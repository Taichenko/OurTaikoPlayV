#include "keyscheme.h"

#include "game.h"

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
    [SCHEME_A] = {"类型 A", "方向键和右侧的四个按键都是咚。", 0, 0, 0},
    [SCHEME_B] = {"类型 B", "方向键的上、左和 △、○ 是咔，其余是咚。", 0, B_LEFT, B_RIGHT},
    [SCHEME_C] = {"类型 C", "方向键的上、右和 △、□ 是咔，其余是咚。", 0, C_LEFT, C_RIGHT},
    [SCHEME_D] = {"类型 D", "按键同类型 A，两个摇杆推向任何方向都是咚。", 1, 0, 0},
    [SCHEME_E] = {"类型 E", "按键同类型 B，摇杆的四个方向与同侧的按键一致。", 1, B_LEFT | OTPV_BTN_LS_UP | OTPV_BTN_LS_LEFT,
                  B_RIGHT | OTPV_BTN_RS_UP | OTPV_BTN_RS_RIGHT},
    [SCHEME_F] = {"类型 F", "按键同类型 C，摇杆的四个方向与同侧的按键一致。", 1, C_LEFT | OTPV_BTN_LS_UP | OTPV_BTN_LS_RIGHT,
                  C_RIGHT | OTPV_BTN_RS_UP | OTPV_BTN_RS_LEFT},
    [SCHEME_G] = {"类型 G", "按键同类型 B，两个摇杆推向任何方向都是咚。", 1, B_LEFT, B_RIGHT},
};

const char* keyscheme_name(int scheme) { return scheme >= 0 && scheme < SCHEMES ? ALL[scheme].name : "自定义"; }
const char* keyscheme_text(int scheme) {
  return scheme >= 0 && scheme < SCHEMES ? ALL[scheme].text : "在「按键」中自行绑定的按键。";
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

void keyscheme_apply(OtpvSettings* s, int scheme) {
  if (scheme < 0 || scheme >= SCHEMES) return;
  for (int face = KEY_LEFT_DON; face <= KEY_RIGHT_KA; ++face) settings_set_key(s, face, keyscheme_buttons(scheme, face));
}
