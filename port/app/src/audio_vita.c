// Three threads. The one that hands out what is heard only adds up what is in memory already, and nothing it
// needs is ever held for long; another decodes the music ahead of it; a third opens the menus' files.
#include "audio.h"
#include "audio_pace.h"

#include <arm_neon.h>
#include <malloc.h>
#include <math.h>
#include <psp2/audiodec.h>
#include <psp2/audioout.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vorbis/vorbisfile.h>

#include "log_vita.h"
#include "mixer.h"
#include "mp3_file.h"
#include "settings.h"
#include "song_measure.h"
#include "threads_vita.h"
#include "work.h"

#define AUDIO_SR MIX_RATE
// A sound begins with the next buffer, and that is heard once the one before has been: one and a half of them after it
// was asked for on average, 8 ms.
#define AUDIO_BUFSAMPLES MIX_FRAMES
#define SFX_QUEUE 32

static Mixer g_mix;  // its voices are the sound thread's alone
static volatile int g_sfx_queue[SFX_QUEUE];  // a kind to play, or ~kind to stop it
static volatile uint32_t g_sfx_asked[SFX_KINDS];
static volatile uint32_t g_hit_at_us;  // when the last of them was
static struct { int count, us, most_us; } g_heard;
static volatile uint32_t g_hits_now[2];  // of SFX_DON and SFX_KA, asked for beside the queue, which is the game's thread's
static volatile uint32_t g_sfx_head = 0, g_sfx_tail = 0;

static volatile int g_running = 0;
static volatile int g_song_active = 0;
static volatile int g_song_paused = 0;
// What was given out of the song and its lead-in, and when the last buffer of it began to be heard. The
// count is odd while the two are being changed.
static volatile uint32_t g_song_turn = 0;
static volatile uint64_t g_song_samples = 0, g_song_heard_us = 0;
static double g_song_offset_ms = 0.0;
// The chart's clock runs for the countdown (lead_in_ms in game.c) before the audio starts, which stands
// at g_song_offset_ms on it.
static double g_song_from_ms = 0.0;        // the chart's clock at the first sample given out
static double g_song_rate = 1.0;           // its pace: practice's speed
static double g_song_zero_us;              // when the first of the music is to be heard, 0 once it is given out or for nobody's word
static volatile uint64_t g_song_silence;   // samples before the music
static volatile uint32_t g_song_turn_of = 0;  // counts the places it was put on: a buffer made for the last is not counted
static volatile float g_song_fade = 1.0f;
static volatile float g_song_level = 1.0f, g_preview_level = 1.0f;  // what their loudness has them played at
static int g_has_bgm = 0;

static SceUID g_thread = -1;
static SceUID g_mtx = -1;       // the streams: held while a piece of one is read and decoded
static SceUID g_ring_mtx = -1;  // the rings and where the song is: held for a copy at most
static int g_port = -1;

// One decoded .ogg or .mp3 stream, resampled as it is read.
typedef struct {
  OggVorbis_File vf;
  Mp3File* mp3;       // NULL: Vorbis. The console's own decoder makes it sound.
  SceAudiodecCtrl decoder;
  SceAudiodecInfo info;
  uint8_t* frame;
  int late;           // samples decoded that come before what is wanted
  int rate, channels;
  int16_t* buf;
  int pos, frames;
  double frac;        // between the two frames of the file at hand
  int16_t at[2], next[2];
  int held;           // how many of them there are
} Stream;

// Music that is decoded already, at AUDIO_SR and at the pace it is played at. The decoder's thread writes it,
// the one that is heard reads it.
#define RING 32768  // frames: 0.68 s
#define PIECE 512  // what is decoded at once
typedef struct {
  int16_t data[RING][2];
  uint32_t wrote, read;
  int ended;  // nothing comes after what is in it
} Ring;

static Stream* g_song;
static Ring g_song_ring;
static double g_song_length;   // seconds
static uint32_t g_song_place;  // counts what the ring was emptied for
static int g_starved, g_late;  // for the log: buffers the decoder had no music for, and those handed out too late

// The menus' music and the preview are opened on a thread of their own, as opening reads the file's end.
enum { MENU_MUSIC, MENU_PREVIEW, MENU_STREAMS };
static struct {
  Stream* stream;
  char path[512];  // to be opened, empty when nothing waits
  double start;
  uint32_t generation;  // what is wanted
  uint32_t have;        // and what the stream is
  Ring ring;
} g_menu[MENU_STREAMS];
static volatile float g_music_volume = 1.0f;
static float g_music_gain;
static float g_preview_gain;            // these two are the decoder's
static int64_t g_preview_restart = -1;  // samples since the preview last started again, -1 before that
// The next song's file, opened before it is loaded; under the rings' lock.
static struct { char path[512]; unsigned asked, have; Stream* stream; } g_song_ahead;
static SceUID g_decode_thread = -1, g_open_thread = -1, g_open_sema = -1, g_load_thread = -1;
static char g_sounds_dir[256];

static float frand_fast(uint32_t* st) {
  *st = (*st * 1664525u + 1013904223u);
  return ((float)((*st >> 8) & 0xFFFF) / 32768.0f) - 1.0f;
}

// For a skin without them.
static void synth_hits(void) {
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
    g_mix.sounds[SFX_DON].data = d; g_mix.sounds[SFX_DON].len = len;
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
    g_mix.sounds[SFX_BIG_DON].data = d; g_mix.sounds[SFX_BIG_DON].len = len;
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
    g_mix.sounds[SFX_KA].data = d; g_mix.sounds[SFX_KA].len = len;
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
    g_mix.sounds[SFX_BIG_KA].data = d; g_mix.sounds[SFX_BIG_KA].len = len;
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
    g_mix.sounds[SFX_BALLOON].data = d; g_mix.sounds[SFX_BALLOON].len = len;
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
    g_mix.sounds[SFX_MENU_MOVE].data = d; g_mix.sounds[SFX_MENU_MOVE].len = len;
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
    g_mix.sounds[SFX_MENU_OK].data = d; g_mix.sounds[SFX_MENU_OK].len = len;
  }
}

static void synth_ticks(void) {
  // Metronome tick (beat)
  {
    int len = AUDIO_SR / 25;
    int16_t* d = (int16_t*)malloc((size_t)len * sizeof(int16_t));
    for (int i = 0; i < len; ++i) {
      double t = (double)i / AUDIO_SR;
      double s = sin(2.0 * 3.14159265 * 880.0 * t) * exp(-t * 110.0) * 0.4;
      d[i] = (int16_t)(s * 12000.0);
    }
    g_mix.sounds[SFX_TICK].data = d; g_mix.sounds[SFX_TICK].len = len;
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
    g_mix.sounds[SFX_TICK_BAR].data = d; g_mix.sounds[SFX_TICK_BAR].len = len;
  }
}

static void free_all_sfx(void) {
  for (int i = 0; i < SFX_KINDS; ++i) {
    free(g_mix.sounds[i].data);
    g_mix.sounds[i].data = NULL;
    g_mix.sounds[i].len = 0;
  }
}

#define BUF_BYTES SCE_AUDIODEC_ROUND_UP(8192)
_Static_assert(BUF_BYTES >= SCE_AUDIODEC_MP3_MAX_SAMPLES * 2 * 2, "a frame does not fit");

static void stream_close(Stream* s) {
  if (!s) return;
  if (s->mp3) {
    sceAudiodecDeleteDecoder(&s->decoder);
    mp3_close(s->mp3);
    free(s->mp3);
    free(s->frame);
  } else {
    ov_clear(&s->vf);
  }
  free(s->buf);
  free(s);
}

