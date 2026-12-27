#ifndef OTPV_GAME_H
#define OTPV_GAME_H

#include "lang.h"
#include "songlib.h"
#include "stage_downloads.h"
#include "branch.h"
#include "result_seq.h"
#include "wheel.h"
#include "lyrics.h"
#include "settings.h"
#include "settings_overlay.h"
#include "search.h"
#include "about.h"
#include "kusudama.h"
#include "login.h"
#include "prompts.h"
#include "pause_menu.h"
#include "practice.h"
#include "scrub.h"
#include "title.h"
#include "room_play.h"
#include "remote_scene.h"
#include "room_select.h"

typedef enum { OTPV_MUSIC_NONE, OTPV_MUSIC_ENTRY, OTPV_MUSIC_SELECT, OTPV_MUSIC_RESULT, OTPV_MUSIC_DAN_SELECT, OTPV_MUSIC_DAN_RESULT } OtpvMusic;

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  OTPV_SCREEN_ENTRY = 0,
  OTPV_SCREEN_SELECT = 1,
  OTPV_SCREEN_PLAY = 2,
  OTPV_SCREEN_RESULT = 3,
  OTPV_SCREEN_LOADING = 4,
  OTPV_SCREEN_DAN_SELECT = 5,
  OTPV_SCREEN_DAN_LOADING = 6,
  OTPV_SCREEN_DAN_RESULT = 7,
  OTPV_SCREEN_TITLE = 8,  // PresentedScene, the first one
  OTPV_SCREEN_GHOST_SELECT = 9,  // ghost_select.h
  OTPV_SCREEN_REMOTE = 11,  // Remote.Room (remote_scene.h), from its board on Entry (modes.h)
  OTPV_SCREEN_ROOM = 10,  // Multi.Room, where there is one (room_screen.h: OTPV_ROOMS)
} OtpvScreen;

// Edge-triggered button mask for the current frame.
enum {
  OTPV_BTN_LEFT   = 1u << 0,
  OTPV_BTN_RIGHT  = 1u << 1,
  OTPV_BTN_UP     = 1u << 2,
  OTPV_BTN_DOWN   = 1u << 3,
  OTPV_BTN_CIRCLE = 1u << 4,
  OTPV_BTN_CROSS  = 1u << 5,
  OTPV_BTN_SQUARE = 1u << 6,
  OTPV_BTN_TRI    = 1u << 7,
  OTPV_BTN_L      = 1u << 8,
  OTPV_BTN_R      = 1u << 9,
  OTPV_BTN_START  = 1u << 10,
  OTPV_BTN_SELECT = 1u << 11,
  // The sticks, each pushed over to one side. The caller makes presses of them; only the play screen's
  // keys (settings.h) take them.
  OTPV_BTN_LS_LEFT  = 1u << 12,
  OTPV_BTN_LS_RIGHT = 1u << 13,
  OTPV_BTN_LS_UP    = 1u << 14,
  OTPV_BTN_LS_DOWN  = 1u << 15,
  OTPV_BTN_RS_LEFT  = 1u << 16,
  OTPV_BTN_RS_RIGHT = 1u << 17,
  OTPV_BTN_RS_UP    = 1u << 18,
  OTPV_BTN_RS_DOWN  = 1u << 19,
  OTPV_BTN_ALL      = (1u << 20) - 1,
  OTPV_BTN_STICKS   = 0xFFu << 12,
};

// Entry's boards in their order (Entry.unity); ENTRY_AUTO is the port's own.
enum { ENTRY_ENSO, ENTRY_AUTO, ENTRY_DAN, ENTRY_PRACTICE, ENTRY_GHOST,
#ifdef OTPV_ROOMS
  ENTRY_MULTI,
#endif
  ENTRY_REMOTE, ENTRY_WORLD, ENTRY_SETTINGS, ENTRY_BOARDS };

