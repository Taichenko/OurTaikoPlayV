// A round of マルチ演奏 while it is loaded and played (MultiMode.cs, MultiHudView.cs, and MultiDirector.TryLaunch): the
// room's song and this player's course of it, what the room is told, when it lets the song begin, and the scoreboard
// along the top. It knows the room from multi.h and room_screen.h and nothing of the game, which asks it:
//
//   launch:  room_play_begin, then the song is loaded as any other; room_play_failed when it cannot be
//   play:    room_play_update every frame, once the scene has opened also room_play_wait until ROUND_BEGINS;
//            room_play_finish as the ending begins
//   leaving: room_play_leave with every frame's press, and room_play_end back on the rooms' screen
#ifndef OTPV_ROOM_PLAY_H
#define OTPV_ROOM_PLAY_H

#include "room_screen.h"

#ifdef OTPV_ROOMS

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {  // one of the round's players
  char id[MULTI_ID], name[96], avatar[256];
  char picture[256];  // the file of it, "" until there is one
  int slot;
  int clear_points;   // their course clears at so many of 10000
  int mine, loaded;
} RoundCard;

typedef struct {
  int round;           // the room's number of it; 0: none is on
  OtpvSongEntry song;  // the room's own copy goes with the next room it hears of
  int slot;            // the player's course, of song.courses
  int over_room;       // the curtain closes over the rooms' screen, else over song select
  int waiting;         // loaded, and the others are not
  int off;             // left for the room before its end (MultiMode.Aborted)

  int said_loaded, said_finish;
  int was_cut;         // the connection has been gone since: what was said then is said again
  MultiPlay now, told; // the play as it is, and as the room last heard of it
  int cleared, has_told;
  float quiet;         // seconds since then
  RoomSure leave;

  RoundCard cards[MULTI_MEMBERS];
  int card_count;
  unsigned rooms;      // MultiState.rooms the cards were made of
} RoomPlay;

int room_play_due(const RoomScreen* r);  // the room has a play for this player that was not begun yet
// TryLaunch, of the room's song, NULL for none and why (room_song): 1 when `p` is that play, else the room and the player
// are told that there is none to be had.
int room_play_begin(RoomPlay* p, RoomScreen* r, const OtpvSongEntry* song, const char* code);
void room_play_failed(RoomPlay* p, const char* code);  // it could not be loaded
void room_play_end(RoomPlay* p);

// Every frame while the play is up; `now` is how it stands, `begun` whether its song runs.
void room_play_update(RoomPlay* p, const RoomScreen* r, const MultiPlay* now, int cleared, int begun, float dt_sec);
typedef enum {
  ROUND_WAITS,
  ROUND_BEGINS,
  ROUND_IS_OFF  // back to the room: it is gone, has gone on without this player, or they left
} RoundStart;
RoundStart room_play_wait(RoomPlay* p, RoomScreen* r, int leave_pressed);
// Back, or the plate, was pressed: 1 for the second time within three seconds, which leaves the room.
int room_play_leave(RoomPlay* p, RoomScreen* r);
void room_play_finish(RoomPlay* p);

// The scoreboard, the plate that leaves and what is said while the others load.
#define ROUND_TOAST_Y 640.0f  // MultiDirector: clear of the lane and the scoreboard
// No card is left of `from`, where something else of the play ends.
void room_play_draw(const RoomPlay* p, const RoomScreen* r, float from);
float room_play_cards_end(const RoomPlay* p, float from);
void room_play_draw_ahead(const RoomPlay* p);  // text.h's text_only_asked: its names, and what its numbers are made of
int room_play_on_leave(int x, int y);  // a finger, in design pixels
const char* room_play_picture(int i);  // by number, NULL after the last
uint32_t room_rank_color(int rank);    // MultiHudView.RankColor

#ifdef __cplusplus
}
#endif

#endif  // OTPV_ROOMS
#endif  // OTPV_ROOM_PLAY_H
