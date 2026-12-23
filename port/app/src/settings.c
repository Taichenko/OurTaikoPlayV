#include "settings.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

void settings_load(OtpvSettings* s, const char* path) {
  memset(s, 0, sizeof *s);
  s->lyrics = 1;
  FILE* f = path ? fopen(path, "r") : NULL;
  if (!f) return;
  char line[128], key[64];
  int value;
  while (fgets(line, sizeof line, f)) {
    if (sscanf(line, " %63[a-z_] = %d", key, &value) != 2) continue;
    if (!strcmp(key, "audio_offset_ms")) s->audio_offset_ms = value;
    else if (!strcmp(key, "judge_offset_ms")) s->judge_offset_ms = value;
    else if (!strcmp(key, "lyrics")) s->lyrics = value != 0;
  }
  fclose(f);
}

int settings_save(const OtpvSettings* s, const char* path) {
  if (!path) return 1;
  char temporary[512];
  if (snprintf(temporary, sizeof temporary, "%s.tmp", path) >= (int)sizeof temporary) return 0;
  FILE* f = fopen(temporary, "w");
  if (!f) return 0;
  int ok = fprintf(f, "audio_offset_ms = %d\njudge_offset_ms = %d\nlyrics = %d\n", s->audio_offset_ms, s->judge_offset_ms, s->lyrics) > 0;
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
