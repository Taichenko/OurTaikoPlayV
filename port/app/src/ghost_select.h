// ゴーストバトル's own screen (Scenes/GhostSelectScene.cs): the servers, their categories, the plays others have
// recorded, and the two scores after a battle. Entry has no board for it while there is no battle: tests and the
// bench's script open it, with switch_scene(g, OTPV_SCREEN_GHOST_SELECT).
#ifndef OTPV_GHOST_SELECT_H
#define OTPV_GHOST_SELECT_H

#include "game.h"
#include "online_replays.h"

// GhostMatch and its song: all that a battle is played with.
typedef struct {
  Replay* record;
  OtpvSongEntry song;  // a copy, without what a search looks through; its files are not fetched yet
  int song_at;         // where it is in g->songs, -1 for one that is in no list
  int course, side;    // the block both lanes play: OtpvCourseInfo.course_id and .side
  char nickname[64];   // "" for a player without one
  char score_id[65];
  int server;
  long long score;     // as the server lists it
} GhostMatch;
void ghost_match_free(GhostMatch* match);

// The battle's end of it: called once a play was picked and all of the match is here. It takes the match over, for
// ghost_match_free, begins and returns 1; or it returns 0 and leaves it. While there is none the screen says that it
// could not start the battle. The screen is still there to be drawn under a closing curtain: call ghost_select_leave
// once nothing shows of it.
extern int (*ghost_battle_begin)(OtpvGame* g, GhostMatch* match);

typedef struct {
  int score, good, ok, bad, max_combo, rolls;
  int crown;          // 0 none, 1 clear, 2 full combo, 3 donderful combo
  int course, level;
} GhostSide;
typedef struct {
  char title[96], player_name[64], ghost_name[64];
  GhostSide player, ghost;
} GhostOutcome;
// Back from a battle that was played to its end: before switch_scene. The screen then opens on the two results, and
// closing them returns to the play that was picked. Without this it opens on the servers.
void ghost_select_show(const GhostOutcome* outcome);

// ---- for game.c ----
void ghost_select_enter(OtpvGame* g);
void ghost_select_leave(OtpvGame* g);  // its pictures, lists and questions
void ghost_select_free(void);          // the lists and questions alone
void ghost_select_update(OtpvGame* g, float dt_sec, uint32_t pressed);
void ghost_select_tap(OtpvGame* g, int x, int y);
void ghost_select_draw(const OtpvGame* g);

#endif  // OTPV_GHOST_SELECT_H
