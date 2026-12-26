#include "song_measure.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "chart_offset.h"
#include "threads_vita.h"

#define KEPT 16          // results the game can still ask for
#define STORE_MOST 4096  // records of the file, 32 bytes each; past that the older half goes
#define OFFSET_METER 1   // an offset kept by another one counts as none

// One line of the file; the last one of a key counts.
typedef struct {
  uint64_t key;      // of the music's file
  uint64_t chart;    // of the notes the offset is of
  float offset_ms;
  uint32_t meter, sure, check;
} Record;
_Static_assert(sizeof(Record) == 32, "the file's records");

typedef struct {
  char path[256];
  float offset_ms;
} Found;

typedef struct {
  char path[256];
  OtpvSongEntry song;
} Ask;

static const MeasureSource* s_source;
static char s_store_path[256];
static pthread_t s_thread;
static int s_running;

// The game's own.
static Ask s_asked[MEASURE_ASKS];
static int s_asked_count, s_unsent;
static Found s_known[KEPT];
static unsigned s_known_turn;

// Between the two, held for a copy at most.
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_wake;
static Ask s_todo[MEASURE_ASKS];
static int s_todo_count, s_quit;
static unsigned s_asks_turn;             // changes with what is asked for
static Found s_found[KEPT];
static int s_found_next;
static unsigned s_found_turn;
static int s_given_up;                   // what is measured now is not wanted any more

// The thread's own.
static Record* s_records;
static int s_record_count, s_record_room;

// ---------------------------------------------------------------- what is kept
static uint64_t hash_of(uint64_t h, const void* data, size_t n) {  // FNV-1a
  const uint8_t* p = (const uint8_t*)data;
  for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x100000001B3ull;
  return h;
}
#define HASH_FROM 0xCBF29CE484222325ull

static uint32_t check_of(const Record* r) {
  Record plain = *r;
  plain.check = 0;
  const uint64_t h = hash_of(HASH_FROM, &plain, sizeof plain);
  return (uint32_t)(h ^ h >> 32);
}

// A song of the server's is named by its content's hash. One of the device is taken for the same as long as its name,
// size and time are; 0: there is no such file.
static uint64_t key_of(const char* path) {
  const char* name = strrchr(path, '/');
  name = name ? name + 1 : path;
  if (strspn(name, "0123456789abcdef") == 64 && (name[64] == '.' || !name[64])) return hash_of(HASH_FROM, name, 64);
  struct stat file;
  if (stat(path, &file)) return 0;
  const int64_t about[2] = {(int64_t)file.st_size, (int64_t)file.st_mtime};
  return hash_of(hash_of(HASH_FROM, path, strlen(path)), about, sizeof about);
}

static int record_add(const Record* r) {
  if (s_record_count == s_record_room) {
    const int room = s_record_room ? 2 * s_record_room : 256;
    Record* more = (Record*)realloc(s_records, (size_t)room * sizeof *more);
    if (!more) return 0;
    s_records = more;
    s_record_room = room;
  }
  s_records[s_record_count++] = *r;
  return 1;
}

static void store_read(void) {
  FILE* f = fopen(s_store_path, "rb");
  if (!f) return;
  Record r;
  long whole = 0;
  while (fread(&r, sizeof r, 1, f) == 1) {
    ++whole;
    if (r.check == check_of(&r) && r.meter == OFFSET_METER) record_add(&r);
  }
  fseek(f, 0, SEEK_END);
  const int torn = ftell(f) != whole * (long)sizeof r;
  fclose(f);
  if (!torn && s_record_count <= STORE_MOST) return;
  if (s_record_count > STORE_MOST) {
    memmove(s_records, s_records + s_record_count - STORE_MOST / 2, STORE_MOST / 2 * sizeof *s_records);
    s_record_count = STORE_MOST / 2;
  }
  char next[sizeof s_store_path + 4];
  snprintf(next, sizeof next, "%s.tmp", s_store_path);
  f = fopen(next, "wb");
  if (!f) return;
  const int written = fwrite(s_records, sizeof *s_records, (size_t)s_record_count, f) == (size_t)s_record_count;
  if (fclose(f) || !written) return;
  remove(s_store_path);  // the console's rename does not replace
  rename(next, s_store_path);
}

