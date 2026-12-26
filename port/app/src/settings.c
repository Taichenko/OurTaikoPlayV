#include "settings.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "game.h"
#include "keyscheme.h"
#include "lang.h"

static const struct {
  const char* name;
  size_t at;
  int least, most, usual;
} FIELDS[] = {
#define FIELD(name, least, most, usual) {#name, offsetof(OtpvSettings, name), least, most, usual}
#define NAMED(name, member, least, most, usual) {name, offsetof(OtpvSettings, member), least, most, usual}
    FIELD(version, 0, SETTINGS_VERSION, SETTINGS_VERSION),
    FIELD(audio_offset_ms, -9999, 9999, 0),
    FIELD(judge_offset_ms, -9999, 9999, 0),
    FIELD(auto_offset, 0, 1, 0),
    FIELD(judge_custom, 0, 1, 0),
    NAMED("judge_good_ms", judge_ms[0], 1, 300, 25),
    NAMED("judge_ok_ms", judge_ms[1], 1, 300, 75),
    NAMED("judge_bad_ms", judge_ms[2], 1, 300, 108),
    FIELD(input_delay_ms, 0, 100, 0),
    FIELD(drum_pad, 0, 1, 1),
    FIELD(drum_pad_sides, 0, 1, 0),
    FIELD(drum_pad_size, 50, 150, 100),
    FIELD(fps_counter, 0, 1, 1),
    FIELD(chara_3d, 0, 1, 1),
    FIELD(picture, 0, 1, 1),
    FIELD(lyrics, 0, 1, 1),
    FIELD(language, LANG_EN, LANG_SYSTEM, LANG_SYSTEM),
    NAMED("volume_master", volume[VOLUME_MASTER], 0, 200, 100),
    NAMED("volume_bgm", volume[VOLUME_BGM], 0, 200, 100),
    NAMED("volume_track", volume[VOLUME_TRACK], 0, 200, 100),
    NAMED("volume_drum", volume[VOLUME_DRUM], 0, 200, 100),
    NAMED("volume_effects", volume[VOLUME_EFFECTS], 0, 200, 100),
    NAMED("volume_voice", volume[VOLUME_VOICE], 0, 200, 100),
    FIELD(balance_loudness, 0, 1, 1),
    FIELD(server_line, ONLINE_LINE_AUTOMATIC, ONLINE_LINE_MAINLAND, ONLINE_LINE_AUTOMATIC),
    FIELD(speed, 1, 40, 10),
    FIELD(vanish, 0, 1, 0),
    FIELD(inverse, 0, 1, 0),
    FIELD(random, 0, 2, 0),
    FIELD(neiro, NEIRO_MUTE, NEIRO_SETS - 1, 0),
    FIELD(table_courses, TABLE_ONI_AND_URA, TABLE_URA, TABLE_ONI_AND_URA),
    FIELD(table_scope, TABLE_FOLDER, TABLE_ALL, TABLE_FOLDER),
    FIELD(timing_display, TIMING_GOOD_AND_OK, TIMING_OFF, TIMING_GOOD_AND_OK),
    FIELD(judge_counter, 0, 1, 1),
    FIELD(practice_review, 0, 1, 1),
    FIELD(hidden_pages, 0, (1 << PAGES) - 1, 0),
    FIELD(remote_two_player, 0, 1, 0),
    FIELD(world_mode, 0, 1, 0),
#define PRESSED(name, key, usual) NAMED(name, keys[key], 0, OTPV_BTN_ALL, usual)
    PRESSED("key_left_don", KEY_LEFT_DON, 0),  // these four: SCHEME_DEFAULT's
    PRESSED("key_right_don", KEY_RIGHT_DON, 0),
    PRESSED("key_left_ka", KEY_LEFT_KA, 0),
    PRESSED("key_right_ka", KEY_RIGHT_KA, 0),
    PRESSED("key_pause", KEY_PAUSE, OTPV_BTN_START),
    PRESSED("key_restart", KEY_RESTART, 0),
#define OWN(name, key, usual) NAMED(name, own_keys[key], 0, OTPV_BTN_ALL, usual)
    OWN("own_left_don", KEY_LEFT_DON, 0),
    OWN("own_right_don", KEY_RIGHT_DON, 0),
    OWN("own_left_ka", KEY_LEFT_KA, 0),
    OWN("own_right_ka", KEY_RIGHT_KA, 0),
    OWN("own_pause", KEY_PAUSE, OTPV_BTN_START),
    OWN("own_restart", KEY_RESTART, 0),
};
enum { FIELD_COUNT = sizeof FIELDS / sizeof FIELDS[0] };
_Static_assert(FIELD_COUNT == sizeof(OtpvSettings) / sizeof(int), "a setting that is not kept");

