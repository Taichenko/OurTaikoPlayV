#include "plate.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "draw.h"
#include "gfx.h"
#include "otanim.h"
#include "pictures.h"
#include "stage.h"
#include "text.h"

// NameplateLayout
#define PLATE_W 408
#define PLATE_H 96
#define ICON_FROM 280
#define ICON_GAP 4
#define TITLE_Y 32.0f
#define TITLE_SIZE 22.0f
#define TEXT_SPACING 2.0f
#define ICON_LEFT_SAMPLES 32
#define CUTS 96

typedef struct {
  OnlinePlate plate;
  Otanim* items[ONLINE_PLATE_FILES];
  int clips[ONLINE_PLATE_ROWS];  // of the plates' file, by row
  float cuts[CUTS][4];           // the plain band's shape, a row or several alike of the canvas each
  int cut_count;
  float icon_left;  // where the icon starts, -1 without one
  int ready;        // set by the thread that read it
} Worn;

// What is drawn, and what is being read: the player's, and in a play of two that of the other seat.
static struct { Worn *worn, *next; } g_on[2];
static int g_version, g_side, g_scene = -1, g_given;
static double g_sec;
static Otanim* g_rank;     // the effect's clip: "idle", which is empty, is none
static double g_rank_sec;  // into it

static float text_lift(float size) { return size == 22 ? 2.5f : size == 24 ? 3.0f : size == 30 ? 7.0f : 0.0f; }

static void discard(Worn* w) {
  if (!w) return;
  for (int i = 0; i < ONLINE_PLATE_FILES; ++i) otanim_free(w->items[i]);
  free(w);
}

// NameplateItems.Read: a file for another canvas is not worn.
static Otanim* open_item(const char* path, const char* const* clips, int n) {
  Otanim* a = path[0] ? otanim_open(path, clips, n) : NULL;
  if (a && !otanim_fits(a, PLATE_W, PLATE_H)) {
    otanim_free(a);
    a = NULL;
  }
  return a;
}

// NameplateItems.ClipOf: "idle", or a file's first.
static Otanim* open_layer(const char* path) {
  const char* clip = "idle";
  Otanim* a = open_item(path, &clip, 1);
  clip = NULL;
  return a ? a : open_item(path, &clip, 1);
}

// NameplateItems.MeasureLeft: the first column that is opaque in the title's rows half of the time.
static float measure_left(const Otanim* icon, uint8_t* cover) {
  int counted[PLATE_W] = {0};
  const int frames = otanim_clip_frames(icon, 0), samples = frames < ICON_LEFT_SAMPLES ? frames : ICON_LEFT_SAMPLES;
  for (int i = 0; i < samples; ++i) {
    otanim_cover(icon, 0, i * frames / samples, cover, PLATE_W, PLATE_H);
    for (int x = 0; x < PLATE_W; ++x)
      for (int y = (int)(TITLE_Y - TITLE_SIZE / 2); y < (int)(TITLE_Y + TITLE_SIZE / 2); ++y)
        if (cover[y * PLATE_W + x] >= 128) {
          ++counted[x];
          break;
        }
  }
  for (int x = 0; x < PLATE_W; ++x)
    if (2 * counted[x] >= samples) return (float)x;
  return PLATE_W;
}

static void measure_cuts(Worn* w, const uint8_t* cover) {
  int from = -1, to = -1;
  for (int y = 0; y < PLATE_H; ++y) {
    int x0 = 0, x1 = PLATE_W;
    while (x0 < PLATE_W && !cover[y * PLATE_W + x0]) ++x0;
    while (x1 > x0 && !cover[y * PLATE_W + x1 - 1]) --x1;
    if (x0 == x1) {
      from = to = -1;
      continue;
    }
    if (x0 != from || x1 != to) {
      if (w->cut_count == CUTS) return;
      float* cut = w->cuts[w->cut_count++];
      cut[0] = (float)x0;
      cut[1] = (float)y;
      cut[2] = (float)x1;
      from = x0;
      to = x1;
    }
    w->cuts[w->cut_count - 1][3] = (float)y + 1;
  }
}

