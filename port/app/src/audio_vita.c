#include "audio.h"

#include <math.h>
#include <psp2/audioout.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vorbis/vorbisfile.h>

#define AUDIO_SR 48000
#define AUDIO_BUFSAMPLES 512
#define MAX_VOICES 12
#define MAX_SFX_KINDS 28

typedef struct {
  int16_t* data;
  int len;
} SfxSample;

typedef struct {
  int active;
  const int16_t* data;
  int len;
  int pos;
  float gain;
} Voice;

static SfxSample g_sfx[MAX_SFX_KINDS];
static Voice g_voices[MAX_VOICES];
static volatile int g_sfx_queue[32];
static volatile uint32_t g_sfx_head = 0, g_sfx_tail = 0;

static volatile int g_running = 0;
static volatile int g_song_active = 0;
static volatile int g_song_paused = 0;
static volatile uint64_t g_song_samples = 0;
static double g_song_offset_ms = 0.0;
// The chart's clock runs for LEAD_IN_MS before the audio starts (OurTaikoPlay player.rs LEAD_IN).
// Positive TJA OFFSET moves the chart earlier relative to the audio, so it is added to the clock,
// not to the pre-roll.
#define SONG_LEAD_MS 2200
static volatile int g_song_started = 0;
static volatile float g_song_fade = 1.0f;
static int g_has_bgm = 0;

static SceUID g_thread = -1;
static SceUID g_mtx = -1;
static int g_port = -1;

static OggVorbis_File g_vf;
static int g_vf_open = 0;
static int g_vf_sr = 44100;
static int g_vf_ch = 2;
static int16_t g_ogg_buf[4096];
static int g_ogg_pos = 0;
static int g_ogg_frames = 0;
static double g_ogg_frac = 0.0;

static float frand_fast(uint32_t* st) {
  *st = (*st * 1664525u + 1013904223u);
  return ((float)((*st >> 8) & 0xFFFF) / 32768.0f) - 1.0f;
}

