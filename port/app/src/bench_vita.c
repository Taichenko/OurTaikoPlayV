#include "bench_vita.h"

#ifdef OTPV_BENCH

#include <psp2/gxm.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <vita2d.h>

#include "audio.h"
#include "game_parts.h"
#include "ghost_select.h"
#include "gpu_heap.h"
#include "lang.h"
#include "room_gallery.h"
#include "second_demo.h"
#include "work.h"

static FILE* g_script;
static char g_dir[128], g_shot[64];
static char g_act[16], g_args[200];
static int g_wait, g_have, g_still;
static int g_in_ms;  // g_wait counts us of the game's time, not frames
static uint64_t g_frame_at;
static struct { int left, frames; float x, y, dx, dy; } g_drag;
static int g_gallery;

// How long the Cortex-A9 takes for the same loops is known from its cycle counts, so what they take
// here says how many times faster this CPU is.
static void measure_cpu(void) {
  enum { N = 2000000 };
  uint32_t a = 1, b = 3;
  uint64_t t0 = sceKernelGetProcessTimeWide();
  // eight dependent adds with a rotate (1 cycle each, 1 more for the shifted operand) and the loop's two
  for (int i = N / 8; i > 0; --i)
    __asm__ volatile("add %0, %0, %1, ror #3\n add %1, %1, %0, ror #5\n add %0, %0, %1, ror #3\n add %1, %1, %0, ror #5\n"
                     "add %0, %0, %1, ror #3\n add %1, %1, %0, ror #5\n add %0, %0, %1, ror #3\n add %1, %1, %0, ror #5\n"
                     : "+r"(a), "+r"(b));
  const int whole = (int)(sceKernelGetProcessTimeWide() - t0);
  float x = 1.0f, y = 1.0000001f;
  t0 = sceKernelGetProcessTimeWide();
  // eight dependent multiplies, 5 cycles each
  for (int i = N / 8; i > 0; --i)
    __asm__ volatile("vmul.f32 %0, %0, %1\n vmul.f32 %0, %0, %1\n vmul.f32 %0, %0, %1\n vmul.f32 %0, %0, %1\n"
                     "vmul.f32 %0, %0, %1\n vmul.f32 %0, %0, %1\n vmul.f32 %0, %0, %1\n vmul.f32 %0, %0, %1\n"
                     : "+t"(x) : "t"(y));
  const int real = (int)(sceKernelGetProcessTimeWide() - t0);
  const int whole_vita = (int)(N * 2.0 / 444), real_vita = (int)(N * 5.0 / 444);
  sceClibPrintf("OTPV_BENCH cpu: whole %d us (Vita %d), real %d us (Vita %d), x100 faster: %d %d [%u %d]\n", whole, whole_vita,
                real, real_vita, whole_vita * 100 / (whole + 1), real_vita * 100 / (real + 1), a + b, (int)x);
}

static void next_line(void) {
  char line[256];
  g_have = 0;
  while (g_script && fgets(line, sizeof line, g_script)) {
    int at = 0;
    g_args[0] = 0;
    if (sscanf(line, "%d%n", &g_wait, &at) < 1) continue;
    g_in_ms = !strncmp(line + at, "ms ", 3);
    if (g_in_ms) { g_wait *= 1000; at += 2; }
    if (sscanf(line + at, "%15s %199[^\r\n]", g_act, g_args) < 1) continue;
    g_have = 1;
    return;
  }
}

void bench_start(const char* data_dir) {
  char path[160];
  snprintf(g_dir, sizeof g_dir, "%s/bench", data_dir);
  sceIoMkdir(g_dir, 0777);
  snprintf(path, sizeof path, "%s/bench.txt", data_dir);
  g_script = fopen(path, "r");
  for (int i = 0; i < 3; ++i) measure_cpu();
  sceClibPrintf("OTPV_BENCH clock %lld\n", (long long)time(NULL));
  next_line();
}

