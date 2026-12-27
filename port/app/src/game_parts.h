// What game.c shares with the scenes of 段位道場 (dan_*.c), and those scenes' own state.
#ifndef OTPV_GAME_PARTS_H
#define OTPV_GAME_PARTS_H

#include "dan.h"
#include "game.h"
#include "hints.h"
#include "lang.h"

// ---- game.c ----
void emit(OtpvGame* g, OtpvActionType act, const char* ogg, double off, OtpvSongEntry* song, int slot, int score,
          int crown, int rank);
void sfx(OtpvGame* g, OtpvActionType act);
void expect_screen(OtpvScreen to);
void switch_scene(OtpvGame* g, OtpvScreen to);  // under the cover
void note_best(OtpvGame* g, const OtpvSongEntry* song);  // the device is to keep one of it (OTPV_ACT_SAVE_SCORE)
void read_library(OtpvGame* g);                   // the device's songs, on any thread while nothing uses them
void open_library(OtpvGame* g);                   // afterwards, on the game's own
int take_online_library(OtpvGame* g);             // the servers' lists, when newer ones are here: g->songs moves
// Asks for the pictures and characters Entry will show, a part (from 0) at a time, under what is drawn next.
#define ENTRY_AHEAD_PARTS 5
void draw_entry_ahead(const OtpvGame* g, int part);
// The song of a play: the one chosen on the wheel, the one of 段位道場's course at hand, or the second seat's own.
OtpvSongEntry* song_played(const OtpvGame* g);
void start_song(OtpvGame* g);
void stage_ask_anew(OtpvGame* g);                 // as a play's loading begins
void load_song(OtpvGame* g);                      // every frame until the curtain begins to close over the screen: song_played
double lead_in_ms(const OtpvGame* g);             // PlayScene.LeadIn: from the opened curtain to the music's start
OtpvScreen way_back(const OtpvGame* g);           // from a song, to where it was chosen
void take_result(const OtpvGame* g, OtpvSeat* seat);  // res_clear, res_crown and res_rank, as the seat stands
int stored_crown(const OtpvSeat* seat);           // PlayResult.StoredCrown, once res_crown is there
// The room's round that is loaded, played or over with its result up (room_play.h), and its song; none in a build
// without the rooms.
int in_round(const OtpvGame* g);
OtpvSongEntry* song_played(const OtpvGame* g);    // wherever it is from
#ifdef OTPV_ROOMS
int launch_round(OtpvGame* g);                    // every frame of the rooms' screen, or of song select for a round
#endif
void set_rules(OtpvSeat* seat);                   // of its chart
int score_rank_from_kiwami(int score, int kiwami);
// SongLoadingScene.MeasureOffset: 1 while a song of this music has to be measured before it is played; × gives it up.
int wait_for_measure(OtpvGame* g, const char* path, uint32_t pressed);
int preload_play(OtpvGame* g);                    // one thing for the play screen; 0 when all is in
void preload_for_chart(const OtpvGame* g, const OtpvSeat* seat);
void render_play(const OtpvGame* g);
void player_tag(const OtpvGame* g, float x, float y, float alpha);
const char* visible_subtitle(const char* s);
// PlayOptions' panel.
void reset_options(OtpvGame* g, OtpvSeat* seat);
// Out of the ghost screen into the play of g->second: the curtain closes over it.
void loading_from_ghost(OtpvGame* g);
void open_options(OtpvGame* g, OtpvSeat* seat);
void close_options(OtpvSeat* seat);
void run_options(OtpvSeat* seat, float dt_sec);
void option_input(OtpvGame* g, OtpvSeat* seat, uint32_t pressed);
void option_tap(OtpvGame* g, OtpvSeat* seat, int x, int y);
void draw_option_panel(const OtpvGame* g, const OtpvSeat* seat);
// 良, 可 and 不可 of a seat, ms of the chart either way.
void play_windows(const OtpvGame* g, const OtpvSeat* seat, double* good, double* ok, double* bad);
// Where the song is for what a player's presses decide.
double play_now_ms(const OtpvGame* g, const OtpvSeat* seat);
// The two ways to play a seat that is `recorded` (replay.h, a player at another console), each at `ms` of the chart,
// which may be behind song_ms. Neither moves the other seat or a clock of the game. A press is judged at its own time and
// not recorded again; all that are due are handed over in the record's order, and then the seat is taken to where it has
// got: what nobody hit by then is missed, long notes end, branches are decided. `silent`: counted alike, with no sound
// and none of the effects.
void strike_at(OtpvGame* g, OtpvSeat* seat, double ms, int is_ka, int is_right, int silent);
void advance_to(OtpvGame* g, OtpvSeat* seat, double ms, int silent);
OtpvScreen way_back(const OtpvGame* g);           // from a song, to where it was chosen
int ask_rating(OtpvGame* g);                      // of the result: 1 when the player is asked how the chart was now, then result_rated
// The play at hand as online_submit wants it, with arrays of its own for free_play.
OnlinePlay make_play(const OtpvGame* g, const OtpvSeat* seat, int crown);
void free_play(OnlinePlay* play);

