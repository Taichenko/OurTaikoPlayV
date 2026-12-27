// What online.cpp needs of the platform: HTTPS requests (net.cpp, on libcurl), SHA-256, AES-256-CBC
// and random bytes (net_crypto.cpp, on OpenSSL or macOS's CommonCrypto). net_none.cpp stands in for
// both where there is neither.
#ifndef OTPV_NET_H
#define OTPV_NET_H

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

// Certificates are checked against `ca_file` (the system's own when it is empty).
bool net_start(const std::string& ca_file);
void net_stop();
void net_log(const char* line);  // into the console's log.txt; nothing elsewhere

struct NetRequest {
  std::string url;                  // https only
  std::string method = "GET";
  std::string body;                 // JSON, sent when not empty
  std::string bearer;
  std::string key;                  // the Idempotency-Key
  int timeout_sec = 15;
  bool gzip_as_is = false;          // asks for gzip and hands it over packed
  size_t limit = 4u << 20;          // of `body` in the reply
  std::function<bool(const char*, size_t)> sink;  // takes a 200's body instead; false gives up
  // Asked again and again once it is cancelled, with the bytes that are here: true lets it go on. Giving up closes
  // the connection. Without it a request ends when it is cancelled.
  std::function<bool(long long)> keep_on;
};

struct NetReply {
  int status = 0;       // 0: there was no answer
  bool timed_out = false;
  const char* code = "";  // why there was none: OnlineEndpoint.NetworkCode's
  int retry_after = 0;
  std::string body;
};

// One connection, kept between requests; for one thread.
class NetClient {
 public:
  NetClient();
  ~NetClient();
  NetReply send(const NetRequest& request, const std::atomic<bool>& cancel);
  bool quiet = false;  // what goes wrong is not logged: the same was a moment ago

 private:
  void* handle_;
};

class NetHash {  // SHA-256
 public:
  NetHash();
  ~NetHash();
  NetHash(const NetHash&) = delete;
  NetHash& operator=(const NetHash&) = delete;
  void add(const void* data, size_t size);
  std::string digest();  // 32 bytes

 private:
  void* state_;
};

// PKCS7 padding; "" when it does not decrypt.
std::string net_aes(bool encrypt, const std::string& key, const std::string& iv, const std::string& data);
std::string net_random(size_t size);  // "" where the console has none to give
#ifdef __vita__
// The certificates of net_start's file, read by whoever asks first; NULL when they could not be. Theirs until net_stop.
extern "C" struct x509_store_st* net_trusted(void);
// Has OpenSSL take the console's random numbers as they are. Its port for the Vita seeds a generator of its own from
// them without looking whether they came, and a handshake fails when that generator does. Before anything else of it.
void net_random_start();
#endif

#endif  // OTPV_NET_H
