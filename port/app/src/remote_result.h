// The result of a song played with a remote partner (ResultScene.Remote.cs): both players' numbers one under the other,
// 1P above and 2P below on either machine, over the own result as after any play. The partner's row has numbers only once
// their own game has reported them, and says until then, or when it never will, how that is. Nobody is named the winner.
//
// It is drawn from what the play left (remote_outcome.h) and from the room alone; remote_scene.c has the sounds, the two
// Dons and nameplates, and what a plate does.
#ifndef OTPV_REMOTE_RESULT_H
#define OTPV_REMOTE_RESULT_H

#include "remote_flow.h"
#include "remote_outcome.h"

#ifdef OTPV_ROOMS

#ifdef __cplusplus
extern "C" {
#endif

const char* remote_result_picture(int i);  // by number, NULL after the last
// RemoteClosed: why the room it was played in is no more, "" once nothing is known of it any longer; NULL while it is there.
const char* remote_result_closed(const RemoteOutcome* o, const RemoteState* s);
// Its plates: "again" and "leave" with a room, "find" and "exit" without one, "details" (the own result) with either.
void remote_result_place(Plates* ui, const RemoteOutcome* o, const RemoteState* s, int draining);
void remote_result_draw(const Plates* ui, const RemoteOutcome* o, const RemoteState* s, int draining);  // all under the Dons
void remote_result_draw_ahead(void);  // text.h's text_only_asked: what is only known later

#define REMOTE_ROW_Y(seat) ((seat) ? 610.0f : 330.0f)
#define REMOTE_ROW_DON_X 178.0f
#define REMOTE_ROW_DON_SCALE 0.62f
#define REMOTE_ROW_PLATE_X 474.0f

#ifdef __cplusplus
}
#endif

#endif  // OTPV_ROOMS
#endif  // OTPV_REMOTE_RESULT_H
