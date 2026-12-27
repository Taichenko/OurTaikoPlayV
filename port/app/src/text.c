#include "text.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bench_vita.h"
#ifdef OTPV_BENCH
#include <psp2/kernel/clib.h>
#endif
#include "gfx.h"
#include "threads_vita.h"
#include "ui_font.h"
#include "work.h"

// TextMesh Pro's mobile SDF shader with the UI faces' materials (UiFonts/*SDF Outline.mat): both the
// letter's edge and the outline's are 1 / 0.7071 pixels soft, of which two at 1920x1080 make one here:
// seen through that one, an edge is about a pixel soft. White on black, for the colour is a tint.
#define OUTLINE_EM 0.125f

// ---------------------------------------------------------------- characters
static uint32_t next_char(const char** at) {
  const uint8_t* p = (const uint8_t*)*at;
  uint32_t c = *p++;
  if (c >= 0xC0) {
    c &= c < 0xE0 ? 0x1F : c < 0xF0 ? 0x0F : 0x07;
    while ((*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 0x3Fu);
  }
  *at = (const char*)p;
  return c;
}

static float advance(int face, uint32_t c) {
  static struct { uint32_t key; float em; } known[2048];
  const uint32_t key = c | (uint32_t)(face + 1) << 24;
  const unsigned at = (key * 2654435761u) >> 21;
  if (known[at].key != key) {
    known[at].key = key;
    known[at].em = gfx_glyph_advance(face, c);
  }
  return known[at].em;
}

// ---------------------------------------------------------------- their pictures
#define SHEET 1024
#define PICTURES 4096  // a power of two
enum { NOWHERE, HERE };
typedef struct {
  uint32_t c, how;     // the character; face, size, place in its pixel, outline. `how` 0: free
  int16_t x, y, w, h;  // in its sheet; w 0: a blank
  int16_t left, top;   // from the origin's pixel
  uint8_t state, sheet, asked;  // `asked`: the thread is making it
} Picture;
static Picture g_pictures[PICTURES];
// Two sheets. The older one goes when the newer is full; what is still in use moves over before that.
static GfxTexture* g_sheets[2];
static int g_sheet, g_count, g_x, g_y, g_row, g_full;

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

static uint32_t value_of(float light) {
  const float v = light <= 0.0031308f ? light * 12.92f : 1.055f * powf(light, 1 / 2.4f) - 0.055f;
  return (uint32_t)(v * 255 + 0.5f);
}

static float light_of(uint32_t value) {
  const float v = (float)value / 255;
  return v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
}

// The colours of texts that are not one colour with black about it (text_look), by their number.
typedef struct { uint32_t inside, edge; float width; } Look;
#define LOOKS 512
static Look g_looks[LOOKS];
static int g_look_count = 1;  // 0: the UI's

int text_look(uint32_t inside, uint32_t edge, float width) {
  width = floorf(width * 16 + 0.5f) / 16;
  for (int i = 1; i < g_look_count; ++i)
    if (g_looks[i].inside == inside && g_looks[i].edge == edge && g_looks[i].width == width) return i;
  if (g_look_count == LOOKS) return LOOKS - 1;
  g_looks[g_look_count] = (Look){inside, edge, width};
  return g_look_count++;
}

// A pixel of the letter for `own` of it, the rest its edge's.
static uint32_t blend(const Look* look, float own) {
  const float in = (float)(look->inside >> 24) / 255 * own, about = (float)(look->edge >> 24) / 255 * (1 - own), a = in + about;
  uint32_t c = (uint32_t)(a * 255 + 0.5f) << 24;
  if (a <= 0) return 0;
  for (int k = 0; k < 24; k += 8)
    c |= value_of(clamp01((light_of(look->inside >> k & 255) * in + light_of(look->edge >> k & 255) * about) / a)) << k;
  return c;
}

// The glyph's picture, `m` pixels wider all round. `look` NULL: the UI's.
static uint32_t* paint(const GfxGlyph* g, float outline, int outlined, const Look* look, int m) {
  const int bw = g->w + 2 * m, bh = g->h + 2 * m, side = 2 * m + 1;
  uint32_t* out = (uint32_t*)malloc((size_t)(bw * bh) * 4);
  float* far = (float*)malloc((size_t)(bw * bh + side * side) * sizeof *far);  // pixels outside the glyph's edge
  uint8_t* cover = (uint8_t*)calloc((size_t)(bw * bh), 1);  // the glyph's with the room about it
  if (!out || !far || !cover) {
    free(out);
    free(far);
    free(cover);
    return NULL;
  }
  for (int y = 0; y < g->h; ++y) memcpy(&cover[(y + m) * bw + m], &g->cover[y * g->w], (size_t)g->w);
  float* reach = far + bw * bh;  // from one pixel to those about it
  for (int i = 0; i < side * side; ++i) reach[i] = sqrtf((float)((i % side - m) * (i % side - m) + (i / side - m) * (i / side - m)));
  for (int i = 0; i < bw * bh; ++i) far[i] = 1e9f;
  for (int y = 0; y < g->h; ++y)
    for (int x = 0; x < g->w; ++x) {
      const uint8_t* const here = &cover[(y + m) * bw + x + m];
      if (!*here) continue;
      const float c = (float)*here / 255.0f;
      float* own = &far[(y + m) * bw + x + m];
      if (c < 1) {
        *own = 0.5f - c;
      } else {
        float in = 2;
        int bare = 0;  // clear pixels about it; with none, one of the partly covered is nearer to any
        for (int k = 0; k < 9; ++k) {
          const float n = (float)here[(k / 3 - 1) * bw + k % 3 - 1] / 255.0f;
          bare |= n <= 0;
          if (n < 1) in = fminf(in, (k & 1 ? 1.0f : 1.41421356f) + n - 0.5f);
        }
        *own = -in;
        if (!bare) continue;
      }
      for (int j = 0; j < side; ++j) {
        float* const at = &far[(y + j) * bw + x];
        const uint8_t* const over = &cover[(y + j) * bw + x];
        for (int i = 0; i < side; ++i) {
          if (over[i]) continue;
          const float d = reach[j * side + i] + 0.5f - c;
          if (d < at[i]) at[i] = d;
        }
      }
    }
  free(cover);
  const uint32_t inside = look ? blend(look, 1) : 0, edge = look ? blend(look, 0) : 0;
  for (int i = 0; i < bw * bh; ++i) {
    const float own = clamp01(0.5f - far[i]), all = outlined ? clamp01(0.5f + outline - far[i]) : own;
    if (look) {
      const uint32_t c = own <= 0 ? edge : own >= 1 ? inside : blend(look, own);
      out[i] = (c & 0xFFFFFFu) | (uint32_t)((float)(c >> 24) * all + 0.5f) << 24;
      continue;
    }
    out[i] = outlined ? (own <= 0 ? 0 : own >= 1 ? 255 : value_of(own)) * 0x010101u : 0xFFFFFFu;
    out[i] |= (uint32_t)(all * 255 + 0.5f) << 24;
  }
  free(far);
  return out;
}

// `size` in 1/16 pixels to the em; `fx`, `fy` in quarters. A look's number goes where they leave room.
#define LOOK_BITS(look) (((uint32_t)(look) & 15) << 20 | ((uint32_t)(look) >> 4) << 26)
#define LOOK_OF(how) ((int)((how) >> 20 & 15) | (int)((how) >> 26 & 31) << 4)
static uint32_t how_of(int face, int size, int fx, int fy, int outlined) {
  return 1u << 31 | (uint32_t)face << 24 | (uint32_t)size << 5 | (uint32_t)fx << 3 | (uint32_t)fy << 1 | (uint32_t)outlined;
}

// Where the picture is, or the free place for it.
static Picture* place_of(uint32_t c, uint32_t how) {
  unsigned at = ((c * 2654435761u) ^ (how * 2246822519u)) >> 20;
  while (g_pictures[at].how && (g_pictures[at].how != how || g_pictures[at].c != c)) at = (at + 1) % PICTURES;
  return &g_pictures[at];
}

typedef struct {
  uint32_t* rgba;  // NULL: a blank
  int w, h, left, top;
} Made;

// `reader`: 0 on the game's thread, 1 on the other. 0: that thread has to read the outline first.
static int make(int reader, uint32_t c, uint32_t how, Made* out) {
  const int outlined = how & 1, fy = how >> 1 & 3, fx = how >> 3 & 3, face = how >> 24 & 3, number = LOOK_OF(how);
  const Look* look = number ? &g_looks[number] : NULL;
  const float px = (float)(how >> 5 & 0x7FFF) / 16, outline = look ? look->width : outlined ? OUTLINE_EM * px : 0;
  GfxGlyph g;
  memset(out, 0, sizeof *out);
  const int read = gfx_glyph(reader, face, c, px, (float)fx / 4, (float)fy / 4, &g);
  if (read > 0 && g.cover) {
    const int m = (int)ceilf(outline + 1.5f);
    *out = (Made){paint(&g, outline, outlined || outline > 0, look, m), g.w + 2 * m, g.h + 2 * m, g.left - m, g.top - m};
  }
  free(g.cover);
  return read >= 0;
}

// The sheet holds anything where nothing has been written, and pictures are read half a pixel beyond their edges.
static void clear(int x, int y, int w, int h) {
  static const uint32_t none[SHEET];
  if (w > 0 && h > 0) gfx_texture_write(g_sheets[g_sheet], x, y, w, h, none);
}

// Puts it into the sheet; without room it is lost, and there is some from the next frame on.
static int put(Picture* to, uint32_t c, uint32_t how, const Made* made) {
  if (g_full || !g_sheets[g_sheet]) return 0;
  Picture p = {.c = c, .how = how, .state = HERE, .sheet = (uint8_t)g_sheet};
  if (made->rgba) {
    if (g_x + made->w + 2 > SHEET) {
      g_x = 0;
      g_y += g_row;
      g_row = 0;
    }
    if (g_y + made->h + 2 > SHEET || made->w + 2 > SHEET) {
      g_full = 1;
      return 0;
    }
    clear(g_x, g_y, made->w + 2, 1);
    clear(g_x, g_y + 1, 1, made->h);
    clear(g_x + made->w + 1, g_y + 1, 1, made->h);
    clear(g_x, g_y + made->h + 1, made->w + 2, 1);
    gfx_texture_write(g_sheets[g_sheet], g_x + 1, g_y + 1, made->w, made->h, made->rgba);
    p.x = (int16_t)(g_x + 1);
    p.y = (int16_t)(g_y + 1);
    p.w = (int16_t)made->w;
    p.h = (int16_t)made->h;
    p.left = (int16_t)made->left;
    p.top = (int16_t)made->top;
    g_x += made->w + 1;  // the next one's edge is this one's
    if (made->h + 1 > g_row) g_row = made->h + 1;
  }
  if (!to->how && ++g_count > PICTURES * 3 / 4) g_full = 1;
  *to = p;
  return 1;
}

// ---------------------------------------------------------------- made on a thread
enum { FREE, ASKED, MAKING, DONE };
#define JOBS 640
static struct { int state, later; unsigned turn; uint32_t c, how; Made made; } g_jobs[JOBS];  // `later`: nothing on the screen waits for it
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_wake = PTHREAD_COND_INITIALIZER;
static pthread_t g_thread;
static int g_threaded, g_stop;
static unsigned g_turn;

static void* make_all(void* arg) {
  (void)arg;
  thread_be(PRIORITY_GLYPHS, CORE_HELPERS);
  int face = 0;
  gfx_font_open(face++);
  pthread_mutex_lock(&g_lock);
  while (!g_stop) {
    int next = -1;
    for (int i = 0; i < JOBS; ++i) {
      if (g_jobs[i].state != ASKED) continue;
      if (next < 0 || g_jobs[i].later < g_jobs[next].later || (g_jobs[i].later == g_jobs[next].later && (int)(g_jobs[i].turn - g_jobs[next].turn) < 0)) next = i;
    }
    if (next < 0 && face < GFX_FONT_FACES) {
      pthread_mutex_unlock(&g_lock);
      gfx_font_open(face++);
      pthread_mutex_lock(&g_lock);
      continue;
    }
    if (next < 0) {
      sync_wait(&g_wake, &g_lock);
      continue;
    }
    const uint32_t c = g_jobs[next].c, how = g_jobs[next].how;
    g_jobs[next].state = MAKING;
    pthread_mutex_unlock(&g_lock);
    Made made;
    make(1, c, how, &made);
    pthread_mutex_lock(&g_lock);
    g_jobs[next].made = made;
    g_jobs[next].state = DONE;
  }
  pthread_mutex_unlock(&g_lock);
  return NULL;
}

void text_start_thread(void) {
  if (g_threaded) return;
  static int made;
  if (!made++) sync_make(&g_lock, &g_wake);
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 128 * 1024);
  g_stop = 0;
  g_threaded = pthread_create(&g_thread, &attr, make_all, NULL) == 0;
  if (g_threaded) gfx_font_no_card();
  pthread_attr_destroy(&attr);
}

