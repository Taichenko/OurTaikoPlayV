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
  // from here on in the order of OtpvActionType's sounds after OTPV_ACT_SFX_SKIP
  SFX_SKIP,
  SFX_VOICE_OPTIONS,
  SFX_VOICE_ENTER,
  SFX_ENTRY_START,
  SFX_COUNT_LOOP,
  SFX_COUNT_STOP,
  SFX_ACHIEVE_SOUL,
  SFX_DON_BIG,
  SFX_ATMOS_CLEAR,
  SFX_SCORE_RANK,
  SFX_CROWN_CLEAR,
  SFX_CROWN_FC,
  SFX_CROWN_DFC,
  SFX_VOICE_HIGH_SCORE,
  SFX_VOICE_FULL_COMBO,
  SFX_VOICE_RESULT_MISS,
  SFX_VOICE_RESULT_NEAR,
  SFX_VOICE_RESULT_SUCCESS,
  SFX_VOICE_RESULT_PERFECT,
  SFX_VOICE_DAN_ENTER,
  SFX_DAN_CONFIRM_BOX,
  SFX_VOICE_DAN_CONFIRM,
  SFX_DAN_INTRO,
  SFX_DAN_FAILED,
  SFX_DAN_DOORS_CLOSE,
  SFX_DAN_DOORS_OPEN,
  SFX_VOICE_DAN_ANNOUNCE,
  SFX_DAN_PARTIAL_INTRO,
  SFX_DAN_PARTIAL_PLATE,
  SFX_DAN_TOTAL_INTRO,
  SFX_DAN_COUNT_UP,
  SFX_DAN_ACHIEVE_SOUL,
  SFX_DAN_GAUGE_UP,
  SFX_DAN_GAUGE_DOWN,
  SFX_DAN_GAUGE_JUDGEMENT,
  SFX_DAN_STAMP_CLEAR,
  SFX_DAN_STAMP_GOLD,
  SFX_DAN_STAMP_FAIL,
  SFX_DAN_ATMOS,
  SFX_VOICE_DAN_CLEAR,
  SFX_VOICE_DAN_GOLD,
  SFX_VOICE_DAN_FAIL,
  SFX_DAN_ADVANCE_INTRO,
  SFX_VOICE_DAN_ADVANCE,
  SFX_DAN_ADVANCE_SHOGO,
  SFX_VOICE_DAN_GLAD,
  SFX_DAN_POPUP,
  SFX_VOICE_PRESENTED,
  SFX_ROOM_JOINED,  // the file is in a bench build alone (room_screen.h)
  SFX_VOICE_HIGH_SCORE_2P,  // in the order of 1P's
  SFX_VOICE_FULL_COMBO_2P,
  SFX_VOICE_RESULT_MISS_2P,
  SFX_VOICE_RESULT_NEAR_2P,
  SFX_VOICE_RESULT_SUCCESS_2P,
  SFX_VOICE_RESULT_PERFECT_2P,
  SFX_KINDS
} OtSfxKind;

// Percent, in the order of settings.h's VOLUME_*: the whole's, then each group's.
void audio_set_volumes(const int* percent);
// The drum's sounds (SFX_DON, SFX_KA) come from set `set` of the skin's hit_sounds. Every frame; the set is read
// in the background, and a sound asked for meanwhile is heard once it is there.
void audio_use_hit_sounds(int set);

int audio_init(void);
void audio_fini(void);
// Since the start, for the log: buffers the music was not decoded in time for, buffers that came too late, and samples
// that were louder than there is room for.
void audio_stats(int* starved, int* late, int* clipped);
// What the song and the preview are played at for how loud they are (audio_level_gain), 1 as they are. A change is heard
// over a while, but for music that has not begun.
void audio_set_levels(float song, float preview);
// Decodes the files that song_measure.h measures.
struct MeasureSource;
const struct MeasureSource* audio_measure_source(void);
void audio_play_sfx(OtSfxKind kind);
// SFX_DON or SFX_KA, from the touch panel's thread; 0 if they are not there yet.
int audio_play_hit_now(int ka);
// How many of those began since the last call, the time that took them together, and the longest of them.
void audio_hits_heard(int* count, int* us, int* most_us);
void audio_stop_sfx(OtSfxKind kind);
// Whether the sound was asked for and has not ended (nor been cut short) yet.
int audio_sfx_playing(OtSfxKind kind);
// Replaces the built-in synthetic hit sounds with the skin's own .ogg files (don.ogg, ka.ogg,
// balloon_pop.ogg, ...) and loads the rest in the background. Call after audio_init().
void audio_load_skin_sounds(const char* sounds_dir);

// Has the file opened on another thread meanwhile, for the audio_song_load that follows.
void audio_song_ahead(const char* ogg_path);
// Starts/stops song BGM from an .ogg path (NULL/missing -> silent/metronome mode).
int audio_song_load(const char* ogg_path, double start_offset_ms, int lead_ms);
void audio_song_stop(void);
void audio_song_pause(int paused);
// A paused song goes on from `chart_ms` of the chart's clock, `rate` times as fast; before the music's
// start in silence.
void audio_song_seek(double chart_ms, double rate);
// A paused song that was just loaded goes on so that the first of the music is heard at `zero_sec` of
// sceKernelGetProcessTimeWide's clock, in silence until then. Neither reads the card nor waits for who does.
void audio_song_start_at(double zero_sec);
// SongEnd.Fade: the music's volume (1 to 0) while the ending plays.
void audio_song_set_fade(float fade);
double audio_song_time_ms(void);
int audio_song_has_bgm(void);
int audio_song_over(void);  // it has been played to its end, or there is none
double audio_song_length(void);  // in seconds, 0 without one

// The menus' music, looping; NULL stops it. It opens in the background.
void audio_music_play(const char* ogg_path);
void audio_music_set_volume(float volume);
// Song select's preview (SongPreview): from start_sec on, fading out over its last second and in
// again from start_sec; the menus' music waits while it plays. NULL stops it.
void audio_preview_play(const char* ogg_path, double start_sec);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_AUDIO_H
