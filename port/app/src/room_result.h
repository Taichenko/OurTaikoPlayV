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
int room_result_ready(const MultiResult* of);   // plate_label_ready of all its texts
void room_result_ahead(const MultiState* s);    // has made what can be known of the next one's
const char* room_result_picture(int i);      // what room_screen.c has not already, NULL after the last
// The result screen's word for a count, `h` high and no wider than `max_w`, up to `right` and about `y`.
typedef enum { WORD_GOOD, WORD_OK, WORD_BAD, WORD_ROLLS, WORD_COMBO } ResultWord;
void room_result_word(ResultWord word, float right, float y, float h, float max_w);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_ROOMS
#endif  // OTPV_ROOM_RESULT_H