typedef enum {
  OTPV_ACT_NONE = 0,
  OTPV_ACT_SFX_DON,
  OTPV_ACT_SFX_KA,
  OTPV_ACT_SFX_BIG_DON,
  OTPV_ACT_SFX_BIG_KA,
  OTPV_ACT_SFX_BALLOON,
  OTPV_ACT_SFX_KUSUDAMA,
  OTPV_ACT_SFX_ADLIB,
  OTPV_ACT_SFX_MOVE,
  OTPV_ACT_SFX_OK,
  OTPV_ACT_SFX_TICK,
  OTPV_ACT_SFX_TICK_BAR,
  OTPV_ACT_SONG_AHEAD,  // its file is wanted soon
  OTPV_ACT_START_SONG,
  OTPV_ACT_STOP_SONG,
  OTPV_ACT_PAUSE_SONG,
  OTPV_ACT_RESUME_SONG,
  OTPV_ACT_SAVE_SCORE,
  OTPV_ACT_SFX_ENTRY_SELECT,
  OTPV_ACT_SFX_URA_SWITCH,
  OTPV_ACT_SFX_CANCEL,
  OTPV_ACT_SFX_VOICE_START,
  OTPV_ACT_SFX_COMBO_50,
  OTPV_ACT_SFX_COMBO_100,
  OTPV_ACT_SFX_COMBO_200,
  OTPV_ACT_SFX_COMBO_300,
  OTPV_ACT_SFX_COMBO_400,
  OTPV_ACT_SFX_COMBO_500,
  OTPV_ACT_SFX_COMBO_600,
  OTPV_ACT_SFX_COMBO_700,
  OTPV_ACT_SFX_COMBO_800,
  OTPV_ACT_SFX_COMBO_900,
  OTPV_ACT_SFX_COMBO_1000,
  OTPV_ACT_SFX_ENDING_FAIL,
  OTPV_ACT_SFX_ENDING_CLEAR,
  OTPV_ACT_SFX_ENDING_FULLCOMBO,
  OTPV_ACT_SFX_ENDING_DONDERFUL,
  // in the order of audio.h's sounds after SFX_SKIP
  OTPV_ACT_SFX_SKIP,
  OTPV_ACT_SFX_VOICE_OPTIONS,
  OTPV_ACT_SFX_VOICE_ENTER,
  OTPV_ACT_SFX_ENTRY_START,
  OTPV_ACT_SFX_COUNT_LOOP,
  OTPV_ACT_SFX_COUNT_STOP,
  OTPV_ACT_SFX_ACHIEVE_SOUL,
  OTPV_ACT_SFX_DON_BIG,
  OTPV_ACT_SFX_ATMOS_CLEAR,
  OTPV_ACT_SFX_SCORE_RANK,
  OTPV_ACT_SFX_CROWN_CLEAR,
  OTPV_ACT_SFX_CROWN_FC,
  OTPV_ACT_SFX_CROWN_DFC,
  OTPV_ACT_SFX_VOICE_HIGH_SCORE,
  OTPV_ACT_SFX_VOICE_FULL_COMBO,
  OTPV_ACT_SFX_VOICE_RESULT_MISS,
  OTPV_ACT_SFX_VOICE_RESULT_NEAR,
  OTPV_ACT_SFX_VOICE_RESULT_SUCCESS,
  OTPV_ACT_SFX_VOICE_RESULT_PERFECT,
  OTPV_ACT_SFX_VOICE_DAN_ENTER,
  OTPV_ACT_SFX_DAN_CONFIRM_BOX,
  OTPV_ACT_SFX_VOICE_DAN_CONFIRM,
  OTPV_ACT_SFX_DAN_INTRO,
  OTPV_ACT_SFX_DAN_FAILED,
  OTPV_ACT_SFX_DAN_DOORS_CLOSE,
  OTPV_ACT_SFX_DAN_DOORS_OPEN,
  OTPV_ACT_SFX_VOICE_DAN_ANNOUNCE,
  OTPV_ACT_SFX_DAN_PARTIAL_INTRO,
  OTPV_ACT_SFX_DAN_PARTIAL_PLATE,
  OTPV_ACT_SFX_DAN_TOTAL_INTRO,
  OTPV_ACT_SFX_DAN_COUNT_UP,
  OTPV_ACT_SFX_DAN_ACHIEVE_SOUL,
  OTPV_ACT_SFX_DAN_GAUGE_UP,
  OTPV_ACT_SFX_DAN_GAUGE_DOWN,
  OTPV_ACT_SFX_DAN_GAUGE_JUDGEMENT,
  OTPV_ACT_SFX_DAN_STAMP_CLEAR,
  OTPV_ACT_SFX_DAN_STAMP_GOLD,
  OTPV_ACT_SFX_DAN_STAMP_FAIL,
  OTPV_ACT_SFX_DAN_ATMOS,
  OTPV_ACT_SFX_VOICE_DAN_CLEAR,
  OTPV_ACT_SFX_VOICE_DAN_GOLD,
  OTPV_ACT_SFX_VOICE_DAN_FAIL,
  OTPV_ACT_SFX_DAN_ADVANCE_INTRO,
  OTPV_ACT_SFX_VOICE_DAN_ADVANCE,
  OTPV_ACT_SFX_DAN_ADVANCE_SHOGO,
  OTPV_ACT_SFX_VOICE_DAN_GLAD,
  OTPV_ACT_SFX_DAN_POPUP,
  OTPV_ACT_SFX_VOICE_PRESENTED,
  OTPV_ACT_SFX_ROOM_JOINED,
  OTPV_ACT_SFX_VOICE_HIGH_SCORE_2P,  // the right board's, in the order of the left's
  OTPV_ACT_SFX_VOICE_FULL_COMBO_2P,
  OTPV_ACT_SFX_VOICE_RESULT_MISS_2P,
  OTPV_ACT_SFX_VOICE_RESULT_NEAR_2P,
  OTPV_ACT_SFX_VOICE_RESULT_SUCCESS_2P,
  OTPV_ACT_SFX_VOICE_RESULT_PERFECT_2P,
  OTPV_ACT_STOP_COUNT_LOOP,
  OTPV_ACT_SEEK_SONG,     // the paused song goes on from offset_ms of the chart's clock, at score tenths of its speed
  OTPV_ACT_START_SONG_AT, // the paused song goes on: the first of the music is heard at offset_ms, which are seconds of grpc_now
  OTPV_ACT_TYPE_KEYWORD,  // open the keyboard on the text in ogg_path; game_typed takes the answer
  OTPV_ACT_TYPE_OVER,     // close it again: what it was for is gone. game_typed hears of it as of any other end
} OtpvActionType;

