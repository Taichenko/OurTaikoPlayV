// The host preview on Windows has no libcurl: the game runs as if it had no online side.
#include "net.h"

bool net_start(const std::string&) { return false; }
void net_stop() {}
void net_log(const char*) {}
NetClient::NetClient() : handle_(nullptr) {}
NetClient::~NetClient() {}
NetReply NetClient::send(const NetRequest&, const std::atomic<bool>&) { return {}; }
NetHash::NetHash() : state_(nullptr) {}
NetHash::~NetHash() {}
void NetHash::add(const void*, size_t) {}
std::string NetHash::digest() { return std::string(32, 0); }
std::string net_aes(bool, const std::string&, const std::string&, const std::string&) { return ""; }
std::string net_random(size_t size) { return std::string(size, 0); }
