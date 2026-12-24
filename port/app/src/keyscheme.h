// The official PS Vita game's six ways to lay the drum over the console's buttons and sticks, A to F, and the
// port's own G. Which one is in use is never kept: it is read back from OtpvSettings.keys, the one thing that
// says what a button does.
#ifndef OTPV_KEYSCHEME_H
#define OTPV_KEYSCHEME_H

#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { SCHEME_A, SCHEME_B, SCHEME_C, SCHEME_D, SCHEME_E, SCHEME_F, SCHEME_G, SCHEMES, SCHEME_CUSTOM = SCHEMES };
#define SCHEME_DEFAULT SCHEME_G

const char* keyscheme_name(int scheme);  // 类型 A to 类型 G, 自定义
const char* keyscheme_text(int scheme);
// The OTPV_BTN_* that strike a face, KEY_LEFT_DON to KEY_RIGHT_KA.
int keyscheme_buttons(int scheme, int face);
// The scheme these keys are; SCHEME_CUSTOM when they are none of them. 暂停 and 重新开始 have no say in it.
int keyscheme_of(const int keys[KEYS]);
// Binds the four faces. 暂停 and 重新开始 are what the player last chose for them, but for what the scheme needs.
// SCHEME_CUSTOM: the player's own six again, if there are any.
void keyscheme_apply(OtpvSettings* s, int scheme);
// What of the buttons chosen for KEY_PAUSE or KEY_RESTART this scheme has for the drum.
int keyscheme_takes(const OtpvSettings* s, int scheme, int key);
// Whether there are keys of the player's own to use, or in use.
int keyscheme_has_own(const OtpvSettings* s);
// OtpvSettings.own_keys as `keys` have them now, to be called when these may have changed.
void keyscheme_keep(OtpvSettings* s);
// settings_set_key for a player who changes one key, whose own keys follow.
void keyscheme_bind(OtpvSettings* s, int key, int buttons);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_KEYSCHEME_H
