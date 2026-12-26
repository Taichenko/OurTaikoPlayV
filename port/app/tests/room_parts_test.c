// The parts of the rooms' screens (plates.c, room_parts.c), after PlateUiTests' and MultiFlowTests' sort of questions:
// where the focus goes and stops, what a finger hits, the number's keypad, stamps, toasts, the two ways to ask, and that
// no text leaves its place, in every language and with the longest names. Draws the gallery's pages.
//   room_parts_test <folder> <skin> <fonts> <stage>
#include "play_test.h"

#include "../src/pictures.h"
#include "../src/plates.h"
#include "../src/room_gallery.h"

extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);
extern const uint32_t* gfx_soft_pixels(void);  // three floats each

static Plates ui;
static int at(const char* key) { return !strcmp(plates_focused(&ui), key); }
static int on(const char* key) { return !strcmp(plates_focused(room_gallery_plates()), key); }
static void press(uint32_t button) { room_gallery_update(1.f / 60, button); }
static int tap_plate(const char* key) {
  const Plates* p = room_gallery_plates();
  const int i = plates_find(p, key);
  if (i < 0) return 0;
  room_gallery_tap((int)p->plates[i].x, (int)p->plates[i].y);
  return 1;
}

// ---------------------------------------------------------------- the focus

static void grid(int without) {  // a b c / d e f / g
  static const char* const KEYS[7] = {"a", "b", "c", "d", "e", "f", "g"};
  plates_begin(&ui);
  for (int i = 0; i < 7; ++i) plates_text_button(&ui, KEYS[i], 100, 50, 200 + 150 * (float)(i % 3), 100 + 100 * (float)(i / 3), PLATE_PAPER, KEYS[i], 20, i != without);
}

static void focus(void) {
  memset(&ui, 0, sizeof ui);
  plates_begin(&ui);
  plates_settle(&ui, "empty", "a");
  want("without a plate there is no focus", ui.focus, -1);
  want("and no key does a thing", plates_input(&ui, OTPV_BTN_CIRCLE) + plates_input(&ui, OTPV_BTN_RIGHT) + plates_input(&ui, OTPV_BTN_DOWN) + plates_tap(&ui, 5, 5), 0);
  want("but back", plates_input(&ui, OTPV_BTN_CROSS), PLATE_BACK);

  grid(-1);
  plates_settle(&ui, "one", "nowhere");
  want("nothing preferred: the first", at("a"), 1);
  want("left of the first is the last", plates_input(&ui, OTPV_BTN_LEFT) == PLATE_MOVED && at("g"), 1);
  want("right of the last is the first", plates_input(&ui, OTPV_BTN_RIGHT) == PLATE_MOVED && at("a"), 1);
  want("L and R are the rims", plates_input(&ui, OTPV_BTN_R) == PLATE_MOVED && at("b") && plates_input(&ui, OTPV_BTN_L) == PLATE_MOVED && at("a"), 1);
  want("no row above: it stays, and says so", plates_input(&ui, OTPV_BTN_UP) == PLATE_NOTHING && at("a"), 1);
  plates_focus(&ui, "f");
  want("down to the nearest in a shorter row", plates_input(&ui, OTPV_BTN_DOWN) == PLATE_MOVED && at("g"), 1);
  want("no row below", plates_input(&ui, OTPV_BTN_DOWN) == PLATE_NOTHING && at("g"), 1);
  want("up to the one right above", plates_input(&ui, OTPV_BTN_UP) == PLATE_MOVED && at("d"), 1);
  want("circle and START press", plates_input(&ui, OTPV_BTN_CIRCLE) + 10 * plates_input(&ui, OTPV_BTN_START), 11 * PLATE_PRESSED);
  want("back goes before the others", plates_input(&ui, OTPV_BTN_CROSS | OTPV_BTN_CIRCLE | OTPV_BTN_LEFT) == PLATE_BACK && at("d"), 1);

  grid(-1);
  plates_settle(&ui, "one", "c");
  want("drawn anew it stays where the player put it", at("d"), 1);
  grid(3);
  plates_settle(&ui, "one", "c");
  want("and when that is gone it is on what is preferred", at("c"), 1);
  grid(-1);
  plates_settle(&ui, "two", "e");
  want("as in another context", at("e"), 1);
  grid(-1);
  plates_settle(&ui, "two", "b");
  want("where it follows until the player moves it", at("b"), 1);

  grid(1);
  plates_settle(&ui, "three", "b");
  want("a plate that is off is never it", at("a"), 1);
  want("it is passed over", plates_input(&ui, OTPV_BTN_RIGHT) == PLATE_MOVED && at("c"), 1);
  want("and back over it", plates_input(&ui, OTPV_BTN_LEFT) == PLATE_MOVED && at("a"), 1);
  want("nor can a finger press it", plates_tap(&ui, 350, 100) == PLATE_NOTHING && at("a"), 1);
  plates_begin(&ui);
  plates_button(&ui, "only", 100, 50, 100, 100, PLATE_PAPER, 0);
  plates_settle(&ui, "four", "only");
  want("all of them off: none", ui.focus, -1);

  plates_begin(&ui);
  int placed = 0;
  char key[16];
  for (int i = 0; i < PLATES_MAX + 3; ++i) {
    snprintf(key, sizeof key, "%d", i);
    placed += plates_button(&ui, key, 10, 10, (float)i * 20, 10, PLATE_PAPER, 1) >= 0;
  }
  want("too many are left out", placed == PLATES_MAX && ui.count == PLATES_MAX, 1);
}