static void synth_all_sfx(void) {
  uint32_t rng = 0x13579BDFu;
  // Don: warm low taiko body (165 -> 78 Hz pitch envelope + short skin transient)
  {
    int len = AUDIO_SR / 5;
    int16_t* d = (int16_t*)malloc((size_t)len * sizeof(int16_t));
    double ph = 0.0;
    for (int i = 0; i < len; ++i) {
      double t = (double)i / AUDIO_SR;
      double freq = 76.0 + 95.0 * exp(-t * 28.0);
      ph += 2.0 * 3.14159265358979 * freq / AUDIO_SR;
      double env = exp(-t * 14.0);
      double click = exp(-t * 180.0) * (double)frand_fast(&rng) * 0.45;
      double s = (sin(ph) * 0.85 + sin(ph * 1.98) * 0.20) * env + click;
      if (s > 1.0) s = 1.0; if (s < -1.0) s = -1.0;
      d[i] = (int16_t)(s * 26000.0);
    }
    g_sfx[SFX_DON].data = d; g_sfx[SFX_DON].len = len;
  }
  // Big Don: deeper & fuller
  {
    int len = AUDIO_SR / 4;
    int16_t* d = (int16_t*)malloc((size_t)len * sizeof(int16_t));
    double ph = 0.0;
    for (int i = 0; i < len; ++i) {
      double t = (double)i / AUDIO_SR;
      double freq = 62.0 + 85.0 * exp(-t * 22.0);
      ph += 2.0 * 3.14159265358979 * freq / AUDIO_SR;
      double env = exp(-t * 10.5);
      double click = exp(-t * 150.0) * (double)frand_fast(&rng) * 0.55;
      double s = (sin(ph) * 0.95 + sin(ph * 1.5) * 0.25) * env + click;
      if (s > 1.0) s = 1.0; if (s < -1.0) s = -1.0;
      d[i] = (int16_t)(s * 29000.0);
    }
    g_sfx[SFX_BIG_DON].data = d; g_sfx[SFX_BIG_DON].len = len;
  }
  // Ka: wooden rim clack (high woody partials + tight snap)
  {
    int len = AUDIO_SR / 8;
    int16_t* d = (int16_t*)malloc((size_t)len * sizeof(int16_t));
    for (int i = 0; i < len; ++i) {
      double t = (double)i / AUDIO_SR;
      double env = exp(-t * 52.0);
      double body = (sin(2.0 * 3.14159265 * 780.0 * t) * 0.55 +
                     sin(2.0 * 3.14159265 * 1490.0 * t) * 0.35 +
                     sin(2.0 * 3.14159265 * 2280.0 * t) * 0.22) * env;
      double snap = exp(-t * 260.0) * (double)frand_fast(&rng) * 0.65;
      double s = body + snap;
      if (s > 1.0) s = 1.0; if (s < -1.0) s = -1.0;
      d[i] = (int16_t)(s * 23000.0);
    }
    g_sfx[SFX_KA].data = d; g_sfx[SFX_KA].len = len;
  }
  // Big Ka
  {
    int len = AUDIO_SR / 6;
    int16_t* d = (int16_t*)malloc((size_t)len * sizeof(int16_t));
    for (int i = 0; i < len; ++i) {
      double t = (double)i / AUDIO_SR;
      double env = exp(-t * 36.0);
      double body = (sin(2.0 * 3.14159265 * 680.0 * t) * 0.6 +
                     sin(2.0 * 3.14159265 * 1240.0 * t) * 0.4 +
                     sin(2.0 * 3.14159265 * 2040.0 * t) * 0.25) * env;
      double snap = exp(-t * 220.0) * (double)frand_fast(&rng) * 0.7;
      double s = body + snap;
      if (s > 1.0) s = 1.0; if (s < -1.0) s = -1.0;
      d[i] = (int16_t)(s * 26000.0);
    }
    g_sfx[SFX_BIG_KA].data = d; g_sfx[SFX_BIG_KA].len = len;
  }
  // Balloon pop
  {
    int len = AUDIO_SR / 5;
    int16_t* d = (int16_t*)malloc((size_t)len * sizeof(int16_t));
    for (int i = 0; i < len; ++i) {
      double t = (double)i / AUDIO_SR;
      double s = (double)frand_fast(&rng) * exp(-t * 45.0) * 0.9 +
                 sin(2.0 * 3.14159265 * (520.0 + 380.0 * t) * t) * exp(-t * 18.0) * 0.4;
      if (s > 1.0) s = 1.0; if (s < -1.0) s = -1.0;
      d[i] = (int16_t)(s * 25000.0);
    }
    g_sfx[SFX_BALLOON].data = d; g_sfx[SFX_BALLOON].len = len;
  }
  // Menu move (short wooden pip)
  {
    int len = AUDIO_SR / 18;
    int16_t* d = (int16_t*)malloc((size_t)len * sizeof(int16_t));
    for (int i = 0; i < len; ++i) {
      double t = (double)i / AUDIO_SR;
      double s = sin(2.0 * 3.14159265 * 980.0 * t) * exp(-t * 75.0) * 0.65;
      d[i] = (int16_t)(s * 18000.0);
    }
    g_sfx[SFX_MENU_MOVE].data = d; g_sfx[SFX_MENU_MOVE].len = len;
  }
  // Menu confirm (bright two-tone chime)
  {
    int len = AUDIO_SR / 5;
    int16_t* d = (int16_t*)malloc((size_t)len * sizeof(int16_t));
    for (int i = 0; i < len; ++i) {
      double t = (double)i / AUDIO_SR;
      double freq = (t < 0.055) ? 587.3 : 880.0;
      double s = sin(2.0 * 3.14159265 * freq * t) * exp(-t * 14.0) * 0.7;
      d[i] = (int16_t)(s * 19000.0);
    }
    g_sfx[SFX_MENU_OK].data = d; g_sfx[SFX_MENU_OK].len = len;
  }
  // Metronome tick (beat)
  {
    int len = AUDIO_SR / 25;
    int16_t* d = (int16_t*)malloc((size_t)len * sizeof(int16_t));
    for (int i = 0; i < len; ++i) {
      double t = (double)i / AUDIO_SR;
      double s = sin(2.0 * 3.14159265 * 880.0 * t) * exp(-t * 110.0) * 0.4;
      d[i] = (int16_t)(s * 12000.0);
    }
    g_sfx[SFX_TICK].data = d; g_sfx[SFX_TICK].len = len;
  }
  // Metronome tick (downbeat)
  {
    int len = AUDIO_SR / 22;
    int16_t* d = (int16_t*)malloc((size_t)len * sizeof(int16_t));
    for (int i = 0; i < len; ++i) {
      double t = (double)i / AUDIO_SR;
      double s = sin(2.0 * 3.14159265 * 1320.0 * t) * exp(-t * 95.0) * 0.55;
      d[i] = (int16_t)(s * 14000.0);
    }
    g_sfx[SFX_TICK_BAR].data = d; g_sfx[SFX_TICK_BAR].len = len;
  }
}

