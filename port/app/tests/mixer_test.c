// What is heard: voices, their volumes, and a play that asks for all it can at once.
#include "mixer.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failed;
static void want(const char* what, double got, double wanted) {
  const int ok = fabs(got - wanted) <= 1e-3 * fmax(1, fabs(wanted));
  printf("%-62s %.3f, wanted %.3f  %s\n", what, got, wanted, ok ? "ok" : "FAILED");
  if (!ok) g_failed = 1;
}

static Mixer m;
static int32_t s_left[MIX_FRAMES], s_right[MIX_FRAMES];
static void buffer(void) {
  memset(s_left, 0, sizeof s_left);
  memset(s_right, 0, sizeof s_right);
  mixer_sounds(&m, s_left, s_right);
}

static void flat(int kind, int len, int16_t value) {
  m.sounds[kind].data = (int16_t*)malloc((size_t)len * sizeof(int16_t));
  for (int i = 0; i < len; ++i) m.sounds[kind].data[i] = value;
  m.sounds[kind].len = len;
  m.sounds[kind].group = VOLUME_EFFECTS;
}

// Ten seconds of whatever `strokes` says over music as loud as a file can be. Returns the samples cut off.
static uint32_t loud_music(int strokes, const float volume[VOLUMES], float song, int* peak) {
  static int16_t music[MIX_FRAMES][2];
  int16_t out[2 * MIX_FRAMES];
  for (int i = 0; i < VOLUMES; ++i) m.volume[i] = volume[i];
  m.clipped = 0;
  *peak = 0;
  for (int b = 0; b < 10 * MIX_RATE / MIX_FRAMES; ++b) {
    if (b % strokes == 0) mixer_play(&m, SFX_DON), mixer_play(&m, SFX_KA);
    buffer();
    for (int i = 0; i < MIX_FRAMES; ++i) music[i][0] = music[i][1] = (b * MIX_FRAMES + i) / 109 % 2 ? 32767 : -32768;
    mixer_music((const int16_t (*)[2])music, MIX_FRAMES, 0, s_left, s_right, song, song);
    mixer_out(&m, s_left, s_right, out);
    for (int i = 0; i < MIX_FRAMES; ++i) *peak = abs(s_left[i]) > *peak ? abs(s_left[i]) : *peak;
  }
  return m.clipped;
}

// Every song is turned down by the same, and by nothing of its own.
static void alike(void) {
  static int16_t music[MIX_FRAMES][2];
  static const int LOUD[3] = {32767, 14000, 900};
  for (int i = 0; i < 3; ++i) {
    for (int k = 0; k < MIX_FRAMES; ++k) music[k][0] = music[k][1] = (int16_t)(k % 2 ? LOUD[i] : -LOUD[i]);
    const float song = mixer_song_volume(&m, 1);
    memset(s_left, 0, sizeof s_left);
    memset(s_right, 0, sizeof s_right);
    mixer_music((const int16_t (*)[2])music, MIX_FRAMES, 0, s_left, s_right, song, song);
    char what[64];
    snprintf(what, sizeof what, "a song that peaks at %d", LOUD[i]);
    want(what, s_left[1], floor(LOUD[i] * 0.2016));
    want("both ways", s_right[0], -floor(LOUD[i] * 0.2016));
  }
  want("upstream's 0.8 between the music and the sounds", MIX_MUSIC / MIX_EFFECTS, 0.8);
  want("it fades", mixer_song_volume(&m, 0.5f), 0.35);
  m.volume[VOLUME_TRACK] = 0.5f;
  want("and the player's volume is on top", mixer_song_volume(&m, 1), 0.35);
  m.volume[VOLUME_TRACK] = 1;
}

// A thump of 0.4 s that peaks at full scale.
static void drum(int kind, double hz) {
  const int len = MIX_RATE * 4 / 10;
  flat(kind, len, 0);
  for (int i = 0; i < len; ++i) m.sounds[kind].data[i] = (int16_t)(32000 * sin(2 * M_PI * hz * i / MIX_RATE) * exp(-6.0 * i / MIX_RATE));
}

