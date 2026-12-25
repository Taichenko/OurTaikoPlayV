#include "net.h"

#include <curl/curl.h>

#ifdef __vita__
#include <malloc.h>
#include <netdb.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>

#include "log_vita.h"
#endif

#include <cstdio>
#include <ctime>
#include <mutex>

namespace {

std::string g_ca_file;
#if defined(__vita__) && defined(OTPV_BENCH)
std::string g_proxy;  // run-vita3k.sh: the computer's own, where it reaches the network through one alone
#endif

#ifdef __vita__
// The certificates of `g_ca_file`, read once for every connection: libcurl reads them anew for each client, which
// is most of what a first handshake costs. Kept only when it is whole: with some of them missing, servers would be
// refused for the rest of the run.
X509_STORE* g_trusted;
std::mutex g_trusted_mutex;

// OpenSSL says "malloc failure" for more than memory: how many semaphores the console still gives (one of VitaSDK's
// locks takes 7, so that a single one says little), and the heap.
void log_means() {
  SceUID made[32];
  int n = 0, last = 0;
  while (n < 32 && (last = sceKernelCreateSema("otpv_test", 0, 0, 1, nullptr)) >= 0) made[n++] = last;
  for (int i = 0; i < n; ++i) sceKernelDeleteSema(made[i]);
  const struct mallinfo heap = mallinfo();
  log_line("net: %d of 32 semaphores to be had, 0x%08X; heap: %d KB taken so far, %d of them free", n, (unsigned)(last < 0 ? last : 0),
           (int)(heap.arena / 1024), (int)(heap.fordblks / 1024));
}

X509_STORE* trusted() {
  std::lock_guard<std::mutex> lock(g_trusted_mutex);
  if (g_trusted) return g_trusted;
  FILE* file = fopen(g_ca_file.c_str(), "r");
  if (!file) return nullptr;
  setvbuf(file, nullptr, _IOFBF, 32 * 1024);
  ERR_clear_error();
  X509_STORE* store = X509_STORE_new();
  int n = 0;
  while (X509* one = store ? PEM_read_X509(file, nullptr, nullptr, nullptr) : nullptr) {
    const int added = X509_STORE_add_cert(store, one);
    X509_free(one);
    if (!added) break;
    ERR_clear_error();
    ++n;
  }
  const unsigned long error = ERR_peek_error();  // the file's end is one: no further certificate begins
  const bool whole = n && !ferror(file) && ERR_GET_LIB(error) == ERR_LIB_PEM && ERR_GET_REASON(error) == PEM_R_NO_START_LINE;
  char why[160];
  ERR_error_string_n(error, why, sizeof why);
  ERR_clear_error();
  fclose(file);
  if (!whole) {
    log_line("net: only %d certificates could be read: %s", n, why);
    log_means();  // while what was read still has its share
    X509_STORE_free(store);
    return nullptr;  // libcurl reads them itself, and the next request tries this again
  }
  log_line("net: %d certificates", n);
  X509_STORE_set_flags(store, X509_V_FLAG_TRUSTED_FIRST | X509_V_FLAG_PARTIAL_CHAIN);  // as libcurl does
  return g_trusted = store;
}

CURLcode trust(CURL*, void* context, void* store) {
  SSL_CTX_set1_cert_store((SSL_CTX*)context, (X509_STORE*)store);
  return CURLE_OK;
}
#endif

struct Transfer {
  CURL* curl;
  const NetRequest* request;
  NetReply* reply;
  const std::atomic<bool>* cancel;
};

size_t on_body(char* data, size_t, size_t size, void* user) {
  Transfer* t = (Transfer*)user;
  if (t->request->sink) {
    long status = 0;
    curl_easy_getinfo(t->curl, CURLINFO_RESPONSE_CODE, &status);
    if (status == 200) return t->request->sink(data, size) ? size : 0;
  }
  if (t->reply->body.size() + size > t->request->limit) return 0;
  t->reply->body.append(data, size);
  return size;
}

int on_progress(void* user, curl_off_t, curl_off_t got, curl_off_t, curl_off_t) {
  const Transfer* t = (const Transfer*)user;
  if (!t->cancel->load()) return 0;
  return t->request->keep_on && t->request->keep_on((long long)got) ? 0 : 1;
}

// OnlineEndpoint.NetworkCode
const char* network_code(CURLcode result) {
  switch (result) {
    case CURLE_COULDNT_RESOLVE_HOST: return "NETWORK_DNS_ERROR";
    case CURLE_COULDNT_RESOLVE_PROXY: return "NETWORK_PROXY_DNS_ERROR";
    case CURLE_COULDNT_CONNECT: return "NETWORK_CONNECT_ERROR";
    case CURLE_OPERATION_TIMEDOUT: return "NETWORK_TIMEOUT";
    case CURLE_PEER_FAILED_VERIFICATION: return "TLS_CERTIFICATE_VERIFY_FAILED";
    case CURLE_SSL_CONNECT_ERROR: return "TLS_HANDSHAKE_FAILED";
    default: return "NETWORK_ERROR";
  }
}

// The log names the host alone: what follows it may say who plays.
std::string host_of(const std::string& url) {
  const size_t from = url.find("://");
  return from == std::string::npos ? "?" : url.substr(from + 3, url.find('/', from + 3) - from - 3);
}

}  // namespace