int text_ready(int face) { return !g_threaded || gfx_font_ready(face); }

static int g_only_asked;
static int job_of(const Picture* p) {
  for (int i = 0; i < JOBS; ++i)
    if (g_jobs[i].state != FREE && g_jobs[i].c == p->c && g_jobs[i].how == p->how) return i;
  return -1;
}

static int ask(Picture* p, uint32_t c, uint32_t how) {
  if (p->how && p->asked) {
    if (g_only_asked) return 1;
    pthread_mutex_lock(&g_lock);
    const int job = job_of(p);
    if (job >= 0) g_jobs[job].later = 0;
    pthread_mutex_unlock(&g_lock);
    return 1;
  }
  if (!p->how && g_count >= PICTURES * 3 / 4) {  // the table must not fill up
    g_full = 1;
    return 0;
  }
  int free_one = -1;
  pthread_mutex_lock(&g_lock);
  for (int i = 0; i < JOBS && free_one < 0; ++i)
    if (g_jobs[i].state == FREE) free_one = i;
  for (int i = 0; i < JOBS && free_one < 0 && !g_only_asked; ++i) {  // in the place of one that can wait
    if (g_jobs[i].state != ASKED || !g_jobs[i].later) continue;
    place_of(g_jobs[i].c, g_jobs[i].how)->asked = 0;
    free_one = i;
  }
  if (free_one >= 0) {
    g_jobs[free_one].c = c;
    g_jobs[free_one].how = how;
    g_jobs[free_one].turn = g_turn++;
    g_jobs[free_one].later = g_only_asked;
    g_jobs[free_one].state = ASKED;
    pthread_cond_signal(&g_wake);
  }
  pthread_mutex_unlock(&g_lock);
  if (free_one < 0) return 0;
  if (!p->how) {
    *p = (Picture){.c = c, .how = how};
    ++g_count;
  }
  p->asked = 1;
  return 1;
}