static void stream_seek(Stream* s, double sec) {
  const int64_t to = (int64_t)(sec * s->rate);
  if (s->mp3) {
    // A frame may need what the ones before it left over, up to 511 bytes.
    const int64_t at = to + s->mp3->skip;
    const int frame = (int)(at / s->mp3->samples), from = frame > 10 ? frame - 10 : 0;
    mp3_go(s->mp3, from);
    sceAudiodecClearContext(&s->decoder);
    s->late = (int)(at - (int64_t)from * s->mp3->samples);
  } else {
    ov_pcm_seek(&s->vf, to);
  }
  s->pos = s->frames = s->held = 0;
  s->frac = 0.0;
}

static int decoder_open(Stream* s) {
  s->frame = (uint8_t*)memalign(SCE_AUDIODEC_ALIGNMENT_SIZE, SCE_AUDIODEC_ROUND_UP(SCE_AUDIODEC_MP3_MAX_ES_SIZE));
  if (!s->frame) return 0;
  s->info.mp3.size = sizeof s->info.mp3;
  s->info.mp3.ch = (SceUInt32)s->mp3->channels;
  s->info.mp3.version = (SceUInt32)s->mp3->version;
  s->decoder.size = sizeof s->decoder;
  s->decoder.wordLength = SCE_AUDIODEC_WORD_LENGTH_16BITS;
  s->decoder.pInfo = &s->info;
  s->decoder.pEs = s->frame;
  s->decoder.maxEsSize = SCE_AUDIODEC_MP3_MAX_ES_SIZE;
  s->decoder.pPcm = s->buf;
  s->decoder.maxPcmSize = BUF_BYTES;
  const int error = sceAudiodecCreateDecoder(&s->decoder, SCE_AUDIODEC_TYPE_MP3);
  if (error < 0) sceClibPrintf("OTPV no MP3 decoder: %08x\n", error);
  s->decoder.pEs = s->frame;
  s->decoder.maxEsSize = SCE_AUDIODEC_MP3_MAX_ES_SIZE;
  s->decoder.pPcm = s->buf;
  s->decoder.maxPcmSize = BUF_BYTES;
  return error >= 0;
}

#define FILE_BUFFER (32 * 1024)  // newlib's own is 1 KB, and each time it is empty the memory card is asked

static Stream* stream_open(const char* path) {
  FILE* f = fopen(path, "rb");
  if (!f) return NULL;
  setvbuf(f, NULL, _IOFBF, FILE_BUFFER);
  Stream* s = (Stream*)calloc(1, sizeof *s);
  Mp3File* mp3 = NULL;
  char magic[4] = {0};
  if (s) s->buf = (int16_t*)memalign(SCE_AUDIODEC_ALIGNMENT_SIZE, BUF_BYTES);
  if (!s || !s->buf) {
    if (s) free(s);
    fclose(f);
    return NULL;
  }
  if (fread(magic, 1, 4, f) == 4 && memcmp(magic, "OggS", 4)) mp3 = (Mp3File*)malloc(sizeof *mp3);
  rewind(f);
  if (mp3 && mp3_open(mp3, f)) {
    s->mp3 = mp3;
    s->rate = mp3->rate;
    s->channels = mp3->channels;
    if (decoder_open(s)) {
      stream_seek(s, 0.0);
      return s;
    }
    mp3_close(mp3);
    free(mp3);
    free(s->frame);
    free(s->buf);
    free(s);
    return NULL;
  }
  free(mp3);
  rewind(f);
  if (ov_open_callbacks(f, &s->vf, NULL, 0, OV_CALLBACKS_DEFAULT) != 0) {
    free(s->buf);
    free(s);
    fclose(f);
    return NULL;
  }
  const vorbis_info* vi = ov_info(&s->vf, -1);
  if (!vi || vi->channels < 1 || vi->channels > 2 || vi->rate <= 0) {
    stream_close(s);
    return NULL;
  }
  s->rate = (int)vi->rate;
  s->channels = vi->channels;
  return s;
}

// What ov_read makes of the decoder's floats, floor(x * 32768 + 0.5) held to 16 bits, which takes it a quarter of
// all of its time: here the sum is made positive, so that cutting it off is rounding it down.
static void pcm_of(int16_t* out, float* const* in, int channels, int n) {
  const float32x4_t scale = vdupq_n_f32(32768.0f), up = vdupq_n_f32(32768.5f);
  const uint16x4_t down = vdup_n_u16(0x8000);
#define WHOLE(at) vreinterpret_s16_u16(veor_u16(vqmovn_u32(vcvtq_u32_f32(vmlaq_f32(up, at, scale))), down))
  float rest[2][4] = {{0}};
  int16_t last[8];
  for (int i = 0; i < n; i += 4) {
    const float* from[2] = {in[0] + i, in[channels - 1] + i};
    int16_t* to = out + i * channels;
    if (n - i < 4) {
      for (int c = 0; c < channels; ++c) {
        memcpy(rest[c], from[c], (size_t)(n - i) * sizeof(float));
        from[c] = rest[c];
      }
      to = last;
    }
    if (channels == 1) {
      vst1_s16(to, WHOLE(vld1q_f32(from[0])));
    } else {
      const int16x4x2_t both = {{WHOLE(vld1q_f32(from[0])), WHOLE(vld1q_f32(from[1]))}};
      vst2_s16(to, both);
    }
    if (to == last) memcpy(out + i * channels, last, (size_t)((n - i) * channels) * sizeof *out);
  }
#undef WHOLE
}

// The next piece of the file, decoded; 0 at its end.
static int stream_fill(Stream* s) {
  s->pos = s->frames = 0;
  if (s->mp3) {
    while (mp3_frame(s->mp3, s->frame)) {
      const int bytes = sceAudiodecDecode(&s->decoder) < 0 ? 0 : (int)s->decoder.outputPcmSize;
      s->frames = s->mp3->samples;
      const int missing = s->frames * 2 * s->channels - bytes;  // nothing where it lacks an earlier frame's rest
      if (missing > 0) memset((char*)s->buf + bytes, 0, (size_t)missing);
      if (s->late < s->frames) {
        s->pos = s->late;
        s->late = 0;
        return 1;
      }
      s->late -= s->frames;
    }
    s->frames = 0;
    return 0;
  }
  int section = 0;
  long n;
  float** pcm = NULL;
  do n = ov_read_float(&s->vf, &pcm, BUF_BYTES / (2 * s->channels), &section);
  while (n == OV_HOLE);
  if (n <= 0) return 0;
  pcm_of(s->buf, pcm, s->channels, (int)n);
  s->frames = (int)n;
  return 1;
}

// Where the frame read next is in the music, and how long that is, in seconds.
static double stream_at(Stream* s) {
  const double read = s->mp3 ? (double)s->mp3->next * s->mp3->samples - s->mp3->skip : (double)ov_pcm_tell(&s->vf);
  return (read - (s->frames - s->pos)) / s->rate;
}
static double stream_length(Stream* s) { return (double)(s->mp3 ? s->mp3->total : ov_pcm_total(&s->vf, -1)) / s->rate; }

// The file's next frame; 0 at its end.
static int stream_read(Stream* s, int16_t out[2]) {
  if (s->pos >= s->frames && !stream_fill(s)) return 0;
  out[0] = s->buf[s->pos * s->channels];
  out[1] = s->buf[s->pos * s->channels + s->channels - 1];
  ++s->pos;
  return 1;
}

