// What the screens of the rooms, of remote two-player play and of the world mode are put together from, on plates.h:
// the room number's keypad (RoomCodePad.cs), members' cards and rows and stamps (MultiRoomScene.Build.cs,
// MultiPickViews.cs), the lines over a screen (MultiDirector.cs, RemoteDirector.cs) and the two ways to ask whether
// somebody is sure. They know nothing of a network: who has a room fills in a RoomMember. Each part that can be pressed
// has a `..._place` for the update, after which its keys come out of plates.h, and a `..._draw`.
#ifndef OTPV_ROOM_PARTS_H
#define OTPV_ROOM_PARTS_H

#include <stddef.h>

#include "plates.h"

#ifdef __cplusplus
extern "C" {
#endif

// ---- pictures ----
// Every frame while such a screen is coming: 1 once all of them are there. They are read on skin.h's threads.
int room_parts_ready(void);
const char* room_parts_picture(int i);  // by number, NULL after the last
void room_parts_free(void);             // on leaving the last such screen

// ---- the room's number ----
#define ROOM_CODE_DIGITS 5  // RoomCodePad.Length
typedef struct { char digits[ROOM_CODE_DIGITS + 1]; } CodePad;  // all zero: none typed yet
int code_pad_full(const CodePad* p);
void code_pad_type(CodePad* p, int digit);  // nothing once it is full
void code_pad_delete(CodePad* p);
void code_pad_place(Plates* ui, int enabled);  // settle on "key:ok", as upstream does
// What a pressed key of `ui` does. CODE_ENTERED also with digits missing: upstream then says so in a toast.
typedef enum { CODE_NOT_ITS_KEY, CODE_CHANGED, CODE_ENTERED } CodeAct;
CodeAct code_pad_press(CodePad* p, const char* key);
void code_pad_draw(const CodePad* p, const Plates* ui, const char* heading);

void room_number(long long value, char* out, size_t size);  // with its thousands apart; never below zero

// ---- who is in the room ----
typedef enum { ROOM_LOBBY, ROOM_PICKING, ROOM_DRAWN, ROOM_COURSES, ROOM_LOADING, ROOM_PLAYING, ROOM_RESULTS } RoomPhase;
typedef struct {
  char id[72];        // the account's
  char name[128];     // as the server gives it; empty is "玩家"
  char picture[256];  // a file on this device, "" while there is none
  int slot;           // the place in the room, which gives the colour
  int host, mine, connected;
  int away;           // still at their own result screen
  int picked, ready;  // the song, the course
  int in_round, loaded, finished;
  int course, level;  // plate_course's
  long score;
  int stamp;          // the one sent just now, -1 without
} RoomMember;
#define ROOM_CARD_Y 432.0f
// `slots`: how many places the room has, or members when those are more.
float room_card_width(int slots);
float room_card_x(int slots, int i);
// The host's button on somebody's card, "kick:<id>"; upstream has it in the lobby, on every card but the host's own.
void room_card_place_kick(Plates* ui, const RoomMember* m, float x, float y, float width);
void room_card_draw(const Plates* ui, const RoomMember* m, RoomPhase phase, float x, float y, float width);  // m NULL: an open seat

// The same people in rows beside song select. `right`: at that edge of the screen. The plate under them is "stamps", which △
// presses too: upstream's key for it, up, moves the wheel here.
void room_roster_place(Plates* ui, int right);
void room_roster_draw(const RoomMember* members, int count, RoomPhase phase, int right);
float room_roster_middle(int right);
#define ROOM_ROSTER_WIDTH 340.0f
#define ROOM_ROSTER_FOOT 632.0f  // of that plate

// ---- stamps ----
#define ROOM_STAMPS 16
typedef enum { STAMPS_IN_ROOM, STAMPS_OVER_SCREEN } StampsAt;  // under the cards, or over song select with a shade
void room_stamps_place(Plates* ui, StampsAt at);  // settle on "stamp:0"
void room_stamps_draw(const Plates* ui, StampsAt at);
#define STAMP_NOT_ITS_KEY -1
#define STAMP_CLOSE -2
void room_stamps_ahead(void);  // plate_label_ahead of their words, there and over a card
int room_stamp_pressed(const char* key);  // which it is
const char* room_stamp_text(int stamp);
#define ROOM_STAMP_SEC 3.0f  // so long one is seen (MultiRoomScene.StampSeconds)

// ---- lines over a screen ----
typedef enum {
  LINE_BANNER,         // MultiDirector: what the room is waiting for, at the top
  LINE_TOAST,          // MultiDirector: under it
  LINE_INFO,           // MultiRoomScene: the phase in words, under the cards
  LINE_MESSAGE,        // MultiRoomScene: why it did not work, under the menu's boards
  LINE_REMOTE_NOTICE,  // RemoteDirector: beside the room's title
  LINE_REMOTE_TOAST,   // RemoteDirector: at the foot
  LINE_STYLES
} LineStyle;
void room_line_draw(LineStyle style, const char* text);  // nothing for an empty one
int room_line_ahead(LineStyle style, const char* text);  // text.h's text_ahead
void room_banner_draw(const char* text, int urgent);     // LINE_BANNER, in red in a choice's last seconds
void room_line_draw_at(LineStyle style, float x, float y, const char* text);
// RemoteDirector's lines beside the wheel, 440 wide and as high as the text needs: the next one's `top` is returned.
float room_line_draw_corner(LineStyle style, float top, const char* text);
int room_line_corner_ahead(const char* text);  // text.h's text_ahead
#define ROOM_CORNER_TOP 14.0f

typedef struct {
  char text[256];
  float left;  // seconds
} RoomToast;
void room_toast_say(RoomToast* t, const char* text);  // 3.5 s, in place of another
void room_toast_update(RoomToast* t, float dt_sec);
const char* room_toast_text(const RoomToast* t);  // "" when there is none

// ---- is the player sure ----
// How the rooms ask before what cannot be taken back: the first press says in a toast what a second one within 3 s does.
typedef struct {
  char key[PLATE_KEY_BYTES];
  float left;
} RoomSure;
int room_sure(RoomSure* s, RoomToast* toast, const char* key, const char* question);  // 1: go ahead
void room_sure_update(RoomSure* s, float dt_sec);
// The world mode's sheet with the question and two plates (WorldLobbyScene.BuildBlock), over everything else, with a
// focus of its own that begins on the one that does nothing.
typedef struct {
  int open;
  uint32_t color;  // of the plate that does it
  char title[128], question[256], yes[64];
  Plates ui;
} ConfirmBox;
void confirm_open(ConfirmBox* c, const char* title, const char* question, const char* yes, uint32_t color);
typedef enum { CONFIRM_NOTHING, CONFIRM_MOVED, CONFIRM_NO, CONFIRM_YES } ConfirmAct;  // the last two close it
ConfirmAct confirm_input(ConfirmBox* c, uint32_t pressed);
ConfirmAct confirm_tap(ConfirmBox* c, int x, int y);
void confirm_draw(const ConfirmBox* c);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_ROOM_PARTS_H