// The game's thread makes one itself that it has asked for. 0: the other is about to be through with it.
static int take_back(Picture* p) {
  int mine = 1;
  pthread_mutex_lock(&g_lock);
  const int job = job_of(p);
  if (job >= 0 && g_jobs[job].state == ASKED) g_jobs[job].state = FREE;
  else if (job >= 0) mine = 0;
  pthread_mutex_unlock(&g_lock);
  if (mine) p->asked = 0;
  return mine;
}

static void take_made(void) {
  pthread_mutex_lock(&g_lock);
  for (int i = 0; i < JOBS; ++i) {
    if (g_jobs[i].state != DONE) continue;
    Picture* p = place_of(g_jobs[i].c, g_jobs[i].how);
    if (p->how) {
      p->asked = 0;
      if (p->state != HERE || p->sheet != g_sheet) put(p, g_jobs[i].c, g_jobs[i].how, &g_jobs[i].made);
    }
    free(g_jobs[i].made.rgba);
    g_jobs[i].state = FREE;
  }
  pthread_mutex_unlock(&g_lock);
}

// What a frame has spent on making pictures itself, and how much of it is all right (0: any), in microseconds.
static int g_spent, g_most;
void text_hurry(int most) { g_most = most; }

static int g_missing;
#if defined(OTPV_BENCH) || !defined(__vita__)
#define TELLS_MISSED
static char g_missed[600];
const char* text_missed(void) { return g_missed; }
#endif
int text_missing(void) {
  const int n = g_missing;
  g_missing = 0;
#ifdef TELLS_MISSED
  g_missed[0] = 0;
#endif
  return n;
}
static void missed(const char* utf8, int size) {
  ++g_missing;
#ifdef TELLS_MISSED
  const size_t n = strlen(g_missed);
  snprintf(g_missed + n, sizeof g_missed - n, " [%s] %d/16", utf8, size);
#else
  (void)utf8, (void)size;
#endif
}

