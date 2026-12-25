// The ranking of a round (MultiRoomScene.Build.cs: BuildResult), one of the views of room_screen.c, which has its plates
// pressed: "ok" and "stamps".
#ifndef OTPV_ROOM_RESULT_H
#define OTPV_ROOM_RESULT_H

#include "room_screen.h"

#ifdef OTPV_ROOMS

#ifdef __cplusplus
extern "C" {
#endif

const char* room_result_place(Plates* ui, int in_room, int stamps_open);  // returns what to settle on
void room_result_draw(const RoomScreen* r);  // all but the plates that draw themselves
const char* room_result_picture(int i);      // what room_screen.c has not already, NULL after the last

#ifdef __cplusplus
}
#endif

#endif  // OTPV_ROOMS
#endif  // OTPV_ROOM_RESULT_H