static void read_worn(void* arg) {
  Worn* w = (Worn*)arg;
  const OnlinePlate* p = &w->plate;
  const char* clips[OTANIM_CLIPS];
  int n = 0;
  for (int i = 0; i < p->row_count; ++i)
    if (p->rows[i].role == ONLINE_PLATE_BASE && n < OTANIM_CLIPS) {
      w->clips[i] = n;
      clips[n++] = p->rows[i].clip;
    } else {
      w->clips[i] = -1;
    }
  w->items[ONLINE_PLATE_PLATES] = open_item(p->files[ONLINE_PLATE_PLATES], clips, n);
  clips[0] = p->side ? "2p" : "1p";
  w->items[ONLINE_PLATE_BADGES] = open_item(p->files[ONLINE_PLATE_BADGES], clips, 1);
  for (int i = 0; i < p->row_count; ++i)
    if (p->rows[i].role == ONLINE_PLATE_BLANK) {
      clips[0] = p->rows[i].clip;
      w->items[ONLINE_PLATE_BLANKS] = open_item(p->files[ONLINE_PLATE_BLANKS], clips, 1);
    }
  clips[0] = p->dan_clip;
  w->items[ONLINE_PLATE_EMBLEM] = open_item(p->files[ONLINE_PLATE_EMBLEM], clips, 1);
  for (int i = ONLINE_PLATE_BAND_FILE; i <= ONLINE_PLATE_ICON_FILE; ++i) w->items[i] = open_layer(p->files[i]);
  w->items[ONLINE_PLATE_SHAPE] = open_layer(p->files[ONLINE_PLATE_SHAPE]);
  w->icon_left = -1;
  uint8_t* cover = (uint8_t*)malloc(PLATE_W * PLATE_H);
  if (cover && w->items[ONLINE_PLATE_ICON_FILE]) w->icon_left = measure_left(w->items[ONLINE_PLATE_ICON_FILE], cover);
  if (cover && w->items[ONLINE_PLATE_SHAPE]) {
    otanim_cover(w->items[ONLINE_PLATE_SHAPE], 0, 0, cover, PLATE_W, PLATE_H);
    measure_cuts(w, cover);
    otanim_free(w->items[ONLINE_PLATE_SHAPE]);
    w->items[ONLINE_PLATE_SHAPE] = NULL;
  }
  free(cover);
  for (int i = 0; i < ONLINE_PLATE_FILES; ++i) otanim_make_ahead(w->items[i]);
  __atomic_store_n(&w->ready, 1, __ATOMIC_RELEASE);
}

static void start(int who, const OnlinePlate* plate) {
  Worn* const w = g_on[who].next = (Worn*)calloc(1, sizeof *w);
  if (!w) return;
  w->plate = *plate;
  pictures_run(read_worn, w);
}

void plate_wear(const OnlinePlate* plate) {
  g_given = 1;
  start(0, plate);
}

void plate_side(int side) {
  if (side != g_side) g_version = 0;
  g_side = side;
}

// What the other seat is to wear, once the thread has read what it was to wear before.
static OnlinePlate g_other;
static enum { OTHER_IS, OTHER_WANTED, OTHER_GOES } g_other_is;
void plate_wear_other(const OnlinePlate* plate) {
  if (plate) g_other = *plate;
  g_other_is = plate ? OTHER_WANTED : OTHER_GOES;
}

void plate_update(float dt_sec, int scene) {
  if (scene != g_scene) {  // another scene's plate has its effect at rest
    otanim_free(g_rank);
    g_rank = NULL;
  }
  g_rank_sec += dt_sec;
  g_sec = scene == g_scene ? g_sec + dt_sec : 0;
  g_scene = scene;
  for (int i = 0; i < 2; ++i) {
    if (!g_on[i].next || !__atomic_load_n(&g_on[i].next->ready, __ATOMIC_ACQUIRE)) continue;
    discard(g_on[i].worn);
    g_on[i].worn = g_on[i].next;
    g_on[i].next = NULL;
  }
  OnlinePlate plate;
  if (!g_on[0].next && !g_given && online_plate(g_side, &plate, &g_version)) start(0, &plate);
  if (g_on[1].next || !g_other_is) return;
  if (g_other_is == OTHER_WANTED) {
    start(1, &g_other);
  } else {
    discard(g_on[1].worn);
    g_on[1].worn = NULL;
  }
  g_other_is = OTHER_IS;
}

int plate_play_rank(const char* clip) {
  int place = 0;
  for (int i = 0; g_on[0].worn && i < g_on[0].worn->plate.row_count; ++i) place |= g_on[0].worn->plate.rows[i].role == ONLINE_PLATE_RANKUP;
  char path[256];
  snprintf(path, sizeof path, "%s/nameplate/lumen-rankup.otanim", stage_root());
  Otanim* next = place ? open_item(path, &clip, 1) : NULL;
  if (!next) return 0;
  otanim_free(g_rank);
  g_rank = next;
  g_rank_sec = 0;
  return 1;
}

// The pictures have been stopped (pictures_stop), so nothing is being read any more.
void plate_free(void) {
  for (int i = 0; i < 2; ++i) {
    discard(g_on[i].worn);
    discard(g_on[i].next);
    g_on[i].worn = g_on[i].next = NULL;
  }
  otanim_free(g_rank);
  g_rank = NULL;
  g_other_is = OTHER_IS;
  g_version = g_given = 0;
}

static void item(const Worn* w, int file, int clip, float x, float y, float alpha, int cut) {
  if (!w->items[file] || clip < 0) return;
  float cuts[CUTS][4];
  for (int i = 0; cut && i < w->cut_count; ++i) {
    cuts[i][0] = DSX(x + w->cuts[i][0]);
    cuts[i][1] = DSY(y + w->cuts[i][1]);
    cuts[i][2] = DSX(x + w->cuts[i][2]);
    cuts[i][3] = DSY(y + w->cuts[i][3]);
  }
  otanim_draw_clip(w->items[file], clip, g_sec, DSX(x), DSY(y), DSW(PLATE_W), DSH(PLATE_H), alpha, 1,
                   cut ? cuts : NULL, cut ? w->cut_count : 0);
}