static const Picture* picture(uint32_t c, uint32_t how) {
  Picture* p = place_of(c, how);
  if (p->state == HERE) {
    if (g_threaded && p->sheet != g_sheet) ask(p, c, how);
    return p;
  }
  if (g_full || !g_sheets[g_sheet]) return NULL;
  if (g_threaded && g_most && g_spent >= 2 * g_most) {
    ask(p, c, how);
    return NULL;
  }
  if (p->how && p->asked && !take_back(p)) return NULL;
#ifdef OTPV_BENCH
  const uint64_t since = bench_us();
#endif
  Made made;
  const int was = work_on(WORK_GLYPHS);
  const uint64_t begun = work_clock();
  if (!make(0, c, how, &made)) {
    g_spent += (int)(work_clock() - begun);  // it tried
    work_on(was);
    if (g_threaded) ask(p, c, how);
    return NULL;
  }
  const int there = put(p, c, how, &made);
  g_spent += (int)(work_clock() - begun);
  work_did(WORK_GLYPHS, (size_t)(made.w * made.h) * 4);
  work_on(was);
  free(made.rgba);
#ifdef OTPV_BENCH
  bench_spent(BENCH_GLYPH, since);
#endif
  return there ? p : NULL;
}

// Whether all of the text's pictures are there for its place in the pixel, or for a `whole` one; with `wanted`
// those that are not are asked for.
static int all_there(int face, int size, float at, float base, float px, float spacing, int outline, int whole, int wanted, const char* utf8) {
  int there = 1;
  while (*utf8) {
    const uint32_t c = next_char(&utf8);
    const float x = floorf(at * 4 + 0.5f) / 4;
    const uint32_t how = how_of(face, size, whole ? 0 : (int)((x - floorf(x)) * 4), whole ? 0 : (int)((base - floorf(base)) * 4), outline);
    Picture* p = place_of(c, how);
    if (p->state != HERE) {
      if (!wanted) return 0;
      ask(p, c, how);
      there = 0;
    } else if (wanted && g_threaded && p->sheet != g_sheet) {
      ask(p, c, how);  // it would go with the next sheet
    }
    at += advance(face, c) * px + spacing;
  }
  return there;
}

