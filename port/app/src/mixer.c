#include "mixer.h"

#include <stddef.h>
#include <string.h>

void mixer_init(Mixer* m) {
  memset(m, 0, sizeof *m);
  for (int i = 0; i < VOLUMES; ++i) m->volume[i] = 1;
}

static float gain_of(const Mixer* m, int kind) {
  return (kind == SFX_TICK || kind == SFX_TICK_BAR ? 0.65f : MIX_EFFECTS) * m->volume[m->sounds[kind].group];
}

static void end(Mixer* m, int kind, int early) {
  MixVoice* const v = &m->voices[kind];
  if (!v->active) return;
  if (early && v->pos) {  // else none of it was heard yet, and what goes out is the one before
    const int left = m->sounds[kind].len - v->pos;
    v->fading = m->sounds[kind].data + v->pos;
    v->left = left < MIX_FADE ? left : MIX_FADE;
    v->faded = 0;
  }
  v->active = 0;
  ++m->done[kind];
}

void mixer_stop(Mixer* m, int kind) { end(m, kind, 1); }

void mixer_play(Mixer* m, int kind) {
  if (!m->sounds[kind].data) {
    ++m->done[kind];
    return;
  }
  if (m->sounds[kind].voice)
    for (int i = 0; i < SFX_KINDS; ++i)
      if (m->sounds[i].voice) end(m, i, 1);
  end(m, kind, 1);
  m->voices[kind].active = 1;
  m->voices[kind].pos = 0;
}

int16_t* mixer_swap(Mixer* m, int kind, int16_t* data, int len) {
  int16_t* const old = m->sounds[kind].data;
  end(m, kind, 0);
  m->voices[kind].fading = NULL;
  m->sounds[kind].data = data;
  m->sounds[kind].len = len;
  return old;
}

void mixer_sounds(Mixer* m, int32_t left[MIX_FRAMES], int32_t right[MIX_FRAMES]) {
  for (int kind = 0; kind < SFX_KINDS; ++kind) {
    MixVoice* const v = &m->voices[kind];
    const MixSound* const s = &m->sounds[kind];
    if (!v->active && !v->fading) continue;
    const float gain = gain_of(m, kind);
    if (v->fading) {  // never longer than a buffer
      for (int i = 0; i < v->left; ++i) {
        const int32_t x = (int32_t)((float)v->fading[i] * gain * (float)(MIX_FADE - i) / MIX_FADE);
        left[i] += x;
        right[i] += x;
      }
      v->fading = NULL;
    }
    for (int at = 0; v->active && at < MIX_FRAMES;) {
      const int there = s->len - v->pos, n = there < MIX_FRAMES - at ? there : MIX_FRAMES - at;
      const int16_t* const in = s->data + v->pos;
      for (int i = 0; i < n; ++i) {
        const int32_t x = (int32_t)((float)in[i] * gain);
        left[at + i] += x;
        right[at + i] += x;
      }
      at += n;
      v->pos += n;
      if (v->pos < s->len) continue;
      if (s->loop) v->pos = 0;
      else end(m, kind, 0);
    }
  }
}

void mixer_music(const int16_t (*in)[2], int n, int first, int32_t left[MIX_FRAMES], int32_t right[MIX_FRAMES], float from, float to) {
  for (int i = 0; i < n; ++i) {
    const float gain = MIX_MUSIC * (from + (to - from) * (float)(first + i) / MIX_FRAMES);
    left[first + i] += (int32_t)(in[i][0] * gain);
    right[first + i] += (int32_t)(in[i][1] * gain);
  }
}

void mixer_out(Mixer* m, const int32_t left[MIX_FRAMES], const int32_t right[MIX_FRAMES], int16_t out[2 * MIX_FRAMES]) {
  uint32_t clipped = 0;
  for (int i = 0; i < MIX_FRAMES; ++i) {
    const int32_t l = left[i] > 32767 ? 32767 : left[i] < -32768 ? -32768 : left[i];
    const int32_t r = right[i] > 32767 ? 32767 : right[i] < -32768 ? -32768 : right[i];
    clipped += (uint32_t)((l != left[i]) + (r != right[i]));
    out[2 * i] = (int16_t)l;
    out[2 * i + 1] = (int16_t)r;
  }
  if (clipped) m->clipped += clipped;
}

float mixer_glide(float from, float to) {
  const float step = 1.003691f;  // 10 ^ (6 / 20 * MIX_FRAMES / MIX_RATE)
  if (from <= 0 || to <= 0) return to;
  return to > from * step ? from * step : to < from / step ? from / step : to;
}