// The next frame at AUDIO_SR, `rate` times as fast as the file goes, on the line between its two
// neighbours; 0 once the file is over.
static int stream_next(Stream* s, double rate, int16_t* l, int16_t* r) {
  while (s->held < 2) {
    int16_t* to = s->held ? s->next : s->at;
    if (!stream_read(s, to)) {
      if (!s->held) return 0;
      to[0] = to[1] = 0;
    }
    ++s->held;
  }
  const float t = (float)s->frac;
  *l = (int16_t)((float)s->at[0] + (float)(s->next[0] - s->at[0]) * t);
  *r = (int16_t)((float)s->at[1] + (float)(s->next[1] - s->at[1]) * t);
  for (s->frac += rate * s->rate / AUDIO_SR; s->frac >= 1.0; s->frac -= 1.0) {
    memcpy(s->at, s->next, sizeof s->at);
    if (stream_read(s, s->next)) continue;
    if (s->held == 2) {  // the last one
      s->next[0] = s->next[1] = 0;
      s->held = 3;
    } else {
      s->held = 0;
      s->frac = 0.0;
      break;
    }
  }
  return 1;
}

// ---------------------------------------------------------------- the rings
static void ring_lock(void) { sceKernelLockMutex(g_ring_mtx, 1, NULL); }
static void ring_unlock(void) { sceKernelUnlockMutex(g_ring_mtx, 1); }

static void ring_empty(Ring* r) { r->wrote = r->read = 0; r->ended = 0; }

// Copies up to `n` of its frames out of it, with the lock held. Returns how many there were.
static int ring_take(Ring* r, int16_t (*out)[2], int n) {
  const int there = (int)(r->wrote - r->read), k = there < n ? there : n;
  const uint32_t at = r->read % RING, whole = RING - at < (uint32_t)k ? RING - at : (uint32_t)k;
  memcpy(out, r->data[at], whole * sizeof *out);
  memcpy(out + whole, r->data[0], ((uint32_t)k - whole) * sizeof *out);
  r->read += (uint32_t)k;
  return k;
}

// SongPreview.Loop: the preview's volume now; it starts again where its end is reached.
static float preview_volume(Stream* s, double start) {
  if (g_preview_restart >= 0 && g_preview_restart < AUDIO_SR) {
    const float v = (float)g_preview_restart / AUDIO_SR;
    g_preview_restart += PIECE;
    return v;
  }
  const double left = stream_length(s) - stream_at(s);
  if (left > 0.05) return left < 1.0 ? (float)left : 1.0f;
  stream_seek(s, start);
  g_preview_restart = 0;
  g_preview_gain = 0.0f;
  return 0.0f;
}

// The next piece of a stream; fewer than PIECE at its end.
static int decode(Stream* s, double rate, int16_t (*out)[2]) {
  const double step = rate * s->rate / AUDIO_SR;
  int n = 0;
  while (n < PIECE) {
    // stream_next within the decoded piece at hand, for what is not faster than what is heard
    if (s->held == 2 && step <= 1.0) {
      const int16_t* in = s->buf + s->pos * s->channels;
      const int16_t* const end = s->buf + s->frames * s->channels;
      const int other = s->channels - 1;
      int l = s->at[0], r = s->at[1], l2 = s->next[0], r2 = s->next[1];
      double frac = s->frac;
      for (; n < PIECE && in < end; ++n) {
        const float t = (float)frac;
        out[n][0] = (int16_t)((float)l + (float)(l2 - l) * t);
        out[n][1] = (int16_t)((float)r + (float)(r2 - r) * t);
        if ((frac += step) < 1.0) continue;
        frac -= 1.0;
        l = l2;
        r = r2;
        l2 = in[0];
        r2 = in[other];
        in += s->channels;
      }
      s->at[0] = (int16_t)l;
      s->at[1] = (int16_t)r;
      s->next[0] = (int16_t)l2;
      s->next[1] = (int16_t)r2;
      s->frac = frac;
      s->pos = (int)(in - s->buf) / s->channels;
      if (n == PIECE) break;
    }
    if (!stream_next(s, rate, &out[n][0], &out[n][1])) break;
    ++n;
  }
  return n;
}

static void ring_put(Ring* r, const int16_t (*in)[2], int n) {
  const uint32_t at = r->wrote % RING, whole = RING - at < (uint32_t)n ? RING - at : (uint32_t)n;
  memcpy(r->data[at], in, whole * sizeof *in);
  memcpy(r->data[0], in + whole, ((uint32_t)n - whole) * sizeof *in);
  r->wrote += (uint32_t)n;
}

static uint32_t ring_room(const Ring* r) { return r->ended ? 0 : RING - (r->wrote - r->read); }

#ifdef OTPV_BENCH
// What a second of a stream costs to decode, every 4 s of it: the least of them, as other threads run in between.
static void bench_decoded(int which, uint64_t since) {
  static struct { int pieces, us, least, seconds; } spent[MENU_STREAMS + 1];
  spent[which].us += (int)(sceKernelGetProcessTimeWide() - since);
  if (++spent[which].pieces < AUDIO_SR / PIECE) return;
  if (!spent[which].seconds || spent[which].us < spent[which].least) spent[which].least = spent[which].us;
  spent[which].pieces = spent[which].us = 0;
  if (++spent[which].seconds < 4) return;
  sceClibPrintf("OTPV_BENCH decoded %s: 1 s in %d us\n", which == MENU_MUSIC ? "music" : which == MENU_PREVIEW ? "preview" : "song",
                spent[which].least);
  spent[which].seconds = 0;
}
#endif

// Decodes one piece of whichever ring has least in it. 0: all are full.
static int decode_some(void) {
  static int16_t piece[PIECE][2];
  int which = -1;  // MENU_STREAMS: the song
  uint32_t most = PIECE - 1;
  sceKernelLockMutex(g_mtx, 1, NULL);
  ring_lock();
  if (g_song && ring_room(&g_song_ring) > most) {
    most = ring_room(&g_song_ring);
    which = MENU_STREAMS;
  }
  for (int i = 0; i < MENU_STREAMS; ++i)
    if (g_menu[i].stream && g_menu[i].have == g_menu[i].generation && ring_room(&g_menu[i].ring) > most) {
      most = ring_room(&g_menu[i].ring);
      which = i;
    }
  const uint32_t place = g_song_place;
  const double rate = g_song_rate;
  ring_unlock();
  if (which >= 0) {
    Stream* s = which == MENU_STREAMS ? g_song : g_menu[which].stream;
    int n;
#ifdef OTPV_BENCH
    const uint64_t since = sceKernelGetProcessTimeWide();
#endif
    if (which == MENU_PREVIEW) {
      const float to = preview_volume(s, g_menu[which].start), from = g_preview_gain;
      n = decode(s, 1.0, piece);
      for (int i = 0; i < n; ++i) {
        const float gain = from + (to - from) * (float)i / PIECE;
        piece[i][0] = (int16_t)(piece[i][0] * gain);
        piece[i][1] = (int16_t)(piece[i][1] * gain);
      }
      g_preview_gain = to;
      if (n < PIECE) {  // it was shorter than its head made it seem
        stream_seek(s, g_menu[which].start);
        g_preview_restart = 0;
        g_preview_gain = 0.0f;
      }
    } else {
      n = decode(s, which == MENU_STREAMS ? rate : 1.0, piece);
      if (n < PIECE && which == MENU_MUSIC) stream_seek(s, 0.0);
    }
#ifdef OTPV_BENCH
    bench_decoded(which, since);
#endif
    ring_lock();
    if (which == MENU_STREAMS) {
      // Nobody moves the song without g_mtx.
      if (place == g_song_place) {
        ring_put(&g_song_ring, (const int16_t (*)[2])piece, n);
        g_song_ring.ended = n < PIECE;
      }
    } else {
      ring_put(&g_menu[which].ring, (const int16_t (*)[2])piece, n);
      if (!n && !g_menu[which].ring.wrote) g_menu[which].ring.ended = 1;  // a file without music
    }
    ring_unlock();
  }
  sceKernelUnlockMutex(g_mtx, 1);
  return which >= 0;
}