static void fingers_on(void) {
  grid(-1);
  plates_settle(&ui, "fingers", "a");
  // "b": 300 to 400, 75 to 125
  static const struct { int x, y; const char* what; } POINTS[] = {
      {300, 75, "b"}, {399, 124, "b"}, {299, 100, NULL}, {400, 100, NULL}, {350, 74, NULL}, {350, 125, NULL}, {200, 300, "g"}, {-5, -5, NULL}};
  int right = 0;
  for (int i = 0; i < 8; ++i) {
    plates_focus(&ui, "e");
    const PlateAct act = plates_tap(&ui, POINTS[i].x, POINTS[i].y);
    right += POINTS[i].what ? act == PLATE_PRESSED && at(POINTS[i].what) : act == PLATE_NOTHING && at("e");
  }
  want("a finger presses what it is on, to the pixel", right, 8);
  plates_button(&ui, "over", 40, 40, 350, 100, PLATE_ROSE, 1);
  want("the one on top", plates_tap(&ui, 350, 100) == PLATE_PRESSED && at("over"), 1);
}

// ---------------------------------------------------------------- the parts

static void keypad(void) {
  CodePad p = {{0}};
  code_pad_delete(&p);
  want("nothing to delete", strlen(p.digits), 0);
  for (int i = 1; i <= 7; ++i) code_pad_type(&p, i % 10);
  want("five digits, and no more", !strcmp(p.digits, "12345") && code_pad_full(&p), 1);
  code_pad_delete(&p);
  want("one less", !strcmp(p.digits, "1234") && !code_pad_full(&p), 1);
  code_pad_type(&p, 10);
  code_pad_type(&p, -1);
  want("only digits", strlen(p.digits), 4);
  want("another's key is not its own", code_pad_press(&p, "back") + code_pad_press(&p, "key:") + code_pad_press(&p, "key:12"), CODE_NOT_ITS_KEY);

  room_gallery_open(GALLERY_CODE, 0);
  want("the focus begins on OK", on("key:ok"), 1);
  press(OTPV_BTN_CIRCLE);
  want("which says that digits are missing", !strcmp(room_gallery_toast(), "房间号是 5 位数字。") && !room_gallery_did()[0], 1);
  press(OTPV_BTN_UP);
  want("up is 9", on("key:9"), 1);
  press(OTPV_BTN_CIRCLE);
  press(OTPV_BTN_LEFT);
  press(OTPV_BTN_CIRCLE);
  press(OTPV_BTN_DOWN);
  want("under 8 is 0", on("key:0"), 1);
  press(OTPV_BTN_CIRCLE);
  want("980", !strcmp(room_gallery_code(), "980"), 1);
  press(OTPV_BTN_LEFT);
  want("beside it the one that deletes", on("key:delete"), 1);
  press(OTPV_BTN_CIRCLE);
  want("98", !strcmp(room_gallery_code(), "98"), 1);
  press(OTPV_BTN_DOWN);
  want("below is back", on("back"), 1);
  static const char* const REST[] = {"key:1", "key:0", "key:7", "key:3"};
  for (int i = 0; i < 4; ++i) tap_plate(REST[i]);
  want("by finger, the last one too many", !strcmp(room_gallery_code(), "98107"), 1);
  tap_plate("key:ok");
  want("entered", !strcmp(room_gallery_did(), "join 98107"), 1);
  press(OTPV_BTN_CROSS);
  want("back empties it", strlen(room_gallery_code()), 0);
  room_gallery_open(GALLERY_CODE, 1);
  want("nothing can be typed while it is off", tap_plate("key:1") && !room_gallery_code()[0] && !plates_focused(room_gallery_plates())[0], 1);
}