typedef struct {
  int (*on_action)(void* user, OtpvActionType act, const char* ogg_path, double offset_ms,
                   OtpvSongEntry* song, int course_slot, int score, int crown, int rank);
  void* user;
} OtpvCallbacks;

typedef struct {
  int active;
  int kind;    // 1..4 note kind
  float age;   // seconds since hit (0..0.5001)
  float from[2];  // where #JPOSSCROLL had the judge
} OtpvFlyNote;

// PlayOptions, with what a shuffle of the colours came to.
typedef struct {
  int auto_play, speed, display, inverse, random, neiro;
  unsigned roll;
} OtpvPlayOptions;

typedef enum { OTPV_DON_NONE, OTPV_DON_LOGIN, OTPV_DON_ENTRY, OTPV_DON_SELECT, OTPV_DON_PLAY, OTPV_DON_RESULT,
               OTPV_DON_DAN_SELECT, OTPV_DON_DAN_RESULT, OTPV_DON_DAN_PASSED, OTPV_DON_REMOTE } OtpvDonScene;

// What each player has of their own: choosing a course (DifficultyCursor, OptionMenu), playing it (PlayerLane) and
// what came of it (ResultBoard). The song, the clocks, the music, the pause menu and the kusudama are the scenes',
// OtpvGame's.
typedef struct {
  // Difficulty selector (OurTaikoPlay DifficultyCursor) and 演奏オプション (OptionMenu).
  int diff_focus;        // -2 Back, -1 Modifier, 0..4 course (Oni 3 and Ura 4 share a column)
  int diff_ura;          // the shared column shows Ura
  int last_course;       // SceneSwitcher.LastDifficulty: the course last decided on, -1 for none
  int sel_course;        // SeatPlay.Course: index into the courses of the song at hand
  int option_open;       // until it has slid out
  int option_closing;
  int option_row;        // 7 confirmed; 0 Auto, 1 Speed, 2 Display, 3 Inverse, 4 Random, 5 Skip, 6 Neiro
  float option_timer;    // seconds since the panel opened, or began to close (SlideMs 333.33)
  int opt_speed;         // tenths: 10 = x1.0 ... 40 = x4.0, wraps through 30 (same StepSpeed)
  int opt_display;       // ドロン: notes hidden
  int opt_inverse;       // あべこべ: notes colour swapped
  int opt_random;        // 0 off, 1 気まぐれ (30%), 2 でたらめ (50%)
  int opt_neiro;         // 音色: a set of drum sounds, NEIRO_MUTE for none
  int opt_nudge_dir;     // -1 left / +1 right arrow nudge in OptionPanel
  float opt_nudge_timer; // counts down from 0.25s
  int don_option_open;   // SelectPanelUp / SelectPanelDown follow the option panel
  int don_option_down;   // the panel was closed on purpose, not walked through to its end

  // Active play
  OtpvLoadedChart chart;
  int has_chart;
  int auto_play;
  // PlayerLane.Replay and Remote: the drum is struck by a recorded play, or by a player at another console, at times
  // of their own (strike_at), and none of it is this player's.
  int recorded;
  double judged_ms;  // such a seat's own place in the chart, which may be behind song_ms
  int silent;        // while a stretch too old for its effects is judged (RemotePlayout.Silent)
  OtpvSettings played;  // the offsets and the judge's windows this play ran with
  // What the chart says at song_ms, on the routes this seat plays.
  int gogo_active;
  double cur_bpm;

  // Scoring & stats
  int base_good_score;
  int base_ok_score;      // ShinuchiScoring.OkPoints = good/2 down to ten
  int kiwami_threshold;   // ShinuchiScoring.KiwamiThreshold (ScoreRankUtil line)
  int score;
  int score_pop;
  float score_pop_timer;
  int combo;
  int combo_carried;       // of `combo`, what the songs before left, until it breaks
  int combo_top;           // the longest combo shown in this song
  int max_combo;
  int good;
  int ok;
  int bad;
  int rolls;
  double gauge;        // 0..10000 (SoulGauge.Points; clear >= ClearPoints)
  double gauge_inc[3][3];  // SoulGauge.Increment: percent per 良 / 可 / 不可 on each route
  int judged;                // notes so far
  int adlib_good, adlib_ok;  // bonus notes, not counted as 良 / 可
  int mines;                 // hit mines: no 不可, but no full combo either
  int kadon_waiting;         // the Kadon whose other colour is awaited, -1 for none
  int kadon_first_ka;
  int struck_ka;             // the colour of the last press
  double kadon_first_ms;
  OtpvBranchPlay branch;   // which routes are played, and what their conditions count
  // BranchLaneView: the route the lane shows, the one it came from, and the change between them.
  int lane_route, lane_prev_route;
  int lane_animating;
  double lane_changed_ms;
  int play_rank;             // PlayScoreRankView: ScoreRankUtil.FromScore of the live score
  double play_rank_changed_ms;  // real_ms at which the rank last changed
  int miss_streak;           // PlayerLane.MissStreak: consecutive Bad judgments (tints the Don)
  // NoteArcView trails: every big note hit starts a 0.7 s run of firework sparks along its arc.
  double trail_start_ms[16];
  float trail_from[16][2];  // where #JPOSSCROLL had the judge
  int trail_next;
  // ScoreAdditionView pool: every score increase runs its own 0.4467 s row (several overlap).
  struct { double start_ms; int points; } score_adds[16];
  int score_add_next;

  // Visual feedback
  float flash_l_don, flash_r_don, flash_l_ka, flash_r_ka;
  float combo_pop;
  int last_judge;      // 0 none, 1 good, 2 ok, 3 bad
  float judge_timer;
  double timing_ms;    // real_ms of the press whose offset is shown (TimingFeedbackView), -1e12 for none
  float last_offset_ms;
  float ring_timer;
  int ring_kind;       // 1 good, 2 ok, 3 bad
  int active_roll_idx; // >= 0 if hitting a roll/balloon
  int roll_counter;
  float roll_counter_timer;
  int active_balloon_rem;
  int active_balloon_total;  // BalloonCounterView.RecordHit total (inflation = hits*6/total)
  int is_balloon_active;
  int balloon_note;          // the note its counter was last of, -1 for none yet
  float balloon_timer;       // time since the last balloon hit (text stretch clip, up to 0.65 s)

  // OurTaikoPlay play-screen animation feedback
  int last_hit_kind;   // 1..4 note kind of the most recent good/ok hit
  float hit_timer;     // counts down from 0.35s (hit flash + outer ring)
  int hit_judge;       // 1 good, 2 ok: what they show, whatever was judged since
  double ray_ms;       // song_ms of the last large hit, whose rays outlive a small one's ring
  int ray_good;
  float gogo_timer;    // seconds since GOGO started (fireworks + lane open)
  int prev_gogo;
  float full_gauge_sec;
  float combo_announce_timer;
  int combo_announce_val;
  OtpvFlyNote fly_notes[32];
  int fly_next;
  float landed_timer;
  int landed_kind;
  double gauge_prev_points;       // SoulGaugeView.previousPoints (before the latest judgment)
  double gauge_cell_changed_ms;   // cellChangedAt in song ms (-1e12 when no rise)
  float balloon_pop_timer;
  float drum_squeeze_timer;  // unused: the lane drum is static (NoteLane.prefab); DrumPad's
                             // squeeze is the bottom touch pad, not this one
  float stage_clear_alpha;   // StageBandView crossfade 0..1 toward the clear header (fade 0.25s)
  float stage_shade;         // StageBandView.Shade of the header: 0.55 in a streak of misses
  double expr_open_start, expr_fast_start, expr_angry_start;  // NoteExpression tier beats (NaN = not reached)
  int auto_flash_right;      // AUTO drum-flash hand alternation (PlayerLane.nextAutoRight)

  // Timing offset diagnostics (for ResultAnalysisView TimingPage)
  double offset_sum;
  int offset_count;
  float hit_offsets[4096];
  int hit_offset_count;      // every judged press, 不可 too
  OnlineInput* inputs;       // PlayRecord.Inputs
  int input_count, input_room;
  int auto_used;             // autoplay struck some of it: no record of the player's

  // InputManager: the drum's presses that wait out the input delay, as bits of KEY_LEFT_DON to KEY_RIGHT_KA,
  // and the touch drum's (DrumPad) since the last frame.
  struct { double due_ms; int faces; } presses[32];
  int press_count;
  int pad_faces;  // and above the bits which of them was first
  double pad_age_ms;     // how long ago the first in pad_faces came down
  double press_age_ms;   // while a press is judged: that much before the frame's own time
  double advanced_ms;    // play_now_ms of the frame before
  int pad_sounded;       // the first finger's sound is under way already: 1 don, 2 ka

  int ending_crown;    // EndingView: which clip plays over the lane
  int no_ending;       // the song was over before their play was (PlayMode.PlaysEnding)

  // ResultBoard: what the play came to, and its page switch (ScorePage <-> TimingPage)
  int res_crown;
  int res_rank;
  int res_clear;
  ResultSeq res_seq;
  double res_success_at;  // on the scene's clock, -1 before it comes
  int res_page_dir;    // the side the shown page came in from: 1 right, -1 left
  int res_high_diff;   // ScoreDifference shown by the high-score plate (0 = no record)
  int res_page;       // 0 = 成绩, 1 = 判定详情
  float res_page_t;   // transition progress 0..1
  TimingCalibration calibration;
  int calibration_failed[2];  // the setting could not be saved
  int don_result_miss;   // ResultBoard.donMissLoop
} OtpvSeat;