static int decode_thread(SceSize args, void* argp) {
  (void)args; (void)argp;
  // The wait lets those who want the streams have them, and what decodes behind this thread run.
  while (g_running) sceKernelDelayThread(decode_some() ? 100 : 5000);
  return 0;
}

static void mix_menu_music(int32_t* left, int32_t* right) {
  int16_t in[AUDIO_BUFSAMPLES][2];
  int n = 0;
  static float track = 1, bgm = 1, level = 1;  // the volumes the last buffer ended with
  static uint32_t heard;                       // the preview it was of
  float from = 1, to = 1;
  ring_lock();
  if (g_menu[MENU_PREVIEW].stream && g_menu[MENU_PREVIEW].have == g_menu[MENU_PREVIEW].generation &&
      g_menu[MENU_PREVIEW].ring.wrote >= 8 * PIECE) {
    n = ring_take(&g_menu[MENU_PREVIEW].ring, in, AUDIO_BUFSAMPLES);
    if (heard != g_menu[MENU_PREVIEW].have) level = g_preview_level;
    heard = g_menu[MENU_PREVIEW].have;
    from = track * level;
    level = mixer_glide(level, g_preview_level);
    to = (track = g_mix.volume[VOLUME_TRACK]) * level;
  } else if (g_menu[MENU_MUSIC].stream && g_menu[MENU_MUSIC].have == g_menu[MENU_MUSIC].generation &&
             g_menu[MENU_MUSIC].ring.wrote >= 8 * PIECE) {
    from = g_music_gain;
    to = g_music_gain = g_music_volume;
    n = ring_take(&g_menu[MENU_MUSIC].ring, in, AUDIO_BUFSAMPLES);
    from *= bgm;
    to *= bgm = g_mix.volume[VOLUME_BGM];
  } else {
    ring_unlock();
    return;
  }
  ring_unlock();
  if (n < AUDIO_BUFSAMPLES) ++g_starved;
  mixer_music((const int16_t (*)[2])in, n, 0, left, right, from, to);
}

// Closes and opens the menus' streams.
static int open_thread(SceSize args, void* argp) {
  (void)args; (void)argp;
  while (sceKernelWaitSema(g_open_sema, 1, NULL) >= 0 && g_running) {
    for (int i = 0; i < MENU_STREAMS; ++i) {
      char path[sizeof g_menu[i].path];
      sceKernelLockMutex(g_mtx, 1, NULL);
      ring_lock();
      const uint32_t generation = g_menu[i].generation;
      Stream* old = NULL;
      const int changed = generation != g_menu[i].have;
      double start = g_menu[i].start;
      if (changed) {
        old = g_menu[i].stream;
        g_menu[i].stream = NULL;
        g_menu[i].have = generation;
        snprintf(path, sizeof path, "%s", g_menu[i].path);
      }
      ring_unlock();
      sceKernelUnlockMutex(g_mtx, 1);
      if (!changed) continue;
      stream_close(old);
      Stream* s = path[0] ? stream_open(path) : NULL;
      if (!s) continue;
      if (i == MENU_PREVIEW) {  // Math.Clamp(demoStart, 0, length - 0.1)
        const double last = stream_length(s) - 0.1;
        if (start > last) start = last;
        if (start < 0.0) start = 0.0;
        if (start > 0.0) stream_seek(s, start);
      }
      sceKernelLockMutex(g_mtx, 1, NULL);
      ring_lock();
      const int wanted = generation == g_menu[i].generation;
      if (wanted) {
        g_menu[i].stream = s;
        g_menu[i].start = start;
        ring_empty(&g_menu[i].ring);
        if (i == MENU_PREVIEW) {
          g_preview_gain = 1.0f;
          g_preview_restart = -1;
        } else {
          g_music_gain = g_music_volume;
        }
      }
      ring_unlock();
      sceKernelUnlockMutex(g_mtx, 1);
      if (!wanted) stream_close(s);
    }
    char path[sizeof g_song_ahead.path];
    ring_lock();
    const unsigned asked = g_song_ahead.asked;
    const int next = asked != g_song_ahead.have;
    Stream* before = next ? g_song_ahead.stream : NULL;
    if (next) g_song_ahead.stream = NULL;
    snprintf(path, sizeof path, "%s", g_song_ahead.path);
    ring_unlock();
    if (!next) continue;
    stream_close(before);
    Stream* s = path[0] ? stream_open(path) : NULL;
    ring_lock();
    g_song_ahead.stream = s;
    g_song_ahead.have = asked;
    ring_unlock();
  }
  return 0;
}

void audio_song_ahead(const char* ogg_path) {
  ring_lock();
  ++g_song_ahead.asked;
  snprintf(g_song_ahead.path, sizeof g_song_ahead.path, "%s", ogg_path ? ogg_path : "");
  ring_unlock();
  sceKernelSignalSema(g_open_sema, 1);
}

// It, when it is this file; what else was opened goes.
static Stream* take_song_ahead(const char* path) {
  if (g_open_thread < 0 || !g_song_ahead.path[0]) return NULL;
  while (__atomic_load_n(&g_song_ahead.have, __ATOMIC_ACQUIRE) != g_song_ahead.asked) sceKernelDelayThread(1000);
  Stream* s = g_song_ahead.stream;
  g_song_ahead.stream = NULL;
  const int same = !strcmp(g_song_ahead.path, path);
  g_song_ahead.path[0] = 0;
  if (same) return s;
  stream_close(s);
  return NULL;
}

// It is not heard from now on; the rest is the other thread's.
static void menu_stream_play(int which, const char* path, double start) {
  ring_lock();
  ++g_menu[which].generation;
  g_menu[which].start = start;
  snprintf(g_menu[which].path, sizeof g_menu[which].path, "%s", path ? path : "");
  ring_unlock();
  sceKernelSignalSema(g_open_sema, 1);
}

void audio_music_play(const char* ogg_path) { menu_stream_play(MENU_MUSIC, ogg_path, 0.0); }
void audio_music_set_volume(float volume) { g_music_volume = volume; }
void audio_preview_play(const char* ogg_path, double start_sec) {
  menu_stream_play(MENU_PREVIEW, ogg_path, start_sec);
}

// The drum's sounds of another set: read by a thread of its own, put in place by the one that plays them.
static MixSound g_new_hits[2];
static volatile int g_hits_wanted = 0, g_hits_read = 0, g_hits_there = 0, g_hits_swap = 0;  // sets; and whether to swap
static uint32_t g_hits_missed = 0;  // SFX_DON, SFX_KA: asked for while they were not there, bits
static SceUID g_hits_thread = -1, g_hits_sema = -1;

static void swap_hits(void) {
  if (!g_hits_swap) return;
  for (int i = 0; i < 2; ++i) {
    if (!g_new_hits[i].data) continue;
    g_new_hits[i].data = mixer_swap(&g_mix, SFX_DON + i, g_new_hits[i].data, g_new_hits[i].len);  // the other thread's to free
  }
  g_hits_there = g_hits_read;
  __sync_synchronize();
  g_hits_swap = 0;
}

// With the ring's lock held: the silence before the music is made as long as it takes from `next_us` on, when the next
// buffer begins to be heard, and the chart's clock with it.
static void keep_start(double next_us) {
  const uint64_t silence = g_song_samples + audio_silence_until(g_song_zero_us, next_us, AUDIO_SR);
  ++g_song_turn;
  __sync_synchronize();
  g_song_silence = silence;
  g_song_from_ms = g_song_offset_ms - (double)silence * 1000.0 / AUDIO_SR;
  __sync_synchronize();
  ++g_song_turn;
}

