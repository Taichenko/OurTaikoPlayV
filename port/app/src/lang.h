// L10n: the interface's text in the player's language. The sources hold it in Simplified Chinese, and that is what
// it is looked up by; port/app/i18n/*.csv has the English and the Japanese, and port/tools/strings.py makes
// lang_table.h of them and finds what was forgotten.
//
//   tr("返回")            the text now. For what is drawn or put together: ask again each time, never keep it.
//   TRC("board", "返回")  where one Chinese text is two in another language: `context` tells them apart.
//   N_("返回"), NC_(...)  only marks a text of a table; tr(TABLE[i]) or trc(TABLE[i]) shows it.
//
// A text that is not in the tables comes back as it is.
#ifndef OTPV_LANG_H
#define OTPV_LANG_H

#ifdef __cplusplus
extern "C" {
#endif

// GeneralSettings.Languages, by number as settings.txt keeps them.
typedef enum { LANG_EN, LANG_JA, LANG_ZH, LANGUAGES } Lang;

#if defined(__GNUC__)
#define OTPV_FORMAT_ARG(n) __attribute__((format_arg(n)))
#else
#define OTPV_FORMAT_ARG(n)
#endif

const char* tr(const char* text) OTPV_FORMAT_ARG(1);
const char* trc(const char* text);  // of an NC_: its context goes, also where nothing is found
#define TRC(context, text) trc(context "\004" text)
#define N_(text) text
#define NC_(context, text) context "\004" text

// Any thread may ask; the language changes on the game's own.
void lang_set(Lang lang);
Lang lang_now(void);
// The setting: a Lang, or LANG_SYSTEM for a player who has not picked one, who gets lang_set_system's (Chinese until
// it is told).
#define LANG_SYSTEM LANGUAGES
void lang_choose(int setting);
void lang_set_system(Lang lang);
const char* lang_code(void);          // "en", "ja", "zh": as the servers and the charts name it
extern const char* const LANG_NAMES[LANGUAGES];  // each in itself
// GeneralSettings.SystemLanguage, of a SCE_SYSTEM_PARAM_LANG_*.
Lang lang_of_console(int sce_lang);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_LANG_H