void net_log(const char* line) {
#ifdef __vita__
  log_line("%s", line);
#else
  (void)line;
#endif
}

#ifdef __vita__
extern "C" X509_STORE* net_trusted(void) { return trusted(); }

// curl takes any answer but 0 for "this is an IP address" when it checks a certificate's name. The
// console answers 0 to a host name, Vita3K an error. (CMakeLists.txt: --wrap=inet_pton)
extern "C" int __real_inet_pton(int family, const char* text, void* address);
extern "C" int __wrap_inet_pton(int family, const char* text, void* address) {
  const int found = __real_inet_pton(family, text, address);
  return found < 0 ? 0 : found;
}

// VitaSDK's keeps the address it found in one place for all threads: of two that ask at once, one may be sent to the
// other's server, whose certificate is then refused. Each thread has its own here. (--wrap=gethostbyname)
extern "C" struct hostent* __wrap_gethostbyname(const char* name) {
  static thread_local SceNetInAddr address;
  static thread_local char* addresses[2];
  static thread_local struct hostent host;
  const int resolver = sceNetResolverCreate("otpv", nullptr, 0);
  if (resolver < 0) return nullptr;
  const int error = sceNetResolverStartNtoa(resolver, name, &address, 0, 0, 0);
  sceNetResolverDestroy(resolver);
  if (error < 0) return nullptr;
  addresses[0] = (char*)&address;
  addresses[1] = nullptr;
  host.h_name = (char*)name;
  host.h_aliases = nullptr;
  host.h_addrtype = SCE_NET_AF_INET;
  host.h_length = sizeof address;
  host.h_addr_list = addresses;
  return &host;
}
#endif

bool net_start(const std::string& ca_file) {
  g_ca_file = ca_file;
#ifdef __vita__
  { std::lock_guard<std::mutex> lock(g_trusted_mutex); }  // made now (threads_vita.h)
#ifdef OTPV_BENCH
  if (FILE* file = fopen("ux0:data/ourtaiko/bench_proxy.txt", "r")) {
    char line[256] = "";
    if (fscanf(file, "%255s", line) == 1) {
      g_proxy = line;
      g_ca_file = "ux0:data/ourtaiko/bench_ca.pem";
    }
    fclose(file);
  }
#endif
  static char memory[1024 * 1024] __attribute__((aligned(64)));
  sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
  SceNetInitParam param = {memory, sizeof memory, 0};
  const int net = sceNetInit(&param);
  if (net < 0 && net != (int)SCE_NET_ERROR_EBUSY) return false;
  sceNetCtlInit();
  net_random_start();
#endif
  return curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
}

void net_stop() {
  curl_global_cleanup();
#ifdef __vita__
  X509_STORE_free(g_trusted);
  g_trusted = nullptr;
  sceNetCtlTerm();
  sceNetTerm();
#endif
}

NetClient::NetClient() : handle_(curl_easy_init()) {}
NetClient::~NetClient() {
  if (handle_) curl_easy_cleanup((CURL*)handle_);
}