// ---- room_select.c, and what it moves of song select (room_select.h) ----
#ifdef OTPV_ROOMS
void room_select_enter(OtpvGame* g);     // the screen, from the room's
void room_select_leave(OtpvGame* g);     // back to that
// The room's song, put into g->songs when this game does not list it, or not as the room describes it: its place there, or
// -1 and why. That place is behind the last song, and good until the next one or until the lists are renewed.
int room_song(OtpvGame* g, const char** code);
// Before the screen's own input; returns what of `pressed` is left for that.
uint32_t room_select_update(OtpvGame* g, float dt_sec, uint32_t pressed);
int room_select_tap(OtpvGame* g, int x, int y);  // 1: it was the room's
int room_select_blocks(const OtpvGame* g);       // the wheel and the courses take nothing
int room_select_confirm(OtpvGame* g);    // ○ on the wheel; 0: what it does anywhere else
void room_select_ask_leave(OtpvGame* g);
void room_select_decided(OtpvGame* g);   // the course, when the start voice is through

void room_select_draw(const OtpvGame* g);
void room_select_draw_ahead(int part);  // text.h's text_only_asked
int room_select_hints(const OtpvGame* g, Hint out[HINTS_MAX]);
const RoomPick* room_select_pick(const OtpvGame* g, const WheelBoard* b);  // whose board it is, NULL for none
void room_select_draw_pick(const OtpvGame* g, const WheelBoard* b);
const char* room_select_random_title(const OtpvGame* g, const WheelBoard* b);
const char* room_select_random_line(const WheelBoard* b);

