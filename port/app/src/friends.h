// "A friend is online" (FriendOnlineOverlay.cs, FriendToastStack) in the bottom right corner, and what the screens are to
// the site's presence (PresenceTracker.cs). The cards take no presses and make no sound.
#ifndef OTPV_FRIENDS_H
#define OTPV_FRIENDS_H

#include "game.h"
#include "presence.h"

void friends_update(const OtpvGame* g, float dt_sec);  // every frame, after the screen has moved on
void friends_draw(void);  // over the screen, under the settings and the cover between screens
void friends_forget(void);

// ---- for the tests ----
void friends_came(const PresenceNews* news);  // as presence_take gives them
int friends_shown(int card, char* name, char* line, int size);  // the card's texts, the bottom one first; 0 for none
int friends_kept(void);  // how many wait for a menu
void friends_activity(const OtpvGame* g, PresenceActivity* out);  // PresenceScenes.Of; `out` stays while a song loads

#endif  // OTPV_FRIENDS_H
