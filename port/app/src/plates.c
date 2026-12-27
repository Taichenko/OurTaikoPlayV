#include "plates.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "draw.h"
#include "game.h"
#include "lang.h"
#include "pictures.h"
#include "text.h"

// ---------------------------------------------------------------- the focus

void plates_begin(Plates* ui) {
  ui->count = 0;
  ui->focus = -1;
}

int plates_button(Plates* ui, const char* key, float w, float h, float x, float y, uint32_t color, int enabled) {
  if (ui->count >= PLATES_MAX) return -1;
  Plate* p = &ui->plates[ui->count];
  memset(p, 0, sizeof *p);
  snprintf(p->key, sizeof p->key, "%s", key);
  p->x = x, p->y = y, p->w = w, p->h = h;
  p->color = color;
  p->enabled = enabled;
  p->part = 1;
  return ui->count++;
}

int plates_text_button(Plates* ui, const char* key, float w, float h, float x, float y, uint32_t color, const char* text, float size, int enabled) {
  const int i = plates_button(ui, key, w, h, x, y, color, enabled);
  if (i < 0) return i;
  ui->plates[i].part = 0;
  ui->plates[i].size = size;
  snprintf(ui->plates[i].text, sizeof ui->plates[i].text, "%s", text);
  return i;
}

int plates_find(const Plates* ui, const char* key) {
  for (int i = 0; i < ui->count; ++i)
    if (!strcmp(ui->plates[i].key, key)) return i;
  return -1;
}

static int control(const Plates* ui, const char* key) {
  const int i = plates_find(ui, key);
  return i >= 0 && ui->plates[i].enabled ? i : -1;
}

static void focus_on(Plates* ui, int i) {
  ui->focus = i;
  snprintf(ui->focus_key, sizeof ui->focus_key, "%s", i < 0 ? "" : ui->plates[i].key);
}

void plates_settle(Plates* ui, const char* context, const char* preferred) {
  if (strcmp(context, ui->context)) {
    snprintf(ui->context, sizeof ui->context, "%s", context);
    ui->moved = ui->keeps_column = 0;
  }
  const int kept = control(ui, ui->focus_key), wanted = control(ui, preferred);
  int focus = ui->moved && kept >= 0 ? kept : wanted >= 0 ? wanted : kept;
  for (int i = 0; focus < 0 && i < ui->count; ++i)
    if (ui->plates[i].enabled) focus = i;
  focus_on(ui, focus);
}

const char* plates_focused(const Plates* ui) { return ui->focus < 0 ? "" : ui->plates[ui->focus].key; }

int plates_focus(Plates* ui, const char* key) {
  const int i = control(ui, key);
  if (i < 0) return 0;
  focus_on(ui, i);
  ui->moved = 1;
  return 1;
}

int plates_move(Plates* ui, int delta) {
  if (ui->focus < 0 || !delta) return 0;
  const int step = delta < 0 ? ui->count - 1 : 1;
  int i = ui->focus;
  for (int left = delta < 0 ? -delta : delta; left > 0; --left) do i = (i + step) % ui->count; while (!ui->plates[i].enabled);
  focus_on(ui, i);
  ui->moved = 1;
  return 1;
}

static const float SAME_ROW = 12;  // PlateUi.RowTolerance

int plates_move_beside(Plates* ui, int direction) {
  if (ui->focus < 0 || !direction) return 0;
  const Plate* here = &ui->plates[ui->focus];
  int best = -1;
  float best_across = 0;
  for (int i = 0; i < ui->count; ++i) {
    const Plate* p = &ui->plates[i];
    const float across = (p->x - here->x) * (float)direction;
    if (!p->enabled || fabsf(p->y - here->y) >= SAME_ROW || across <= 0 || (best >= 0 && across >= best_across)) continue;
    best = i;
    best_across = across;
  }
  if (best < 0) return 0;
  focus_on(ui, best);
  ui->moved = 1;
  ui->keeps_column = 0;
  return 1;
}

int plates_move_row(Plates* ui, int direction) {
  if (ui->focus < 0) return 0;
  const Plate* here = &ui->plates[ui->focus];
  const float column = ui->by_place && ui->keeps_column ? ui->column : here->x;
  int best = -1;
  float best_down = 0, best_across = 0;
  for (int i = 0; i < ui->count; ++i) {
    const Plate* p = &ui->plates[i];
    const float down = (p->y - here->y) * (float)direction, across = fabsf(p->x - column);
    if (!p->enabled || down < SAME_ROW) continue;
    const int same = best >= 0 && fabsf(down - best_down) < SAME_ROW;
    if (best >= 0 && !(same ? across < best_across : down < best_down)) continue;
    best = i;
    if (!same) best_down = down;
    best_across = across;
  }
  if (best < 0) return 0;
  focus_on(ui, best);
  ui->moved = 1;
  ui->column = column;
  ui->keeps_column = 1;
  return 1;
}

