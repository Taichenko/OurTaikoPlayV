// The modes upstream has and does not announce, 远程双人 and 世界: Entry has their boards once the star button or a
// code on the settings' sidebar turned them on (SceneSwitcher.Offers, EntryScene.ShowUnannounced, SecretCode).
#ifndef OTPV_MODES_H
#define OTPV_MODES_H

#include <stdint.h>

#include "room_screen.h"  // OTPV_ROOMS
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

// The OtpvScreen a mode opens, -1 while the port has none. This is the one place that says a mode can be entered:
// without a screen it has no board, and neither the star button nor its code does or says anything.
#ifdef OTPV_ROOMS
#define REMOTE_TWO_PLAYER_SCREEN OTPV_SCREEN_REMOTE
#else
#define REMOTE_TWO_PLAYER_SCREEN (-1)
#endif
#define WORLD_MODE_SCREEN (-1)  // the port will not have it

enum { MODE_REMOTE_TWO_PLAYER = 1, MODE_WORLD = 2 };  // bits

int modes_enterable(void);
// Those with a board: turned on, and to be entered.
int modes_shown(const OtpvSettings* s);
// The star button turns on whatever can be entered, and nothing off. 0: there was nothing to turn on.
int modes_show_all(OtpvSettings* s);

// SecretCode: how far the presses are in each mode's code.
typedef struct { int entered[2]; } ModeCodes;
enum { CODE_UP, CODE_DOWN, CODE_LEFT, CODE_RIGHT, CODE_A, CODE_B };

void mode_codes_reset(ModeCodes* c);
// SettingsOverlay.EnterCode: one more press (CODE_*). A finished code turns its mode on or off in `s`, and *said is
// what to tell the player. Returns whether the press was a code's alone.
int mode_codes_enter(ModeCodes* c, OtpvSettings* s, int press, const char** said);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_MODES_H