// ---- remote_scene.c (remote_scene.h) ----
void remote_scene_enter(OtpvGame* g);    // the room's screen, from Entry and from everywhere the room leads to
void remote_scene_leave(OtpvGame* g);    // back to Entry, from there or from the result
void remote_scene_follow(OtpvGame* g, float dt_sec);  // every frame, whatever the screen
void remote_scene_update(OtpvGame* g, float dt_sec, uint32_t pressed);
void remote_scene_tap(OtpvGame* g, int x, int y);
void remote_scene_signed_in(OtpvGame* g, int joined);
void remote_scene_draw(const OtpvGame* g);
void remote_scene_lines(const OtpvGame* g);  // over any screen
int remote_side(const OtpvGame* g);      // the player's place in the room: 0 1P, 1 2P
const OnlinePlate* remote_partner_plate(const OtpvGame* g);  // the other player's, NULL while no more than their name is known
const DonDress* remote_partner_don(const OtpvGame* g);       // likewise
int remote_dons(const OtpvGame* g);      // both Dons are remote_scene.c's
int own_result_ahead(const OtpvGame* g);  // text.h's text_ahead: what the own result begins with
const char* player_tag_name(const OtpvGame* g);
void remote_dons_update(OtpvGame* g, int anew, float dt_sec);
int remote_scene_whole(const OtpvGame* g);  // whether who is to be seen can be: the cover waits for them
void remote_scene_hidden(OtpvGame* g, float dt_sec);  // a frame of that waiting
void remote_select_enter(OtpvGame* g);   // song select, for a pick
uint32_t remote_select_update(OtpvGame* g, uint32_t pressed);  // before the screen's own input
int remote_select_blocks(const OtpvGame* g);  // the wheel takes nothing
int remote_select_confirm(OtpvGame* g);  // ○ on the wheel; 0: what it does anywhere else
int remote_select_pick(OtpvGame* g);     // the song in focus goes to the room; 0 without one
int remote_select_hints(const OtpvGame* g, Hint out[HINTS_MAX]);
void remote_curtain_shut(OtpvGame* g);   // the room's pictures go
void remote_curtain_draw(const OtpvGame* g);  // over the curtain
int remote_result_up(const OtpvGame* g);  // the two results are, not the own
void remote_result_update(OtpvGame* g, float dt_sec, uint32_t pressed);
void remote_result_tap(OtpvGame* g, int x, int y);
int remote_result_back(OtpvGame* g);     // the way out of the own result: 1 when it led to the two
int remote_result_rated(OtpvGame* g);    // 1: what waited for the answer goes on
void remote_result_show(const OtpvGame* g);

void close_select_panels(OtpvGame* g);
void enter_select(OtpvGame* g, int song);
void enter_courses(OtpvGame* g);                  // of the song in focus
void show_library(OtpvGame* g);                   // on the wheel, every folder closed
void renew_lists(OtpvGame* g);
#endif

// ---- title.c ----
void title_begin(OtpvGame* g, void (*also)(void));
int title_opened(const OtpvGame* g);              // the thread it began is through, or there was none
void title_end(OtpvGame* g);                      // waits for that
void title_update(OtpvGame* g, float dt_sec);
void title_draw(const OtpvGame* g);

// ---- the scenes ----
typedef struct {
  int score, crown, rank;  // PlayResult's, for the song's own best
  int counts[4];
  OnlinePlay play;         // for its server
} DanSongResult;

struct DanScenes {
  DanPages pages;
  DanCourse* course;       // the one chosen last: the select opens on it again
  char* found;             // the course a code brought last, as it came

  // CourseSelect.Dan, on g->sel_ms
  int page, lists_version, left;
  Lang lang;               // its courses' titles and what is wrong with them are in
  int rank_max;            // the highest rank its pages listed
  DanSelect flow;
  double slid_from, slid_to, slid_at;  // the first course shown, before and after the ribbon's last slide
  int risen;               // the chip that goes back into line
  int shown;               // the course on the board, and since when
  double shown_at;
  DanExamBests bests;      // its
  int intro_full, intro_over, intro_sounded, music;
  double intro_at;         // -1 until the cover has opened
  struct {
    int open, asking;
    char text[8], asked[8], message[208];
  } code;

  // SongLoadingScene.LoadDan under DanLoadingCover
  double load_ms;
  int load_over_play;      // it closes over the play it starts again
  int load_song;           // the one at hand, the course's count once all are here
  int load_files;          // of which the files are on their way
  int load_closed;
  double load_failed_at;   // load_ms, -1 for no failure
  char load_status[192];
  int load_picture;
  OtpvLoadedChart charts[DAN_SONGS];
  int has_chart[DAN_SONGS];
  char lyrics[DAN_SONGS][256];
  float open_sec;          // the cover fades away over the play, from 0 on

