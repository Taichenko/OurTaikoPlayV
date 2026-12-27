// What the thread of a room (room_run.h) reaches the outside with, for マルチ演奏's (multi.h) and remote two-player
// play's (remote.h): the site's own, or a test's.
#ifndef OTPV_ROOM_SERVICES_H
#define OTPV_ROOM_SERVICES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ROOM_CODE 32

typedef struct {
  int ended;            // the stream is over, `code` says what that means (grpc_code_of); else a message
  char code[ROOM_CODE];
  const uint8_t* data;  // until the next take
  size_t size;
  double at;
} RoomHeard;

typedef struct {  // all on the room's thread; the first three may wait, but look whether the player still wants it
  const char* (*find)(void* user, char* url, size_t size, int* protocol);     // "" or a code
  const char* (*session)(void* user, int renew, char* session, size_t size);  // likewise
  // 0: to be left, as the player wants out or another account plays by now. Asked every few ms.
  int (*stays)(void* user);
  void* (*open)(void* user, const char* url, const char* session);
  void (*send)(void* user, void* link, const void* message, size_t size);
  int (*take)(void* user, void* link, RoomHeard* out);
  void (*close)(void* user, void* link);  // what was sent before still goes
  double (*now)(void* user);
  void (*log)(void* user, const char* line);
  void* user;
  int (*signed_in)(void);  // whether an account plays, on the game's thread; NULL: the site's answer
} RoomServices;

#ifdef __cplusplus
}
#endif

#endif  // OTPV_ROOM_SERVICES_H