static void store_add(Record r) {
  r.meter = OFFSET_METER;
  r.check = check_of(&r);
  record_add(&r);
  FILE* f = fopen(s_store_path, "ab");
  if (!f) return;
  fwrite(&r, sizeof r, 1, f);
  fclose(f);
}

// The last of this music with this chart.
static const Record* store_find(uint64_t key, uint64_t chart) {
  for (int i = s_record_count - 1; i >= 0; --i)
    if (s_records[i].key == key && s_records[i].chart == chart) return &s_records[i];
  return NULL;
}

// ---------------------------------------------------------------- the thread
static int given_up(void) { return __atomic_load_n(&s_given_up, __ATOMIC_ACQUIRE); }

static void tell(const Found* found) {
  pthread_mutex_lock(&s_lock);
  int at = -1;
  for (int i = 0; i < KEPT; ++i)
    if (!strcmp(s_found[i].path, found->path)) at = i;
  if (at < 0) at = s_found_next++ % KEPT;
  s_found[at] = *found;
  __atomic_add_fetch(&s_found_turn, 1, __ATOMIC_RELEASE);
  pthread_mutex_unlock(&s_lock);
}

static int64_t now_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

// Reads the whole file once, and says nothing if it is given up.
static void measure(const Ask* a, Found* found, uint64_t key, double* times, int notes, uint64_t chart) {
  int rate = 0, channels = 0;
  const uint64_t ran = s_source->spent_us();
  const int64_t began = now_ms();
  void* stream = s_source->open(a->path, &rate, &channels);
  if (!stream) {
    s_source->log("not measured, it does not decode: %s", a->path);
    tell(found);
    return;
  }
  OnsetBuilder* onsets = notes ? onsets_begin(rate, channels) : NULL;
  const int16_t* samples;
  long long frames = 0;
  int n;
  while (onsets && !given_up() && (n = s_source->read(stream, &samples)) > 0) {
    onsets_add(onsets, samples, n);
    frames += n;
  }
  s_source->close(stream);
  OnsetEnvelope envelope = {0};
  const int heard = onsets ? onsets_end(onsets, &envelope) : 0;
  if (given_up()) {
    free(envelope.values);
    return;
  }
  Record r = {.key = key, .chart = chart};
  if (heard) {
    OffsetResult result;
    char told[320];
    offset_measure(&envelope, times, notes, &result);
    offset_told(&result, told, sizeof told);
    r.offset_ms = found->offset_ms = offset_correction(&result);
    r.sure = (uint32_t)result.confidence;
    s_source->log("AutoOffset %s: %s%s", a->song.title, told, found->offset_ms != 0 ? " (applied)" : "");
  }
  free(envelope.values);
  store_add(r);
  tell(found);
  const char* name = strrchr(a->path, '/');
  s_source->log("the onsets of %.40s: %d s of music in %d ms, %d of them on a core", name ? name + 1 : a->path, (int)(frames / rate),
                (int)(now_ms() - began), (int)((s_source->spent_us() - ran) / 1000));
}

static void answer(const Ask* a) {
  Found found;
  memset(&found, 0, sizeof found);
  snprintf(found.path, sizeof found.path, "%s", a->path);
  const uint64_t key = key_of(a->path);
  double* times = NULL;
  const int notes = songlib_note_times(&a->song, &times);
  const uint64_t chart = hash_of(HASH_FROM, times, (size_t)notes * sizeof *times);
  const Record* kept = key ? store_find(key, chart) : NULL;
  if (kept) {
    found.offset_ms = kept->offset_ms;
    s_source->log("AutoOffset %s: %+.1f ms, as measured before%s", a->song.title, found.offset_ms, found.offset_ms != 0 ? " (applied)" : "");
    tell(&found);
  } else {
    measure(a, &found, key, times, notes, chart);
  }
  free(times);
}

