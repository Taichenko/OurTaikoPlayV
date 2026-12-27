// A recorded play (Core/PlayRecord.cs): as it goes to a server and as one gives it back, its chart made again from
// its options, and its presses handed out in turn (Core/ReplayFeed.cs) for strike_at (game_parts.h). It has no
// judgments: those come of playing it.
#ifndef OTPV_REPLAY_H
#define OTPV_REPLAY_H

#include "online.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  int version;                            // 1 has no options: the chart was played as it is
  int audio_offset_ms, visual_offset_ms;  // what the play ran with; the times have it taken off already
  OnlineInput* inputs;                    // in the order they were judged, by the music's time
  int input_count;
  int speed, inverse, display, random;    // PlayOptions, the speed in tenths
  int* flipped;                           // OtpvNote.number of those `random` turned, ascending
  int flipped_count;
} Replay;

// NULL for what is no record of version 1 or 2, or has anything out of range in it. Fields nobody knows are passed over.
Replay* replay_parse(const char* json, size_t size);
void replay_free(Replay* replay);
// The record of a play as version 2, "null" for one that is too long or holds an invalid press. For free().
char* replay_write(const OnlinePlay* play, int client);

// ChartModifiers.Apply(chart, record): the notes' colours as they were played, from those of the chart as it was read,
// also when start_song has drawn others since. Speed and ドロン are the renderer's, by the options of the game.
void replay_apply(const Replay* replay, OtpvLoadedChart* chart);

typedef struct {
  const Replay* of;
  double offset_ms;  // from the music's time to the chart's, which counts from #START
  int next;          // of its inputs
} ReplayFeed;
ReplayFeed replay_feed(const Replay* replay, const OtpvLoadedChart* chart);
// The next press once it is due by `ms` of the chart. An earlier one may come after a later one: their order is the
// record's, as the game judged them.
int replay_take(ReplayFeed* feed, double ms, double* at, int* is_ka, int* is_right);

#ifdef __cplusplus
}

#include <string>

class JsonReader;
// The value that comes next in a document. False when the document is broken, not when it is no record.
bool replay_read(JsonReader& in, Replay** out);
std::string replay_text(const OnlinePlay& play, bool client);
#endif

#endif  // OTPV_REPLAY_H