static void room(void) {
  want("up to five cards are as wide as one may be", room_card_width(1) + room_card_width(5), 2 * 336);
  want("more of them fill 1800", fabs(room_card_width(8) * 8 + 7 * 16 - 1800) < 0.01, 1);
  want("about the middle", room_card_x(2, 0) + room_card_x(2, 1), 1920);
  want("no place counts as one", room_card_x(0, 0), 960);

  room_gallery_open(GALLERY_MEMBERS, 4);
  want("the focus is on none of the host's crosses", on("stamps"), 1);
  press(OTPV_BTN_UP);
  want("up they are", !strncmp(plates_focused(room_gallery_plates()), "kick:", 5), 1);
  room_gallery_tap((int)(room_card_x(5, 2) + room_card_width(5) / 2) - 44, 344);
  want("a finger on the third's", on("kick:account-2") && !strcmp(room_gallery_toast(), "再按一次将 鼓打 移出房间。") && !room_gallery_did()[0], 1);
  tap_plate("kick:account-3");
  want("then on another's: asked anew", !strcmp(room_gallery_toast(), "再按一次将 玩家 移出房间。") && !room_gallery_did()[0], 1);
  press(OTPV_BTN_CIRCLE);
  want("twice on the same", !strcmp(room_gallery_did(), "kick:account-3"), 1);

  room_gallery_open(GALLERY_MEMBERS, 1);
  press(OTPV_BTN_CROSS);
  want("back asks", !strcmp(room_gallery_toast(), "再按一次退出房间。") && !room_gallery_did()[0], 1);
  room_gallery_update(3.05f, 0);
  want("the toast stands longer than the question counts", room_gallery_toast()[0] != 0, 1);
  press(OTPV_BTN_CROSS);
  want("3 s later it asks again", !room_gallery_did()[0], 1);
  room_gallery_update(2.9f, 0);
  press(OTPV_BTN_CROSS);
  want("within them it is done", !strcmp(room_gallery_did(), "leave"), 1);
  room_gallery_update(3.6f, 0);
  want("and the toast has gone", !room_gallery_toast()[0], 1);

  press(OTPV_BTN_CIRCLE);
  want("the stamps open on the first", on("stamp:0"), 1);
  press(OTPV_BTN_LEFT);
  want("before it is the close plate", on("closeStamps"), 1);
  press(OTPV_BTN_RIGHT);
  for (int i = 0; i < 3; ++i) press(OTPV_BTN_RIGHT);
  press(OTPV_BTN_DOWN);
  want("the second row has eight more", on("stamp:11"), 1);
  press(OTPV_BTN_CIRCLE);
  want("sent, and closed", !strcmp(room_gallery_did(), "stamp 11") && on("stamps"), 1);
  press(OTPV_BTN_CIRCLE);
  press(OTPV_BTN_CROSS);
  want("back closes them, and leaves nothing", on("stamps") && !room_gallery_toast()[0], 1);
  want("which stamp a key is", room_stamp_pressed("stamp:15") * 1000 + (room_stamp_pressed("stamp:16") == STAMP_NOT_ITS_KEY) * 100 +
       (room_stamp_pressed("stamp:x") == STAMP_NOT_ITS_KEY) * 10 + (room_stamp_pressed("closeStamps") == STAMP_CLOSE), 15111);
}

static void box(void) {
  room_gallery_open(GALLERY_CONFIRM, 0);
  want("it begins on the one that does nothing", on("no"), 1);
  press(OTPV_BTN_RIGHT);
  want("beside it the other", on("yes"), 1);
  press(OTPV_BTN_CIRCLE);
  want("which does it, and closes", !strcmp(room_gallery_did(), "blocked") && on("block"), 1);
  press(OTPV_BTN_CIRCLE);
  press(OTPV_BTN_CIRCLE);
  want("no", !room_gallery_did()[0] && on("block"), 1);
  press(OTPV_BTN_CIRCLE);
  press(OTPV_BTN_RIGHT);
  press(OTPV_BTN_CROSS);
  want("back is a no wherever the focus is", !room_gallery_did()[0] && on("block"), 1);
  press(OTPV_BTN_CIRCLE);
  room_gallery_tap(960, 500);
  want("a finger beside them does nothing, nor does one on what is behind", on("no") && !room_gallery_did()[0], 1);
  tap_plate("yes");
  want("and on it", !strcmp(room_gallery_did(), "blocked"), 1);
}