// ---------------------------------------------------------------- what stands still
// A text that is where it was a frame ago is made of pictures for its very place. One on the move is
// read bilinearly out of those for a whole pixel, and one that grows out of those of the next size of a
// row, so that neither needs new ones every frame.
#define SEEN 1024  // a power of two
static uint32_t g_seen[2][SEEN];
static int g_now;

static int was_there(uint32_t mark) {
  if (!mark) mark = 1;
  unsigned at = mark % SEEN;
  for (int n = 0; n < 16 && g_seen[g_now][at] && g_seen[g_now][at] != mark; ++n) at = (at + 1) % SEEN;
  g_seen[g_now][at] = mark;
  at = mark % SEEN;
  for (int n = 0; n < 16 && g_seen[!g_now][at]; ++n, at = (at + 1) % SEEN)
    if (g_seen[!g_now][at] == mark) return 1;
  return 0;
}

static int g_moving;
void text_moving(int how) { g_moving = how; }
void text_only_asked(int on) { g_only_asked = on && g_threaded; }

static uint32_t mix(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }

// The other sheet is started afresh, and the pictures in it are gone.
static void turn_over(void) {
  static Picture old[PICTURES];
  const int next = g_sheets[g_sheet] ? !g_sheet : g_sheet;
  gfx_texture_free(g_sheets[next]);
  g_sheets[next] = gfx_texture_create(NULL, SHEET, SHEET);
  memcpy(old, g_pictures, sizeof old);
  memset(g_pictures, 0, sizeof g_pictures);
  g_count = g_x = g_y = g_row = g_full = 0;
  g_sheet = next;
  for (int i = 0; i < PICTURES; ++i) {
    if (!old[i].how) continue;
    if (old[i].state == HERE && old[i].sheet == next) old[i].state = NOWHERE;
    if (old[i].state != HERE && !old[i].asked) continue;
    *place_of(old[i].c, old[i].how) = old[i];
    ++g_count;
  }
}

