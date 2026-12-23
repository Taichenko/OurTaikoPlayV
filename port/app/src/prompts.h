// Two small panels: the result screen's question about an online chart (ChartRatingPrompt), and the
// offsets behind Entry's 游戏设置 board.
#ifndef OTPV_PROMPTS_H
#define OTPV_PROMPTS_H

#include <stdint.h>

#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  int open;
  int focus;  // 0 good, 1 skip, 2 bad
  char title[96];
} RatingPrompt;

#define RATING_NONE -2
void rating_open(RatingPrompt* p, const char* song_title);
// The vote chosen (1, 0 for none, -1), or RATING_NONE. `*moved`: the focus did.
int rating_input(RatingPrompt* p, uint32_t pressed, int* moved);
int rating_tap(RatingPrompt* p, int x, int y);
void rating_draw(const RatingPrompt* p);

typedef struct {
  int open;
  float shown_sec;
  int row;         // 0 offset A, 1 offset B, 2 back
  int failed;      // the last change was not saved
  float held_sec;  // a held left or right
} SettingsPanel;

typedef enum { SETTINGS_NOTHING, SETTINGS_MOVED, SETTINGS_CHANGED, SETTINGS_CLOSED } SettingsAct;
void settings_panel_open(SettingsPanel* p);
SettingsAct settings_panel_input(SettingsPanel* p, OtpvSettings* s, uint32_t pressed, uint32_t held, float dt_sec);
SettingsAct settings_panel_tap(SettingsPanel* p, OtpvSettings* s, int x, int y);
void settings_panel_draw(const SettingsPanel* p, const OtpvSettings* s);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_PROMPTS_H