static uint32_t buttons(const char* names) {
  static const struct { const char* name; uint32_t bit; } ALL[] = {
      {"left", OTPV_BTN_LEFT}, {"right", OTPV_BTN_RIGHT}, {"up", OTPV_BTN_UP}, {"down", OTPV_BTN_DOWN},
      {"circle", OTPV_BTN_CIRCLE}, {"cross", OTPV_BTN_CROSS}, {"square", OTPV_BTN_SQUARE}, {"triangle", OTPV_BTN_TRI},
      {"l", OTPV_BTN_L}, {"r", OTPV_BTN_R}, {"start", OTPV_BTN_START}, {"select", OTPV_BTN_SELECT},
      {"ls-left", OTPV_BTN_LS_LEFT}, {"ls-right", OTPV_BTN_LS_RIGHT}, {"ls-up", OTPV_BTN_LS_UP}, {"ls-down", OTPV_BTN_LS_DOWN},
      {"rs-left", OTPV_BTN_RS_LEFT}, {"rs-right", OTPV_BTN_RS_RIGHT}, {"rs-up", OTPV_BTN_RS_UP}, {"rs-down", OTPV_BTN_RS_DOWN}};
  char copy[200];
  uint32_t out = 0;
  snprintf(copy, sizeof copy, "%s", names);
  for (char* name = strtok(copy, " "); name; name = strtok(NULL, " "))
    for (int i = 0; i < (int)(sizeof ALL / sizeof *ALL); ++i)
      if (!strcmp(name, ALL[i].name)) out |= ALL[i].bit;
  return out;
}

// Asked from the panel's thread: on a beat of its own, down for half of it.
static struct { int x, y, times, every_us; uint64_t from; } g_finger;
static struct { int x, y, dx, dy, us, stays_us, id; uint64_t from; } g_slide;
static volatile int g_fingers;  // the script's lines so far
int bench_finger(int* x, int* y) {
  if (!g_fingers) return 0;
  if (g_slide.us) {
    const uint64_t gone = sceKernelGetProcessTimeWide() - g_slide.from, us = (uint64_t)g_slide.us;
    if (gone >= us + (uint64_t)g_slide.stays_us) return 0;
    const float part = gone < us ? (float)gone / (float)us : 1;
    *x = g_slide.x + (int)((float)g_slide.dx * part);
    *y = g_slide.y + (int)((float)g_slide.dy * part);
    return 200 + g_slide.id;
  }
  const uint64_t us = sceKernelGetProcessTimeWide() - g_finger.from;
  const int turn = (int)(us / (uint64_t)g_finger.every_us);
  if (turn >= g_finger.times || us % (uint64_t)g_finger.every_us > (uint64_t)g_finger.every_us / 2) return 0;
  *x = g_finger.x;
  *y = g_finger.y;
  return 1 + turn % 100;
}

int bench_still(void) { return g_still > 0 && g_still--; }

int bench_draw(void) {
  static int whole;
  if (!g_gallery) return 0;
  const int ready = room_parts_ready();
  if (ready != whole) sceClibPrintf("OTPV_BENCH gallery: the pictures are %s\n", ready ? "there" : "on their way");
  whole = ready;
  room_gallery_draw();
  return 1;
}

// Several threads that open, read and close files at once, as those that read pictures, charts and lists ahead do.
#define FILERS 4
static struct { pthread_t thread; char path[160], text[8]; FILE* volatile has; int turns, twice, wrong; } g_filers[FILERS];
static void* open_and_close(void* arg) {
  const int me = (int)(intptr_t)arg;
  for (int turn = 0; turn < g_filers[me].turns; ++turn) {
    FILE* const f = turn % 8 ? fmemopen(g_filers[me].text, 5, "r") : fopen(g_filers[me].path, "r");
    if (!f) { ++g_filers[me].wrong; continue; }
    __atomic_store_n(&g_filers[me].has, f, __ATOMIC_SEQ_CST);
    for (int i = 0; i < FILERS; ++i) g_filers[me].twice += i != me && __atomic_load_n(&g_filers[i].has, __ATOMIC_SEQ_CST) == f;
    char read[8] = "";
    g_filers[me].wrong += fread(read, 1, 5, f) != 5 || read[0] != g_filers[me].text[0];
    __atomic_store_n(&g_filers[me].has, NULL, __ATOMIC_SEQ_CST);
    fclose(f);
  }
  return NULL;
}
static void bench_files(int turns) {
  for (int i = 0; i < FILERS; ++i) {
    snprintf(g_filers[i].path, sizeof g_filers[i].path, "%s/filer%d", g_dir, i);
    snprintf(g_filers[i].text, sizeof g_filers[i].text, "%dfile", i);
    FILE* const f = fopen(g_filers[i].path, "w");
    if (f) fputs(g_filers[i].text, f), fclose(f);
    g_filers[i].turns = turns, g_filers[i].twice = g_filers[i].wrong = 0;
  }
  int twice = 0, wrong = 0;
  for (int i = 0; i < FILERS; ++i) pthread_create(&g_filers[i].thread, NULL, open_and_close, (void*)(intptr_t)i);
  for (int i = 0; i < FILERS; ++i) pthread_join(g_filers[i].thread, NULL), twice += g_filers[i].twice, wrong += g_filers[i].wrong;
  for (int i = 0; i < FILERS; ++i) remove(g_filers[i].path);
  sceClibPrintf("OTPV_BENCH files: %d threads, %d files each: %d were another's too, %d read wrong\n", FILERS, turns, twice, wrong);
}

