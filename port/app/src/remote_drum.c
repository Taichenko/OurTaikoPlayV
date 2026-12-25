#include "remote_drum.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MAX_WAITING 4096        // RemoteInputs.cs:15
#define BACKLOG_SEC 0.25        // RemotePlayout.cs:20-23
#define CATCH_UP_RATE 2
#define INPUTS_PER_FRAME 256
#define PROGRESS_SEC 0.095      // RemoteLink.cs:20
#define FINISH_AGAIN_SEC 2      // :21

static int room_for(OnlineInput** inputs, int* room, int count) {
  if (count <= *room) return 1;
  int more = *room ? *room : REMOTE_ROOM;
  while (more < count) more *= 2;
  OnlineInput* moved = (OnlineInput*)realloc(*inputs, sizeof *moved * (size_t)more);
  if (!moved) return 0;
  *inputs = moved;
  *room = more;
  return 1;
}

// ---- the partner's, as it arrives ----

struct RemoteWaitingBatch {
  RemoteWaitingBatch* next;
  uint32_t number;
  int count;
  double progress_ms;
  OnlineInput inputs[];
};

int remote_inputs_make(RemoteInputs* in) {
  memset(in, 0, sizeof *in);
  in->complete_ms = -INFINITY;
  return room_for(&in->inputs, &in->room, REMOTE_ROOM);
}

void remote_inputs_free(RemoteInputs* in) {
  while (in->waiting) {
    RemoteWaitingBatch* next = in->waiting->next;
    free(in->waiting);
    in->waiting = next;
  }
  free(in->inputs);
  memset(in, 0, sizeof *in);
}

int remote_inputs_whole(const RemoteInputs* in) { return in->ended && in->last_batch >= in->final_batch; }

static void close_inputs(RemoteInputs* in) {
  if (remote_inputs_whole(in)) in->complete_ms = fmax(in->complete_ms, in->final_ms);
}

static void unpack(OnlineInput* to, const double* times_ms, const uint8_t* types, int count) {
  for (int i = 0; i < count; ++i) to[i].ms = times_ms[i], to[i].type = types[i];
}

int remote_inputs_add(RemoteInputs* in, uint32_t batch, const double* times_ms, const uint8_t* types, int count, double progress_ms) {
  // RemoteLink.InputsOf. A time that is none would hold up every strike after it, there for good.
  if (count < 0 || isnan(progress_ms)) return REMOTE_NOT_A_BATCH;
  for (int i = 0; i < count; ++i)
    if (types[i] > 3 || !isfinite(times_ms[i])) return REMOTE_NOT_A_BATCH;
  if (batch <= in->last_batch || batch - in->last_batch > MAX_WAITING) return REMOTE_KNOWN;
  RemoteWaitingBatch** at = &in->waiting;
  while (*at && (*at)->number < batch) at = &(*at)->next;
  if (*at && (*at)->number == batch) return REMOTE_KNOWN;
  if (count > REMOTE_MAX_INPUTS - in->count - in->waiting_inputs) return REMOTE_NOT_A_BATCH;
  // For those that wait too, so that nothing can fail on the way.
  if (!room_for(&in->inputs, &in->room, in->count + in->waiting_inputs + count)) return REMOTE_NO_MEMORY;
  if (batch != in->last_batch + 1) {
    RemoteWaitingBatch* w = (RemoteWaitingBatch*)malloc(sizeof *w + sizeof w->inputs[0] * (size_t)count);
    if (!w) return REMOTE_NO_MEMORY;
    w->next = *at;
    w->number = batch;
    w->count = count;
    w->progress_ms = progress_ms;
    unpack(w->inputs, times_ms, types, count);
    in->waiting_inputs += count;
    *at = w;
    return REMOTE_TAKEN;
  }
  unpack(in->inputs + in->count, times_ms, types, count);
  in->count += count;
  in->last_batch = batch;
  in->complete_ms = fmax(in->complete_ms, progress_ms);
  while (in->waiting && in->waiting->number == in->last_batch + 1) {
    RemoteWaitingBatch* w = in->waiting;
    if (w->count) memcpy(in->inputs + in->count, w->inputs, sizeof w->inputs[0] * (size_t)w->count);
    in->count += w->count;
    in->waiting_inputs -= w->count;
    in->last_batch = w->number;
    in->complete_ms = fmax(in->complete_ms, w->progress_ms);
    in->waiting = w->next;
    free(w);
  }
  close_inputs(in);
  return REMOTE_TAKEN;
}

