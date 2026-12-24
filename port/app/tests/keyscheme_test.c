// The seven ways to play: what every button is in each, as the official game's picture has them, and which one
// some keys are.
#include <stdio.h>

#include "../src/game.h"
#include "../src/keyscheme.h"

static int s_fail = 0;
static void want(const char* what, int got, int expected) {
  const int ok = got == expected;
  printf("%s %-58s %d%s", ok ? "ok  " : "FAIL", what, got, ok ? "\n" : "");
  if (!ok) printf(" (want %d)\n", expected);
  s_fail |= !ok;
}

int main(void) {
  // Left, right, up, down; ○ × □ △; L R; START SELECT; the left stick's; the right one's.
  // d 咚, k 咔, - nothing. The left ones are the left hand's.
  static const char* const ALL[SCHEMES] = {
      "dddd" "dddd" "kk" "--" "----" "----",  // A
      "kdkd" "kddk" "kk" "--" "----" "----",  // B
      "dkkd" "ddkk" "kk" "--" "----" "----",  // C
      "dddd" "dddd" "kk" "--" "dddd" "dddd",  // D
      "kdkd" "kddk" "kk" "--" "kdkd" "dkkd",  // E
      "dkkd" "ddkk" "kk" "--" "dkkd" "kdkd",  // F
      "kdkd" "kddk" "kk" "--" "dddd" "dddd",  // G
  };
  static const char RIGHT_HAND[] = "0000" "1111" "01" "00" "0000" "1111";
  for (int scheme = 0; scheme < SCHEMES; ++scheme) {
    OtpvSettings s;
    settings_defaults(&s);
    s.keys[KEY_RESTART] = OTPV_BTN_SELECT;
    keyscheme_apply(&s, scheme);
    int wrong = 0;
    for (int i = 0; i < 20; ++i) {
      const char is = ALL[scheme][i];
      const int face = is == '-' ? -1 : (is == 'd' ? KEY_LEFT_DON : KEY_LEFT_KA) + (RIGHT_HAND[i] - '0');
      for (int k = KEY_LEFT_DON; k <= KEY_RIGHT_KA; ++k) wrong += (s.keys[k] >> i & 1) != (k == face);
    }
    want(keyscheme_name(scheme), wrong, 0);
    want("  is what its keys are", keyscheme_of(s.keys), scheme);
    want("  pause and restart are left alone", s.keys[KEY_PAUSE] == OTPV_BTN_START && s.keys[KEY_RESTART] == OTPV_BTN_SELECT, 1);
  }

  OtpvSettings s;
  settings_defaults(&s);
  want("the usual one", keyscheme_of(s.keys), SCHEME_G);
  for (int face = KEY_LEFT_DON; face <= KEY_RIGHT_KA; ++face) want("the usual keys of a face", settings_default_key(face), keyscheme_buttons(SCHEME_G, face));
  settings_set_key(&s, KEY_PAUSE, OTPV_BTN_SELECT);
  want("another pause key is no other scheme", keyscheme_of(s.keys), SCHEME_G);
  settings_set_key(&s, KEY_PAUSE, OTPV_BTN_START | OTPV_BTN_L);
  want("one it took is", keyscheme_of(s.keys), SCHEME_CUSTOM);
  keyscheme_apply(&s, SCHEME_B);
  want("until a scheme takes it back", keyscheme_of(s.keys) == SCHEME_B && s.keys[KEY_PAUSE] == OTPV_BTN_START, 1);
  settings_set_key(&s, KEY_RIGHT_DON, s.keys[KEY_RIGHT_DON] | OTPV_BTN_L);
  want("so is a hand's button in the other", keyscheme_of(s.keys), SCHEME_CUSTOM);
  keyscheme_apply(&s, SCHEME_CUSTOM);
  want("which is nothing to apply", s.keys[KEY_RIGHT_DON], OTPV_BTN_SQUARE | OTPV_BTN_CROSS | OTPV_BTN_L);
  printf(s_fail ? "keyscheme: FAILED\n" : "keyscheme: all as wanted\n");
  return s_fail;
}
