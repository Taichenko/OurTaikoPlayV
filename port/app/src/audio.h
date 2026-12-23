#ifndef OTPV_AUDIO_H
#define OTPV_AUDIO_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  SFX_DON = 0,
  SFX_KA = 1,
  SFX_BIG_DON = 2,
  SFX_BIG_KA = 3,
  SFX_BALLOON = 4,
  SFX_MENU_MOVE = 5,
  SFX_MENU_OK = 6,
  SFX_TICK = 7,
  SFX_TICK_BAR = 8,
  SFX_ENTRY_SELECT,
  SFX_URA_SWITCH,
  SFX_CANCEL,
  SFX_KUSUDAMA,
  SFX_ADLIB,
  SFX_VOICE_START,
  SFX_COMBO_50,
  SFX_COMBO_100,
  SFX_COMBO_200,
  SFX_COMBO_300,
  SFX_COMBO_400,
  SFX_COMBO_500,
  SFX_COMBO_600,
  SFX_COMBO_700,
  SFX_COMBO_800,
  SFX_COMBO_900,
  SFX_COMBO_1000,
  SFX_ENDING_FAIL,
  SFX_ENDING_CLEAR,
  SFX_ENDING_FULLCOMBO,
  SFX_ENDING_DONDERFUL,
} OtSfxKind;

int audio_init(void);
void audio_fini(void);
void audio_play_sfx(OtSfxKind kind);
// Replaces the built-in synthetic hit sounds with the skin's own .ogg files (don.ogg, ka.ogg,
// balloon_pop.ogg, ...). Call after audio_init().
void audio_load_skin_sounds(const char* sounds_dir);

// Starts/stops song BGM from an .ogg path (NULL/missing -> silent/metronome mode).
int audio_song_load(const char* ogg_path, double start_offset_ms);
void audio_song_stop(void);
void audio_song_pause(int paused);
// SongEnd.Fade: the music's volume (1 to 0) while the ending plays.
void audio_song_set_fade(float fade);
double audio_song_time_ms(void);
int audio_song_has_bgm(void);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_AUDIO_H