static uint32_t follow(OtpvGame* g, uint32_t* held) {
  const uint64_t now = sceKernelGetProcessTimeWide();
  const int passed = g_frame_at && now - g_frame_at < 50000 ? (int)(now - g_frame_at) : 50000;  // as main_vita.c's dt
  g_frame_at = now;
  if (g_drag.left) {
    g_drag.x += g_drag.dx;
    g_drag.y += g_drag.dy;
    const int last = --g_drag.left == 0;
    game_pointer(g, last ? OTPV_POINTER_UP : OTPV_POINTER_MOVE, (int)g_drag.x, (int)g_drag.y);
    return 0;
  }
  if (!g_have) return 0;
  if (!strcmp(g_act, "until")) {
    int screen = 0, most = 0;
    sscanf(g_args, "%d %d", &screen, &most);
    if (((int)g->screen != screen || g->cover) && ++g_wait < most) return 0;
    if (g_wait >= most) {
      sceClibPrintf("OTPV_BENCH gave up waiting for screen %d\n", screen);
      sceKernelExitProcess(0);
    }
    next_line();
    return 0;
  }
  if (!strcmp(g_act, "song")) {
    int ms = 0;
    sscanf(g_args, "%d", &ms);
    if (g->screen == OTPV_SCREEN_PLAY && (!g->song_running || g->song_ms < ms)) return 0;
    next_line();
    return 0;
  }
  if (!strcmp(g_act, "partner")) {  // until there is one in the remote room, or with "none" no more
    if (bench_partner() == !strcmp(g_args, "none")) return 0;
    next_line();
    return 0;
  }
  if ((g_wait -= g_in_ms ? passed : 1) > 0) return 0;
  uint32_t down = 0;
  if (!strcmp(g_act, "press")) {
    down = buttons(g_args);
    *held |= down;
  } else if (!strcmp(g_act, "touch") && g_gallery) {
    int x = 0, y = 0;
    sscanf(g_args, "%d %d", &x, &y);
    room_gallery_tap(x, y);
  } else if (!strcmp(g_act, "gallery")) {
    int page = 0, state = 0;
    char lang[8] = "";
    g_gallery = sscanf(g_args, "%d %d %7s", &page, &state, lang) >= 1 && page >= 0 && page < GALLERY_PAGES;
    for (Lang l = LANG_EN; l < LANGUAGES; ++l)
      if (!strncmp(lang, (const char* const[]){"en", "ja", "zh"}[l], 2)) lang_set(l);
    if (g_gallery) room_gallery_open((GalleryPage)page, state);  // some of its texts are put together here
  } else if (!strcmp(g_act, "touch")) {
    float x = 0, y = 0, x2 = 0, y2 = 0;
    int frames = 1;
    if (sscanf(g_args, "%f %f %f %f %d", &x, &y, &x2, &y2, &frames) < 5) { x2 = x; y2 = y; frames = 1; }
    if (!game_touch_drum(g, (int)x, (int)y)) game_pointer(g, OTPV_POINTER_DOWN, (int)x, (int)y);
    g_drag.left = frames;
    g_drag.x = x;
    g_drag.y = y;
    g_drag.dx = (x2 - x) / (float)frames;
    g_drag.dy = (y2 - y) / (float)frames;
  } else if (!strcmp(g_act, "finger")) {
    g_fingers = g_slide.us = 0;
    if (sscanf(g_args, "%d %d %d %d", &g_finger.x, &g_finger.y, &g_finger.times, &g_finger.every_us) == 4) {
      g_finger.every_us *= 1000;
      g_finger.from = now;
      __sync_synchronize();
      g_fingers = 1;
    }
  } else if (!strcmp(g_act, "slide")) {
    int x2, y2;
    g_fingers = 0;
    if (sscanf(g_args, "%d %d %d %d %d %d", &g_slide.x, &g_slide.y, &x2, &y2, &g_slide.us, &g_slide.stays_us) == 6) {
      g_slide.dx = x2 - g_slide.x;
      g_slide.dy = y2 - g_slide.y;
      g_slide.us *= 1000;
      g_slide.stays_us *= 1000;
      g_slide.id = !g_slide.id;
      g_slide.from = now;
      __sync_synchronize();
      g_fingers = 1;
    }
  } else if (!strcmp(g_act, "where")) {
    const OtpvSeat* const seat = &g->seats[0];
    sceClibPrintf("OTPV_BENCH practice %d: start %d us, begun at %d us, lane %d us, music %d us, speed %d, measure %d, %s%s, counted %d/%d/%d\n", g->practice_mode,
                  (int)(g->practice.at.target * 1000), (int)(g->practice.start_ms * 1000), (int)(g->song_ms * 1000),
                  (int)((audio_song_time_ms() - game_audio_offset_ms(g) * g->song_rate) * 1000), g->practice.at.speed, g->practice.at.measure + 1,
                  g->paused ? "paused" : "playing", g->practice.dragging ? ", dragged" : "", seat->good, seat->ok, seat->bad);
  } else if (!strcmp(g_act, "shot")) {
    snprintf(g_shot, sizeof g_shot, "%.60s", g_args);
    sceClibPrintf("OTPV_BENCH at sel_ms=%d closing_us=%d opening_us=%d %s\n", (int)g->sel_ms, (int)(g->loading_timer * 1e6f),
                  g->intro_curtain ? (int)(g->intro_curtain_t * 1e6f) : -1, g_shot);
  } else if (!strcmp(g_act, "stall")) {
    sceKernelDelayThread((SceUInt)atoi(g_args) * 1000);
  } else if (!strcmp(g_act, "still")) {
    g_still = atoi(g_args);
  } else if (!strcmp(g_act, "ask") && g->screen == OTPV_SCREEN_RESULT) {
    rating_open(&g->rating, g->songs[g->sel_song].title);
    g->rating_at = g->res_ms;
  } else if (!strcmp(g_act, "ghost")) {  // with two scores: back from a battle
    GhostOutcome o = {.title = "Bench", .player_name = "Player", .ghost_name = "Ghost",
                      .player = {0, 301, 18, 2, 251, 24, 1, 3, 9}, .ghost = {0, 311, 10, 0, 321, 31, 2, 3, 9}};
    if (sscanf(g_args, "%d %d", &o.player.score, &o.ghost.score) == 2) ghost_select_show(&o);
    switch_scene(g, OTPV_SCREEN_GHOST_SELECT);
  } else if (!strcmp(g_act, "second")) {  // "ghost" or "partner" for the next song, and "below" for the player's own lane
    second_demo(g, strstr(g_args, "partner") ? SECOND_REMOTE : SECOND_GHOST, strstr(g_args, "below") != NULL, -1);
  } else if (!strcmp(g_act, "battle")) {  // on the ghost screen, with a made-up record of the first song
    sceClibPrintf("OTPV_BENCH battle %d\n", battle_demo(g));
  } else if (!strcmp(g_act, "note")) {
    sceClibPrintf("OTPV_BENCH %s\n", g_args);
  } else if (!strcmp(g_act, "files")) {
    bench_files(atoi(g_args));
  } else if (!strcmp(g_act, "line")) {
    bench_line(g_args);
  } else if (!strcmp(g_act, "room")) {
    bench_room(g_args);
  } else if (!strcmp(g_act, "duel")) {
    bench_duel(g_args);
  } else if (!strcmp(g_act, "duo")) {
    bench_duo(g, g_args);
  } else if (!strcmp(g_act, "plate")) {
    bench_plate(g, g_args);
  } else if (!strcmp(g_act, "remote")) {
    bench_remote(g_args);
  } else if (!strcmp(g_act, "rooms")) {
    bench_rooms(g_args);
    if (!strstr(g_args, "board")) game_open_room(g);
  } else if (!strcmp(g_act, "quit")) {
    sceKernelExitProcess(0);
  }
  next_line();
  return down;
}

