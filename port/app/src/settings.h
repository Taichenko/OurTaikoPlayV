// The settings the port has (GameSettings, PlaySettings), kept as text in the data folder, and the result
// screen's TimingCalibration, which suggests new offsets.
#ifndef OTPV_SETTINGS_H
#define OTPV_SETTINGS_H

#ifdef __cplusplus
extern "C" {
#endif

// AudioGroup's, after the whole's.
enum { VOLUME_MASTER, VOLUME_BGM, VOLUME_TRACK, VOLUME_DRUM, VOLUME_EFFECTS, VOLUME_VOICE, VOLUMES };
// What the play screen's buttons do; the menus have theirs.
enum { KEY_LEFT_DON, KEY_RIGHT_DON, KEY_LEFT_KA, KEY_RIGHT_KA, KEY_PAUSE, KEY_RESTART, KEYS };
// The settings' pages, a bit of hidden_pages each: a new one goes to the end, and where the overlay shows it is
// settings_overlay.c's (PAGE_ORDER).
enum { PAGE_CONTROLS, PAGE_PLAY, PAGE_DISPLAY, PAGE_SOUND, PAGE_ACCOUNTS, PAGE_PERSONAL, PAGE_SIDEBAR, PAGE_SCHEME, PAGES };
enum { TIMING_GOOD_AND_OK, TIMING_OK, TIMING_OFF };
enum { TABLE_ONI_AND_URA, TABLE_EASY, TABLE_NORMAL, TABLE_HARD, TABLE_ONI, TABLE_URA };
enum { TABLE_FOLDER, TABLE_ALL };

#define NEIRO_SETS 21  // DefaultSkin/Sounds/hit_sounds
#define NEIRO_MUTE -1

// What a file says it was written by. 0, or none: before the schemes (keyscheme.h).
#define SETTINGS_VERSION 1

typedef struct {
  int version;          // always SETTINGS_VERSION once loaded
  int audio_offset_ms;  // A: moves the chart against the music. Below 0 earlier, above 0 later.
  int judge_offset_ms;  // B: moves the judgment alone, the same way.
  int auto_offset;      // a chart is moved by how far it is off its music, under A (song_measure.h)
  int judge_custom;     // the three below for every course, and no score is kept
  int judge_ms[3];      // 良, 可, 不可: how far off a press may be
  int input_delay_ms;   // what a drum press waits before it is judged, heard and shown
  int drum_pad, drum_pad_sides, drum_pad_size;  // the touch drum: shown, one in each corner, percent
  int fps_counter, chara_3d, picture;
  int lyrics;           // display.lyrics
  int language;         // general.language: a Lang, or LANG_SYSTEM
  int volume[VOLUMES];  // percent
  int balance_loudness; // every song about as loud as the others
  int server_line;      // ONLINE_LINE_*
  int speed, vanish, inverse, random, neiro;  // the options every song starts with
  int table_courses, table_scope;
  int timing_display, judge_counter, practice_review;
  int hidden_pages;
  int remote_two_player, world_mode;  // general.remoteTwoPlayer, worldMode: on Entry, once they can be entered (modes.h)
  int keys[KEYS];       // OTPV_BTN_* each
  // The player's own, for when a scheme is in use (keyscheme.h): the last faces that were none of the schemes, all
  // 0 when there have been none, and 暂停 and 重新开始 as last chosen, whether or not the scheme leaves them.
  int own_keys[KEYS];
} OtpvSettings;

void settings_defaults(OtpvSettings* s);
// PlaySettings.SetJudgeMs: the other two make way, so that 良 <= 可 <= 不可.
void settings_set_judge(OtpvSettings* s, int window, int ms);
// KeyboardBindings.Set: takes the buttons from whatever else had them.
void settings_set_key(OtpvSettings* s, int key, int buttons);
int settings_default_key(int key);
int option_step_speed(int value, int direction);  // of 流速, in tenths
// A NULL path keeps them in memory only. A file of an earlier version is brought up to this one.
void settings_load(OtpvSettings* s, const char* path);
int settings_save(const OtpvSettings* s, const char* path);

typedef struct {
  OtpvSettings played;     // what the play ran with
  int known;               // a press was judged, so there is a correction
  int correction_ms;       // half the mean error
  int audio_applied, judge_applied;
} TimingCalibration;

enum { CALIBRATE_AUDIO, CALIBRATE_JUDGE };

void calibration_begin(TimingCalibration* c, const OtpvSettings* played, int judged, double mean_ms);
int calibration_recommended(const TimingCalibration* c, int which);
int calibration_matches(const TimingCalibration* c, const OtpvSettings* now);
int calibration_can_apply(const TimingCalibration* c, const OtpvSettings* now, int which);
// Puts one recommendation into `now` and saves it. Used up only once it is saved.
int calibration_apply(TimingCalibration* c, OtpvSettings* now, int which, const char* path);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_SETTINGS_H