static int* field(OtpvSettings* s, int i) { return (int*)((char*)s + FIELDS[i].at); }

void settings_defaults(OtpvSettings* s) {
  for (int i = 0; i < FIELD_COUNT; ++i) *field(s, i) = FIELDS[i].usual;
  for (int i = KEY_LEFT_DON; i <= KEY_RIGHT_KA; ++i) s->keys[i] = keyscheme_buttons(SCHEME_DEFAULT, i);
}

int settings_default_key(int key) {
  OtpvSettings s;
  settings_defaults(&s);
  return s.keys[key];
}

void settings_set_judge(OtpvSettings* s, int window, int ms) {
  int* w = s->judge_ms;
  w[window] = ms < 1 ? 1 : ms > 300 ? 300 : ms;
  for (int i = window + 1; i < 3; ++i) if (w[i] < w[i - 1]) w[i] = w[i - 1];
  for (int i = window - 1; i >= 0; --i) if (w[i] > w[i + 1]) w[i] = w[i + 1];
}

void settings_set_key(OtpvSettings* s, int key, int buttons) {
  for (int i = 0; i < KEYS; ++i) s->keys[i] &= ~buttons;
  s->keys[key] = buttons;
}

// Before the sticks were read: 左咚, 右咚, 左咔, 右咔.
static const int FIRST_KEYS[4] = {
    OTPV_BTN_LEFT | OTPV_BTN_DOWN | OTPV_BTN_RIGHT, OTPV_BTN_SQUARE | OTPV_BTN_CROSS | OTPV_BTN_CIRCLE,
    OTPV_BTN_L | OTPV_BTN_UP, OTPV_BTN_R | OTPV_BTN_TRI};

// The faces' keys a file lacks are -1 here, and were the usual ones of its time.
static void bring_up_to_date(OtpvSettings* s) {
  OtpvSettings usual;
  settings_defaults(&usual);
  int as_first = 1;
  for (int i = KEY_LEFT_DON; i <= KEY_RIGHT_KA; ++i) {
    if (s->keys[i] < 0) s->keys[i] = s->version ? usual.keys[i] : FIRST_KEYS[i];
    as_first = as_first && s->keys[i] == FIRST_KEYS[i];
  }
  if (s->version < 1) {
    if (as_first) memcpy(s->keys, usual.keys, sizeof FIRST_KEYS);  // nobody chose these: the new usual ones
    s->drum_pad = usual.drum_pad;                                  // written there whether or not it was chosen
  }
  s->version = SETTINGS_VERSION;
}

// A button does one thing: the first that has it.
static void share_out(int keys[KEYS]) {
  for (int i = 0, used = 0; i < KEYS; used |= keys[i++]) keys[i] &= ~used;
}