uint32_t bench_input(OtpvGame* g, uint32_t* held) {
  const uint32_t down = follow(g, held) | bench_remote_frame(g);
  if (!g_gallery) return down;
  room_gallery_update(1.0f / 60, down);
  return 0;
}

static struct { int n, us; } g_spent[BENCH_KINDS];

uint64_t bench_us(void) { return sceKernelGetProcessTimeWide(); }

void bench_spent(int what, uint64_t since) {
  ++g_spent[what].n;
  g_spent[what].us += (int)(bench_us() - since);
}

int bench_count(int what) { return g_spent[what].n; }

// The most there was at the end of any frame of a screen: what the log says every other second may miss it.
static void most_textures(int screen) {
  static int of = -1;
  static uint32_t most;
  if (screen != of) {
    if (of >= 0) sceClibPrintf("OTPV_BENCH screen %d had %d KB of textures at most\n", of, (int)(most / 1024));
    of = screen;
    most = 0;
  }
  const uint32_t now = gpu_heap_used();
  if (now > most) most = now;
}

void bench_slow(int screen, int phase, int update_us, int don_us, int render_us) {
  most_textures(screen);
  if (update_us + don_us + render_us > 8000)
    sceClibPrintf("OTPV_SLOW screen=%d phase=%d update_us=%d don_us=%d render_us=%d glyphs=%d/%d pictures=%d/%d textures=%d/%d\n",
                  screen, phase, update_us, don_us, render_us, g_spent[0].n, g_spent[0].us, g_spent[1].n, g_spent[1].us,
                  g_spent[2].n, g_spent[2].us);
  // What does not depend on whose CPU it is, or on how often it has run this before.
  size_t bytes = 0;
  for (int i = 0; i < WORK_KINDS; ++i) bytes += work_bytes(i);
  if (bytes > 65536 || update_us + don_us + render_us > 5000)
    sceClibPrintf("OTPV_WORK screen=%d us=%d/%d/%d files=%d/%u decode=%d/%u textures=%d/%u glyphs=%d/%u | %s\n", screen, update_us, don_us, render_us,
                  work_count(WORK_FILES), (unsigned)work_bytes(WORK_FILES), work_count(WORK_DECODE), (unsigned)work_bytes(WORK_DECODE),
                  work_count(WORK_TEXTURES), (unsigned)work_bytes(WORK_TEXTURES), work_count(WORK_GLYPHS), (unsigned)work_bytes(WORK_GLYPHS), work_told());
  memset(g_spent, 0, sizeof g_spent);
}

