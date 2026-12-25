// What one play's backdrop is made of, as the stage draws it (stage.c), and where its files are. Which it is
// stage_downloads.h chooses.
#ifndef OTPV_STAGE_PLAN_H
#define OTPV_STAGE_PLAN_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The part folders, as a catalog has them.
enum { STAGE_HEADER, STAGE_SCENE, STAGE_CLEAR, STAGE_DANCERS, STAGE_FOOTER, STAGE_CROWD, STAGE_RENDA, STAGE_CHIBI, STAGE_PARTS };
#define STAGE_NAME 64
#define STAGE_SPREADS 64
#define STAGE_DANCERS_MOST 5

typedef struct {
  char sets[STAGE_PARTS][STAGE_NAME];  // "" where it has none; of STAGE_DANCERS the troupe's, without a dancer's number
  int clear_none;                      // the scene plays no clear clip of its own either
  int sync_clear;                      // StageSet.syncClear, of the header
  int two;                             // StageMode.Double: a header over each of two lanes, and the scene not at all
  int members, dance, leave[STAGE_DANCERS_MOST], lead_first, movie;  // StageTroupe
  int spreads;
  float spread[STAGE_SPREADS][2];      // StageSet.hitSpread, of the renda
} StagePlan;

enum { STAGE_SINGLE, STAGE_DAN, STAGE_PRACTICE, STAGE_DOUBLE };  // StageMode

// The Stage folder beside the player's songs and Resources/Stage, where the fetched ones are; the game's own are at
// stage_root(). Before the network starts: it makes locks (threads_vita.h).
void stage_library_start(const char* data_dir);

// Where one of the plan's files is: the player's (place 0), then the fetched (1), then the game's (2). Returns the first
// place from `place` on that has it, or -1. Reads the card.
int stage_file(int part, const char* name, int place, char* path, size_t size);

// A play's backdrop out of what is here. Reads the card.
// `seed`: StageAsk's.
void stage_choose_here(const char* const* presets, int count, int mode, uint32_t seed, StagePlan* out);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_STAGE_PLAN_H