// The player at this console, and who plays on the second lane while there is one (second_seat.h).
enum { OTPV_SEATS = 2 };
typedef struct SecondSeat SecondSeat;

typedef struct {
  OtpvScreen screen;
  float time_sec;

  // Library: the songs of the device, then the online servers' (online.h) once their lists are here.
  OtpvSongEntry* songs;
  int song_count, local_songs;
  OtpvFolder folders[OTPV_MAX_FOLDERS];
  int folder_count, local_folders;
  int* local_lists;
  OnlineLibrary* online;
  char songs_dir[256], scores_path[256], settings_path[256], dan_path[272];

  OtpvSettings settings;
  // PlayerDefaults: the device's settings with the account's own, where it has them, in their place.
  OtpvSettings own;
  OnlineSettings account;
  int account_version;
  int options_played;  // a song was played since the options were last put back
  int sel_song;       // the song whose courses were last opened

  // Song select (SongSelectManager, SongSelectScene): one wheel of folders and songs.
  Wheel wheel;
  double sel_ms;      // the scene's clock
  int select_phase;   // 1 = browsing, 2 = choosing a course, 3 = decided (the start voice plays)
  int select_drawing; // a random board's song is on its way
  struct { int stage; double fired_at; } select_repeat[2];  // KeyRepeat of a held left / right
  int strip, strip_from, strip_late;  // the backdrop, the one it fades in over; it had to be waited for
  int panel_ahead;                 // which of the course panel's pictures is looked after next
  Lang lang;                       // the songs' and folders' titles are in
  int titled, titled_in;           // the focus and the wheel's state the titles about were last made for
  double strip_at, strip_genre_at; // since when; the wheel's genre_at it came with
  int jacket_song, jacket_shown;  // the song whose picture is wanted, and the one drawn (-1: none)
  float jacket_alpha;
  double expired_at;     // entry_ms when the notice of an expired sign-in came up, -1 for none
  int table_folder;   // the folder the score table counts, OTPV_MAX_FOLDERS for all, -1 before the first
  int table_counts[10];
  float table_alpha;
  int best_song;      // whose best scores are listed, -1 for none
  double best_since;

  // Search (SongSelectManager.Search): the wheel shows its results instead of the library.
  SearchPanel search;
  int searching;
  SearchQuery query;
  int search_scope, search_home;  // the source searched and the folder that was open, -1 for none
  OtpvFolder* found_folders;
  int* found_songs;
  int found_count;
  char search_status[96];         // the servers out of reach as it was run

  // The finger on the screen, in design px.
  struct {
    int down, dragging, spent;  // spent: this touch stopped the wheel, or another did before it, and is no tap
    int start_x, start_y, x, y;
    int pending;                  // of a swipe over Entry's boards
    int about;                    // the AboutPart it came down on
    double since;                 // when, by res_ms
    int lane;                     // it came down on practice's lane, which it may drag yet
  } pointer;

  // Entry menu
  int entry_boards[ENTRY_BOARDS], entry_board_count;  // the ENTRY_* of this Entry, from the top
  int entry_modes;         // modes_shown when they were made
  int entry_focus;         // the one in focus
  int entry_auto_mode;
#ifdef OTPV_ROOMS
  RoomScreen room;
  RoomSelect room_select;
  RemoteScene remote;
  RoomPlay round;      // of the room, from its launch until the rooms' screen is back
  int round_leave;     // the plate that leaves was tapped since the last frame
#endif
  LoginPanel login;
  SettingsOverlay overlay;
  PageCard page_card;
  char player_name[64];    // the account's, "" for a guest
  int entry_joined;
  double entry_ms;         // the scene's clock; the times below are on it, -1 before they come
  int entry_asked;  // GitHub, for its stars
  double entry_joined_at, entry_shown_at, entry_selected_at;
  int entry_leaps;        // the Don comes from the login panel's pedestal: its place and scale there
  float entry_leap[3];
  int entry_announced;
  struct {
    float from[2], to[2];  // its slide between list slots
    double slide_at, open_at;
    int opening;
  } entry_board[ENTRY_BOARDS];

  // SceneSwitcher's cover between scenes: 0 none, 1 closing, 2 opening. No input while it is up.
  int cover;
  float cover_t;
  OtpvScreen cover_to;

  // The menus' 3D Don (EntryDons, SongSelectScene.PlaceDons, ResultBoard.PlaceDon)
  int don_scene;         // OtpvDonScene it was placed for
  int don_version;       // online_don's
  double don_ms;         // since it was placed

  // Active play
  OtpvSeat seats[OTPV_SEATS];
  // The clock stands from the menu's opening until it has closed, or until the scene is left; in
  // practice until the lane has scrolled back to where it plays from.
  int paused;
  PauseMenu pause;
  PauseRow pause_choice;  // what closes the menu
  int has_picture, picture_on;  // the chart's BGIMAGE
  int keeps_picture;            // a retry goes on with what the pause menu made of it
  Lyrics* lyrics;               // of the song at hand, NULL for none
  char online_lyrics[256], online_background[256];  // what came with the server's song, "" for none
  int kept_picture;
  double song_rate;       // chart time per real time: practice's speed
  int practice_mode;      // as chosen on Entry's board, or with the menu's switch since
  // PracticeMode: the play stops at a measure, and starts from it as often as wanted.
  struct {
    PracticeProgress at;
    int rewinding;        // the lane scrolls back to where it plays from
    int route;            // what every branch takes
    double start_ms;      // where the attempt begins: what lies before is not played
    double furthest;      // 0..1, of the attempts since the last restart
    int has_entry, entry_route;  // a normal play was left for this one, at entry_ms
    double entry_ms;
    unsigned roll;        // tells one shuffle of the colours from the next
    OtpvPlayOptions own, kept;  // the player's from before; those before a change in the menu
    double kept_target;
    int kept_speed, kept_route;
    // The lane dragged by a finger (scrub.h), which upstream has not: where it was let go practice starts, and starts anew.
    int dragging, has_start, kept_has_start;
    double start, kept_start;
    ScrubMap map;
    // While an attempt plays: the player as they were when the last finger came down on the lane. If that one turns out to
    // drag it, it struck nothing.
    int touched;
    double touched_ms;  // real_ms
    OtpvSeat before;
    // PracticeTimingReview: of the last attempt, note by note, until the next.
    struct { int timed, missed; float offset_ms; } * review;
    int reviewed;
  } practice;

  // 段位道場 (dan_*.c). The play of its songs is this one: each is a chart of its own, but the gauge, the
  // counts and the combo go on from one to the next.
  int dan_mode;
  struct DanScenes* dan;

  // The flip of the course panels' shared column between Oni and Ura.
  double diff_ura_at;    // sel_ms of the last flip, -1 when it is over
  int diff_ura_frame;    // of the flip, -1 before its first picture is there

  // Between select and play: the covers, and what is loaded behind them.
  float hidden_sec;      // how long the scene has been made ready behind the shut cover, -1 once it is whole
  int hidden_frames;     // and drawn
  int settling;          // the threads may still have some of its pictures
  float loading_timer;   // SongLoadingScene rainbow curtain timer (closing + parked)
  int loading_step;      // of the play screen's pictures and stage: 0 to be begun with, -1 all there
  int loading_chart;     // those the chart itself needs have been asked for
  StageAsk stage_ask;    // PlayRequest.ScenePresets: for the chart's own the first place is free
  int stage_asked;       // stage_choose_begin was for this play
  int stage_chosen;      // SceneSwitcher.PreparedStage: a restart keeps it
  float stage_sec;       // how long its files have been waited for
  int stage_said;        // and on the curtain
  int loading_over_play; // the curtain closes over the play screen (SceneSwitcher.SwitchPlayMode)
  int loading_over_ghost;  // the same over the ghost screen: 2 until the curtain can be drawn, 1 while it closes, else 0
  int measure_wait;      // for the chart's offset (song_measure.h): 1 the curtain says so, 2 given up
  int loading_files;     // an online song's: 0 none to wait for, 1 on their way
  float loading_error;   // seconds a failure has been shown, -1 for none
  float intro_curtain_t; // SongTransition opening half over the play scene
  int intro_curtain;
  int ending_active;     // EndingView clip over the stopped play screen
  float ending_t;
  float ending_duration;
  double song_ms;
  double told_sec;       // the frame's time by grpc_now, the caller's to set; 0: nobody says it
  int suspended;         // likewise: the console slept, or had another program up, since the frame before
  int music_missing;     // the caller could not open the song's music, though it has some
  double late_ms;        // of the console's time: how far a press now is behind the time the frame is told (pace.h)
  double real_ms;        // GameTimeline.FrameTime: goes on under the pause menu
  float frame_sec;       // the last frame's length
  double paused_ms;      // how long the menu has been up: what only the lane shows catches up after it
  int song_running;      // SongClock.Started: once the curtain or the cover has opened
  double end_timer;
  int last_beat_idx;

  const SecondSeat* second;  // who plays beside the player, NULL in a play alone

  // Kusudama: one ball for whoever plays. What two seats strike together is one of `balls`.
  KusudamaBalls balls;
  int kusudama_ball;         // which one that is, -1 in a play alone
  int kusudama_active;
  double kusudama_first_s, kusudama_last_s, kusudama_popped_s;
  int kusudama_popped, kusudama_rem;

  float measured_offset_ms;  // SongDefinition.measuredOffsetMs: under offset A, and no part of the settings
  int bests_version;         // of the account's bests the songs show

  // Result
  double res_ms;       // the scene's clock
  int res_loops;           // boards that count on the one loop
  double res_reveal_at, res_fuji_at;  // on it, -1 before they come
  RatingPrompt rating;
  double rating_at;  // when it opened, by res_ms
  int rating_due;     // the play was a record on an online chart, and nothing was asked yet

  // What the caller should be playing: the menus' music and song select's preview.
  int music;           // OtpvMusic
  int music_muted;
  int preview_song;    // a song, or -1
  int preview_of;      // the song whose excerpt was started, until the focus leaves it
  char preview_path[256];
  double preview_start;

  // Set by the caller before each game_update: the buttons held down, and whether the voice of
  // Entry's join or of a decided song still plays.
  uint32_t held;
  uint32_t menu_held, spent;  // of those, what a menu hears of (menu_buttons); and what was down before it listened
  double touch_age_ms;   // how long ago the finger being told of came down
  double pad_at_ms[2];   // real_ms at which each side was struck: it squeezes
  // FpsCounter
  int fps_frames, fps;  // -1 before the first count
  float fps_sec;
  int saved_counts[4];  // 良 可 不可 連打 of the play that OTPV_ACT_SAVE_SCORE is about
  int music_over;  // the song has played to its end, or there is none; the caller's to say
  double music_sec;  // how long it is, 0 when that is not known; said as it starts
  int voice_playing;

  TitleScreen title;

  // Callbacks
  OtpvCallbacks cb;
} OtpvGame;