static int audio_thread(SceSize args, void* argp) {
  (void)args; (void)argp;
  // sceAudioOutOutput comes back while the console still plays from the buffer it was given: writing the next
  // sound into the same one is heard as a crackle, all the time.
  static int16_t outs[4][AUDIO_BUFSAMPLES * 2] __attribute__((aligned(64)));
  uint64_t before = 0;
  uint32_t hits[2] = {0, 0};
  float level = 1;  // the song's
  static AudioPace pace;
  for (unsigned turn = 0; g_running; ++turn) {
    int16_t* out = outs[turn % 4];
    swap_hits();
    // Drain SFX queue
    while (g_sfx_tail != g_sfx_head) {
      int k = g_sfx_queue[g_sfx_tail % SFX_QUEUE];
      g_sfx_tail++;
      if (k < 0) mixer_stop(&g_mix, ~k);
      else mixer_play(&g_mix, k);
    }

    int hit = 0;
    for (int i = 0; i < 2; ++i)
      while (hits[i] != g_hits_now[i]) {
        ++hits[i];
        mixer_play(&g_mix, SFX_DON + i);
        hit = 1;
      }
    const uint32_t hit_at_us = g_hit_at_us;

    int32_t mixL[AUDIO_BUFSAMPLES];
    int32_t mixR[AUDIO_BUFSAMPLES];
    memset(mixL, 0, sizeof mixL);
    memset(mixR, 0, sizeof mixR);

    // The song: a buffer it was paused in the middle of being made is still given out and counted. Music that is
    // not decoded yet is not counted: it is heard later, and the notes are with it.
    const int song_runs = g_song_active && !g_song_paused;
    int counted = AUDIO_BUFSAMPLES;
    uint32_t song_turn = 0;
    if (song_runs) {
      int16_t in[AUDIO_BUFSAMPLES][2];
      ring_lock();
      song_turn = g_song_turn_of;
      if (g_song_zero_us > 0) keep_start(audio_pace_next_us(&pace, AUDIO_BUFSAMPLES, AUDIO_SR, sceKernelGetProcessTimeWide()));
      const int first = g_song_samples >= g_song_silence ? 0
          : g_song_silence - g_song_samples < AUDIO_BUFSAMPLES ? (int)(g_song_silence - g_song_samples) : AUDIO_BUFSAMPLES;
      if (first < AUDIO_BUFSAMPLES) g_song_zero_us = 0;
      int n = 0;
      if (first < AUDIO_BUFSAMPLES && g_has_bgm) {
        n = ring_take(&g_song_ring, in, AUDIO_BUFSAMPLES - first);
        if (first + n < AUDIO_BUFSAMPLES && !g_song_ring.ended) {
          counted = first + n;
          ++g_starved;
        }
      }
      // Its loudness may be known only now: before the first of the music at once, and then over a while.
      if (g_song_samples <= g_song_silence) level = g_song_level;
      ring_unlock();
      const float volume = g_song_fade * g_mix.volume[VOLUME_TRACK], before_it = level;
      level = mixer_glide(level, g_song_level);
      mixer_music((const int16_t (*)[2])in, n, first, mixL, mixR, volume * before_it, volume * level);
    }
    mix_menu_music(mixL, mixR);

    mixer_sounds(&g_mix, mixL, mixR);
    mixer_out(&g_mix, mixL, mixR, out);

    if (g_port >= 0) {
      sceAudioOutOutput(g_port, out);
    } else {
      sceKernelDelayThread(1000000 * AUDIO_BUFSAMPLES / AUDIO_SR);
    }

    const uint64_t now = sceKernelGetProcessTimeWide();
    if (before && now - before > 1500000ull * AUDIO_BUFSAMPLES / AUDIO_SR) ++g_late;
    before = now;
    audio_pace_taken(&pace, now);
    if (hit) {  // the console plays from the buffer from here on
      const int us = (int)((uint32_t)now - hit_at_us);
      ++g_heard.count;
      g_heard.us += us;
      if (us > g_heard.most_us) g_heard.most_us = us;
    }

    if (song_runs) {
      ring_lock();
      ++g_song_turn;
      __sync_synchronize();
      if (g_song_turn_of == song_turn) g_song_samples += (uint64_t)counted;
      g_song_heard_us = now;
      __sync_synchronize();
      ++g_song_turn;
      ring_unlock();
    }
  }
  return 0;
}

int audio_init(void) {
  mixer_init(&g_mix);
  synth_ticks();
  g_mtx = sceKernelCreateMutex("otpv_audio_mtx", 0, 0, NULL);
  g_ring_mtx = sceKernelCreateMutex("otpv_ring_mtx", 0, 0, NULL);
  g_port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, AUDIO_BUFSAMPLES, AUDIO_SR,
                               SCE_AUDIO_OUT_MODE_STEREO);
  int vols[2] = {SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB};
  if (g_port >= 0) sceAudioOutSetVolume(g_port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, vols);
  SceAudiodecInitParam mp3;
  memset(&mp3, 0, sizeof mp3);
  mp3.mp3.size = sizeof mp3.mp3;
  mp3.mp3.totalStreams = 5;  // the song, the preview, the next of each before the last is closed, and the one measured
  const int error = sceAudiodecInitLibrary(SCE_AUDIODEC_TYPE_MP3, &mp3);
  if (error < 0) sceClibPrintf("OTPV no MP3 decoding: %08x\n", error);
  g_running = 1;
  g_thread = sceKernelCreateThread("otpv_audio", audio_thread, PRIORITY_SOUND, 0x10000, 0, CORE_SOUND, NULL);
  if (g_thread >= 0) sceKernelStartThread(g_thread, 0, NULL);
  g_decode_thread = sceKernelCreateThread("otpv_decode", decode_thread, PRIORITY_MUSIC, 0x20000, 0, CORE_HELPERS, NULL);
  if (g_decode_thread >= 0) sceKernelStartThread(g_decode_thread, 0, NULL);
  g_open_sema = sceKernelCreateSema("otpv_music", 0, 0, 64, NULL);
  g_open_thread = sceKernelCreateThread("otpv_music", open_thread, PRIORITY_MUSIC + 1, 0x20000, 0, CORE_HELPERS, NULL);
  if (g_open_thread >= 0) sceKernelStartThread(g_open_thread, 0, NULL);
  return g_port >= 0;
}

void audio_fini(void) {
  g_running = 0;
  sceKernelSignalSema(g_open_sema, 1);
  if (g_hits_sema >= 0) sceKernelSignalSema(g_hits_sema, 1);
  SceUID* const helpers[4] = {&g_decode_thread, &g_open_thread, &g_load_thread, &g_hits_thread};
  for (int i = 0; i < 4; ++i) {
    if (*helpers[i] < 0) continue;
    sceKernelWaitThreadEnd(*helpers[i], NULL, NULL);
    sceKernelDeleteThread(*helpers[i]);
    *helpers[i] = -1;
  }
  if (g_thread >= 0) {
    sceKernelWaitThreadEnd(g_thread, NULL, NULL);
    sceKernelDeleteThread(g_thread);
    g_thread = -1;
  }
  stream_close(g_song);
  g_song = NULL;
  stream_close(g_song_ahead.stream);
  g_song_ahead.stream = NULL;
  for (int i = 0; i < MENU_STREAMS; ++i) {
    stream_close(g_menu[i].stream);
    g_menu[i].stream = NULL;
  }
  sceAudiodecTermLibrary(SCE_AUDIODEC_TYPE_MP3);
  if (g_open_sema >= 0) { sceKernelDeleteSema(g_open_sema); g_open_sema = -1; }
  if (g_port >= 0) { sceAudioOutReleasePort(g_port); g_port = -1; }
  if (g_mtx >= 0) { sceKernelDeleteMutex(g_mtx); g_mtx = -1; }
  if (g_ring_mtx >= 0) { sceKernelDeleteMutex(g_ring_mtx); g_ring_mtx = -1; }
  if (g_hits_sema >= 0) { sceKernelDeleteSema(g_hits_sema); g_hits_sema = -1; }
  for (int i = 0; i < 2; ++i) { free(g_new_hits[i].data); g_new_hits[i].data = NULL; }
  free_all_sfx();
}

