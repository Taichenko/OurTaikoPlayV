#include "keyscheme.h"

#include <string.h>

#include "game.h"
#include "lang.h"

// The left hand has the pad, its stick and L, the right hand ○×△□, its stick and R; so a scheme is the ones that
// are 咔 in each hand, and the others of those it uses are 咚.
#define PAD (OTPV_BTN_LEFT | OTPV_BTN_RIGHT | OTPV_BTN_UP | OTPV_BTN_DOWN)
#define SIGNS (OTPV_BTN_CIRCLE | OTPV_BTN_CROSS | OTPV_BTN_SQUARE | OTPV_BTN_TRI)
#define LEFT_STICK (OTPV_BTN_LS_LEFT | OTPV_BTN_LS_RIGHT | OTPV_BTN_LS_UP | OTPV_BTN_LS_DOWN)
#define RIGHT_STICK (OTPV_BTN_RS_LEFT | OTPV_BTN_RS_RIGHT | OTPV_BTN_RS_UP | OTPV_BTN_RS_DOWN)

#define B_LEFT (OTPV_BTN_UP | OTPV_BTN_LEFT)
#define B_RIGHT (OTPV_BTN_TRI | OTPV_BTN_CIRCLE)
#define C_LEFT (OTPV_BTN_UP | OTPV_BTN_RIGHT)
#define C_RIGHT (OTPV_BTN_TRI | OTPV_BTN_SQUARE)

static const struct {
  const char *name, *text;
  int sticks;       // whether they strike at all
  int left, right;  // 咔 but for L and R, which always are
} ALL[SCHEMES] = {
    [SCHEME_A] = {N_("类型 A"), N_("方向键和右侧的四个按键都是咚。"), 0, 0, 0},
    [SCHEME_B] = {N_("类型 B"), N_("方向键的上、左和 △、○ 是咔，其余是咚。"), 0, B_LEFT, B_RIGHT},
    [SCHEME_C] = {N_("类型 C"), N_("方向键的上、右和 △、□ 是咔，其余是咚。"), 0, C_LEFT, C_RIGHT},
    [SCHEME_D] = {N_("类型 D"), N_("按键同类型 A，两个摇杆推向任何方向都是咚。"), 1, 0, 0},
    [SCHEME_E] = {N_("类型 E"), N_("按键同类型 B，摇杆的四个方向与同侧的按键一致。"), 1, B_LEFT | OTPV_BTN_LS_UP | OTPV_BTN_LS_LEFT,
                  B_RIGHT | OTPV_BTN_RS_UP | OTPV_BTN_RS_RIGHT},
    [SCHEME_F] = {N_("类型 F"), N_("按键同类型 C，摇杆的四个方向与同侧的按键一致。"), 1, C_LEFT | OTPV_BTN_LS_UP | OTPV_BTN_LS_RIGHT,
                  C_RIGHT | OTPV_BTN_RS_UP | OTPV_BTN_RS_LEFT},
    [SCHEME_G] = {N_("类型 G"), N_("按键同类型 B，两个摇杆推向任何方向都是咚。"), 1, B_LEFT, B_RIGHT},
};

const char* keyscheme_name(int scheme) { return tr(scheme >= 0 && scheme < SCHEMES ? ALL[scheme].name : N_("自定义")); }
const char* keyscheme_text(int scheme) {
  return tr(scheme >= 0 && scheme < SCHEMES ? ALL[scheme].text : N_("在「按键」中自行绑定的按键，连同暂停和重新开始。"));
}

int keyscheme_buttons(int scheme, int face) {
  const int left = PAD | (ALL[scheme].sticks ? LEFT_STICK : 0), right = SIGNS | (ALL[scheme].sticks ? RIGHT_STICK : 0);
  switch (face) {
    case KEY_LEFT_DON: return left & ~ALL[scheme].left;
    case KEY_RIGHT_DON: return right & ~ALL[scheme].right;
    case KEY_LEFT_KA: return ALL[scheme].left | OTPV_BTN_L;
    case KEY_RIGHT_KA: return ALL[scheme].right | OTPV_BTN_R;
    default: return 0;
  }
}

int keyscheme_of(const int keys[KEYS]) {
  for (int scheme = 0; scheme < SCHEMES; ++scheme) {
    int face = KEY_LEFT_DON;
    while (face <= KEY_RIGHT_KA && keys[face] == keyscheme_buttons(scheme, face)) ++face;
    if (face > KEY_RIGHT_KA) return scheme;
  }
  return SCHEME_CUSTOM;
}

static int faces_of(const int keys[KEYS]) { return keys[KEY_LEFT_DON] | keys[KEY_RIGHT_DON] | keys[KEY_LEFT_KA] | keys[KEY_RIGHT_KA]; }

int keyscheme_has_own(const OtpvSettings* s) { return keyscheme_of(s->keys) == SCHEME_CUSTOM || faces_of(s->own_keys); }

void keyscheme_keep(OtpvSettings* s) {
  if (keyscheme_of(s->keys) == SCHEME_CUSTOM) memcpy(s->own_keys, s->keys, sizeof s->own_keys);
  else if (keyscheme_of(s->own_keys) != SCHEME_CUSTOM) memset(s->own_keys, 0, 4 * sizeof s->own_keys[0]);  // a scheme's are nobody's own
}

void keyscheme_bind(OtpvSettings* s, int key, int buttons) {
  int* const own = s->own_keys;
  settings_set_key(s, key, buttons);
  if (key <= KEY_RIGHT_KA) {
    memset(own, 0, 4 * sizeof own[0]);  // also when it makes a scheme of them: then there are none of one's own
  } else {
    own[KEY_PAUSE] &= ~buttons;
    own[KEY_RESTART] &= ~buttons;
    own[key] = buttons & ~faces_of(own);
  }
  keyscheme_keep(s);
}

int keyscheme_takes(const OtpvSettings* s, int scheme, int key) {
  if (scheme < 0 || scheme >= SCHEMES) return 0;
  int faces = 0;
  for (int face = KEY_LEFT_DON; face <= KEY_RIGHT_KA; ++face) faces |= keyscheme_buttons(scheme, face);
  return (s->keys[key] | s->own_keys[key]) & faces;
}

void keyscheme_apply(OtpvSettings* s, int scheme) {
  if (scheme < 0 || scheme > SCHEMES || (scheme == SCHEME_CUSTOM && !faces_of(s->own_keys))) return;
  keyscheme_keep(s);
  if (scheme == SCHEME_CUSTOM) {
    memcpy(s->keys, s->own_keys, sizeof s->keys);
    return;
  }
  // What a scheme before took from these two comes back, unless the other one has got it since.
  const int pause = s->keys[KEY_PAUSE] | (s->own_keys[KEY_PAUSE] & ~s->keys[KEY_RESTART]);
  const int restart = s->keys[KEY_RESTART] | (s->own_keys[KEY_RESTART] & ~s->keys[KEY_PAUSE]);
  for (int face = KEY_LEFT_DON; face <= KEY_RIGHT_KA; ++face) s->keys[face] = keyscheme_buttons(scheme, face);
  s->keys[KEY_PAUSE] = pause & ~faces_of(s->keys);
  s->keys[KEY_RESTART] = restart & ~faces_of(s->keys);
}
