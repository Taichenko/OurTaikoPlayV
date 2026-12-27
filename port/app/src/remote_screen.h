// Remote two-player play's room (RemoteRoomScene.cs), and what the room asks of the game on whatever screen is up
// (RemoteDirector.cs): the ways into a room, the waiting for somebody, whose song it is, each one's course and options,
// and how it ended. It knows the room from remote.h alone, whose services a test may replace; the game brings the
// presses, the sounds, the sign-in panel, the two Dons and nameplates, and the way to other screens (remote_scene.c).
//
//   entering:       remote_screen_open(&r, 1), once remote_screen_ready() under the cover
//   a frame:        wish = remote_screen_update(&r, dt, pressed);  then remote_screen_sounds(&r), remote_screen_draw(&r)
//   leaving:        remote_screen_close(&r), which gives every picture back
//   other screens:  remote_screen_follow(&r, dt) every frame, remote_screen_lines(&r, at) over what they draw, and back
//                   here remote_screen_open(&r, 0)
//
// It alone takes the session's events (remote_take), and looks at it (remote_look) but while a play does (remote_play.h):
// `now` is good until the next frame.
//
// Only a build with the rooms has any of it (OTPV_ROOMS).
#ifndef OTPV_REMOTE_SCREEN_H
#define OTPV_REMOTE_SCREEN_H

#include "remote_flow.h"

#ifdef OTPV_ROOMS

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { REMOTE_BY_MATCH, REMOTE_BY_ROOM, REMOTE_BY_NUMBER } RemoteWay;

// What the game has to do for it.
typedef enum {
  REMOTE_WISH_NOTHING,
  REMOTE_WISH_SIGN_IN,  // LoginPanel.Ask: the panel, then remote_screen_signed_in
  REMOTE_WISH_LEAVE     // back to Entry
} RemoteWish;

enum { REMOTE_SOUND_DON = 1, REMOTE_SOUND_KA = 2, REMOTE_SOUND_JOINED = 4, REMOTE_SOUND_STARTED = 8 };

// PlayOptions, of which this mode has these four alone: it is played by hand and judged as usual.
typedef struct { int speed, inverse, display, random; } RemoteOptions;

typedef struct {
  const RemoteState* now;  // remote_look's
  int up;                  // the room screen itself is
  int in_play;             // the play is: the game says so
  RemoteView view;
  Plates ui;
  CodePad pad;
  RoomToast toast;
  RoomSure sure;           // AskLeave
  unsigned sounds;         // since they were last asked for
  RemoteWish wish;
  int has_left;            // on the way to Entry: nothing is taken any more
  float clock;             // of the waiting's rings
  int unseen;              // a partner who has come is not to be seen yet, and their seat still looks empty: the game says so
  int ahead;               // remote_screen_ahead: what it is at
  float title_sec;         // for so long the song just picked has waited for its characters

  int entering;            // the number
  char message[256];       // under the menu's boards, or the keypad
  int way;                 // RemoteWay
  char number[ROOM_CODE_DIGITS + 1];
  int joins;               // a way in was chosen, and may be tried again after a sign-in
  int asked_to_sign_in, signing_in;
  char asked_for[ROOM_CODE];
  int find_again;          // FindAgain: the next opening looks for another partner

  // RemoteDirector's, of the session
  int in_session;
  int met;                 // the first meeting has been shown: the song may be picked
  float meeting;           // seconds of it
  int draining, was_reconnecting;
  int told_in;             // the phase the toast is of
  int pending, launched;   // rounds: to be played once this screen can go; the last begun
  char failure[256];       // why the last round came to nothing, until another begins or another song is up

  // the room's song. The game says what it has listed: `songs` may change at any time.
  const OtpvSongEntry* songs;
  int song_count;
  char song_id[REMOTE_ID + 20];
  unsigned song_looked;
  const OtpvSongEntry* song_listed;
  int has_song;            // this game can play it
  char title[96], subtitle[96];

  // the own setup
  RemoteOptions defaults;  // the player's own, the game's to fill in
  int last_course;         // LastDifficulty: likewise, and chosen here
  int course;              // -1 without one
  RemoteOptions options;
  char chosen_for[REMOTE_ID + 20];
  int chosen_round;
} RemoteScreen;

int remote_screen_ready(void);             // every frame while it is coming: 1 once its pictures are there
const char* remote_screen_picture(int i);  // by number, NULL after the last
void remote_screen_open(RemoteScreen* r, int visit);  // `visit`: from Entry, else from another screen of the mode
void remote_screen_close(RemoteScreen* r);

RemoteWish remote_screen_update(RemoteScreen* r, float dt_sec, uint32_t pressed);
RemoteWish remote_screen_tap(RemoteScreen* r, int x, int y);
void remote_screen_signed_in(RemoteScreen* r, int joined);  // the panel has closed
unsigned remote_screen_sounds(RemoteScreen* r);
// The backdrop, then who sits at `seat` with the Don and the nameplate there, then the rest over them.
typedef enum { REMOTE_NOBODY, REMOTE_OWN, REMOTE_OTHER } RemoteSitter;
RemoteSitter remote_screen_sitter(const RemoteScreen* r, int seat);
void remote_screen_draw_back(const RemoteScreen* r);
void remote_screen_draw(const RemoteScreen* r);
void remote_screen_draw_seat(const RemoteScreen* r, int seat);  // one that waits for somebody
void remote_screen_draw_ahead(int part);  // text.h's text_only_asked: what comes up at a press
// Once a frame while the room is up: has the characters made of all that it may say without the player's doing.
void remote_screen_ahead(RemoteScreen* r);
void remote_screen_select_ahead(RemoteScreen* r);  // the same over song select
#define REMOTE_AHEAD_PARTS 2
#define REMOTE_SEAT_X(seat) ((seat) ? 1620.0f : 300.0f)
#define REMOTE_DON_Y 640.0f
#define REMOTE_PLATE_Y 664.0f

// ---- wherever the player is (RemoteDirector) ----
void remote_screen_follow(RemoteScreen* r, float dt_sec);  // remote_screen_update has it done already
int remote_screen_ask_leave(RemoteScreen* r);              // AskLeave: 1 once the room is being left
void remote_screen_say(RemoteScreen* r, const char* text); // Toast
void remote_screen_forget(RemoteScreen* r);                // what is left of a session that is over
// What stands over a screen: at song select the banner too, stacked in its corner, elsewhere than on the mode's own
// screens only what was just said.
void remote_screen_lines(const RemoteScreen* r, RemotePlace at);
void remote_banner_text(const RemoteScreen* r, char* out, size_t size);
const char* remote_notice_line(const RemoteScreen* r, RemotePlace at);
int remote_idle_seconds(const RemoteState* s, double now);  // until the room closes for want of anything happening, -1 while that is far off
void remote_idle_text(const RemoteState* s, double now, char* out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_ROOMS
#endif  // OTPV_REMOTE_SCREEN_H