static float row_size(const OnlinePlateRow* r, float room, const char* s) {
  const float width = text_spaced_width(r->size, TEXT_SPACING, s);
  return width > room ? r->size * room / width : r->size;
}

// Centred at (row.x, row.y) of the canvas, by its capitals.
static void row_text(const OnlinePlateRow* r, float room, float x, float y, float alpha, const char* s) {
  if (!s[0] || room <= 0) return;
  const float size = row_size(r, room, s), spacing = TEXT_SPACING * size / r->size;
  text_draw_spaced(DSX(x + r->x), DSY(y + r->y - text_lift(r->size)), size * 0.5f, spacing * 0.5f, with_alpha(r->color, alpha), r->stroke > 0, s);
}

static const OnlinePlateRow NAME_ALONE = {.x = 226, .y = 53, .width = 190, .size = 30, .stroke = 3, .color = WHITE};  // PlateComposition.TextOnly

// NameplateLayout.TitleRoom
static float title_room(const Worn* w, const OnlinePlateRow* title) {
  return title && w->icon_left >= 0 ? fminf(title->width, 2 * (fmaxf(w->icon_left, ICON_FROM) - ICON_GAP - title->x)) : title ? title->width : 0;
}

static int row_ahead(const OnlinePlateRow* r, float room, const char* s) {
  return !s[0] || room <= 0 || text_ahead(row_size(r, room, s) * 0.5f, r->stroke > 0, s);
}

int plate_there(int who, const char* name) {
  const Worn* const w = g_on[who].worn;
  if (g_on[who].next || (who && g_other_is != OTHER_IS)) return 0;
  if (!who && w && !g_given && w->plate.side != g_side) return 0;
  if (!w) return row_ahead(&NAME_ALONE, NAME_ALONE.width, name);
  int there = 1;
  for (int i = 0; i < w->plate.row_count; ++i) {
    const OnlinePlateRow* const r = &w->plate.rows[i];
    if (r->role == ONLINE_PLATE_TITLE) there &= row_ahead(r, title_room(w, r), w->plate.title);
    if (r->role == ONLINE_PLATE_NAME) there &= row_ahead(r, r->width, name);
  }
  return there;
}

static void draw_worn(const Worn* w, const char* name, float x, float y, float alpha) {
  if (alpha <= 0.002f) return;
  if (!w) {
    row_text(&NAME_ALONE, NAME_ALONE.width, x, y, alpha, name);
    return;
  }
  const OnlinePlate* p = &w->plate;
  const OnlinePlateRow* title = NULL;
  int badge = 0, titled = 0;
  for (int i = 0; i < p->row_count; ++i) {
    if (p->rows[i].role == ONLINE_PLATE_TITLE) title = &p->rows[i];
    badge |= p->rows[i].role == ONLINE_PLATE_BADGE;
  }
  const float room = title_room(w, title);
  for (int i = 0; i < p->row_count; ++i) {
    const OnlinePlateRow* r = &p->rows[i];
    switch (r->role) {
      case ONLINE_PLATE_BASE: item(w, ONLINE_PLATE_PLATES, w->clips[i], x, y, alpha, 0); break;
      case ONLINE_PLATE_BAND:
        item(w, ONLINE_PLATE_BAND_FILE, 0, x, y, alpha, p->cut_band);
        if (title) row_text(title, room, x, y, alpha, p->title);
        titled = 1;
        item(w, ONLINE_PLATE_EFFECT_FILE, 0, x, y, alpha, p->cut_effect);
        if (!badge) item(w, ONLINE_PLATE_ICON_FILE, 0, x, y, alpha, 0);
        break;
      case ONLINE_PLATE_BADGE:
        item(w, ONLINE_PLATE_ICON_FILE, 0, x, y, alpha, 0);
        item(w, ONLINE_PLATE_BADGES, 0, x, y, alpha, 0);
        break;
      case ONLINE_PLATE_DAN: item(w, ONLINE_PLATE_EMBLEM, 0, x, y, alpha, 0); break;
      case ONLINE_PLATE_TITLE:
        if (!titled) row_text(r, room, x, y, alpha, p->title);
        break;
      case ONLINE_PLATE_BLANK: item(w, ONLINE_PLATE_BLANKS, 0, x, y, alpha, 0); break;
      case ONLINE_PLATE_RANKUP:
        if (g_rank && w == g_on[0].worn) otanim_draw_clip(g_rank, 0, g_rank_sec, DSX(x), DSY(y), DSW(PLATE_W), DSH(PLATE_H), alpha, 1, NULL, 0);
        break;
      default: row_text(r, r->width, x, y, alpha, name); break;
    }
  }
}

void plate_draw(const char* name, float x, float y, float alpha) { draw_worn(g_on[0].worn, name, x, y, alpha); }

void plate_draw_other(const char* name, float x, float y, float alpha) { draw_worn(g_on[1].worn, name, x, y, alpha); }
