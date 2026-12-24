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
// Binds the four faces, by settings_set_key: 暂停 and 重新开始 keep what the scheme does not need.
void keyscheme_apply(OtpvSettings* s, int scheme);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_KEYSCHEME_H
