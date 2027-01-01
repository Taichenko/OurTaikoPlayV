// OurTaikoPlay's online side: the two built-in song servers of net.ourtaiko.org, the files of their
// charts, votes, and the account a player signs in with. Everything runs on threads of its own; the
// calls here return at once and are made from the game's thread.
#ifndef OTPV_ONLINE_H
#define OTPV_ONLINE_H

#include "don_outfit.h"
#include "songlib.h"

#ifdef __cplusplus
extern "C" {
#endif

// `data_dir` keeps the catalog, the songs' files and the accounts, the last sealed with `secret`; `seed_dir`
// holds the nameplates that came with the game (nameplate_fetch.py), or is NULL.
// Returns 0 where the build has no network code; everything below then does nothing.
int online_start(const char* data_dir, const char* seed_dir, const char* ca_file, const char* secret);
void online_stop(void);
int online_enabled(void);

// ---- the song lists (OnlineManager, OnlineClient.Catalog) ----
// The servers' songs and folders. A folder's `parent` and the songs it lists are within the library.
typedef struct {
  OtpvSongEntry* songs;
  int song_count;
  int front;  // places before `songs`, of the same block, for the device's own: the game takes the block as it is
  OtpvFolder* folders;
  int folder_count;
  int* lists;
  char* text;
  OtpvScoreIndex index;  // of the songs
  int lang;              // their titles', and the folders': songlib_name_songs and songlib_name_folders if it is another now
} OnlineLibrary;

// How many places are left before the songs of the lists made from now on; until this is said, OTPV_MAX_LOCAL_SONGS.
void online_leave_front(int songs);
// The newest lists that were not taken yet, or NULL.
OnlineLibrary* online_take_library(void);
void online_free_library(OnlineLibrary* library);
// The lists came from the servers in this run, not only from the copy kept before.
int online_connected(void);

// OnlineManager.StartUpAsync: whether the first lists and the nameplate are still on their way, and in `text`
// what is done for them. 0 where nothing was started; safe while online_start runs on another thread.
int online_starting(char* text, int size);

// ---- the site's addresses (SiteLines) ----
enum { ONLINE_LINE_AUTOMATIC, ONLINE_LINE_ORIGIN, ONLINE_LINE_MAINLAND };
void online_set_line(int line);  // before online_start too
int online_line(void);           // the one in use: never automatic

// ---- what the settings' account page does (OnlineManager.LoadSongListAsync, LoginAsync, SignOutAsync) ----
enum { ONLINE_TASK_NONE, ONLINE_TASK_LIST, ONLINE_TASK_LOGIN, ONLINE_TASK_SIGN_OUT };
typedef struct {
  int running;     // which one is at it
  char text[256];  // what it is doing, then how it went
} OnlineTask;
int online_begin_task(int task);  // 0 while another one runs
void online_task(OnlineTask* out);
void online_forget_task(void);    // nobody waits for it any more; it goes on

// ---- the account's own game settings (OnlineSettings, PlayerGameSettings) ----
typedef struct {  // -1 where the device's stand
  int table_courses, table_scope, timing_display, judge_counter, practice_review;
  int has_options;  // the five below, together or not at all
  int speed, vanish, inverse, random, neiro;  // neiro -1 is no sound
} OnlineSettings;
// Who plays has others than `*version` says; it says so then.
int online_settings(OnlineSettings* out, int* version);

// ---- a song's files (OnlineClient.PrepareAsync) ----
void online_prepare(const OtpvSongEntry* song);
void online_cancel_prepare(void);
typedef struct {
  int state;  // 0 at it, 1 ready, -1 failed
  char status[192];
  char tja_path[256], ogg_path[256];
  char lyrics_path[256], background_path[256];  // "" for none
  double offset_sec;
  char audio_hash[72];  // OnlineChart.AudioHash
} OnlinePrepare;
void online_prepare_state(OnlinePrepare* out);

// OnlineChart.Blocks: every side of a song's courses, as the server listed them when online_prepare last fetched the
// song. Returns how many: none for a song that is not kept, or was fetched by a version that kept one side only.
// It reads the memory card.
typedef struct {
  int course;           // OtpvCourseInfo.course_id
  int side;             // 0 single, 1 P1, 2 P2
  int level;
  long long id;         // difficultyId
  char hash[72];        // chartHash
} OnlineBlock;
#define ONLINE_MAX_BLOCKS (OTPV_MAX_COURSES * 3)
int online_song_blocks(const OtpvSongEntry* song, OnlineBlock out[ONLINE_MAX_BLOCKS]);
// OnlineChart.Block: the one a seat (0: 1P, 1: 2P) plays on a course, alone or as one of two; NULL when it has none.
const OnlineBlock* online_seat_block(const OnlineBlock* blocks, int count, int course, int seat, int together);

// The excerpt song select plays; NULL when none is wanted any more. The last ones stay, and are there at once.
void online_preview(const OtpvSongEntry* song);
int online_preview_ready(const OtpvSongEntry* song, char* path, int size, double* start);  // seconds into that file

// The song's cover: whether it is here, and its file. Asking fetches it; ask again every frame it is wanted.
int online_cover(const OtpvSongEntry* song, char* path, int size);
// The same of a playlist's picture (OnlineManager.LoadCover): 1 it is here, 0 on its way, -1 there is none to be had.
// One is fetched at a time, a song's or a playlist's: the last that was asked for.
int online_folder_cover(const OtpvFolder* folder, char* path, int size);
// Another player's account picture (MultiAvatars.Get) by its address, for pictures_get: 1 it is here, 0 on its way, -1
// there is none to be had. They come one after the other, and a song's excerpt and cover go before them.
int online_picture(const char* url, char* path, int size);

// ---- the game's page (GitHubProject.cs) ----

// Asks GitHub how many stars the repository has, unless that was within ten minutes.
void online_ask_stars(void);
int online_stars(void);  // -1 until it has said

// ---- votes (OnlineClient.Votes) ----
#define ONLINE_VOTE_UNKNOWN -2
void online_ask_vote(const OtpvSongEntry* song);
int online_my_vote(void);  // of the song last asked about: -1, 0, 1, or unknown
void online_vote(const OtpvSongEntry* song, int value);

// ---- scores (OnlineClient.Submit, SongScores) ----
typedef struct {
  double ms;  // when it was judged
  int type;   // 0 left ka, 1 left don, 2 right don, 3 right ka
} OnlineInput;
#define ONLINE_MAX_INPUTS 100000
typedef struct {
  int course;  // OtpvCourseInfo.course_id
  int side;    // the block played, 1 P1 or 2 P2; 0 for the single one, or what stands for it in the song list
  int good, ok, bad, rolls, max_combo;
  int crown;  // PlayResult.StoredCrown
  int adlib_good, adlib_ok, mines;
  // PlayRecord; without one when `inputs` is NULL.
  const OnlineInput* inputs;
  int input_count;
  int audio_offset_ms, visual_offset_ms;
  int speed, inverse, display, random;  // PlayOptions, the speed in tenths
  const int* flipped;                   // which notes `random` turned
  int flipped_count;
  // ScoreMatch: the remote two-player play it is one seat of, 32 hex; NULL for none. The seat is 1 or 2.
  const char* match;
  int match_seat;
} OnlinePlay;

// Queues a finished play for the account that plays. It is kept in a file until the server has it. Returns 0
// when nothing is queued: for a guest, and for a chart that never was here.
int online_submit(const OtpvSongEntry* song, const OnlinePlay* play);
// RemoteSession.Takes: whether the song's server takes the scores of remote two-player play ("remoteScoreMatchVersion").
// Only such a song may be picked there; one that was played nevertheless waits in the queue until its server does.
int online_takes_remote(const OtpvSongEntry* song);
// ---- 段位道場 (OnlineClient.Dans, SubmitDanAttempt) ----
// The courses a server lists, as JSON for dan_build_pages; for free(). NULL for none.
char* online_dans(int server);
int online_dans_version(void);  // another one once they changed
// Asks for the course of a code. Returns 0 when the server cannot be asked.
int online_find_dan(int server, const char* code);
// 0 not yet, 1 `*text` is the course, -1 there is none, -2 `*text` says what went wrong. For free().
int online_found_dan(char** text);
// Queues an attempt at a server's course with the scores of the `count` songs that were played, as online_submit
// does a single one. Returns 0 when nothing is queued: the songs' scores are then to go up alone.
int online_submit_dan(int server, const char* course, int verdict, int count, const OtpvSongEntry* const* songs, const OnlinePlay* plays);

// The account's own bests take the place of what the first `count` of the index's songs say. Returns 0 when there
// are none to go by: a guest, or they have not come yet.
int online_bests(OtpvSongEntry* songs, int count, OtpvScoreIndex* index);
int online_has_bests(void);
// The account's best score on one side of a song's course, whether or not a list shows that side (or the song). 0 for none.
int online_best_score(const OtpvSongEntry* song, int course, int side);
int online_bests_version(void);  // another one once they changed

// ---- accounts (AccountStore, AccountCenter) ----
#define ONLINE_MAX_ACCOUNTS 6
typedef struct {
  char id[33];
  char username[64], nickname[64];
  int once;  // in online_accounts: who plays, and is not kept here
} OnlineAccount;

// The accounts kept on this device, the last used first, and before them one that plays only this once.
int online_accounts(OnlineAccount* out, int max);
// Who plays: returns 0 for a guest.
int online_current(OnlineAccount* out);
int online_last_was_guest(void);

typedef enum {
  ONLINE_LOGIN_IDLE,
  ONLINE_LOGIN_WORKING,     // signing in
  ONLINE_LOGIN_ASKING,      // asking the account centre for a code
  ONLINE_LOGIN_CODE,        // `page` and `user_code` wait for the player's phone
  ONLINE_LOGIN_AUTHORIZED,  // the player agreed there: online_sign_in goes on
  ONLINE_LOGIN_DONE,
  ONLINE_LOGIN_FAILED,
} OnlineLoginState;
typedef struct {
  int state;
  char user_code[16];  // eight characters, which the page shows too: the player compares them
  char page[160];      // the address the QR code holds; like the code "" but for ONLINE_LOGIN_CODE
  OnlineAccount who;
  char message[160];  // what a sign-in is doing, or why it failed
  char picture[256];  // the authorized account's, "" until it is here
} OnlineLogin;

void online_use_guest(void);
void online_use_account(const char* id);
// A new account, by the player's approval on the account centre's page, which their phone opens (AccountCenter
// .BrowserLoginAsync). No password comes near the game.
void online_authorize(void);
void online_password(const char* username, const char* password);  // goes with its last caller
void online_sign_in(int save);
void online_login_cancel(void);
void online_login_state(OnlineLogin* out);
// True once after the account centre refused the player's sign-in in the middle of a game (OnlineManager.TakeExpired).
int online_take_expired(void);

// ---- nameplates (NameplateDownloads, NameplateItems, PlateComposition) ----
enum {
  ONLINE_PLATE_BASE,   // `clip` of the plates' file
  ONLINE_PLATE_BAND,   // the title's band, the title on it and its effect
  ONLINE_PLATE_BADGE,
  ONLINE_PLATE_DAN,
  ONLINE_PLATE_TITLE,
  ONLINE_PLATE_NAME,
  ONLINE_PLATE_BLANK,   // the blank label, `clip` of its file: "off" unless something asks for another
  ONLINE_PLATE_RANKUP,  // where plate_play_rank's effect goes
};
typedef struct {
  int role;
  char clip[32];
  float x, y, width, size, stroke;  // of a text
  uint32_t color;
} OnlinePlateRow;

enum {
  ONLINE_PLATE_PLATES,
  ONLINE_PLATE_BADGES,
  ONLINE_PLATE_EMBLEM,
  ONLINE_PLATE_BAND_FILE,
  ONLINE_PLATE_EFFECT_FILE,
  ONLINE_PLATE_ICON_FILE,
  ONLINE_PLATE_BLANKS,
  ONLINE_PLATE_SHAPE,  // the plain band, for what is cut to it
  ONLINE_PLATE_FILES
};
#define ONLINE_PLATE_ROWS 12
typedef struct {
  int side;         // whose badge it has: 0 1P's, 1 2P's
  char title[128];  // "" for none
  OnlinePlateRow rows[ONLINE_PLATE_ROWS];  // from the back
  int row_count;
  char files[ONLINE_PLATE_FILES][256];
  char dan_clip[16];
  int cut_band, cut_effect;
} OnlinePlate;

// The interface has another language: the plate's title is worn in it, and asked for again.
void online_language_changed(void);
// What the player's plate is made of on a side (0 1P's, 1 2P's), when that is something else than `*version` says; it says so then.
int online_plate(int side, OnlinePlate* out, int* version);
// The plate of somebody of whom only the name is known (GhostMode.cs), on 1P's or 2P's side. 0 while there is no set.
int online_plain_plate(int side, OnlinePlate* out);

// ---- how the other player of a remote room looks (RemotePartner.cs) ----
// Asks the site for the plate and the Don of an account, for the seat it is on, unless they are here; what failed is asked
// for again by the next call. "": nobody any more. Something more pressing, a song's files among it, ends a question.
void online_partner(const char* account, int side);
enum { ONLINE_PARTNER_PLATE = 1, ONLINE_PARTNER_DON = 2, ONLINE_PARTNER_ASKED = 4 };
// Which of the two have come, and whether the site has yet to answer. They are written when that is something else than
// `*version` says; it says so then.
int online_partner_look(OnlinePlate* plate, DonDress* dress, int* version);

// ---- the look of the player's Don (DonDownloads) ----
// What it wears, when that is something else than `*version` says; it says so then. Part of the sign-in.
int online_don(DonDress* out, int* version);
// What the account wore when it last signed in here; 0 if that is not known, or not here. Reads files: not for the
// game's thread, any other may ask.
int online_last_don(const char* account, DonDress* out);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_ONLINE_H