void settings_load(OtpvSettings* s, const char* path) {
  settings_defaults(s);
  FILE* f = path ? fopen(path, "r") : NULL;
  if (!f) return;
  s->version = 0;
  for (int i = KEY_LEFT_DON; i <= KEY_RIGHT_KA; ++i) s->keys[i] = -1;
  for (int i = 0; i < KEYS; ++i) s->own_keys[i] = -1;
  char line[128], key[64];
  int value;
  while (fgets(line, sizeof line, f)) {
    if (sscanf(line, " %63[a-z0-9_] = %d", key, &value) != 2) continue;
    for (int i = 0; i < FIELD_COUNT; ++i)
      if (!strcmp(key, FIELDS[i].name))
        *field(s, i) = value < FIELDS[i].least ? FIELDS[i].least : value > FIELDS[i].most ? FIELDS[i].most : value;
  }
  fclose(f);
  bring_up_to_date(s);
  s->hidden_pages &= ~(1 << PAGE_SIDEBAR);  // the way back to the others
  settings_set_judge(s, 1, s->judge_ms[1]);
  share_out(s->keys);
  int whole = 1;
  for (int i = 0; i < KEYS; ++i) whole = whole && s->own_keys[i] >= 0;
  if (!whole) memcpy(s->own_keys, s->keys, sizeof s->own_keys);  // from before they were kept
  share_out(s->own_keys);
  keyscheme_keep(s);
}

int settings_save(const OtpvSettings* s, const char* path) {
  if (!path) return 1;
  char temporary[512];
  if (snprintf(temporary, sizeof temporary, "%s.tmp", path) >= (int)sizeof temporary) return 0;
  FILE* f = fopen(temporary, "w");
  if (!f) return 0;
  int ok = 1;
  for (int i = 0; i < FIELD_COUNT; ++i) ok = fprintf(f, "%s = %d\n", FIELDS[i].name, *field((OtpvSettings*)s, i)) > 0 && ok;
  ok = fclose(f) == 0 && ok;
  if (!ok) { remove(temporary); return 0; }
  // The Vita's rename does not replace a file.
  if (rename(temporary, path) == 0) return 1;
  remove(path);
  return rename(temporary, path) == 0;
}

void calibration_begin(TimingCalibration* c, const OtpvSettings* played, int judged, double mean_ms) {
  memset(c, 0, sizeof *c);
  c->played = *played;
  c->known = judged > 0;
  if (c->known) c->correction_ms = (int)round(mean_ms / 2);  // away from zero
}

int calibration_recommended(const TimingCalibration* c, int which) {
  return (which == CALIBRATE_AUDIO ? c->played.audio_offset_ms : c->played.judge_offset_ms) + c->correction_ms;
}

int calibration_matches(const TimingCalibration* c, const OtpvSettings* now) {
  return now->audio_offset_ms == c->played.audio_offset_ms + (c->audio_applied ? c->correction_ms : 0) &&
         now->judge_offset_ms == c->played.judge_offset_ms + (c->judge_applied ? c->correction_ms : 0);
}

int calibration_can_apply(const TimingCalibration* c, const OtpvSettings* now, int which) {
  return c->known && c->correction_ms && !(which == CALIBRATE_AUDIO ? c->audio_applied : c->judge_applied) &&
         calibration_matches(c, now);
}

int calibration_apply(TimingCalibration* c, OtpvSettings* now, int which, const char* path) {
  if (!calibration_can_apply(c, now, which)) return 0;
  OtpvSettings updated = *now;
  if (which == CALIBRATE_AUDIO) updated.audio_offset_ms = calibration_recommended(c, which);
  else updated.judge_offset_ms = calibration_recommended(c, which);
  if (!settings_save(&updated, path)) return 0;
  *now = updated;
  if (which == CALIBRATE_AUDIO) c->audio_applied = 1;
  else c->judge_applied = 1;
  return 1;
}

// PlayOptions.StepSpeed: 0.1 steps to 2.0, then 3.0 and 4.0, wrapping at both ends.
int option_step_speed(int value, int direction) {
  if (direction > 0) {
    if (value >= 40) return 1;
    if (value >= 30) return 40;
    if (value >= 20) return 30;
    return value + 1;
  }
  if (value <= 1) return 40;
  if (value <= 20) return value - 1;
  if (value <= 30) return 20;
  return 30;
}