// NULL paths keep the scores and settings in memory.
void game_init(OtpvGame* g, const char* songs_dir, const char* scores_path, const char* settings_path,
               OtpvCallbacks cb);
// The same, but it begins with the title page: a thread runs `also` (or NULL) and reads the songs behind it.
void game_init_title(OtpvGame* g, const char* songs_dir, const char* scores_path, const char* settings_path,
                     OtpvCallbacks cb, void (*also)(void));
void game_fini(OtpvGame* g);
void game_update(OtpvGame* g, float dt_sec, double external_song_ms, int use_external_clock,
                 uint32_t pressed_mask);
// Call before game_render, outside the frame's GPU scene: draws what has a target of its own.
void game_prepare(const OtpvGame* g);
int game_unseen(const OtpvGame* g);  // the cover is shut in front of what is drawn
double game_audio_offset_ms(const OtpvGame* g);  // how much later than its own times the chart is on the music
int game_still(const OtpvGame* g);   // that, or nothing that is shown moves
void game_render(const OtpvGame* g);
// Once a frame, with the time since the last: for the frame rate shown in a corner.
void game_count_frame(OtpvGame* g, float sec);
// The front touch panel, in design px (touch_panel.h). Every finger that comes down goes to the drum first:
// 1 when that took it, and it is no pointer. AUTO has no drum.
int game_touch_drum(OtpvGame* g, int design_x, int design_y);
// A finger the drum has, the only one on the panel since it came down at `from`: 1 once it drags practice's lane instead,
// and is a pointer from there on.
int game_lane_slid(OtpvGame* g, int from_x, int from_y, int design_x, int design_y);
// For another thread, which has the drum sound before the frame that judges the finger: what it is now, 0 where a finger
// strikes nothing or not at once; and what a finger there sounds like: 1 don, 2 ka, 0 nothing. That goes into pad_sounded.
int game_drum_now(const OtpvGame* g);
int game_drum_sound(int drum, int design_x, int design_y);
typedef enum { OTPV_POINTER_DOWN, OTPV_POINTER_MOVE, OTPV_POINTER_UP } OtpvPointer;
void game_pointer(OtpvGame* g, OtpvPointer phase, int design_x, int design_y);
// The keyboard OTPV_ACT_TYPE_KEYWORD asked for is gone; NULL when it was cancelled.
void game_typed(OtpvGame* g, const char* text);
#ifdef OTPV_ROOMS
void game_open_room(OtpvGame* g);  // from Entry; for the tests and a bench script, as no board of Entry's leads there
void game_open_remote(OtpvGame* g);  // likewise: remote two-player play
#endif

// Helpers for host preview & result formatting
const char* game_rank_name(int rank);
const char* game_crown_name(int crown);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_GAME_H
