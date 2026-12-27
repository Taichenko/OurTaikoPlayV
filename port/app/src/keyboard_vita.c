#include "keyboard_vita.h"

#include <psp2/apputil.h>
#include <psp2/common_dialog.h>
#include <psp2/ime_dialog.h>
#include <string.h>

#include "room_screen.h"

#define MAX_LENGTH 200

static int g_up;
static uint16_t g_title[SCE_IME_DIALOG_MAX_TITLE_LENGTH + 1], g_initial[MAX_LENGTH + 1], g_input[MAX_LENGTH + 1];
static char g_text[MAX_LENGTH * 3 + 1];

static void to_utf16(const char* s, uint16_t* out, int max) {
  int n = 0;
  while (*s && n < max) {
    const unsigned char c = (unsigned char)*s++;
    uint32_t u = c < 0x80 ? c : c < 0xE0 ? c & 31 : c < 0xF0 ? c & 15 : c & 7;
    while ((*s & 0xC0) == 0x80) u = (u << 6) | (uint32_t)(*s++ & 63);
    if (u < 0x10000) {
      out[n++] = (uint16_t)u;
    } else if (n + 2 <= max) {
      out[n++] = (uint16_t)(0xD800 + ((u - 0x10000) >> 10));
      out[n++] = (uint16_t)(0xDC00 + ((u - 0x10000) & 0x3FF));
    }
  }
  out[n] = 0;
}

static void to_utf8(const uint16_t* s, char* out) {
  while (*s) {
    uint32_t u = *s++;
    if (u >= 0xD800 && u < 0xDC00 && *s >= 0xDC00 && *s < 0xE000) u = 0x10000 + ((u - 0xD800) << 10) + (*s++ - 0xDC00u);
    if (u < 0x80) {
      *out++ = (char)u;
    } else if (u < 0x800) {
      *out++ = (char)(0xC0 | (u >> 6));
      *out++ = (char)(0x80 | (u & 63));
    } else if (u < 0x10000) {
      *out++ = (char)(0xE0 | (u >> 12));
      *out++ = (char)(0x80 | ((u >> 6) & 63));
      *out++ = (char)(0x80 | (u & 63));
    } else {
      *out++ = (char)(0xF0 | (u >> 18));
      *out++ = (char)(0x80 | ((u >> 12) & 63));
      *out++ = (char)(0x80 | ((u >> 6) & 63));
      *out++ = (char)(0x80 | (u & 63));
    }
  }
  *out = 0;
}

int keyboard_init(void) {
  SceAppUtilInitParam init;
  SceAppUtilBootParam boot;
  SceCommonDialogConfigParam config;
  int language = SCE_SYSTEM_PARAM_LANG_ENGLISH_US;
  memset(&init, 0, sizeof init);
  memset(&boot, 0, sizeof boot);
  sceAppUtilInit(&init, &boot);
  sceCommonDialogConfigParamInit(&config);
  sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &language);
  config.language = (SceSystemParamLang)language;
  sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_ENTER_BUTTON, (int*)&config.enterButtonAssign);
  sceCommonDialogSetConfigParam(&config);
  return language;
}

int keyboard_open(const char* title, const char* text, KeyboardKind kind) {
  SceImeDialogParam param;
  sceImeDialogParamInit(&param);
  to_utf16(title, g_title, SCE_IME_DIALOG_MAX_TITLE_LENGTH);
  to_utf16(text, g_initial, MAX_LENGTH);
  memset(g_input, 0, sizeof g_input);
  param.type = kind == KEYBOARD_PASSWORD ? SCE_IME_TYPE_BASIC_LATIN : SCE_IME_TYPE_DEFAULT;
  if (kind != KEYBOARD_TEXT) param.option = SCE_IME_OPTION_NO_AUTO_CAPITALIZATION | SCE_IME_OPTION_NO_ASSISTANCE;
  if (kind == KEYBOARD_PASSWORD) param.textBoxMode = SCE_IME_DIALOG_TEXTBOX_MODE_PASSWORD;
  param.title = g_title;
  param.maxTextLength = MAX_LENGTH;
  param.initialText = g_initial;
  param.inputTextBuffer = g_input;
  g_up = sceImeDialogInit(&param) >= 0;
  return g_up;
}

#ifdef OTPV_ROOMS
void keyboard_close(void) {
  if (g_up) sceImeDialogAbort();
}
#endif

int keyboard_up(void) { return g_up; }

int keyboard_poll(const char** text) {
  if (!g_up || sceImeDialogGetStatus() != SCE_COMMON_DIALOG_STATUS_FINISHED) return 0;
  SceImeDialogResult result;
  memset(&result, 0, sizeof result);
  sceImeDialogGetResult(&result);
  sceImeDialogTerm();
  g_up = 0;
  to_utf8(g_input, g_text);
  *text = result.button == SCE_IME_DIALOG_BUTTON_ENTER ? g_text : NULL;
  return 1;
}

void keyboard_forget(void) {
  volatile unsigned char* at = (volatile unsigned char*)g_input;
  for (size_t i = 0; i < sizeof g_input; ++i) at[i] = 0;
  at = (volatile unsigned char*)g_initial;
  for (size_t i = 0; i < sizeof g_initial; ++i) at[i] = 0;
  at = (volatile unsigned char*)g_text;
  for (size_t i = 0; i < sizeof g_text; ++i) at[i] = 0;
}
