#include "net.h"

#include <cstdlib>

#ifdef __APPLE__
#include <CommonCrypto/CommonCrypto.h>
#include <CommonCrypto/CommonRandom.h>
#else
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#endif

#ifdef __vita__
#include <psp2/kernel/rng.h>

#include <algorithm>
#include <cstdio>
#endif

#ifdef __APPLE__

NetHash::NetHash() : state_(new CC_SHA256_CTX) { CC_SHA256_Init((CC_SHA256_CTX*)state_); }
NetHash::~NetHash() { delete (CC_SHA256_CTX*)state_; }
void NetHash::add(const void* data, size_t size) { CC_SHA256_Update((CC_SHA256_CTX*)state_, data, (CC_LONG)size); }
std::string NetHash::digest() {
  std::string out(32, 0);
  CC_SHA256_Final((unsigned char*)&out[0], (CC_SHA256_CTX*)state_);
  return out;
}

std::string net_aes(bool encrypt, const std::string& key, const std::string& iv, const std::string& data) {
  std::string out(data.size() + 16, 0);
  size_t size = 0;
  if (key.size() != 32 || iv.size() != 16 ||
      CCCrypt(encrypt ? kCCEncrypt : kCCDecrypt, kCCAlgorithmAES, kCCOptionPKCS7Padding, key.data(), 32, iv.data(),
              data.data(), data.size(), &out[0], out.size(), &size) != kCCSuccess)
    return "";
  out.resize(size);
  return out;
}

std::string net_random(size_t size) {
  std::string out(size, 0);
  if (CCRandomGenerateBytes(&out[0], size) != kCCSuccess) abort();
  return out;
}

#else

NetHash::NetHash() : state_(new SHA256_CTX) { SHA256_Init((SHA256_CTX*)state_); }
NetHash::~NetHash() { delete (SHA256_CTX*)state_; }
void NetHash::add(const void* data, size_t size) { SHA256_Update((SHA256_CTX*)state_, data, size); }
std::string NetHash::digest() {
  std::string out(32, 0);
  SHA256_Final((unsigned char*)&out[0], (SHA256_CTX*)state_);
  return out;
}

std::string net_aes(bool encrypt, const std::string& key, const std::string& iv, const std::string& data) {
  if (key.size() != 32 || iv.size() != 16) return "";
  std::string out(data.size() + 32, 0);
  int first = 0, last = 0;
  EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
  const bool ok = c &&
      EVP_CipherInit_ex(c, EVP_aes_256_cbc(), nullptr, (const unsigned char*)key.data(), (const unsigned char*)iv.data(), encrypt) &&
      EVP_CipherUpdate(c, (unsigned char*)&out[0], &first, (const unsigned char*)data.data(), (int)data.size()) &&
      EVP_CipherFinal_ex(c, (unsigned char*)&out[first], &last);
  EVP_CIPHER_CTX_free(c);
  out.resize(ok ? (size_t)(first + last) : 0);
  return out;
}

#ifdef __vita__

namespace {

// The console's own generator, which gives 64 bytes at most at a time.
int console_bytes(unsigned char* out, int size) {
  for (int at = 0, n; at < size; at += n) {
    n = std::min(size - at, 64);
    const int error = sceKernelGetRandomNumber(out + at, (SceSize)n);
    if (error < 0) {
      char line[80];
      snprintf(line, sizeof line, "net: no random numbers, 0x%08X", (unsigned)error);
      net_log(line);
      return 0;
    }
  }
  return 1;
}
int console_seed(const void*, int) { return 1; }
int console_add(const void*, int, double) { return 1; }
int console_status() { return 1; }

}  // namespace

void net_random_start() {
  static const RAND_METHOD CONSOLE = {console_seed, console_bytes, nullptr, console_add, console_bytes, console_status};
  RAND_set_rand_method(&CONSOLE);
}

std::string net_random(size_t size) {
  std::string out(size, 0);
  return console_bytes((unsigned char*)&out[0], (int)size) ? out : "";
}

#else

std::string net_random(size_t size) {
  std::string out(size, 0);
  if (RAND_bytes((unsigned char*)&out[0], (int)size) != 1) abort();
  return out;
}

#endif

#endif
