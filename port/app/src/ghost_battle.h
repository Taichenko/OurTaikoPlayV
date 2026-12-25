// ゴーストバトル's play (Play/GhostMode.cs): the player on the upper lane against a recorded play of the same block on the
// lower one.
#ifndef OTPV_GHOST_BATTLE_H
#define OTPV_GHOST_BATTLE_H

#include "ghost_select.h"

// Begins it over the ghost screen (ghost_battle_begin). 0: the song has no such course, and the match stays the caller's.
int ghost_battle(OtpvGame* g, GhostMatch* match);

#endif  // OTPV_GHOST_BATTLE_H