static int enqueue(int command) {
  const uint32_t next = g_sfx_head + 1;
  if (next - g_sfx_tail > SFX_QUEUE) return 0;
  g_sfx_queue[g_sfx_head % SFX_QUEUE] = command;
  g_sfx_head = next;
  return 1;
}

void audio_play_sfx(OtSfxKind kind) {
  if (kind >= SFX_KINDS) return;
  if ((kind == SFX_DON || kind == SFX_KA) && g_hits_wanted != g_hits_there && g_hits_thread >= 0) {
    g_hits_missed |= 1u << kind;
    return;
  }
  __atomic_add_fetch(&g_sfx_asked[kind], 1, __ATOMIC_RELAXED);
  if (!enqueue((int)kind)) __atomic_sub_fetch(&g_sfx_asked[kind], 1, __ATOMIC_RELAXED);
}

int audio_play_hit_now(int ka) {
  if (g_hits_wanted != g_hits_there) return 0;  // the game's own call waits for them
  __atomic_add_fetch(&g_sfx_asked[SFX_DON + ka], 1, __ATOMIC_RELAXED);
  g_hit_at_us = (uint32_t)sceKernelGetProcessTimeWide();
  __atomic_add_fetch(&g_hits_now[ka], 1, __ATOMIC_RELEASE);
  return 1;
}

void audio_hits_heard(int* count, int* us, int* most_us) {
  *count = g_heard.count;
  *us = g_heard.us;
  *most_us = g_heard.most_us;
  memset(&g_heard, 0, sizeof g_heard);
}

void audio_stop_sfx(OtSfxKind kind) { enqueue(~(int)kind); }

void audio_set_volumes(const int* percent) {
  for (int i = 0; i < VOLUMES; ++i)
    g_mix.volume[i] = (float)percent[VOLUME_MASTER] * (i == VOLUME_MASTER ? 1.0f : (float)percent[i] / 100.0f) / 100.0f;
}

void audio_use_hit_sounds(int set) {
  if (set >= 0 && set != g_hits_wanted) {
    g_hits_wanted = set;
    if (g_hits_sema >= 0) sceKernelSignalSema(g_hits_sema, 1);
  }
  if (g_hits_missed && g_hits_wanted == g_hits_there) {
    const uint32_t missed = g_hits_missed;
    g_hits_missed = 0;
    for (int i = 0; i < 2; ++i)
      if (missed >> (SFX_DON + i) & 1) audio_play_sfx((OtSfxKind)(SFX_DON + i));
  }
}

int audio_sfx_playing(OtSfxKind kind) { return g_sfx_asked[kind] != g_mix.done[kind]; }

static void set_song(Stream* s) {
  const int was = work_on(WORK_WAIT);
  sceKernelLockMutex(g_mtx, 1, NULL);
  work_on(WORK_FILES);
  Stream* old = g_song;
  g_song_length = s ? stream_length(s) : 0.0;
  ring_lock();
  g_song = s;
  g_has_bgm = s != NULL;
  ++g_song_place;
  ring_empty(&g_song_ring);
  ring_unlock();
  sceKernelUnlockMutex(g_mtx, 1);
  stream_close(old);
  work_on(was);
}

// Where the song goes on. The file itself stands there already, and g_mtx is held.
static void place_song(double chart_ms, double rate) {
  ring_lock();
  ++g_song_turn_of;
  ++g_song_place;
  ring_empty(&g_song_ring);
  g_song_from_ms = chart_ms;
  g_song_zero_us = 0;
  g_song_rate = rate;
  g_song_samples = 0;
  g_song_silence = (uint64_t)(fmax(0.0, g_song_offset_ms - chart_ms) / rate * AUDIO_SR / 1000.0 + 0.5);
  ring_unlock();
}

#ifdef OTPV_BENCH
// What the console's decoder makes of an MP3: three seconds from its start and two from its fourth second.
static void bench_mp3(const char* path) {
  const size_t n = strlen(path);
  Stream* s = n > 4 && !strcmp(path + n - 4, ".mp3") ? stream_open(path) : NULL;
  if (!s) return;
  FILE* out = fopen("ux0:data/ourtaiko/bench/mp3.pcm", "wb");
  const uint64_t since = sceKernelGetProcessTimeWide();
  int16_t frame[2];
  for (int i = 0; out && i < 3 * s->rate && stream_read(s, frame); ++i) fwrite(frame, 1, sizeof frame, out);
  const uint64_t read = sceKernelGetProcessTimeWide();
  stream_seek(s, 4.0);
  const uint64_t sought = sceKernelGetProcessTimeWide();
  for (int i = 0; out && i < 2 * s->rate && stream_read(s, frame); ++i) fwrite(frame, 1, sizeof frame, out);
  if (out) fclose(out);
  sceClibPrintf("OTPV_BENCH mp3 %d Hz, %d samples before, %d ms long: 3 s in %d us, the seek in %d us\n", s->rate, s->mp3 ? s->mp3->skip : 0,
                (int)(1000 * stream_length(s)), (int)(read - since), (int)(sought - read));
  stream_close(s);
}
#endif

int audio_song_load(const char* ogg_path, double start_offset_ms, int lead_ms) {
  g_song_active = 0;
#ifdef OTPV_BENCH
  if (ogg_path) bench_mp3(ogg_path);
#endif
  Stream* s = take_song_ahead(ogg_path ? ogg_path : "");
  set_song(s || !ogg_path || !*ogg_path ? s : stream_open(ogg_path));
  sceKernelLockMutex(g_mtx, 1, NULL);
  if (g_song) stream_seek(g_song, 0.0);  // the decoder may have begun
  g_song_offset_ms = start_offset_ms;
  place_song(start_offset_ms - lead_ms, 1.0);
  sceKernelUnlockMutex(g_mtx, 1);
  g_song_paused = 0;
  g_song_fade = 1.0f;
  g_song_active = 1;
  return g_has_bgm;
}

void audio_song_stop(void) {
  g_song_active = 0;
  g_song_paused = 0;
  g_song_fade = 1.0f;
  set_song(NULL);
}

void audio_song_pause(int paused) {
  g_song_paused = paused ? 1 : 0;
}

void audio_song_start_at(double zero_sec) {
  ring_lock();
  ++g_song_turn_of;
  g_song_samples = 0;
  g_song_zero_us = zero_sec * 1e6;
  keep_start((double)sceKernelGetProcessTimeWide());
  g_song_paused = 0;
  ring_unlock();
}

void audio_song_seek(double chart_ms, double rate) {
  sceKernelLockMutex(g_mtx, 1, NULL);
  if (g_song) stream_seek(g_song, fmax(0.0, chart_ms - g_song_offset_ms) / 1000.0);
  place_song(chart_ms, rate);
  sceKernelUnlockMutex(g_mtx, 1);
}

void audio_song_set_fade(float fade) {
  if (fade < 0.0f) fade = 0.0f;
  if (fade > 1.0f) fade = 1.0f;
  g_song_fade = fade;
}

