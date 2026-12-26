// The servers' public list of recorded plays and the recordings themselves (OnlineClient.Replays.cs), for whoever
// plays, a guest too. Nothing is asked and no thread is there until one of these is called; the thread leaves by itself
// half a minute after the last answer.
//
// A question returns at once and is the caller's until online_replay_forget. All of this is for the game's thread.
#ifndef OTPV_ONLINE_REPLAYS_H
#define OTPV_ONLINE_REPLAYS_H

#include "online.h"
#include "replay.h"

#ifdef __cplusplus
extern "C" {
#endif

// OnlineReplay: a play on a server's list. The texts are cut to fit.
typedef struct {
  int server;                // OtpvSongEntry.server
  char score_id[65], user_id[65], song_id[33];
  int course;                // OtpvCourseInfo.course_id
  int side;                  // 0 for one player, 1 or 2 one side of two
  char title[96], subtitle[96], nickname[64];
  long long difficulty_id, score;
  int level, good, ok, bad, max_combo, clear_status;
  int latest;                // it was played on the files the song has now
  long long submitted_at;    // seconds since 1970, 0 when the server's time cannot be read
} OnlineReplay;

typedef struct {
  int server, page, page_size;
  int more;                  // the server has a next page
  long long total;           // of all pages
  OnlineReplay* items;
  int count, skipped;        // skipped: rows this version cannot play
} OnlineReplayPage;

typedef struct OnlineReplayAsk OnlineReplayAsk;

// ReplaysAsync, of one server: page 1, 2, ..., the newest plays first or the best. `category`: a catalog category's id,
// NULL for all songs.
OnlineReplayAsk* online_replay_ask_page(int server, const char* category, int page, int by_score);
// ReplayRecordAsync
OnlineReplayAsk* online_replay_ask_record(const OnlineReplay* listed);
// ReplayChartAsync, for a song that is not in the lists the game has: a published one outside every category.
OnlineReplayAsk* online_replay_ask_song(const OnlineReplay* listed);

int online_replay_answered(const OnlineReplayAsk* ask);
// Once it is answered: "" or upstream's code of what went wrong, and "HTTP_404" for a page of a server without a list.
const char* online_replay_error(const OnlineReplayAsk* ask);
// What was asked for, while there is no error; NULL from the other questions. They go with the question, but for the
// recording: that is the caller's now, for replay_free.
const OnlineReplayPage* online_replay_page(const OnlineReplayAsk* ask);
Replay* online_replay_take_record(OnlineReplayAsk* ask);
const OtpvSongEntry* online_replay_song(const OnlineReplayAsk* ask);  // in no folder, and nothing to search it by
// Gives it up, answered or not, and never waits.
void online_replay_forget(OnlineReplayAsk* ask);

// online_stop's: what is still asked is answered DOWNLOAD_CANCELLED, and the thread is gone.
void online_replays_stop(void);

#ifdef __cplusplus
}

#include <string>

// ---- of online.cpp ----
std::string online_source_url(int server);
int online_course(const std::string& name);  // OtpvCourseInfo.course_id, -1 for one that is not played here
bool online_read_song(const std::string& json, int server, OtpvSongEntry* out);  // a chart as the server describes it
#endif

#endif  // OTPV_ONLINE_REPLAYS_H