NetReply NetClient::send(const NetRequest& request, const std::atomic<bool>& cancel) {
  NetReply reply;
  CURL* curl = (CURL*)handle_;
  if (!curl || cancel.load()) return reply;
  Transfer transfer = {curl, &request, &reply, &cancel};
  curl_easy_reset(curl);  // the connection stays
  curl_easy_setopt(curl, CURLOPT_URL, request.url.c_str());
  curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
#ifdef __vita__
  X509_STORE* const store = trusted();
  if (store) {
    curl_easy_setopt(curl, CURLOPT_CAINFO, nullptr);
    curl_easy_setopt(curl, CURLOPT_CAPATH, nullptr);
    curl_easy_setopt(curl, CURLOPT_SSL_CTX_FUNCTION, trust);
    curl_easy_setopt(curl, CURLOPT_SSL_CTX_DATA, store);
  }
#else
  const void* const store = nullptr;
#endif
  if (!store && !g_ca_file.empty()) curl_easy_setopt(curl, CURLOPT_CAINFO, g_ca_file.c_str());
#if defined(__vita__) && defined(OTPV_BENCH)
  if (!g_proxy.empty()) curl_easy_setopt(curl, CURLOPT_PROXY, g_proxy.c_str());
#endif
  curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
  curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, (long)request.timeout_sec);
  curl_easy_setopt(curl, CURLOPT_USERAGENT, "OurTaikoPlay (PS Vita)");
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, on_body);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &transfer);
  curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, on_progress);
  curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &transfer);
  curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
  struct curl_slist* headers = curl_slist_append(nullptr, "Accept: */*");
  if (request.gzip_as_is) headers = curl_slist_append(headers, "Accept-Encoding: gzip");
  else curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "gzip");
  if (!request.key.empty()) headers = curl_slist_append(headers, ("Idempotency-Key: " + request.key).c_str());
  if (!request.bearer.empty()) headers = curl_slist_append(headers, ("Authorization: Bearer " + request.bearer).c_str());
  if (!request.body.empty()) {
    headers = curl_slist_append(headers, "Content-Type: application/json");
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)request.body.size());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request.body.c_str());
  }
  if (request.method != "GET") curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, request.method.c_str());
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
  char why[CURL_ERROR_SIZE] = "";
  curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, why);
  const CURLcode result = curl_easy_perform(curl);
  curl_slist_free_all(headers);
  curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, nullptr);
#ifdef __vita__
  if (result != CURLE_OK && result != CURLE_ABORTED_BY_CALLBACK && !quiet) {
    // A certificate is refused when the console's clock is wrong, and nothing answers without Wi-Fi.
    int state = -1;
    sceNetCtlInetGetState(&state);
    const time_t now = time(nullptr);
    char day[32] = "";
    if (const struct tm* t = gmtime(&now)) strftime(day, sizeof day, "%Y-%m-%d %H:%M", t);
    long error = 0;
    curl_easy_getinfo(curl, CURLINFO_OS_ERRNO, &error);
    log_line("net: %s: %s (curl %d, errno %ld); Wi-Fi state %d, clock %s UTC", host_of(request.url).c_str(),
             why[0] ? why : curl_easy_strerror(result), (int)result, error, state, day);
    if (result == CURLE_OUT_OF_MEMORY || result == CURLE_SSL_CONNECT_ERROR || result == CURLE_SSL_CACERT_BADFILE) log_means();
  }
#endif
#ifdef OTPV_BENCH
  curl_off_t took = 0, came = 0;
  curl_easy_getinfo(curl, CURLINFO_TOTAL_TIME_T, &took);
  curl_easy_getinfo(curl, CURLINFO_SIZE_DOWNLOAD_T, &came);
  curl_off_t named = 0, met = 0, sealed = 0, first = 0;
  curl_easy_getinfo(curl, CURLINFO_NAMELOOKUP_TIME_T, &named);
  curl_easy_getinfo(curl, CURLINFO_CONNECT_TIME_T, &met);
  curl_easy_getinfo(curl, CURLINFO_APPCONNECT_TIME_T, &sealed);
  curl_easy_getinfo(curl, CURLINFO_STARTTRANSFER_TIME_T, &first);
  sceClibPrintf("OTPV_BENCH net: curl %d (%s) in %d ms, %d bytes; name %d, connected %d, TLS %d, first byte %d; %s\n", (int)result, why,
                (int)(took / 1000), (int)came, (int)(named / 1000), (int)(met / 1000), (int)(sealed / 1000), (int)(first / 1000),
                host_of(request.url).c_str());
#endif
  if (result == CURLE_OK) {
    long status = 0;
    curl_off_t after = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_getinfo(curl, CURLINFO_RETRY_AFTER, &after);
    reply.status = (int)status;
    reply.retry_after = (int)after;
    if (status >= 400 && !quiet) net_log(("net: " + host_of(request.url) + ": HTTP " + std::to_string(status)).c_str());
  } else {
    reply.timed_out = result == CURLE_OPERATION_TIMEDOUT;
    reply.code = network_code(result);
    // Shown to the player. libcurl's "Out of memory" is also what it says when OpenSSL cannot begin, and it blames the
    // certificates' file when they cannot be kept; the log has why.
    const bool unsure = result == CURLE_OUT_OF_MEMORY || result == CURLE_SSL_CACERT_BADFILE;
    reply.body = unsure ? "no secure connection, curl " + std::to_string((int)result) : curl_easy_strerror(result);
  }
  return reply;
}