// Where upstream's code has them: the scene, the control, and its centre and size there.
static void places(void) {
  static const struct { GalleryPage page; int state; const char* open; const char* key; float x, y, w, h; } THERE[] = {
      // MultiRoomScene.Build.cs:87-104, PlateUi.cs:209
      {GALLERY_PLATES, 0, NULL, "quick", 380, 500, 520, 340}, {GALLERY_PLATES, 0, NULL, "join", 1540, 500, 520, 340},
      // RoomCodePad.cs:77-88
      {GALLERY_CODE, 0, NULL, "key:1", 774, 452, 170, 96}, {GALLERY_CODE, 0, NULL, "key:5", 960, 562, 170, 96}, {GALLERY_CODE, 0, NULL, "key:9", 1146, 672, 170, 96},
      {GALLERY_CODE, 0, NULL, "key:delete", 774, 782, 170, 96}, {GALLERY_CODE, 0, NULL, "key:0", 960, 782, 170, 96}, {GALLERY_CODE, 0, NULL, "key:ok", 1146, 782, 170, 96},
      // MultiRoomScene.Build.cs:136-141 and 176-183
      {GALLERY_MEMBERS, 4, NULL, "kick:account-1", 732, 344, 76, 76}, {GALLERY_MEMBERS, 4, NULL, "kick:account-4", 1788, 344, 76, 76},
      // :286-299
      {GALLERY_MEMBERS, 4, "stamps", "stamp:0", 316, 656, 172, 190}, {GALLERY_MEMBERS, 4, "stamps", "stamp:15", 1604, 852, 172, 190},
      {GALLERY_MEMBERS, 4, "stamps", "closeStamps", 960, 1000, 300, 70},
      // MultiPickViews.cs:128-137 and 94
      {GALLERY_STAMPS, 0, NULL, "stamp:8", 316, 636, 172, 190}, {GALLERY_STAMPS, 0, NULL, "closeStamps", 960, 772, 300, 70},
      {GALLERY_ROSTER, 0, NULL, "stamps", 200, 596, 340, 72}, {GALLERY_ROSTER, 1, NULL, "stamps", 1720, 596, 340, 72},
      // WorldLobbyScene.Build.cs:508-514, its sheet's corner at 400, 330
      {GALLERY_CONFIRM, 0, NULL, "no", 720, 648, 420, 96}, {GALLERY_CONFIRM, 0, NULL, "yes", 1200, 648, 420, 96}};
  const int n = (int)(sizeof THERE / sizeof *THERE);
  int right = 0;
  for (int i = 0; i < n; ++i) {
    room_gallery_open(THERE[i].page, THERE[i].state);
    if (THERE[i].open) tap_plate(THERE[i].open);
    const Plates* all = room_gallery_plates();
    const int k = plates_find(all, THERE[i].key);
    const Plate* p = k < 0 ? NULL : &all->plates[k];
    if (p && p->x == THERE[i].x && p->y == THERE[i].y && p->w == THERE[i].w && p->h == THERE[i].h) ++right;
    else printf("     %s: %g, %g, %g x %g\n", THERE[i].key, p ? p->x : 0, p ? p->y : 0, p ? p->w : 0, p ? p->h : 0);
  }
  want("the controls are where upstream has them", right, n);
}

static void pages(void) {
  room_gallery_open(GALLERY_PLATES, 0);
  int seen = 0;
  for (int i = 0; i < GALLERY_PAGES; ++i) {
    seen |= 1 << room_gallery_page();
    press(OTPV_BTN_TRI);
  }
  want("the gallery's pages go round", seen == (1 << GALLERY_PAGES) - 1 && room_gallery_page() == GALLERY_PLATES, 1);
  want("a board that is on can be pressed", on("quick"), 1);
  press(OTPV_BTN_SQUARE);
  want("one that is off not", on("back") && tap_plate("quick") && on("back"), 1);
}

// ---------------------------------------------------------------- pictures