double audio_song_time_ms(void) {
  // Same stream for silence and song: the position counts through the lead-in.
  // Of the last buffer only as much is heard as time has gone since it was taken.
  uint32_t turn;
  uint64_t samples, since;
  double from_ms;
  do {
    turn = g_song_turn;
    __sync_synchronize();
    samples = g_song_samples;
    since = g_song_heard_us;
    from_ms = g_song_from_ms;
    __sync_synchronize();
  } while ((turn & 1) || turn != g_song_turn);
  double ms = (double)samples * 1000.0 / AUDIO_SR;
  if (samples) {
    const double buffer = AUDIO_BUFSAMPLES * 1000.0 / AUDIO_SR;
    ms -= buffer - fmin(buffer, (double)(sceKernelGetProcessTimeWide() - since) / 1000.0);
  }
  return ms * g_song_rate + from_ms;
}

int audio_song_over(void) {
  return !g_song || audio_song_time_ms() >= g_song_offset_ms + 1000.0 * g_song_length;
}

double audio_song_length(void) { return g_song_length; }

void audio_stats(int* starved, int* late, int* clipped) {
  *starved = g_starved;
  *late = g_late;
  *clipped = (int)g_mix.clipped;
}

void audio_set_levels(float song, float preview) {
  g_song_level = song;
  g_preview_level = preview;
}

// ---------------------------------------------------------------- a file to be measured (song_measure.h)
static void* measure_open(const char* path, int* rate, int* channels) {
  Stream* s = stream_open(path);
  if (s) *rate = s->rate, *channels = s->channels;
  return s;
}
static int measure_read(void* stream, const int16_t** samples) {
  Stream* s = (Stream*)stream;
  if (!stream_fill(s)) return 0;
  *samples = s->buf + s->pos * s->channels;
  return s->frames - s->pos;
}
static void measure_close(void* stream) { stream_close((Stream*)stream); }
static uint64_t measure_spent_us(void) {
  SceKernelThreadInfo me = {0};
  me.size = sizeof me;
  return sceKernelGetThreadInfo(sceKernelGetThreadId(), &me) < 0 ? 0 : me.runClocks;
}
const MeasureSource* audio_measure_source(void) {
  static const MeasureSource SOURCE = {measure_open, measure_read, measure_close, measure_spent_us, log_line};
  return &SOURCE;
}

int audio_song_has_bgm(void) {
  return g_has_bgm;
}

// ---------------------------------------------------------------- skin sounds
static int16_t* decode_ogg_mono(const char* path, int* out_len) {
  FILE* f = fopen(path, "rb");
  if (!f) return NULL;
  setvbuf(f, NULL, _IOFBF, FILE_BUFFER);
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

// The hit and menu sounds come first: they are decoded before the game starts, the rest while it runs.
#define SOUNDS_AT_ONCE 1    // the title page's
#define SOUNDS_AT_START 10  // with the drum's, which its own thread reads first
enum { LOOPS = 1, IS_VOICE = 2 };
static const struct { const char* file; int kind, flags; } SKIN_SOUNDS[] = {
    {"presented/ourtaiko.ogg", SFX_VOICE_PRESENTED, IS_VOICE},
#ifdef OTPV_BENCH
    {"song_select/entry_2p_add.ogg", SFX_ROOM_JOINED, 0},  // MultiArt.joined
#endif
    {"don.ogg", SFX_DON, 0},
    {"don.ogg", SFX_BIG_DON, 0},
    {"don.ogg", SFX_MENU_OK, 0},
    {"ka.ogg", SFX_KA, 0},
    {"ka.ogg", SFX_BIG_KA, 0},
    {"ka.ogg", SFX_MENU_MOVE, 0},
    {"balloon_pop.ogg", SFX_BALLOON, 0},
    {"kusudama_pop.ogg", SFX_KUSUDAMA, 0},
    {"adlib.ogg", SFX_ADLIB, 0},
    {"entry/select_mode.ogg", SFX_ENTRY_SELECT, IS_VOICE},
    {"song_select/ura_switch.ogg", SFX_URA_SWITCH, 0},
    {"song_select/cancel.ogg", SFX_CANCEL, 0},
    {"song_select/voice_start_song_1p.ogg", SFX_VOICE_START, IS_VOICE},
    {"combo/50_1p.ogg", SFX_COMBO_50, 0},
    {"combo/100_1p.ogg", SFX_COMBO_100, 0},
    {"combo/200_1p.ogg", SFX_COMBO_200, 0},
    {"combo/300_1p.ogg", SFX_COMBO_300, 0},
    {"combo/400_1p.ogg", SFX_COMBO_400, 0},
    {"combo/500_1p.ogg", SFX_COMBO_500, 0},
    {"combo/600_1p.ogg", SFX_COMBO_600, 0},
    {"combo/700_1p.ogg", SFX_COMBO_700, 0},
    {"combo/800_1p.ogg", SFX_COMBO_800, 0},
    {"combo/900_1p.ogg", SFX_COMBO_900, 0},
    {"combo/1000_1p.ogg", SFX_COMBO_1000, 0},
    {"game/fail.ogg", SFX_ENDING_FAIL, 0},
    {"game/clear.ogg", SFX_ENDING_CLEAR, 0},
    {"game/full_combo.ogg", SFX_ENDING_FULLCOMBO, 0},
    {"game/donderful_combo.ogg", SFX_ENDING_DONDERFUL, 0},
    {"song_select/skip.ogg", SFX_SKIP, 0},
    {"song_select/voice_options_1p.ogg", SFX_VOICE_OPTIONS, IS_VOICE},
    {"song_select/voice_enter.ogg", SFX_VOICE_ENTER, IS_VOICE},
    {"entry/entry_start_1p.ogg", SFX_ENTRY_START, IS_VOICE},
    {"result/count_up_loop_c.ogg", SFX_COUNT_LOOP, LOOPS},
    {"result/count_stop.ogg", SFX_COUNT_STOP, 0},
    {"result/achieve_tamashii_l.ogg", SFX_ACHIEVE_SOUL, 0},
    {"result/don_big.ogg", SFX_DON_BIG, 0},
    {"result/atmos_clear_c.ogg", SFX_ATMOS_CLEAR, 0},
    {"result/scorerank_c.ogg", SFX_SCORE_RANK, 0},
    {"result/crown_silver_c.ogg", SFX_CROWN_CLEAR, 0},
    {"result/crown_gold_c.ogg", SFX_CROWN_FC, 0},
    {"result/crown_rainbow_c.ogg", SFX_CROWN_DFC, 0},
    {"result/high_score_voice_1p.ogg", SFX_VOICE_HIGH_SCORE, IS_VOICE},
    {"result/full_combo_voice_1p.ogg", SFX_VOICE_FULL_COMBO, IS_VOICE},
    {"result/max_fail_voice_1p.ogg", SFX_VOICE_RESULT_MISS, IS_VOICE},
    {"result/fail_voice_1p.ogg", SFX_VOICE_RESULT_NEAR, IS_VOICE},
    {"result/clear_voice_1p.ogg", SFX_VOICE_RESULT_SUCCESS, IS_VOICE},
    {"result/max_clear_voice_1p.ogg", SFX_VOICE_RESULT_PERFECT, IS_VOICE},
    {"result/high_score_voice_2p.ogg", SFX_VOICE_HIGH_SCORE_2P, IS_VOICE},
    {"result/full_combo_voice_2p.ogg", SFX_VOICE_FULL_COMBO_2P, IS_VOICE},
    {"result/max_fail_voice_2p.ogg", SFX_VOICE_RESULT_MISS_2P, IS_VOICE},
    {"result/fail_voice_2p.ogg", SFX_VOICE_RESULT_NEAR_2P, IS_VOICE},
    {"result/clear_voice_2p.ogg", SFX_VOICE_RESULT_SUCCESS_2P, IS_VOICE},
    {"result/max_clear_voice_2p.ogg", SFX_VOICE_RESULT_PERFECT_2P, IS_VOICE},
    {"dan_select/dan_select.ogg", SFX_VOICE_DAN_ENTER, IS_VOICE},
    {"dan_select/confirm_box.ogg", SFX_DAN_CONFIRM_BOX, 0},
    {"dan_select/dan_confirm.ogg", SFX_VOICE_DAN_CONFIRM, IS_VOICE},
    {"song_select/dan_intro.ogg", SFX_DAN_INTRO, 0},
    {"game/dan_failed.ogg", SFX_DAN_FAILED, 0},
    {"game/fusuma_close.ogg", SFX_DAN_DOORS_CLOSE, 0},
    {"game/fusuma_open.ogg", SFX_DAN_DOORS_OPEN, 0},
    {"dan_result/announce.ogg", SFX_VOICE_DAN_ANNOUNCE, IS_VOICE},
    {"dan_result/partial_intro.ogg", SFX_DAN_PARTIAL_INTRO, 0},
    {"dan_result/partial_plate.ogg", SFX_DAN_PARTIAL_PLATE, 0},
    {"dan_result/total_intro.ogg", SFX_DAN_TOTAL_INTRO, 0},
    {"dan_result/count_up_loop.ogg", SFX_DAN_COUNT_UP, 0},
    {"dan_result/achieve_tamashii.ogg", SFX_DAN_ACHIEVE_SOUL, 0},
    {"dan_result/gauge_up_loop.ogg", SFX_DAN_GAUGE_UP, 0},
    {"dan_result/gauge_down_loop.ogg", SFX_DAN_GAUGE_DOWN, 0},
    {"dan_result/gauge_judgement.ogg", SFX_DAN_GAUGE_JUDGEMENT, 0},
    {"dan_result/stamp_clear_normal.ogg", SFX_DAN_STAMP_CLEAR, 0},
    {"dan_result/stamp_clear_upper.ogg", SFX_DAN_STAMP_GOLD, 0},
    {"dan_result/stamp_notclear.ogg", SFX_DAN_STAMP_FAIL, 0},
    {"dan_result/atmos_clear.ogg", SFX_DAN_ATMOS, 0},
    {"dan_result/voice_clear_normal.ogg", SFX_VOICE_DAN_CLEAR, IS_VOICE},
    {"dan_result/voice_clear_upper.ogg", SFX_VOICE_DAN_GOLD, IS_VOICE},
    {"dan_result/voice_notclear.ogg", SFX_VOICE_DAN_FAIL, IS_VOICE},
    {"dan_result/advance_intro.ogg", SFX_DAN_ADVANCE_INTRO, 0},
    {"dan_result/voice_advance.ogg", SFX_VOICE_DAN_ADVANCE, IS_VOICE},
    {"dan_result/advance_shogo.ogg", SFX_DAN_ADVANCE_SHOGO, 0},
    {"dan_result/voice_glad.ogg", SFX_VOICE_DAN_GLAD, IS_VOICE},
    {"dan_result/popup_superlative.ogg", SFX_DAN_POPUP, 0},
};
#define SKIN_SOUND_COUNT ((int)(sizeof SKIN_SOUNDS / sizeof SKIN_SOUNDS[0]))

static void load_skin_sounds(int from, int to) {
  for (int i = from; i < to && g_running; ++i) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s", g_sounds_dir, SKIN_SOUNDS[i].file);
    int len = 0;
    int16_t* d = NULL;
    const MixSound* last = i > from && !strcmp(SKIN_SOUNDS[i].file, SKIN_SOUNDS[i - 1].file) ? &g_mix.sounds[SKIN_SOUNDS[i - 1].kind] : NULL;
    if (last && last->data && (d = (int16_t*)malloc((size_t)last->len * sizeof *d))) memcpy(d, last->data, (size_t)(len = last->len) * sizeof *d);
    else d = decode_ogg_mono(path, &len);
    if (!d || len <= 0) {
      free(d);
      continue;
    }
    MixSound* sample = &g_mix.sounds[SKIN_SOUNDS[i].kind];
    int16_t* old = sample->data;  // only the start's sounds replace one, and nothing plays yet
    sample->len = len;
    sample->voice = (SKIN_SOUNDS[i].flags & IS_VOICE) != 0;
    sample->loop = (SKIN_SOUNDS[i].flags & LOOPS) != 0;
    __sync_synchronize();
    sample->data = d;
    free(old);
  }
}

