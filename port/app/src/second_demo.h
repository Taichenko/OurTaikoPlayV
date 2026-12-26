// A second lane without a server, for the pictures, the tests and OTPV_BENCH: somebody who plays the player's song by
// a made-up record. The game itself has no way here.
#ifndef OTPV_SECOND_DEMO_H
#define OTPV_SECOND_DEMO_H

#include "game.h"

#ifdef __cplusplus
extern "C" {
#endif

// As a ghost battle has it, or as a player at another console would come in, who is out of reach for a while.
typedef enum { SECOND_GHOST, SECOND_REMOTE } SecondDemo;
#define DEMO_LOST_FROM_MS 13000.0 // of the music
#define DEMO_LOST_TO_MS 14500.0
// The next song played has it. `course` is the other's, of the song's list, -1 for the player's.
void second_demo(OtpvGame* g, SecondDemo kind, int own_below, int course);
// On the ghost screen: a battle on the list's first song, its hardest course, as if its play had been picked there.
int battle_demo(OtpvGame* g);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_SECOND_DEMO_H
