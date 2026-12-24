#include "net.h"

#include <curl/curl.h>

#ifdef __vita__
#include <malloc.h>
#include <psp2/kernel/clib.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>

#include "log_vita.h"
#endif

#include <ctime>

namespace {

std::string g_ca_file;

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

int on_progress(void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
  return ((Transfer*)user)->cancel->load() ? 1 : 0;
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
// curl takes any answer but 0 for "this is an IP address" when it checks a certificate's name. The
// console answers 0 to a host name, Vita3K an error. (CMakeLists.txt: --wrap=inet_pton)
extern "C" int __real_inet_pton(int family, const char* text, void* address);
extern "C" int __wrap_inet_pton(int family, const char* text, void* address) {
  const int found = __real_inet_pton(family, text, address);
  return found < 0 ? 0 : found;
}
#endif

bool net_start(const std::string& ca_file) {
  g_ca_file = ca_file;
#ifdef __vita__
  static char memory[1024 * 1024] __attribute__((aligned(64)));
  sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
  SceNetInitParam param = {memory, sizeof memory, 0};
  const int net = sceNetInit(&param);
  if (net < 0 && net != (int)SCE_NET_ERROR_EBUSY) return false;
  sceNetCtlInit();
#endif
  return curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
}

void net_stop() {
  curl_global_cleanup();
#ifdef __vita__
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
  if (!g_ca_file.empty()) curl_easy_setopt(curl, CURLOPT_CAINFO, g_ca_file.c_str());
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
  if (result != CURLE_OK && result != CURLE_ABORTED_BY_CALLBACK) {
    // A certificate is refused when the console's clock is wrong, and nothing answers without Wi-Fi.
    int state = -1;
    sceNetCtlInetGetState(&state);
    const time_t now = time(nullptr);
    char day[32] = "";
    if (const struct tm* t = gmtime(&now)) strftime(day, sizeof day, "%Y-%m-%d %H:%M", t);
    log_line("net: %s: %s (curl %d); Wi-Fi state %d, clock %s UTC", host_of(request.url).c_str(), why[0] ? why : curl_easy_strerror(result),
             (int)result, state, day);
  }
#endif
#ifdef OTPV_BENCH
  curl_off_t took = 0, came = 0;
  curl_easy_getinfo(curl, CURLINFO_TOTAL_TIME_T, &took);
  curl_easy_getinfo(curl, CURLINFO_SIZE_DOWNLOAD_T, &came);
  sceClibPrintf("OTPV_BENCH net: curl %d (%s) in %d ms, %d bytes\n", (int)result, why, (int)(took / 1000), (int)came);
#endif
  if (result == CURLE_OK) {
    long status = 0;
    curl_off_t after = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_getinfo(curl, CURLINFO_RETRY_AFTER, &after);
    reply.status = (int)status;
    reply.retry_after = (int)after;
    if (status >= 400) net_log(("net: " + host_of(request.url) + ": HTTP " + std::to_string(status)).c_str());
  } else {
    reply.timed_out = result == CURLE_OPERATION_TIMEDOUT;
    reply.body = curl_easy_strerror(result);
  }
  return reply;
}