void text_frame(void) {
  g_now = !g_now;
  g_spent = 0;
  memset(g_seen[g_now], 0, sizeof g_seen[g_now]);
  if (!g_sheets[g_sheet] || g_full) turn_over();
  if (g_threaded) take_made();
}

void text_free(void) {
  if (g_threaded) {
    pthread_mutex_lock(&g_lock);
    g_stop = 1;
    pthread_cond_signal(&g_wake);
    pthread_mutex_unlock(&g_lock);
    pthread_join(g_thread, NULL);
    g_threaded = 0;
  }
  for (int i = 0; i < JOBS; ++i) {
    if (g_jobs[i].state == DONE) free(g_jobs[i].made.rgba);
    g_jobs[i].state = FREE;
  }
  for (int i = 0; i < 2; ++i) {
    gfx_texture_free(g_sheets[i]);
    g_sheets[i] = NULL;
  }
  memset(g_pictures, 0, sizeof g_pictures);
}

// ---------------------------------------------------------------- texts
float text_width_in(int face, float px, const char* utf8) {
  float em = 0;
  while (utf8 && *utf8) em += advance(face, next_char(&utf8));
  return em * px;
}

float text_width(float px, const char* utf8) { return utf8 && *utf8 ? text_width_in(ui_font_pick(utf8), px, utf8) : 0; }

// from the middle of the line to its baseline, in ems: (ascent + descent) / 2 of UiFonts/*SDF.asset
static const float MIDDLE[GFX_FONT_FACES] = {0.436f, 0.38f, 0.385f};
static const float HALF_CAPITAL[GFX_FONT_FACES] = {0.375f, 0.40625f, 0.3828125f};  // their m_CapLine / 2

