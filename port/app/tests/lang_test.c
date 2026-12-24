// lang.c: the lookup, and that every row of the table is where it is looked for.
#include <stdio.h>
#include <string.h>

#include "../src/lang.c"

static int s_failures;
static void want(const char* what, int ok) {
  if (!ok) ++s_failures, printf("wrong: %s\n", what);
}

int main(void) {
  want("Chinese until told", lang_now() == LANG_ZH && !strcmp(lang_code(), "zh"));
  want("the sources' own", !strcmp(tr("不在表里"), "不在表里") && !strcmp(TRC("where", "返回"), "返回"));
  want("the consoles' languages", lang_of_console(0) == LANG_JA && lang_of_console(1) == LANG_EN && lang_of_console(2) == LANG_EN &&
                                      lang_of_console(10) == LANG_ZH && lang_of_console(11) == LANG_ZH && lang_of_console(18) == LANG_EN);
  lang_set_system(LANG_JA);
  lang_choose(LANG_SYSTEM);
  want("the console's", lang_now() == LANG_JA);
  lang_choose(LANG_EN);
  want("the player's", lang_now() == LANG_EN && !strcmp(lang_code(), "en"));
  for (int i = 0; i < OTPV_TEXTS; ++i) {
    want("in order", !i || strcmp(otpv_texts[i - 1][0], otpv_texts[i][0]) < 0);
    lang_set(LANG_EN);
    want("English", trc(otpv_texts[i][0]) == otpv_texts[i][1]);
    lang_set(LANG_JA);
    want("Japanese", trc(otpv_texts[i][0]) == otpv_texts[i][2]);
  }
  want("no such text", !strcmp(tr("不在表里"), "不在表里") && !strcmp(TRC("where", "不在表里"), "不在表里") && !tr(NULL));
  lang_set(LANGUAGES);
  want("no such language", lang_now() == LANG_JA);
  printf("lang_test: %d texts, %d failures\n", OTPV_TEXTS, s_failures);
  return s_failures != 0;
}