void remote_inputs_end(RemoteInputs* in, uint32_t last_batch, double final_ms) {
  if (in->ended) return;
  in->ended = 1;
  in->final_batch = last_batch;
  in->final_ms = isnan(final_ms) ? in->complete_ms : final_ms;
  close_inputs(in);
}

// ---- the partner's, as it is shown ----

void remote_playout_make(RemotePlayout* p, const RemoteInputs* of, double delay_sec, double offset_ms) {
  memset(p, 0, sizeof *p);
  p->of = of;
  p->offset_ms = offset_ms;
  p->delay_sec = fmax(0, delay_sec);
  p->judged_sec = p->drawn_sec = -INFINITY;
}

void remote_playout_follow(RemotePlayout* p, double delay_sec, double song_sec) {
  if (p->fixed) return;
  p->delay_sec = fmax(0, delay_sec);
  p->fixed = song_sec >= 0;
}

int remote_playout_reached(const RemotePlayout* p, double song_ms) {
  return p->judged_sec >= (song_ms - p->offset_ms) / 1000 || (remote_inputs_whole(p->of) && p->judged_sec >= p->of->final_ms / 1000);
}

// RemotePlayout.Advance, up to its call of Judge.
void remote_playout_frame(RemotePlayout* p, double song_ms) {
  const double drawn = (song_ms - p->offset_ms) / 1000;
  const double step = isinf(p->drawn_sec) ? 0 : fmax(0, drawn - p->drawn_sec), run = step * CATCH_UP_RATE;
  const double complete = p->of->complete_ms / 1000, behind = drawn - p->delay_sec;
  const double target = complete < behind ? complete : behind;  // fmin would take `complete` of a frame without a time
  p->drawn_sec = fmax(p->drawn_sec, drawn);
  p->starved = behind > complete;
  p->advances = p->restored = p->judging = 0;
  if (!(target > p->judged_sec)) {
    p->silent = 0;
    return;
  }
  // A catch-up that a frame's limit cut short goes on to the end.
  if (target - p->judged_sec > BACKLOG_SEC) p->silent = 1;
  p->to_sec = p->silent ? target : fmin(target, p->judged_sec + run);
  p->limit = INPUTS_PER_FRAME;
  p->judging = 1;
}

// RemotePlayout.Judge, a strike at a time.
int remote_playout_take(RemotePlayout* p, double* at_ms, int* is_ka, int* is_right) {
  if (!p->judging) return 0;
  const OnlineInput* next = p->next < p->of->count ? &p->of->inputs[p->next] : NULL;
  if (next && next->ms / 1000 <= p->to_sec) {
    if (p->silent && !p->limit--) {
      p->judging = 0;
      p->restored = 1;
      return 0;
    }
    ++p->next;
    // A resync of the sender's music can leave an earlier time after a later one.
    p->judged_sec = fmax(p->judged_sec, next->ms / 1000);
    *at_ms = next->ms + p->offset_ms;
    *is_ka = next->type == 0 || next->type == 3;
    *is_right = next->type >= 2;
    return 1;
  }
  const double to_ms = p->to_sec * 1000;
  p->judging = 0;
  p->judged_sec = fmax(p->judged_sec, p->to_sec);
  p->advances = 1;
  p->advance_ms = (next ? fmin(to_ms, next->ms) : to_ms) + p->offset_ms;  // to_ms may round to just behind the next one
  p->restored = p->silent;
  p->silent = 0;
  return 0;
}

// ---- the own, as it goes out ----

int remote_own_make(RemoteOwn* own) {
  memset(own, 0, sizeof *own);
  own->progress_ms = own->sent_progress_ms = own->sent_at = own->finish_sent_at = -INFINITY;
  own->unsure = malloc(sizeof *own->unsure * REMOTE_UNSURE);
  if (own->unsure && room_for(&own->inputs, &own->room, REMOTE_ROOM)) return 1;
  remote_own_free(own);
  return 0;
}