static void draw_line(int face, float x, float base, float px, float spacing, uint32_t color, int outline, const char* utf8) {
  if (!utf8 || !*utf8 || px < 1 || !(color >> 24)) return;
  outline = !!outline;
  int size = (int)(px * 16 + 0.5f);
  if (size > 0x7FFF) return;
  uint32_t mark = mix(2166136261u, (uint32_t)(face * 2 + outline));
  for (const char* p = utf8; *p; ++p) mark = mix(mark, (uint8_t)*p);
  int known = was_there(mix(mark, 77)), sized = was_there(mix(mark = mix(mark, (uint32_t)size), 78));
  int placed = was_there(mix(mix(mark, (uint32_t)(int)floorf(x * 8 + 0.5f)), (uint32_t)(int)floorf(base * 8 + 0.5f)));
  if (g_moving) {
    known = 1;
    placed = 0;
    sized = g_moving == 1;
  }
  int still = !known || placed;
  // One that has been seen in another size, and whose characters for this one were asked for, does not grow.
  if (known && !sized && !g_moving && g_threaded && all_there(face, size, x, 0, px, spacing, outline, 1, 0, utf8)) sized = 1;
  if (known && !sized) {
    float next = 8;
    while (next < px && next < 200) next *= 1.189207f;
    size = (int)(next * 16 + 0.5f);
  }
  const float scale = known && !sized ? px / ((float)size / 16) : 1;
  static GfxPiece pieces[2][256];
  int n[2] = {0, 0};
  // While the thread makes the pictures for this very place, those for a whole pixel do.
  if (still && g_threaded && all_there(face, size, x, 0, px, spacing, outline, 1, 0, utf8) &&
      !all_there(face, size, x, floorf(base * 4 + 0.5f) / 4, px, spacing, outline, 0, 1, utf8))
    still = 0;
  if (still) base = floorf(base * 4 + 0.5f) / 4;
  // Enough of this frame has gone: the thread makes the rest, and the text shows as soon as it is whole.
  // Not of a number, which changes: it is finished in any case, and shows what there is of it.
  const int number = !utf8[strspn(utf8, "0123456789+-,.:%/ ")];
  if (!number && g_threaded && !g_only_asked && g_most && g_spent >= g_most && !all_there(face, size, x, base, px, spacing, outline, !still, 1, utf8)) {
    missed(utf8, size);
    return;
  }
  const char* const whole = utf8;
  const float from = x;
#ifdef OTPV_BENCH
  const int made = bench_count(BENCH_GLYPH);
#endif
  while (*utf8 && n[0] < 256 && n[1] < 256) {
    const uint32_t c = next_char(&utf8);
    const float at = still ? floorf(x * 4 + 0.5f) / 4 : x, ox = still ? floorf(at) : at, oy = still ? floorf(base) : base;
    const uint32_t how = how_of(face, size, (int)((at - ox) * 4), (int)((base - oy) * 4), outline);
    if (g_only_asked) {
      Picture* p = place_of(c, how);
      if (p->state != HERE) ask(p, c, how);
      x += advance(face, c) * px + spacing;
      continue;
    }
    const Picture* p = NULL;
    if (number || !g_threaded || !g_most || g_spent < g_most || place_of(c, how)->state == HERE) p = picture(c, how);
    if (!p && g_threaded && !number) {  // the same amid a text
      all_there(face, size, from, base, px, spacing, outline, !still, 1, whole);
      missed(whole, size);
      return;
    }
    if (!p) missed(whole, size);
    if (p && p->w)
      pieces[p->sheet][n[p->sheet]++] = (GfxPiece){p->x, p->y, p->w, p->h, ox + (float)p->left * scale, oy + (float)p->top * scale, (float)p->w * scale, (float)p->h * scale};
    x += advance(face, c) * px + spacing;
  }
#ifdef OTPV_BENCH
  if (bench_count(BENCH_GLYPH) > made) sceClibPrintf("OTPV_BENCH makes %d of %s, %d/16 px\n", bench_count(BENCH_GLYPH) - made, whole, size);
#endif
  for (int i = 0; i < 2; ++i)
    if (n[i]) gfx_texture_draw_pieces(g_sheets[i], pieces[i], n[i], color);
}

void text_draw_in(int face, float x, float cy, float px, uint32_t color, int outline, const char* utf8) {
  draw_line(face, x, cy + px * MIDDLE[face], px, 0, color, outline, utf8);
}

void text_draw_spaced_in(int face, float x, float cy, float px, float spacing, uint32_t color, int outline, const char* utf8) {
  draw_line(face, x, cy + px * MIDDLE[face], px, spacing, color, outline, utf8);
}

float text_spaced_width(float px, float spacing, const char* utf8) {
  int n = 0;
  for (const char* p = utf8; *p; ++p) n += (*p & 0xC0) != 0x80;
  return text_width(px, utf8) + spacing * (float)(n > 0 ? n - 1 : 0);
}

void text_draw_spaced(float cx, float cy, float px, float spacing, uint32_t color, int outline, const char* utf8) {
  if (!utf8 || !*utf8) return;
  const int face = ui_font_pick(utf8);
  draw_line(face, cx - text_spaced_width(px, spacing, utf8) * 0.5f, cy + px * HALF_CAPITAL[face], px, spacing, color, outline, utf8);
}

void text_draw(float x, float cy, float px, uint32_t color, int outline, const char* utf8) {
  if (utf8 && *utf8) text_draw_in(ui_font_pick(utf8), x, cy, px, color, outline, utf8);
}