static void* measure_main(void* unused) {
  (void)unused;
  thread_be(PRIORITY_MEASURE, CORE_HELPERS);
  static Ask now;
  int done = 0, stored = 0;
  unsigned turn = 0;
  for (;;) {
    pthread_mutex_lock(&s_lock);
    while (!s_quit && s_asks_turn == turn && done >= s_todo_count) sync_wait(&s_wake, &s_lock);
    const int quit = s_quit;
    if (s_asks_turn != turn) done = 0;
    turn = s_asks_turn;
    const int more = !quit && done < s_todo_count;
    if (more) now = s_todo[done];
    __atomic_store_n(&s_given_up, 0, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&s_lock);
    if (quit) break;
    if (more) {
      if (!stored++) store_read();
      answer(&now);
    }
    ++done;
  }
  free(s_records);
  s_records = NULL;
  s_record_count = s_record_room = 0;
  return NULL;
}

// ---------------------------------------------------------------- the game's side
void song_measure_start(const char* store_path, const MeasureSource* source) {
  if (s_running) return;
  s_source = source;
  snprintf(s_store_path, sizeof s_store_path, "%s", store_path);
  s_quit = 0;
  if (!sync_make(&s_lock, &s_wake)) return;
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 512 * 1024);
  s_running = !pthread_create(&s_thread, &attr, measure_main, NULL);
  pthread_attr_destroy(&attr);
  if (!s_running) pthread_cond_destroy(&s_wake);
}

void song_measure_stop(void) {
  if (!s_running) return;
  pthread_mutex_lock(&s_lock);
  s_quit = 1;
  __atomic_store_n(&s_given_up, 1, __ATOMIC_RELEASE);
  pthread_cond_signal(&s_wake);
  pthread_mutex_unlock(&s_lock);
  pthread_join(s_thread, NULL);
  pthread_cond_destroy(&s_wake);
  s_running = s_unsent = s_todo_count = s_asked_count = 0;
  memset(s_known, 0, sizeof s_known);
  memset(s_found, 0, sizeof s_found);
}

static int same(const Ask* a, const Ask* b) {
  return !strcmp(a->path, b->path) && !strcmp(a->song.tja_path, b->song.tja_path) && a->song.builtin_idx == b->song.builtin_idx;
}

void song_measure_ask(const MeasureAsk* asks, int count) {
  if (!s_running) return;
  s_asked_count = 0;
  for (int i = 0; i < count && s_asked_count < MEASURE_ASKS; ++i) {
    if (!asks[i].path || !asks[i].path[0]) continue;
    Ask* a = &s_asked[s_asked_count++];
    snprintf(a->path, sizeof a->path, "%s", asks[i].path);
    a->song = *asks[i].song;
  }
  s_unsent = 1;
  song_measure_frame();
}

void song_measure_frame(void) {
  if (!s_running) return;
  if (!s_unsent && s_known_turn == __atomic_load_n(&s_found_turn, __ATOMIC_ACQUIRE)) return;
  if (pthread_mutex_trylock(&s_lock)) return;  // the next frame's then
  if (s_unsent) {
    // The one that is measured now goes on if it is asked for first again.
    const int goes_on = s_asked_count && s_todo_count == 1 && same(&s_asked[0], &s_todo[0]);
    memcpy(s_todo, s_asked, sizeof s_todo);
    s_todo_count = s_asked_count;
    if (!goes_on) {
      ++s_asks_turn;
      __atomic_store_n(&s_given_up, 1, __ATOMIC_RELEASE);
    }
    s_unsent = 0;
    pthread_cond_signal(&s_wake);
  }
  memcpy(s_known, s_found, sizeof s_known);
  s_known_turn = __atomic_load_n(&s_found_turn, __ATOMIC_RELAXED);
  pthread_mutex_unlock(&s_lock);
}

static const Found* known(const char* path) {
  for (int i = 0; path && path[0] && i < KEPT; ++i)
    if (!strcmp(s_known[i].path, path)) return &s_known[i];
  return NULL;
}

int song_measure_offset(const char* path, float* ms) {
  const Found* f = known(path);
  *ms = f ? f->offset_ms : 0;
  return !s_running || !path || !path[0] || f;
}