uint32_t plates_hold(Plates* ui, uint32_t pressed, uint32_t held, float dt_sec) {
  const uint32_t ARROWS = OTPV_BTN_LEFT | OTPV_BTN_RIGHT | OTPV_BTN_UP | OTPV_BTN_DOWN;
  const float FIRST_SEC = 0.2f, STEP_SEC = 0.12f;  // ghost_select.c: HELD_MS, STEP_MS
  if (pressed) {
    ui->held = pressed & ARROWS & (~(pressed & ARROWS) + 1);  // one of them
    ui->next_in = FIRST_SEC;
    return pressed;
  }
  if (!(held & ui->held)) ui->held = 0;
  if (!ui->held || (ui->next_in -= dt_sec) > 0) return 0;
  ui->next_in += STEP_SEC;
  return ui->held;
}

// PlateUi.ReadKeys
PlateAct plates_input(Plates* ui, uint32_t pressed) {
  const int row = !!(pressed & OTPV_BTN_DOWN) - !!(pressed & OTPV_BTN_UP);
  const int ka = !!(pressed & (OTPV_BTN_RIGHT | OTPV_BTN_R)) - !!(pressed & (OTPV_BTN_LEFT | OTPV_BTN_L));
  if (pressed & OTPV_BTN_CROSS) return PLATE_BACK;
  if (pressed & (OTPV_BTN_CIRCLE | OTPV_BTN_START)) return ui->focus < 0 ? PLATE_NOTHING : PLATE_PRESSED;
  if (row) return plates_move_row(ui, row) ? PLATE_MOVED : PLATE_NOTHING;
  return (ui->by_place ? plates_move_beside(ui, ka) : plates_move(ui, ka)) ? PLATE_MOVED : PLATE_NOTHING;
}

PlateAct plates_tap(Plates* ui, int x, int y) {
  for (int i = ui->count - 1; i >= 0; --i) {  // the one on top first
    const Plate* p = &ui->plates[i];
    if (!p->enabled || !panel_hit(x, y, p->x - p->w / 2, p->y - p->h / 2, p->w, p->h)) continue;
    focus_on(ui, i);
    ui->moved = 1;
    ui->keeps_column = 0;
    return PLATE_PRESSED;
  }
  return PLATE_NOTHING;
}

// ---------------------------------------------------------------- drawing

void plate_panel(float x, float y, float w, float h, uint32_t tint) {
  sel_nineslice("multi/panel.png", x - w / 2, y - h / 2, w, h, 32, 96, 96, tint);
}

void plate_plate(float x, float y, float w, float h, uint32_t color) {
  static const SliceBorder BORDER = {32, 30, 32, 36};  // plate.png.meta
  sel_sliced("multi/plate.png", x - w / 2, y - h / 2, w, h, BORDER, 96, 96, color);
}

void plate_inset(float x, float y, float w, float h, uint32_t color) {
  sel_nineslice("multi/inset.png", x - w / 2, y - h / 2, w, h, 20, 64, 64, color);
}

void plate_icon(const char* rel, float x, float y, float w, float h) { sel_tex(rel, x - w / 2, y - h / 2, w, h, WHITE); }

void plate_label_in(const char* text, float size, float x, float y, float max_w, uint32_t color, int outline, int align) {
  if (!text || !*text) return;
  float w = sel_text_width(size, text);
  if (max_w > 0 && w > max_w) {
    size *= max_w / w;
    w = max_w;
  }
  sel_text_c(x - (float)align * w / 2, y, size, color, outline, text);
}

void plate_label(const char* text, float size, float x, float y, float max_w, int dark, int align) {
  plate_label_in(text, size, x, y, max_w, dark ? PLATE_INK : WHITE, !dark, align);
}

int plate_label_ready(const char* text, float size, float max_w, int outline) {
  if (!text || !*text) return 1;
  const float w = sel_text_width(size, text);
  if (max_w > 0 && w > max_w) size *= max_w / w;
  return text_ahead(size * 0.5f, outline, text);
}

void plates_draw_one(const Plates* ui, int plate) {
  if (plate < 0 || plate >= ui->count) return;
  const Plate* p = &ui->plates[plate];
  plate_plate(p->x, p->y, p->w, p->h, p->enabled ? p->color : PLATE_DIM);
  if (plate == ui->focus && !ui->hides_focus)
    sel_nineslice("multi/focus.png", p->x - p->w / 2 - 17, p->y - p->h / 2 - 19, p->w + 34, p->h + 34, 44, 120, 120, WHITE);
  if (p->text[0]) plate_label(p->text, p->size, p->x, p->y - 3, p->w - 36, 1, 0);
}

