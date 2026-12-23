// OurTaikoPlay's online side: the two built-in song servers of net.ourtaiko.org, the files of their
// charts, votes, and the account a player signs in with. Everything runs on threads of its own; the
// calls here return at once and are made from the game's thread.
#ifndef OTPV_ONLINE_H
#define OTPV_ONLINE_H

#include "songlib.h"

#ifdef __cplusplus
extern "C" {
#endif

// `data_dir` keeps the catalog, the songs' files and the accounts, the last sealed with `secret`.
// Returns 0 where the build has no network code; everything below then does nothing.
int online_start(const char* data_dir, const char* ca_file, const char* secret);
void online_stop(void);
int online_enabled(void);

// ---- the song lists (OnlineManager, OnlineClient.Catalog) ----
// The servers' songs and folders. A folder's `parent` and the songs it lists are within the library.
typedef struct {
  OtpvSongEntry* songs;
  int song_count;
  OtpvFolder* folders;
  int folder_count;
  int* lists;
  char* text;
} OnlineLibrary;

// The newest lists that were not taken yet, or NULL.
OnlineLibrary* online_take_library(void);
void online_free_library(OnlineLibrary* library);
// The lists came from the servers in this run, not only from the copy kept before.
int online_connected(void);
// What is going on with the lists, "" for nothing worth saying.
void online_list_status(char* out, int size);

// ---- a song's files (OnlineClient.PrepareAsync) ----
void online_prepare(const OtpvSongEntry* song);
void online_cancel_prepare(void);
typedef struct {
  int state;  // 0 at it, 1 ready, -1 failed
  char status[192];
  char tja_path[256], ogg_path[256];
  double offset_sec;
} OnlinePrepare;
void online_prepare_state(OnlinePrepare* out);

// The excerpt song select plays; NULL when none is wanted any more.
void online_preview(const OtpvSongEntry* song);
int online_preview_ready(const OtpvSongEntry* song, char* path, int size);

// ---- votes (OnlineClient.Votes) ----
#define ONLINE_VOTE_UNKNOWN -2
void online_ask_vote(const OtpvSongEntry* song);
int online_my_vote(void);  // of the song last asked about: -1, 0, 1, or unknown
void online_vote(const OtpvSongEntry* song, int value);

// ---- accounts (AccountStore, AccountCenter) ----
#define ONLINE_MAX_ACCOUNTS 6
typedef struct {
  char id[33];
  char username[64], nickname[64];
} OnlineAccount;

// The accounts kept on this device, the last used first.
int online_accounts(OnlineAccount* out, int max);
// Who plays: returns 0 for a guest.
int online_current(OnlineAccount* out);
int online_last_was_guest(void);

typedef enum {
  ONLINE_LOGIN_IDLE,
  ONLINE_LOGIN_WORKING,     // signing in
  ONLINE_LOGIN_ASKING,      // asking the account centre for a code
  ONLINE_LOGIN_CODE,        // user_code and page wait for the player's phone
  ONLINE_LOGIN_AUTHORIZED,  // the player agreed: online_sign_in goes on
  ONLINE_LOGIN_DONE,
  ONLINE_LOGIN_FAILED,
} OnlineLoginState;
typedef struct {
  int state;
  char user_code[16];
  char page[160];
  OnlineAccount who;
  char message[160];  // why it failed
} OnlineLogin;

void online_use_guest(void);
void online_use_account(const char* id);
void online_authorize(void);
void online_sign_in(int save);
void online_login_cancel(void);
void online_login_state(OnlineLogin* out);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_ONLINE_H