static void free_all_sfx(void) {
  for (int i = 0; i < MAX_SFX_KINDS; ++i) {
    free(g_sfx[i].data);
    g_sfx[i].data = NULL;
    g_sfx[i].len = 0;
  }
}

static void close_ogg_locked(void) {
  if (g_vf_open) {
    ov_clear(&g_vf);
    g_vf_open = 0;
  }
  g_ogg_pos = 0;
  g_ogg_frames = 0;
  g_ogg_frac = 0.0;
  g_has_bgm = 0;
}

static int refill_ogg(void) {
  if (!g_vf_open) return 0;
  int sec = 0;
  const int bytes = (int)sizeof(g_ogg_buf);
  long r = ov_read(&g_vf, (char*)g_ogg_buf, bytes, 0, 2, 1, &sec);
  if (r <= 0) return 0;
  g_ogg_pos = 0;
  g_ogg_frames = (int)(r / (2 * g_vf_ch));
  return g_ogg_frames;
}

static void spawn_voice(int kind) {
  if (kind < 0 || kind >= MAX_SFX_KINDS || !g_sfx[kind].data) return;
  int slot = -1;
  int furthest = -1;
  for (int i = 0; i < MAX_VOICES; ++i) {
    if (!g_voices[i].active) { slot = i; break; }
    if (g_voices[i].pos > furthest) { furthest = g_voices[i].pos; slot = i; }
  }
  if (slot < 0) slot = 0;
  g_voices[slot].active = 1;
  g_voices[slot].data = g_sfx[kind].data;
  g_voices[slot].len = g_sfx[kind].len;
  g_voices[slot].pos = 0;
  g_voices[slot].gain = (kind == SFX_TICK || kind == SFX_TICK_BAR) ? 0.65f : 0.90f;
}

static int audio_thread(SceSize args, void* argp) {
  (void)args; (void)argp;
  static int16_t out[AUDIO_BUFSAMPLES * 2];

  while (g_running) {
    if (g_song_active && !g_song_paused && !g_song_started) {
      const uint64_t lead_samples = (uint64_t)SONG_LEAD_MS * (uint64_t)AUDIO_SR / 1000ULL;
      if (g_song_samples >= lead_samples) g_song_started = 1;
    }
    // Drain SFX queue
    while (g_sfx_tail != g_sfx_head) {
      int k = g_sfx_queue[g_sfx_tail & 31];
      g_sfx_tail++;
      spawn_voice(k);
    }

    int32_t mixL[AUDIO_BUFSAMPLES];
    int32_t mixR[AUDIO_BUFSAMPLES];
    memset(mixL, 0, sizeof mixL);
    memset(mixR, 0, sizeof mixR);

    // Optional OGG BGM
    if (g_song_active && !g_song_paused && g_song_started && g_vf_open) {
      sceKernelLockMutex(g_mtx, 1, NULL);
      if (g_vf_open) {
        const double step = (double)g_vf_sr / (double)AUDIO_SR;
        for (int i = 0; i < AUDIO_BUFSAMPLES; ++i) {
          if (g_ogg_pos >= g_ogg_frames) {
            if (!refill_ogg()) break;
          }
          int16_t sl, sr;
          if (g_vf_ch == 1) {
            sl = sr = g_ogg_buf[g_ogg_pos];
          } else {
            sl = g_ogg_buf[g_ogg_pos * g_vf_ch + 0];
            sr = g_ogg_buf[g_ogg_pos * g_vf_ch + 1];
          }
          mixL[i] += (int32_t)(sl * 0.72f * g_song_fade);
          mixR[i] += (int32_t)(sr * 0.72f * g_song_fade);
          g_ogg_frac += step;
          while (g_ogg_frac >= 1.0) {
            g_ogg_frac -= 1.0;
            g_ogg_pos++;
          }
        }
      }
      sceKernelUnlockMutex(g_mtx, 1);
    }

    // Active SFX voices
    for (int v = 0; v < MAX_VOICES; ++v) {
      if (!g_voices[v].active) continue;
      for (int i = 0; i < AUDIO_BUFSAMPLES; ++i) {
        if (g_voices[v].pos >= g_voices[v].len) {
          g_voices[v].active = 0;
          break;
        }
        int32_t s = (int32_t)((float)g_voices[v].data[g_voices[v].pos++] * g_voices[v].gain);
        mixL[i] += s;
        mixR[i] += s;
      }
    }

    for (int i = 0; i < AUDIO_BUFSAMPLES; ++i) {
      int32_t l = mixL[i], r = mixR[i];
      if (l > 32767) l = 32767; if (l < -32768) l = -32768;
      if (r > 32767) r = 32767; if (r < -32768) r = -32768;
      out[i * 2 + 0] = (int16_t)l;
      out[i * 2 + 1] = (int16_t)r;
    }

    if (g_port >= 0) {
      sceAudioOutOutput(g_port, out);
    } else {
      sceKernelDelayThread(10666);
    }

    if (g_song_active && !g_song_paused) {
      g_song_samples += AUDIO_BUFSAMPLES;
    }
  }
  return 0;
}