  // Play.Dan
  int song;
  double gauge_inc[3][3];
  DanProgress progress;
  DanStats carry;          // what the songs before counted
  int song_over;
  double play_ms, song_over_ms;  // real time without the pauses
  double doors_ms;         // since they started, -1 before
  int doors_opened, failed_out, auto_used;
  struct {
    double gauge, rank_changed_ms;
    int combo, rank;
  } kept;                  // at the end of the song before, beside `carry`
  DanSongResult results[DAN_SONGS];
  int result_count;

  // Result.Dan
  int verdict, recorded, result_started;
  DanBest best;            // of the attempts before
  double gauge_points, result_ms;
  DanStats total;
  DanView views[DAN_EXAMS];
  DanResult result;
  int plates_heard;
  unsigned cues, judged, filled;  // which sounds were played
  char total_text[7][12];  // 良 可 不可 連打 max combo, hits, the score
};
typedef struct DanScenes DanScenes;

// dan_select.c
void dan_enter_select(OtpvGame* g, int from_entry);
void dan_leave_select(OtpvGame* g);
void dan_update_select(OtpvGame* g, float dt_sec, uint32_t pressed);
void dan_tap_select(OtpvGame* g, int x, int y);
#define DAN_SWIPE_PX 96                         // of a finger, for every course the ribbon moves by
int dan_swipes_select(const OtpvGame* g, int y);
void dan_swipe_select(OtpvGame* g, int direction);
void dan_typed(OtpvGame* g, const char* text);
void dan_draw_select(const OtpvGame* g);
void dan_free(OtpvGame* g);
// A name top to bottom, `pitch` ems a line, as large as fits `height` and `width` between two sizes.
void dan_draw_vertical(float cx, float cy, float width, float height, float largest, float smallest, float pitch,
                       uint32_t color, int outline, const char* s);
float dan_line_pitch(const char* s);  // of the face that has them
// One line of `size` in black outlines. `side`: 0 begins at x, 1 stands about it, 2 ends there. `y` is that of
// its box as TextMesh Pro's vertical alignments take it: the top, the middle, the middle for what is inked, the bottom.
typedef enum { DAN_TEXT_TOP, DAN_TEXT_MIDDLE, DAN_TEXT_INK, DAN_TEXT_BOTTOM } DanTextAt;
void dan_text(float x, int side, float y, DanTextAt at, float size, float max_w, uint32_t color, const char* s);
void dan_digits(const char* folder, const char* digits, float left, float y, float pitch, float w, float h, uint32_t tint);

// dan_play.c
void dan_begin(OtpvGame* g, int over_play);         // the course chosen, from its first song
void dan_update_loading(OtpvGame* g, float dt_sec, uint32_t pressed);
void dan_draw_loading(const OtpvGame* g);
OtpvSongEntry* dan_song_entry(const OtpvGame* g);
int dan_song_slot(const OtpvGame* g);
void dan_song_started(OtpvGame* g);                 // by start_song, before the chart's clock is set
int dan_covered(const OtpvGame* g);
void dan_run_covered(OtpvGame* g, float dt_sec);
int dan_accepts_hits(const OtpvGame* g);
void dan_run(OtpvGame* g, float dt_sec);            // after a frame's judgments
void dan_draw_exams(const OtpvGame* g);             // the half of the screen under the lane
void dan_draw_gauge_border(const OtpvGame* g);
void dan_draw_doors(const OtpvGame* g);
void dan_draw_cover(const OtpvGame* g);
void dan_draw_ending_text(const OtpvGame* g);
int dan_border_cell(const OtpvGame* g);             // where the gauge turns gold
void dan_drop_songs(OtpvGame* g);                   // charts and records that nobody will come back to

// dan_result.c
void dan_enter_result(OtpvGame* g);
void dan_update_result(OtpvGame* g, float dt_sec, uint32_t pressed);
void dan_tap_result(OtpvGame* g, int x, int y);
void dan_draw_result(const OtpvGame* g);

#endif  // OTPV_GAME_PARTS_H