// The frame just drawn, as a 32-bit BMP.
void bench_frame_done(void) {
  if (!g_shot[0]) return;
  char path[220];
  snprintf(path, sizeof path, "%s/%s.bmp", g_dir, g_shot);
  sceClibPrintf("OTPV_BENCH shot %s\n", g_shot);
  g_shot[0] = 0;
  vita2d_wait_rendering_done();
  uint8_t header[54] = {'B', 'M'};
  const uint32_t size = 960 * 544 * 4, all = size + 54, at = 54, info = 40, w = 960;
  const int32_t h = -544;
  const uint16_t planes = 1, bits = 32;
  memcpy(header + 2, &all, 4);
  memcpy(header + 10, &at, 4);
  memcpy(header + 14, &info, 4);
  memcpy(header + 18, &w, 4);
  memcpy(header + 22, &h, 4);
  memcpy(header + 26, &planes, 2);
  memcpy(header + 28, &bits, 2);
  uint8_t* copy = (uint8_t*)malloc(size);
  FILE* f = copy ? fopen(path, "wb") : NULL;
  if (f) {
    memcpy(copy, vita2d_get_current_fb(), size);  // BMP keeps blue first
    for (uint32_t i = 0; i < size; i += 4) { const uint8_t r = copy[i]; copy[i] = copy[i + 2]; copy[i + 2] = r; }
    fwrite(header, 1, sizeof header, f);
    fwrite(copy, 1, size, f);
    fclose(f);
  }
  free(copy);
}

#endif  // OTPV_BENCH
