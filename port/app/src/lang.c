#include "lang.h"

#include <string.h>

#include "lang_table.h"

const char* const LANG_NAMES[LANGUAGES] = {"English", "日本語", "简体中文"};
static int s_lang = LANG_ZH, s_system = LANG_ZH;

void lang_set(Lang lang) {
  if (lang >= LANG_EN && lang < LANGUAGES) __atomic_store_n(&s_lang, (int)lang, __ATOMIC_RELAXED);
}
Lang lang_now(void) { return (Lang)__atomic_load_n(&s_lang, __ATOMIC_RELAXED); }

void lang_set_system(Lang lang) { s_system = lang; }
void lang_choose(int setting) { lang_set(setting >= LANG_EN && setting < LANGUAGES ? (Lang)setting : (Lang)s_system); }

const char* lang_code(void) {
  static const char* const CODES[LANGUAGES] = {"en", "ja", "zh"};
  return CODES[lang_now()];
}

Lang lang_of_console(int sce_lang) {
  return sce_lang == 0 ? LANG_JA : sce_lang == 10 || sce_lang == 11 ? LANG_ZH : LANG_EN;  // both Chinese scripts
}

static const char* find(const char* key) {
  const Lang lang = lang_now();
  if (lang == LANG_ZH) return NULL;
  int low = 0, high = OTPV_TEXTS - 1;
  while (low <= high) {
    const int middle = (low + high) / 2, order = strcmp(key, otpv_texts[middle][0]);
    if (!order) return otpv_texts[middle][lang == LANG_EN ? 1 : 2];
    if (order < 0) high = middle - 1;
    else low = middle + 1;
  }
  return NULL;
}

const char* tr(const char* text) {
  const char* found = text ? find(text) : NULL;
  return found ? found : text;
}

const char* trc(const char* text) {
  const char* found = text ? find(text) : NULL;
  const char* end = text && !found ? strchr(text, '\004') : NULL;
  return found ? found : end ? end + 1 : text;
}