int text_ahead_in(int face, float px, int outline, const char* utf8) {
  if (!g_threaded || !utf8 || !*utf8 || px < 1 || px > 2047) return 1;
  return all_there(face, (int)(px * 16 + 0.5f), 0, 0, px, 0, !!outline, 1, 1, utf8);
}

int text_ahead(float px, int outline, const char* utf8) { return !utf8 || !*utf8 || text_ahead_in(ui_font_pick(utf8), px, outline, utf8); }

// ---------------------------------------------------------------- character by character
void text_looks_forget(void) {
  if (g_look_count == 1) return;
  // Their pictures' places stay taken until the sheet goes, by a character there is not.
  for (int i = 0; i < PICTURES; ++i)
    if (LOOK_OF(g_pictures[i].how)) g_pictures[i].c = UINT32_MAX;
  g_look_count = 1;
}

static GfxPiece g_put[256];
static int g_put_count, g_put_sheet;
static uint32_t g_put_tint;

void text_put_end(void) {
  if (g_put_count) gfx_texture_draw_pieces(g_sheets[g_put_sheet], g_put, g_put_count, g_put_tint);
  g_put_count = 0;
}

static uint32_t how_put(const TextPut* t, float* x, float* y) {
  const int still = !t->moving && t->stretch == 1 && t->slant == 0;
  *x = still ? floorf(t->x * 4 + 0.5f) / 4 : t->x;
  *y = still ? floorf(t->base * 4 + 0.5f) / 4 : t->base;
  const float ox = floorf(*x), oy = floorf(*y);
  const int fx = still ? (int)((*x - ox) * 4) : 0, fy = still ? (int)((*y - oy) * 4) : 0;
  if (still) *x = ox, *y = oy;
  return how_of(t->face, (int)(t->px * 16 + 0.5f), fx, fy, 0) | LOOK_BITS(t->look);
}

int text_put_ahead(const TextPut* t) {
  if (!g_threaded || t->px < 1 || t->px > 2047) return 1;
  float x, y;
  const uint32_t how = how_put(t, &x, &y);
  Picture* p = place_of(t->c, how);
  return p->state == HERE || (ask(p, t->c, how), 0);
}

void text_put(const TextPut* t) {
  if (t->px < 1 || t->px > 2047 || t->alpha <= 0) return;
  float x, y;
  const uint32_t how = how_put(t, &x, &y), tint = (uint32_t)(clamp01(t->alpha) * 255 + 0.5f) << 24 | 0xFFFFFFu;
  const Picture* p = picture(t->c, how);
  if (!p) ++g_missing;
  if (!p || !p->w) return;
  if (g_put_count && (g_put_sheet != p->sheet || g_put_tint != tint || g_put_count == 256 || t->slant != 0)) text_put_end();
  GfxPiece piece = {p->x, p->y, p->w, p->h, x + (float)p->left * t->stretch, y + (float)p->top, (float)p->w * t->stretch, p->h};
  if (t->to > t->from) {  // a slice of it
    const float a = fmaxf(piece.dx, t->from), b = fminf(piece.dx + piece.dw, t->to);
    if (b <= a) return;
    piece.sx += (a - piece.dx) * piece.sw / piece.dw;
    piece.sw *= (b - a) / piece.dw;
    piece.dx = a;
    piece.dw = b - a;
  }
  if (t->slant != 0) {
    const float top = t->slant * (t->base - piece.dy) - t->lean, bottom = top - t->slant * piece.dh;
    const float x1 = piece.dx + piece.dw, y1 = piece.dy + piece.dh;
    const float xy[8] = {piece.dx + top, piece.dy, x1 + top, piece.dy, x1 + bottom, y1, piece.dx + bottom, y1};
    const float uv[8] = {piece.sx, piece.sy, piece.sx + piece.sw, piece.sy, piece.sx + piece.sw, piece.sy + piece.sh, piece.sx, piece.sy + piece.sh};
    gfx_texture_draw_quad(g_sheets[p->sheet], xy, uv, tint);
    return;
  }
  g_put_sheet = p->sheet;
  g_put_tint = tint;
  g_put[g_put_count++] = piece;
}

float text_advance(int face, uint32_t c) { return advance(face, c); }