void remote_own_free(RemoteOwn* own) {
  free(own->unsure);
  free(own->inputs);
  memset(own, 0, sizeof *own);
}

int remote_own_report(RemoteOwn* own, const OnlineInput* inputs, int count, double progress_ms, double now) {
  return remote_own_more(own, inputs + (count > own->count ? own->count : 0), count > own->count ? count - own->count : 0, progress_ms, now);
}

int remote_own_more(RemoteOwn* own, const OnlineInput* more, int count, double progress_ms, double now) {
  if (own->left || own->ended) return 1;
  if (count > REMOTE_MAX_INPUTS - own->count) count = REMOTE_MAX_INPUTS - own->count;  // the server ends the session over one more
  if (count) {
    if (!room_for(&own->inputs, &own->room, own->count + count)) return 0;  // nor any progress past them
    memcpy(own->inputs + own->count, more, sizeof *more * (size_t)count);
    own->count += count;
  }
  if (!isfinite(progress_ms)) return 1;
  own->progress_ms = fmax(own->progress_ms, progress_ms);
  own->reported_at = now;
  return 1;
}

void remote_own_finish(RemoteOwn* own, double final_ms) {
  if (own->left || own->ended) return;
  own->ended = 1;
  own->final_ms = final_ms;
  own->progress_ms = fmax(own->progress_ms, final_ms);
}

void remote_own_leave(RemoteOwn* own) {
  if (own->left || own->ended) return;
  own->left = 1;
  own->unsure_count = 0;
}

double remote_own_at(const RemoteOwn* own, double at) {
  const double since_ms = (at - own->reported_at) * 1000;
  return own->progress_ms + since_ms;
}

int remote_own_batch(RemoteOwn* own, double now, RemoteBatch* out) {
  if (own->left || own->unsure_count == REMOTE_UNSURE || own->last_batch == REMOTE_MAX_BATCHES) return 0;
  const int waiting = own->count - own->batched, taken = waiting < REMOTE_BATCH_INPUTS ? waiting : REMOTE_BATCH_INPUTS;
  if (!waiting && !(own->progress_ms > own->sent_progress_ms && (own->ended || now - own->sent_at >= PROGRESS_SEC))) return 0;
  // What is left for the next batch was judged before the progress: this one ends short of it.
  double until = own->progress_ms;
  for (int i = own->batched + taken; i < own->count; ++i) until = fmin(until, own->inputs[i].ms);
  own->sent_progress_ms = fmax(own->sent_progress_ms, until);
  own->sent_at = now;
  const int slot = (own->unsure_first + own->unsure_count++) % REMOTE_UNSURE;
  own->unsure[slot].number = ++own->last_batch;
  own->unsure[slot].first = own->batched;
  own->unsure[slot].count = taken;
  own->unsure[slot].progress_ms = own->sent_progress_ms;
  own->batched += taken;
  return remote_own_again(own, own->unsure_count - 1, out);
}

int remote_own_again(const RemoteOwn* own, int i, RemoteBatch* out) {
  if (i < 0 || i >= own->unsure_count) return 0;
  const int slot = (own->unsure_first + i) % REMOTE_UNSURE;
  out->number = own->unsure[slot].number;
  out->inputs = own->inputs + own->unsure[slot].first;
  out->count = own->unsure[slot].count;
  out->progress_ms = own->unsure[slot].progress_ms;
  return 1;
}

int remote_own_finish_due(RemoteOwn* own, double now) {
  if (!own->ended || own->finish_known || now - own->finish_sent_at < FINISH_AGAIN_SEC) return 0;
  if (own->batched < own->count || own->progress_ms > own->sent_progress_ms) return 0;  // no batch comes after the last
  own->finish_sent_at = now;
  return 1;
}

void remote_own_acknowledged(RemoteOwn* own, uint32_t batch) {
  while (own->unsure_count && own->unsure[own->unsure_first].number <= batch) {
    own->unsure_first = (own->unsure_first + 1) % REMOTE_UNSURE;
    --own->unsure_count;
  }
}

void remote_own_finish_acknowledged(RemoteOwn* own) { own->finish_known = 1; }

void remote_own_resumed(RemoteOwn* own, uint32_t acknowledged) {
  remote_own_acknowledged(own, acknowledged);
  own->finish_sent_at = -INFINITY;
}