static float s_before[960 * 544][3];
static void draw_page(void) {
  for (int i = 0; i < 2; ++i) {  // texts settle where they are (text.c)
    gfx_soft_clear(OTPV_RGB(0, 0, 0));
    skin_frame();
    text_frame();
    room_gallery_draw();
  }
}
static void shot(const char* name) {
  char path[600];
  snprintf(path, sizeof path, "%s/%s_%s.png", s_dir, name, lang_code());
  draw_page();
  if (!gfx_soft_save_png(path)) printf("cannot write %s\n", path);
}

// What a text covers: drawn alone on nothing, within `box` of the design (left, top, right, bottom)?
static int s_out;
static void inside(const char* what, const float box[4]) {
  const float(*now)[3] = (const float(*)[3])gfx_soft_pixels();
  int found = 0, out = 0;
  for (int i = 0; i < 960 * 544; ++i) {
    if (!memcmp(now[i], s_before[i], sizeof now[i])) continue;
    const float x = (float)(i % 960) + 0.5f, y = (float)(i / 960) + 0.5f;
    ++found;
    out += x < DSX(box[0]) || x > DSX(box[2]) || y < DSY(box[1]) || y > DSY(box[3]);
  }
  if (!out) return;
  printf("     %s (%s): %d of %d pixels outside\n", what, lang_code(), out, found);
  ++s_out;
}
static void clean(void) {
  gfx_soft_clear(OTPV_RGB(90, 90, 90));
  memcpy(s_before, gfx_soft_pixels(), sizeof s_before);
  skin_frame();
  text_frame();
}

// Every text of a plate stays on it; so do those of the cards, whose plates are drawn first and taken for the ground.
static void texts_inside(void) {
  static const GalleryPage PAGES[] = {GALLERY_PLATES, GALLERY_CODE, GALLERY_MEMBERS, GALLERY_STAMPS, GALLERY_ROSTER, GALLERY_CONFIRM};
  for (int p = 0; p < 6; ++p)
    for (int state = 0; state < room_gallery_states(PAGES[p]); ++state) {
      room_gallery_open(PAGES[p], state);
      const Plates* all = room_gallery_plates();
      for (int i = 0; i < all->count; ++i) {
        const Plate* b = &all->plates[i];
        if (!b->text[0]) continue;
        clean();
        plate_label(b->text, b->size, b->x, b->y - 3, b->w - 36, 1, 0);
        inside(b->text, (const float[4]){b->x - b->w / 2 + 14, b->y - b->h / 2, b->x + b->w / 2 - 14, b->y + b->h / 2});
      }
    }
  static const char* const NAMES[] = {"WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", "一位名字特别特别特别特别特别特别特别特别特别长的玩家", "ＷＷＷＷＷＷＷＷＷＷＷＷＷＷＷＷＷＷＷＷＷＷＷＷ", "a b"};
  for (int slots = 1; slots <= 8; ++slots)
    for (int n = 0; n < 4; ++n)
      for (int ph = ROOM_LOBBY; ph <= ROOM_RESULTS; ++ph) {
        RoomMember m = {.id = "a", .slot = 1, .host = 1, .mine = 1, .connected = n != 3, .away = 1, .ready = 1, .finished = 1, .in_round = n != 2, .course = 3, .level = 10, .score = 1234560, .stamp = -1};
        const float w = room_card_width(slots), x = 960;
        snprintf(m.name, sizeof m.name, "%s", NAMES[n]);
        plates_begin(&ui);
        clean();
        room_card_draw(&ui, &m, (RoomPhase)ph, x, ROOM_CARD_Y, w);
        inside(NAMES[n], (const float[4]){x - w / 2 - 1, ROOM_CARD_Y - 133, x + w / 2 + 1, ROOM_CARD_Y + 133});
      }
  RoomMember row[2];
  memset(row, 0, sizeof row);
  row[0].connected = row[1].connected = 1, row[0].stamp = row[1].stamp = -1;
  snprintf(row[0].name, sizeof row[0].name, "%s", NAMES[0]);
  snprintf(row[1].name, sizeof row[1].name, "%s", NAMES[1]);
  clean();
  room_roster_draw(row, 2, ROOM_PICKING, 1);
  inside("the rows", (const float[4]){1920 - 371, 120, 1920 - 29, 286});
  for (int i = 0; i < ROOM_STAMPS; ++i) {
    clean();
    plate_label(room_stamp_text(i), 21, 960, 500, 150, 1, 0);
    inside(room_stamp_text(i), (const float[4]){960 - 80, 480, 960 + 80, 520});
  }
  static const char LINE[] = "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW";
  static const float WIDE[LINE_STYLES] = {980, 1100, 1100, 1500, 980, 1320};
  for (int i = 0; i < LINE_STYLES; ++i) {
    clean();
    room_line_draw_at((LineStyle)i, 960, 540, LINE);
    inside("a line", (const float[4]){960 - WIDE[i] / 2 - 1, 480, 960 + WIDE[i] / 2 + 1, 600});
  }
  clean();
  const float low = room_line_draw_corner(LINE_REMOTE_TOAST, 14, tr("你还没回到房间，下一局就开始了，已被移出房间。"));
  inside("a line in the corner", (const float[4]){1465, 13, 1907, low});
}