int plates_ready(const Plates* ui) {
  int ready = 1;
  for (int i = 0; i < ui->count; ++i) ready &= plate_label_ready(ui->plates[i].text, ui->plates[i].size, ui->plates[i].w - 36, 0);
  return ready;
}

void plates_draw(const Plates* ui) {
  for (int i = 0; i < ui->count; ++i)
    if (!ui->plates[i].part) plates_draw_one(ui, i);
}

int plates_board(Plates* ui, const char* key, float x, float y, uint32_t color, int enabled) {
  return plates_button(ui, key, 520, 340, x, y, color, enabled);
}

int plates_board_ready(const char* title, const char* info0, const char* info1) {
  return plate_label_ready(title, 44, 470, 0) & plate_label_ready(info0, 26, 440, 0) & plate_label_ready(info1, 26, 440, 0);
}

void plates_draw_board(const Plates* ui, const char* key, const char* icon, const char* title, const char* info0, const char* info1) {
  const int i = plates_find(ui, key);
  if (i < 0) return;
  const float x = ui->plates[i].x, top = ui->plates[i].y - 170;
  plates_draw_one(ui, i);
  plate_inset(x, top + 258, 464, 132, white_a(0.5f));
  plate_icon(icon, x, top + 70, 100, 100);
  plate_label(title, 44, x, top + 148, 470, 1, 0);
  plate_label(info0, 26, x, top + 236, 440, 1, 0);
  plate_label(info1, 26, x, top + 278, 440, 1, 0);
}

// ---------------------------------------------------------------- players

uint32_t plate_slot_color(int slot) {
  static const uint32_t COLORS[8] = {OTPV_RGB(255, 89, 54),  OTPV_RGB(69, 199, 232),  OTPV_RGB(255, 201, 61),  OTPV_RGB(97, 214, 122),
                                     OTPV_RGB(168, 133, 240), OTPV_RGB(255, 128, 176), OTPV_RGB(140, 153, 179), OTPV_RGB(242, 153, 77)};
  return COLORS[((slot % 8) + 8) % 8];  // MultiArt.SlotColors
}

const char* plate_name(const char* name) { return name && name[strspn(name, " \t\r\n")] ? name : tr("玩家"); }

static void first_letter(const char* name, char out[8]) {
  int n = 1;
  name = plate_name(name);
  while ((name[n] & 0xC0) == 0x80 && n < 4) ++n;
  memset(out, 0, 8);
  memcpy(out, name, (size_t)n);
  out[0] = (char)toupper((unsigned char)out[0]);
}

int plate_avatar_ready(const char* name, float size) {
  char first[8];
  first_letter(name, first);
  return plate_label_ready(first, size * 0.5f, 0, 1);
}

void plate_avatar(int slot, const char* name, const char* picture, float size, float x, float y) {
  const float side = size * 0.84f;
  GfxTexture* face = picture && picture[0] ? pictures_get(picture, (int)(DSW(side) + 0.5f), 1) : NULL;
  sel_tex("multi/disc.png", x - size / 2, y - size / 2, size, size, face ? WHITE : plate_slot_color(slot));
  if (face) {
    gfx_texture_draw(face, DSX(x - side / 2), DSY(y - side / 2), DSW(side), DSH(side), WHITE);
    return;
  }
  char first[8];
  first_letter(name, first);
  plate_label(first, size * 0.5f, x, y - size * 0.03f, 0, 0, 0);
}

#define LEVEL "★%d"
int plate_level_ready(int level, float height) {
  char text[16];
  snprintf(text, sizeof text, LEVEL, level);
  return level <= 0 || plate_label_ready(text, height * 0.44f, 0, 1);
}

void plate_course(int course, int level, float height, float x, float y) {
  if (course < 0 || course > 4) {  // PlateUi.CoursePill of a course without a name
    plate_plate(x, y, 210, fminf(54, height), OTPV_RGB(102, 102, 115));
    return;
  }
  char text[16];
  const float w = height * 132 / 96;
  sel_uv("game/lane/lane_difficulty.png", 0, (float)course / 7, 1, (float)(course + 1) / 7, x - 34 - w / 2, y - height / 2, w, height, WHITE);
  if (level <= 0) return;
  snprintf(text, sizeof text, LEVEL, level);
  plate_label(text, height * 0.44f, x + w / 2 - 26, y - 2, 0, 0, -1);
}