int main(void) {
  mixer_init(&m);
  flat(SFX_DON, 1000, 10000);
  flat(SFX_KA, 300, 1000);
  mixer_play(&m, SFX_DON);
  buffer();
  want("a sound at once", s_left[0], 3600);
  want("on both sides", s_right[255], 3600);
  mixer_play(&m, SFX_DON);
  want("asked for again, the one before has ended", m.done[SFX_DON], 1);
  buffer();
  want("it starts anew over the rest of the last", s_left[0], 7200);
  want("which goes out", s_left[32], 5400);
  want("and is not heard twice", s_left[64], 3600);
  mixer_play(&m, SFX_DON);
  mixer_play(&m, SFX_DON);
  mixer_play(&m, SFX_DON);
  buffer();
  want("three in one buffer are one", s_left[64], 3600);
  want("and the rest of the last goes out still", s_left[32], 5400);
  want("each has ended", m.done[SFX_DON], 4);
  mixer_play(&m, SFX_KA);
  buffer();
  want("two sounds are two", s_left[100], 3960);
  buffer();
  want("one ends with its sample", s_left[43], 3960);
  want("exactly", s_left[44], 3600);
  mixer_stop(&m, SFX_DON);
  buffer();
  want("stopped, it goes out", s_left[63], 3600 / 64);
  want("and is gone", s_left[64], 0);
  mixer_play(&m, SFX_BALLOON);
  want("one that is not there has ended at once", m.done[SFX_BALLOON], 1);

  flat(SFX_VOICE_START, 1000, 5000);
  flat(SFX_VOICE_OPTIONS, 1000, 7000);
  m.sounds[SFX_VOICE_START].voice = m.sounds[SFX_VOICE_OPTIONS].voice = 1;
  mixer_play(&m, SFX_VOICE_START);
  buffer();
  mixer_play(&m, SFX_VOICE_OPTIONS);
  buffer();
  want("one voice speaks at a time", s_left[64], 2520);
  mixer_stop(&m, SFX_VOICE_OPTIONS);
  buffer();

  flat(SFX_COUNT_LOOP, 100, 1000);
  m.sounds[SFX_COUNT_LOOP].loop = 1;
  m.volume[VOLUME_EFFECTS] = 0.5f;
  mixer_play(&m, SFX_COUNT_LOOP);
  buffer();
  buffer();
  want("a loop goes on, by its volume", s_left[255], 180);
  mixer_stop(&m, SFX_COUNT_LOOP);
  buffer();
  m.volume[VOLUME_EFFECTS] = 1;

  static int16_t music[MIX_FRAMES][2];
  for (int i = 0; i < MIX_FRAMES; ++i) music[i][0] = 10000, music[i][1] = -10000;
  buffer();
  mixer_music((const int16_t (*)[2])music, 156, 100, s_left, s_right, 1, 1);
  want("silence before the music", s_left[99], 0);
  want("then its left", s_left[100], 2880);
  want("and right", s_right[255], -2880);

  alike();

  // A drum roll at 60 strokes a second on both, a voice, a balloon and loud music, for ten seconds.
  drum(SFX_DON, 90);
  drum(SFX_KA, 700);
  drum(SFX_BALLOON, 300);
  drum(SFX_COMBO_100, 440);
  m.clipped = 0;
  memset((void*)m.done, 0, sizeof m.done);
  uint32_t asked = 0;
  int16_t out[2 * MIX_FRAMES];
  int peak = 0;
  for (int b = 0; b < 10 * MIX_RATE / MIX_FRAMES; ++b) {
    if (b % 3 == 0) mixer_play(&m, SFX_DON), mixer_play(&m, SFX_KA), ++asked;
    if (b % 375 == 0) mixer_play(&m, SFX_COMBO_100), mixer_play(&m, SFX_BALLOON);
    buffer();
    for (int i = 0; i < MIX_FRAMES; ++i) music[i][0] = music[i][1] = (int16_t)(20000 * sin(2 * M_PI * 220 * (b * MIX_FRAMES + i) / MIX_RATE));
    mixer_music((const int16_t (*)[2])music, MIX_FRAMES, 0, s_left, s_right, 1, 1);
    mixer_out(&m, s_left, s_right, out);
    for (int i = 0; i < MIX_FRAMES; ++i) peak = abs(s_left[i]) > peak ? abs(s_left[i]) : peak;
  }
  printf("ten seconds of a roll: %u strokes, the loudest sum %d, %u samples of %d cut off\n", asked, peak, m.clipped, 2 * 10 * MIX_RATE);
  want("every stroke was heard", m.done[SFX_DON] + m.voices[SFX_DON].active, asked);
  want("no sound is cut short by another", m.done[SFX_COMBO_100], 5);
  want("nor louder than one of each", peak <= MIX_EFFECTS * 32000 * 4 + MIX_MUSIC * 20000, 1);

  // Whatever the files are, both sides of the drum have room over any song.
  static const float NOW[VOLUMES] = {1, 1, 1, 1, 1, 1}, BEFORE[VOLUMES] = {2.5f, 2.5f, 2.5f, 2.5f, 2.5f, 2.5f};
  m.clipped = 0;
  mixer_stop(&m, SFX_COMBO_100);
  mixer_stop(&m, SFX_BALLOON);
  buffer();
  want("a roll over the loudest song is not cut off", loud_music(3, NOW, mixer_song_volume(&m, 1), &peak), 0);
  printf("the loudest sum %d\n", peak);
  want("nor could it be", 2 * MIX_EFFECTS + MIX_MUSIC * MIX_SONG <= 1, 1);
  want("as it was at 0.9 with the song evened out to 0.47", loud_music(3, BEFORE, 2.5f * 0.47f, &peak) > 10000, 1);
  printf("%u of %d samples then, the loudest sum %d\n", m.clipped, 2 * 10 * MIX_RATE, peak);
  mixer_swap(&m, SFX_DON, NULL, 0);
  mixer_play(&m, SFX_DON);
  buffer();
  puts(g_failed ? "FAILED" : "passed");
  return g_failed;
}
