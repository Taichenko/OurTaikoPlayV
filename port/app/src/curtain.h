// The song loading curtain (SongTransition.cs): closes over song select, stays on frame 55 of
// loading_song while the song loads, and opens over the play screen.
#ifndef OTPV_CURTAIN_H
#define OTPV_CURTAIN_H

#ifdef __cplusplus
extern "C" {
#endif

#define CURTAIN_SEC 0.532f  // SceneSeconds, either way

// The song it shows. Loads its pictures, one a call, or without `wait` as they come from another thread; 0
// once all is there.
int curtain_load(const char* title, const char* subtitle, int wait);
int curtain_ahead(const char* title, const char* subtitle);  // text.h's text_ahead: 1 once both can be drawn
// The line under the title: how an online song's files come along, or in red why they do not.
void curtain_status(const char* text, int error);
const char* curtain_status_text(void);
// SongTransition.ShowTime: draws the closing or the opening half `t` seconds in.
void curtain_draw(float t, int opening);
float curtain_info(float t, int opening);  // how much of the song's title there is by then
void curtain_hintless(int on);  // the players stand where the hint is (RemoteLoadView)
int curtain_status_ahead(const char* text);
// Whether that hides all of the screen behind it.
int curtain_covers(float t, int opening);
void curtain_free(void);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_CURTAIN_H
