// Song select in a マルチ演奏 room (SongSelectManager.Multi.cs, SongSelectScene.Multi.cs, and of MultiDirector.cs what
// follows the room there): the player picks a song on the wheel, the room draws one of the picks, which the wheel rolls
// to, and the drawn song's courses open for everybody to take one. The screen is game.c's own; room_select.c decides
// what of it is taken and draws the room over it, and game_parts.h has its functions. What there is to see follows from
// the newest state of the room every frame, whatever the player was at: a folder, a search, the options.
//
// Once the room loads, the round's play begins from here as from the rooms' screen (launch_round in game.c): with
// room_song, the course the room has for this player, and the options as they were left beside the courses.
#ifndef OTPV_ROOM_SELECT_H
#define OTPV_ROOM_SELECT_H

#include "room_screen.h"

#ifdef OTPV_ROOMS

#include "wheel.h"

#define ROOM_PICKS 5  // MultiDirector.ShowDraw
typedef struct {      // SongSelectManager.RoomPick
  char id[MULTI_ID], name[96];
  int slot;
  int unknown;        // of a board without a song: the game does not have it, else it was left to chance
} RoomPick;

typedef struct {
  int on;             // SceneSwitcher.MultiPick
  int opened;         // since the player came from Entry: the wheel stays as it was left (selectPrepared)
  int waiting;        // RoomWaiting: the player's choice is with the room
  int drawing;        // RoomDraw: the wheel is `picks`
  int courses;        // RoomCourse: the wheel is the drawn song alone, its courses open
  int round;          // the last one seen choosing
  int draw_round, course_round;  // those shown, -1 for none
  float unpicking;    // RoomUnpicking: seconds in which the room may still speak of a pick taken back
  int doubt;          // what was said last may not have arrived; the state after `doubted` tells
  unsigned doubted, notices;
  RoomPick picks[ROOM_PICKS];
  int roll_steps, roll_done, reveal;  // `reveal`: the drawn song when it was nobody's pick, else -1
  double roll_from;   // sel_ms, -1 before the first board
  int ticked;         // the second that ticked last
  int stamps_open;
  Plates ui;
} RoomSelect;

#endif  // OTPV_ROOMS
#endif  // OTPV_ROOM_SELECT_H
