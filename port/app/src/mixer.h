// What is heard, added up a buffer at a time: a voice for each sound and the music. AudioBus.OneShot: a sound asked
// for again starts anew, and never over itself. Nothing here waits, allocates or reads a file.
#ifndef OTPV_MIXER_H
#define OTPV_MIXER_H

#include <stdint.h>

#include "audio.h"
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MIX_RATE 48000
#define MIX_FRAMES 256
#define MIX_FADE 64      // frames, 1.3 ms: a sound cut short goes out over them, not with a click
// How loud everything is, and always is: nothing here is ever set by what a song measures.
#define MIX_EFFECTS 0.36f // what a sound is played at, upstream's 1: loud songs, both sides of the drum, a voice and a
                          // balloon then stay within 16 bits together, where 0.9 cut them off
#define MIX_MUSIC (0.8f * MIX_EFFECTS) // the music: upstream's AudioSources for it stand at 0.8 in every scene
#define MIX_TICKS 0.26f   // the metronome
#define MIX_SONG 0.7f     // of that, a song and its preview, all alike: halfway in dB between 0.47 and 1, which is where
                          // upstream's balancing (AudioLevel.Gain) puts songs of -3.5 LUFS and of -10 and less

typedef struct {
  int16_t* data;  // one channel at MIX_RATE
  int len;
  int voice;      // one voice speaks at a time: a new one cuts the last short
  int loop;
  int group;      // VOLUME_*
} MixSound;

typedef struct {
  int active, pos;
  const int16_t* fading;  // what it was cut short in, `faded` frames of it given out since
  int faded, left;        // `left` of them are there
} MixVoice;

typedef struct {
  MixSound sounds[SFX_KINDS];
  MixVoice voices[SFX_KINDS];
  volatile uint32_t done[SFX_KINDS];   // times each has ended, or been cut short
  volatile float volume[VOLUMES];      // of each group, the whole's in it
  volatile uint32_t clipped;           // samples held to 16 bits
} Mixer;

void mixer_init(Mixer* m);
void mixer_play(Mixer* m, int kind);
void mixer_stop(Mixer* m, int kind);
// Another sample for a sound, at once; returns the one until now, which nothing reads any more.
int16_t* mixer_swap(Mixer* m, int kind, int16_t* data, int len);

// The sounds that play, added to a buffer.
void mixer_sounds(Mixer* m, int32_t left[MIX_FRAMES], int32_t right[MIX_FRAMES]);
// Adds `n` frames of music from the buffer's `first` on, its volume running from `from` to `to` over the whole buffer.
void mixer_music(const int16_t (*in)[2], int n, int first, int32_t left[MIX_FRAMES], int32_t right[MIX_FRAMES], float from, float to);
// Upstream has no limiter either: what is past full scale is cut off, and counted.
void mixer_out(Mixer* m, const int32_t left[MIX_FRAMES], const int32_t right[MIX_FRAMES], int16_t out[2 * MIX_FRAMES]);
// What mixer_music has a song or its preview at: MIX_SONG, the fade (1 without one) and the player's own volume.
float mixer_song_volume(const Mixer* m, float fade);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_MIXER_H