int audio_init(void) {
  synth_all_sfx();
  memset(g_voices, 0, sizeof g_voices);
  g_mtx = sceKernelCreateMutex("otpv_audio_mtx", 0, 0, NULL);
  g_port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, AUDIO_BUFSAMPLES, AUDIO_SR,
                               SCE_AUDIO_OUT_MODE_STEREO);
  int vols[2] = {SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB};
  if (g_port >= 0) sceAudioOutSetVolume(g_port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, vols);
  g_running = 1;
  g_thread = sceKernelCreateThread("otpv_audio", audio_thread, 0x40, 0x20000, 0, 0, NULL);
  if (g_thread >= 0) sceKernelStartThread(g_thread, 0, NULL);
  return g_port >= 0;
}

void audio_fini(void) {
  g_running = 0;
  if (g_thread >= 0) {
    sceKernelWaitThreadEnd(g_thread, NULL, NULL);
    sceKernelDeleteThread(g_thread);
    g_thread = -1;
  }
  sceKernelLockMutex(g_mtx, 1, NULL);
  close_ogg_locked();
  sceKernelUnlockMutex(g_mtx, 1);
  if (g_port >= 0) { sceAudioOutReleasePort(g_port); g_port = -1; }
  if (g_mtx >= 0) { sceKernelDeleteMutex(g_mtx); g_mtx = -1; }
  free_all_sfx();
}

void audio_play_sfx(OtSfxKind kind) {
  uint32_t next = g_sfx_head + 1;
  if (next - g_sfx_tail <= 32) {
    g_sfx_queue[g_sfx_head & 31] = (int)kind;
    g_sfx_head = next;
  }
}

int audio_song_load(const char* ogg_path, double start_offset_ms) {
  sceKernelLockMutex(g_mtx, 1, NULL);
  close_ogg_locked();
  g_song_samples = 0;
  g_song_offset_ms = start_offset_ms;
  g_song_started = 0;
  g_song_paused = 0;
  g_song_fade = 1.0f;
  g_song_active = 1;
  int ok = 0;
  if (ogg_path && *ogg_path) {
    FILE* f = fopen(ogg_path, "rb");
    if (f) {
      if (ov_open_callbacks(f, &g_vf, NULL, 0, OV_CALLBACKS_DEFAULT) == 0) {
        vorbis_info* vi = ov_info(&g_vf, -1);
        if (vi && (vi->channels == 1 || vi->channels == 2) && vi->rate > 0) {
          g_vf_sr = (int)vi->rate;
          g_vf_ch = vi->channels;
          g_vf_open = 1;
          g_has_bgm = 1;
          ok = 1;
        } else {
          ov_clear(&g_vf);
        }
      } else {
        fclose(f);
      }
    }
  }
  sceKernelUnlockMutex(g_mtx, 1);
  return ok;
}

void audio_song_stop(void) {
  g_song_active = 0;
  g_song_started = 0;
  g_song_paused = 0;
  g_song_fade = 1.0f;
  sceKernelLockMutex(g_mtx, 1, NULL);
  close_ogg_locked();
  sceKernelUnlockMutex(g_mtx, 1);
}

void audio_song_pause(int paused) {
  g_song_paused = paused ? 1 : 0;
}

void audio_song_set_fade(float fade) {
  if (fade < 0.0f) fade = 0.0f;
  if (fade > 1.0f) fade = 1.0f;
  g_song_fade = fade;
}

double audio_song_time_ms(void) {
  // Same stream for silence and song: the position counts through the lead-in, then the music
  // begins at chart time 0. Positive OFFSET moves the chart earlier (chart clock += offset).
  return ((double)g_song_samples * 1000.0 / (double)AUDIO_SR) - (double)SONG_LEAD_MS + g_song_offset_ms;
}

int audio_song_has_bgm(void) {
  return g_has_bgm;
}