static void portrait(void) {  // the picture an account may have, made here
  char path[600];
  snprintf(path, sizeof path, "%s/portrait.png", s_dir);
  gfx_soft_clear(OTPV_RGB(0, 0, 0));
  gfx_rect(0, 0, 960, 544, OTPV_RGB(40, 120, 200));
  gfx_rect(300, 100, 360, 344, OTPV_RGB(250, 220, 60));
  if (gfx_soft_save_png(path)) room_gallery_picture(path);
}

static void gallery(void) {
  static const char* const NAMES[GALLERY_PAGES] = {"plates", "code", "members", "stamps", "roster", "lines", "confirm"};
  char name[64];
  portrait();
  for (Lang lang = LANG_EN; lang < LANGUAGES; ++lang) {
    lang_set(lang);
    s_out = 0;
    clean();
    plate_label("WWWWWWWWWWWWWWWWWWWW", 32, 960, 540, 0, 1, 0);
    printf("     one that is not fitted, to see that it is found out:\n");
    inside("WWWW", (const float[4]){960 - 100, 500, 960 + 100, 580});
    want("a text that is too wide is noticed", s_out, 1);
    s_out = 0;
    texts_inside();
    want("no text leaves its place", s_out, 0);
    for (int p = 0; p < GALLERY_PAGES; ++p)
      for (int state = 0; state < room_gallery_states((GalleryPage)p); ++state) {
        room_gallery_open((GalleryPage)p, state);
        snprintf(name, sizeof name, "room_%s_%d", NAMES[p], state);
        shot(name);
      }
    room_gallery_open(GALLERY_CODE, 0);
    for (int i = 0; i < 5; ++i) tap_plate("key:8");
    shot("room_code_full");
    tap_plate("key:delete");
    shot("room_code_deleted");
    room_gallery_open(GALLERY_MEMBERS, 4);
    tap_plate("kick:account-2");
    shot("room_members_kick");
    room_gallery_open(GALLERY_MEMBERS, 4);
    tap_plate("stamps");
    shot("room_members_stamps");
    tap_plate("stamp:9");
    shot("room_members_bubble");
  }
  lang_set(LANG_ZH);
}

static void list(void) {
  int there = 0, n = 0;
  size_t bytes = 0;
  while (room_parts_picture(n)) {
    GfxTexture* t = skin_get(room_parts_picture(n));
    there += t != NULL;
    if (t) {
      const int w = gfx_texture_width(t), h = gfx_texture_height(t);
      printf("     %-34s %4d x %-4d %7d bytes\n", room_parts_picture(n), w, h, w * h * 4);
      bytes += (size_t)w * (size_t)h * 4;
    }
    ++n;
  }
  printf("     %d pictures, %zu bytes\n", n, bytes);
  want("every picture of the parts is staged", there, n);
  want("and then they are ready", room_parts_ready(), 1);
}

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  s_dir = argv[1];
  lang_set(LANG_ZH);
  skin_set_root(argv[2]);
  static const char* const FACES[3] = {"ui.ttf", "title.ttf", "zh.ttf"};
  char path[600];
  for (int i = 0; i < 3; ++i) {
    snprintf(path, sizeof path, "%s/%s", argv[3], FACES[i]);
    gfx_font_load(i, path);
  }
  snprintf(path, sizeof path, "%s/faces.bin", argv[3]);
  ui_font_load_table(path);
  pictures_at_once();
  focus();
  fingers_on();
  keypad();
  room();
  box();
  places();
  pages();
  list();
  gallery();
  room_parts_free();
  printf("%s\n", s_fail ? "room_parts_test failed" : "room_parts_test passed");
  return s_fail;
}