static int hits_thread(SceSize args, void* argp) {
  (void)args; (void)argp;
  load_skin_sounds(SOUNDS_AT_ONCE, SOUNDS_AT_START);
  if (!g_mix.sounds[SFX_DON].data || !g_mix.sounds[SFX_KA].data || !g_mix.sounds[SFX_BALLOON].data) synth_hits();
  while (sceKernelWaitSema(g_hits_sema, 1, NULL) >= 0 && g_running) {
    while (g_running && g_hits_wanted != g_hits_there) {
      static const char* const FILES[2] = {"don.ogg", "ka.ogg"};
      const int set = g_hits_wanted;
      for (int i = 0; i < 2; ++i) {
        char path[512];
        free(g_new_hits[i].data);
        snprintf(path, sizeof path, "%s/hit_sounds/%d/%s", g_sounds_dir, set, FILES[i]);
        g_new_hits[i].data = decode_ogg_mono(path, &g_new_hits[i].len);
      }
#ifdef OTPV_BENCH
      sceClibPrintf("OTPV_BENCH note drum set %d: %d and %d samples\n", set, g_new_hits[0].len, g_new_hits[1].len);
#endif
      g_hits_read = set;
      __sync_synchronize();
      g_hits_swap = 1;
      while (g_running && g_hits_swap) sceKernelDelayThread(2000);
    }
  }
  return 0;
}

static int load_thread(SceSize args, void* argp) {
  (void)args; (void)argp;
  load_skin_sounds(SOUNDS_AT_START, SKIN_SOUND_COUNT);
  return 0;
}

void audio_load_skin_sounds(const char* sounds_dir) {
  if (!sounds_dir || !*sounds_dir) return;
  snprintf(g_sounds_dir, sizeof g_sounds_dir, "%s", sounds_dir);
  for (int i = 0; i < SKIN_SOUND_COUNT; ++i) {
    const int kind = SKIN_SOUNDS[i].kind;
    g_mix.sounds[kind].group = kind <= SFX_BIG_KA || kind == SFX_ADLIB ? VOLUME_DRUM
                        : SKIN_SOUNDS[i].flags & IS_VOICE || (kind >= SFX_COMBO_50 && kind <= SFX_ENDING_DONDERFUL) ? VOLUME_VOICE
                                                                                                                      : VOLUME_EFFECTS;
  }
  g_mix.sounds[SFX_TICK].group = g_mix.sounds[SFX_TICK_BAR].group = VOLUME_EFFECTS;
  load_skin_sounds(0, SOUNDS_AT_ONCE);
  g_load_thread = sceKernelCreateThread("otpv_sounds", load_thread, PRIORITY_COVERS + 5, 0x20000, 0, CORE_HELPERS, NULL);
  if (g_load_thread >= 0) sceKernelStartThread(g_load_thread, 0, NULL);
  g_hits_sema = sceKernelCreateSema("otpv_hits", 0, 0, 1000000, NULL);
  g_hits_thread = sceKernelCreateThread("otpv_hits", hits_thread, PRIORITY_MUSIC + 1, 0x20000, 0, CORE_HELPERS, NULL);
  if (g_hits_thread >= 0) sceKernelStartThread(g_hits_thread, 0, NULL);
}