// ---------------------------------------------------------------- skin sounds
static int16_t* decode_ogg_mono(const char* path, int* out_len) {
  FILE* f = fopen(path, "rb");
  if (!f) return NULL;
  OggVorbis_File vf;
  if (ov_open_callbacks(f, &vf, NULL, 0, OV_CALLBACKS_DEFAULT) != 0) { fclose(f); return NULL; }
  vorbis_info* vi = ov_info(&vf, -1);
  int ch = vi ? vi->channels : 1;
  int rate = vi ? vi->rate : 48000;
  if (ch < 1) ch = 1;
  int cap = 48000 * 2, len = 0;
  int16_t* buf = (int16_t*)malloc((size_t)cap * sizeof(int16_t));
  if (!buf) { ov_clear(&vf); return NULL; }
  int16_t tmp[4096];
  int sec = 0;
  for (;;) {
    long r = ov_read(&vf, (char*)tmp, sizeof tmp, 0, 2, 1, &sec);
    if (r <= 0) break;
    int frames = (int)(r / (2 * ch));
    for (int i = 0; i < frames; ++i) {
      int acc = 0;
      for (int c = 0; c < ch; ++c) acc += tmp[i * ch + c];
      if (len >= cap) {
        cap *= 2;
        int16_t* nb = (int16_t*)realloc(buf, (size_t)cap * sizeof(int16_t));
        if (!nb) { free(buf); ov_clear(&vf); return NULL; }
        buf = nb;
      }
      buf[len++] = (int16_t)(acc / ch);
    }
  }
  ov_clear(&vf);

  if (rate != 48000 && rate > 0 && len > 0) {
    int newlen = (int)((long long)len * 48000 / rate);
    int16_t* res = (int16_t*)malloc((size_t)newlen * sizeof(int16_t));
    if (res) {
      for (int i = 0; i < newlen; ++i) {
        double src = (double)i * (double)rate / 48000.0;
        int a = (int)src;
        double fr = src - (double)a;
        int b = (a + 1 < len) ? a + 1 : len - 1;
        if (a >= len) a = len - 1;
        res[i] = (int16_t)((double)buf[a] * (1.0 - fr) + (double)buf[b] * fr);
      }
      free(buf);
      buf = res;
      len = newlen;
    }
  }
  *out_len = len;
  return buf;
}

void audio_load_skin_sounds(const char* sounds_dir) {
  if (!sounds_dir || !*sounds_dir) return;
  static const struct { const char* file; int kind; } map[] = {
      {"don.ogg", SFX_DON},
      {"don.ogg", SFX_BIG_DON},
      {"don.ogg", SFX_MENU_OK},
      {"ka.ogg", SFX_KA},
      {"ka.ogg", SFX_BIG_KA},
      {"ka.ogg", SFX_MENU_MOVE},
      {"balloon_pop.ogg", SFX_BALLOON},
      {"kusudama_pop.ogg", SFX_KUSUDAMA},
      {"adlib.ogg", SFX_ADLIB},
      {"entry/select_mode.ogg", SFX_ENTRY_SELECT},
      {"song_select/ura_switch.ogg", SFX_URA_SWITCH},
      {"song_select/cancel.ogg", SFX_CANCEL},
      {"song_select/voice_start_song_1p.ogg", SFX_VOICE_START},
      {"combo/50_1p.ogg", SFX_COMBO_50},
      {"combo/100_1p.ogg", SFX_COMBO_100},
      {"combo/200_1p.ogg", SFX_COMBO_200},
      {"combo/300_1p.ogg", SFX_COMBO_300},
      {"combo/400_1p.ogg", SFX_COMBO_400},
      {"combo/500_1p.ogg", SFX_COMBO_500},
      {"combo/600_1p.ogg", SFX_COMBO_600},
      {"combo/700_1p.ogg", SFX_COMBO_700},
      {"combo/800_1p.ogg", SFX_COMBO_800},
      {"combo/900_1p.ogg", SFX_COMBO_900},
      {"combo/1000_1p.ogg", SFX_COMBO_1000},
      {"game/fail.ogg", SFX_ENDING_FAIL},
      {"game/clear.ogg", SFX_ENDING_CLEAR},
      {"game/full_combo.ogg", SFX_ENDING_FULLCOMBO},
      {"game/donderful_combo.ogg", SFX_ENDING_DONDERFUL},
  };
  char path[512];
  for (unsigned i = 0; i < sizeof(map) / sizeof(map[0]); ++i) {
    snprintf(path, sizeof path, "%s/%s", sounds_dir, map[i].file);
    int len = 0;
    int16_t* d = decode_ogg_mono(path, &len);
    if (d && len > 0) {
      if (g_sfx[map[i].kind].data) free(g_sfx[map[i].kind].data);
      g_sfx[map[i].kind].data = d;
      g_sfx[map[i].kind].len = len;
    }
  }
}
