#include "room_run.h"

#include <cstdio>

#include "net.h"
#include "online.h"

namespace {

const double ACCOUNT_SEC = 0.25;  // how often it is looked at who plays

RoomSite* site_of(void* user) { return (RoomSite*)user; }
const char* say(RoomSite* s, std::string code) { return (s->code = std::move(code)).c_str(); }

const char* find(void* user, char* url, size_t size, int* protocol) {
  RoomSite* s = site_of(user);
  s->player = rooms_player();
  if (s->player.empty()) return "SIGN_IN_REQUIRED";
  RoomServer found;
  const std::string why = rooms_find(s->way->route, s->way->protocol, *s->giving_up, &found);
  if (!why.empty()) return say(s, why);
  if (found.url.size() >= size) return "CONNECTION_LOST";  // as an address that is none
  memcpy(url, found.url.c_str(), found.url.size() + 1);
  *protocol = found.protocol;
  return "";
}

const char* session(void* user, int renew, char* out, size_t size) {
  RoomSite* s = site_of(user);
  if (s->player.empty()) s->player = rooms_player();
  std::string one;
  std::string why = rooms_session(s->player, renew != 0, *s->giving_up, &one);
  if (why.empty() && one.size() >= size) why = "AUTH_REQUIRED";
  if (why.empty()) memcpy(out, one.c_str(), one.size() + 1);
  volatile char* at = one.empty() ? nullptr : &one[0];
  for (size_t i = 0; i < one.size(); ++i) at[i] = 0;
  return say(s, why);
}

int stays(void* user) {
  RoomSite* s = site_of(user);
  if (*s->giving_up) return 0;
  const double now = grpc_now();
  if (s->player.empty() || now - s->looked < ACCOUNT_SEC) return 1;
  s->looked = now;
  return rooms_player() == s->player;
}

void* link_open(void* user, const char* url, const char* session) {
  const RoomSite* s = site_of(user);
  return room_link_watched(url, s->way->path, session, s->way->max_send, s->watch);
}
void link_send(void*, void* link, const void* message, size_t size) { room_link_send((RoomLink*)link, message, size); }
int link_take(void* user, void* link, RoomHeard* out) {
  GrpcEvent e;
  if (!room_link_take((RoomLink*)link, &e)) return 0;
  *out = {};
  out->ended = e.ended;
  if (e.ended) snprintf(out->code, sizeof out->code, "%s", e.status == GRPC_OK ? "CONNECTION_LOST" : site_of(user)->way->code_of(e.status, e.detail));
  out->data = e.data;
  out->size = e.size;
  out->at = e.at;
  return 1;
}
void link_close(void*, void* link) { room_link_close((RoomLink*)link); }
double clock_now(void*) { return grpc_now(); }
void log_line(void*, const char* line) { net_log(line); }

}  // namespace

RoomServices room_site_services(RoomSite* site) {
  return {find, session, stays, link_open, link_send, link_take, link_close, clock_now, log_line, site, nullptr};
}

bool room_signed_in(const RoomServices* chosen) {
  return chosen && chosen->signed_in ? chosen->signed_in() : online_enabled() && online_current(nullptr);
}
