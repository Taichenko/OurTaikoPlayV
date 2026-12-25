// The two players on the loading curtain of a song played with a remote partner (RemoteLoadView.cs), under the song's
// title and in place of the hint: 1P on the left and 2P on the right, each with how far their game is. The Dons and the
// nameplates over them are remote_scene.c's.
#ifndef OTPV_REMOTE_LOAD_H
#define OTPV_REMOTE_LOAD_H

#include "remote_flow.h"

#ifdef OTPV_ROOMS

#ifdef __cplusplus
extern "C" {
#endif

RemoteLoad remote_load_at(const RemoteState* s, int seat);
void remote_load_draw(const RemoteState* s, float alpha);  // as the title: curtain_info
void remote_load_draw_ahead(void);  // text.h's text_only_asked

#define REMOTE_LOAD_X(seat) ((seat) ? 1360.0f : 560.0f)
#define REMOTE_LOAD_DON_Y 860.0f
#define REMOTE_LOAD_DON_SCALE 0.7f
#define REMOTE_LOAD_PLATE_Y 880.0f

#ifdef __cplusplus
}
#endif

#endif  // OTPV_ROOMS
#endif  // OTPV_REMOTE_LOAD_H
