// SettingsOverlay, SettingsNavigator, SettingsOverlayView: the settings behind Entry's 游戏设置 board, with the
// pages and rows of SettingsCatalog the console has something behind.
#ifndef OTPV_SETTINGS_OVERLAY_H
#define OTPV_SETTINGS_OVERLAY_H

#include <stdint.h>

#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SETTINGS_MAX_ROWS 12
#define SETTINGS_TEXT 480

typedef enum { ZONE_RAIL, ZONE_ROWS, ZONE_ADJUST, ZONE_SHEET, ZONE_CAPTURE } SettingsZone;
typedef enum { SETTING_TOGGLE, SETTING_CHOICE, SETTING_LIST, SETTING_NUMBER, SETTING_SLIDER, SETTING_KEYS, SETTING_ACTION, SETTING_SCHEME } SettingKind;

typedef struct {
  int id, kind;
  const char* group;  // the title over it, NULL for another row of the same
  const char* label;
  const char* text;
  const char* const* options;
  int least, most, step, usual;
} SettingRow;

typedef struct {
  int open;        // takes the keys
  int visible;     // drawn: also while it fades after closing
  float fade_sec;  // since it opened or closed
  SettingsZone zone;
  int pages[PAGES], page_count;  // the ones not hidden
  int page;        // in `pages`; page_count is the rail's 关闭
  SettingRow rows[SETTINGS_MAX_ROWS];
  int row_count, row;
  int built;       // the page the rows are of, -1 for none
  int adjust;      // the value while a row is adjusted
  int sheet;       // the focused option
  char texts[SETTINGS_MAX_ROWS][SETTINGS_TEXT];  // of the rows that say more than what is always the same
  char banner[SETTINGS_TEXT];
  int own[KEYS], has_own;  // the last keys that were none of the schemes, to go back to from one
  char who[64];    // who is signed in, "" for a guest
  int running;     // the ONLINE_TASK_* it waits for
  int done;        // bits of those that are over
  char status[256];  // instead of the footer's hint

  // SettingsOverlayView
  float clock, bump_sec;
  int bump;
  float ring[4];
  int ring_placed;
  float expand[SETTINGS_MAX_ROWS], height[SETTINGS_MAX_ROWS], knob[SETTINGS_MAX_ROWS];
  float scroll, scroll_to;
  int following;
  float rail_scroll;
  int rail_follows;
  float sheet_out;     // 1: out of sight
  int sheet_row;       // whose options it shows or last showed
  float sheet_scroll, sheet_scroll_to;
  int last_focus;

  // A held key or a finger
  uint32_t held_key;
  float held_sec, repeat_at;
  int grabbed, grabbed_row;  // a stepper's direction, or GRAB_SLIDER
} SettingsOverlay;

// What the caller does after an input, in bits.
enum {
  SETTINGS_KA = 1, SETTINGS_DON = 2,
  SETTINGS_DRUM = 4, SETTINGS_SPEECH = 8,  // hear the volume just set
  SETTINGS_CHANGED = 16,
  SETTINGS_CLOSED = 32                     // to be written now
};

void settings_overlay_open(SettingsOverlay* o, OtpvSettings* s);
void settings_overlay_update(SettingsOverlay* o, OtpvSettings* s, float dt_sec);  // each frame, open or not
int settings_overlay_input(SettingsOverlay* o, OtpvSettings* s, uint32_t pressed, uint32_t held, float dt_sec);
// A finger in design pixels: where it comes down, where to and by how much it moves, where it taps.
int settings_overlay_press(SettingsOverlay* o, OtpvSettings* s, int x, int y);
int settings_overlay_drag(SettingsOverlay* o, OtpvSettings* s, int x, int y, int dy);
void settings_overlay_release(SettingsOverlay* o);
int settings_overlay_tap(SettingsOverlay* o, OtpvSettings* s, int x, int y);
void settings_overlay_draw(const SettingsOverlay* o, const OtpvSettings* s);

// The options' names, 静音 at NEIRO_MUTE.
const char* settings_neiro_name(int set);
// DrumPad: the half drum's picture where the settings put it, each side's about its bottom centre at `scale`.
void settings_draw_drum_pad(int sides, int percent, float left_scale, float right_scale);
// DrumPad.Zone: the face a point in design pixels strikes, KEY_LEFT_DON to KEY_RIGHT_KA.
int settings_drum_pad_zone(int sides, int percent, int x, int y);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_SETTINGS_OVERLAY_H
