// What the settings do: how they are kept, the overlay's focus (SettingsNavigator) and what each row is for in
// play, and that the lines of buttons fit in every language. Arguments: a folder to write to, the fonts.
#include "play_test.h"

#include "../src/hints.h"
#include "../src/keyscheme.h"
#include "../src/lang.h"
#include "../src/ui_font.h"

static SettingsOverlay o;
static OtpvSettings s;
static int key(uint32_t button) {
  const int done = settings_overlay_input(&o, &s, button, button, 1.0f / 60);
  settings_overlay_update(&o, &s, 1.0f / 60);
  settings_overlay_input(&o, &s, 0, 0, 1.0f / 60);
  return done;
}
static void go(int page) {
  while (o.zone != ZONE_RAIL) key(OTPV_BTN_CROSS);
  while (o.page > 0) key(OTPV_BTN_UP);
  while (o.page < o.page_count && o.pages[o.page] != page) key(OTPV_BTN_DOWN);
  key(OTPV_BTN_CIRCLE);
}
static void rest(void) { for (int i = 0; i < 120; ++i) settings_overlay_update(&o, &s, 1.0f / 60); }
static int touch(int x, int y) {
  const int done = settings_overlay_press(&o, &s, x, y);
  settings_overlay_release(&o);
  return done | settings_overlay_tap(&o, &s, x, y);
}

static void kept(void) {
  char path[600];
  OtpvSettings a, b;
  snprintf(path, sizeof path, "%s/settings.txt", s_dir);
  FILE* f = fopen(path, "w");
  fprintf(f, "audio_offset_ms = -12\njudge_offset_ms = 7\nbalance_loudness = 0\nlyrics = 0\nspeed = 99\nunknown = 3\nkey_pause = 16\n");
  fclose(f);
  settings_load(&a, path);
  want("a file from before keeps its three", a.audio_offset_ms == -12 && a.judge_offset_ms == 7 && !a.lyrics, 1);
  want("what it lacks is as usual", a.volume[VOLUME_MASTER] == 100 && a.neiro == 0 && a.judge_ms[2] == 108, 1);
  want("charts are not moved", a.auto_offset, 0);
  want("what is out of range is not", a.speed, 40);
  want("a button does one thing", a.keys[KEY_PAUSE], 0);
  a.neiro = NEIRO_MUTE;
  a.hidden_pages = 5;
  a.auto_offset = 1;
  settings_set_judge(&a, 0, 90);
  want("saved", settings_save(&a, path), 1);
  settings_load(&b, path);
  want("and read back", memcmp(&a, &b, sizeof a), 0);
  int balance = 0;
  char line[128];
  f = fopen(path, "r");
  while (fgets(line, sizeof line, f)) balance += strstr(line, "balance") != NULL;
  fclose(f);
  want("the old switch for evening songs out is gone from it", balance, 0);
  want("a wider good takes ok along", a.judge_ms[1] == 90 && a.judge_ms[2] == 108, 1);
  settings_set_judge(&a, 2, 20);
  want("a narrower bad the other two", a.judge_ms[0] == 20 && a.judge_ms[1] == 20, 1);
}

// What is loaded of a file that says this.
static OtpvSettings loaded(const char* text) {
  char path[600];
  OtpvSettings a;
  snprintf(path, sizeof path, "%s/old.txt", s_dir);
  FILE* f = fopen(path, "w");
  fputs(text, f);
  fclose(f);
  settings_load(&a, path);
  return a;
}
#define FIRST_KEYS "key_left_don = 11\nkey_right_don = 112\nkey_left_ka = 260\nkey_right_ka = 640\nkey_pause = 1024\nkey_restart = 0\n"

static void brought_up_to_date(void) {
  OtpvSettings usual, a, b;
  char path[600], line[200];
  settings_defaults(&usual);
  want("the usual keys are type G's", keyscheme_of(usual.keys), SCHEME_G);
  want("G is B's buttons with D's sticks",
       usual.keys[KEY_LEFT_DON] == (OTPV_BTN_RIGHT | OTPV_BTN_DOWN | 0xF << 12) && usual.keys[KEY_RIGHT_DON] == (OTPV_BTN_SQUARE | OTPV_BTN_CROSS | 0xF << 16) &&
           usual.keys[KEY_LEFT_KA] == (OTPV_BTN_L | OTPV_BTN_UP | OTPV_BTN_LEFT) && usual.keys[KEY_RIGHT_KA] == (OTPV_BTN_R | OTPV_BTN_TRI | OTPV_BTN_CIRCLE), 1);
  want("pause and restart are as before", usual.keys[KEY_PAUSE] == OTPV_BTN_START && !usual.keys[KEY_RESTART], 1);

  a = loaded("audio_offset_ms = -12\nspeed = 15\nvolume_drum = 80\nhidden_pages = 0\n" FIRST_KEYS);
  want("the first usual keys become G", keyscheme_of(a.keys), SCHEME_G);
  want("with the rest of the file kept", a.audio_offset_ms == -12 && a.speed == 15 && a.volume[VOLUME_DRUM] == 80 && a.keys[KEY_PAUSE] == OTPV_BTN_START, 1);
  want("and the file is of this version", a.version, SETTINGS_VERSION);
  a = loaded("speed = 15\n");
  want("so do those of a file from before the keys", keyscheme_of(a.keys) == SCHEME_G && a.speed == 15, 1);
  a = loaded("key_left_don = 11\nkey_right_don = 112\nkey_left_ka = 260\nkey_right_ka = 640\nkey_pause = 1024\nkey_restart = 2048\n");
  want("a restart key of one's own stays", keyscheme_of(a.keys) == SCHEME_G && a.keys[KEY_RESTART] == OTPV_BTN_SELECT, 1);

  a = loaded("key_left_don = 9\nkey_right_don = 112\nkey_left_ka = 262\nkey_right_ka = 640\nkey_pause = 1024\nkey_restart = 0\n");
  want("keys of one's own stay", a.keys[KEY_LEFT_DON] == 9 && a.keys[KEY_RIGHT_DON] == 112 && a.keys[KEY_LEFT_KA] == 262 && a.keys[KEY_RIGHT_KA] == 640, 1);
  want("and are none of the types", keyscheme_of(a.keys), SCHEME_CUSTOM);
  a = loaded("key_left_ka = 4\nkey_restart = 256\n");
  want("what such a file lacks was the first usual", a.keys[KEY_LEFT_DON] == 11 && a.keys[KEY_LEFT_KA] == 4 && a.keys[KEY_RESTART] == OTPV_BTN_L, 1);

  snprintf(line, sizeof line, "version = 1\n" FIRST_KEYS "drum_pad = %d\n", !usual.drum_pad);
  a = loaded(line);
  want("in a file of this version they were chosen", a.keys[KEY_LEFT_DON] == 11 && a.keys[KEY_RIGHT_KA] == 640, 1);
  want("and so was the touch drum", a.drum_pad, !usual.drum_pad);
  a = loaded("version = 1\nkey_left_ka = 4\n");
  want("what it lacks is type G's", a.keys[KEY_LEFT_KA] == 4 && a.keys[KEY_RIGHT_DON] == usual.keys[KEY_RIGHT_DON], 1);
  snprintf(line, sizeof line, "drum_pad = %d\ndrum_pad_sides = 1\ndrum_pad_size = 120\n", !usual.drum_pad);
  a = loaded(line);
  want("before, it is as usual now", a.drum_pad, usual.drum_pad);
  want("its place and size are kept", a.drum_pad_sides == 1 && a.drum_pad_size == 120, 1);

  a = loaded("hidden_pages = 42\n");
  want("the pages hidden then are hidden", a.hidden_pages, 1 << PAGE_PLAY | 1 << PAGE_SOUND | 1 << PAGE_PERSONAL);
  settings_overlay_open(&o, &a);
  int seen = 0;
  for (int i = 0; i < o.page_count; ++i) seen |= 1 << o.pages[i];
  want("the new one is there, after the keys", seen == (1 << PAGES) - 1 - 42 && o.pages[0] == PAGE_CONTROLS && o.pages[1] == PAGE_SCHEME, 1);
  a = loaded("hidden_pages = 63\n");
  want("all but the sidebar", a.hidden_pages, 63);
  a = loaded("version = 1\nhidden_pages = 255\n");
  want("which cannot be", a.hidden_pages, 255 - (1 << PAGE_SIDEBAR));

  // The player's own keys beside those in use
  want("nobody's own to begin with", keyscheme_has_own(&usual), 0);
  a = loaded("version = 1\n" "key_left_don = 11\nkey_right_don = 112\nkey_left_ka = 260\nkey_right_ka = 640\nkey_pause = 0\nkey_restart = 1024\n");
  want("a file without them: those in use", keyscheme_has_own(&a) && !memcmp(a.keys, a.own_keys, sizeof a.keys), 1);
  a = loaded("speed = 15\n" FIRST_KEYS);
  want("but the first usual keys were nobody's", keyscheme_has_own(&a), 0);
  want("whose pause is known", a.own_keys[KEY_PAUSE], OTPV_BTN_START);
  a = loaded("version = 1\nown_left_don = 8\nown_pause = 32\n");
  want("nor are some of six", keyscheme_has_own(&a) == 0 && a.own_keys[KEY_PAUSE] == OTPV_BTN_START, 1);
  a = loaded("version = 1\nown_left_don = 3\nown_right_don = 32\nown_left_ka = 258\nown_right_ka = 512\nown_pause = 1056\nown_restart = 1024\n");
  want("each set shares its buttons out by itself",
       keyscheme_of(a.keys) == SCHEME_G && a.own_keys[KEY_LEFT_KA] == 256 && a.own_keys[KEY_PAUSE] == 1024 && !a.own_keys[KEY_RESTART], 1);
  a = loaded("version = 1\nown_left_don = 15\nown_right_don = 240\nown_left_ka = 256\nown_right_ka = 512\nown_pause = 1024\nown_restart = 2048\n");
  want("a type's are not one's own", keyscheme_has_own(&a), 0);

  snprintf(path, sizeof path, "%s/kept.txt", s_dir);
  a = usual;
  keyscheme_apply(&a, SCHEME_E);
  a.drum_pad = !usual.drum_pad;
  settings_save(&a, path);
  settings_load(&b, path);
  want("saved and read again it is the same", memcmp(&a, &b, sizeof a) == 0 && keyscheme_of(b.keys) == SCHEME_E, 1);
}

static void navigate(void) {
  settings_defaults(&s);
  settings_overlay_open(&o, &s);
  want("opens on the rail", o.zone == ZONE_RAIL && o.page == 0 && o.page_count == PAGES, 1);
  want("the rail's end", key(OTPV_BTN_UP), 0);
  go(PAGE_PLAY);
  want("into the page", o.zone == ZONE_ROWS && o.row == 0, 1);
  want("right: a step", key(OTPV_BTN_RIGHT) == (SETTINGS_CHANGED | SETTINGS_KA) && s.audio_offset_ms == 1, 1);
  key(OTPV_BTN_CIRCLE);
  for (int i = 0; i < 4; ++i) key(OTPV_BTN_L);
  want("adjusting changes nothing yet", o.zone == ZONE_ADJUST && s.audio_offset_ms == 1 && o.adjust == -3, 1);
  key(OTPV_BTN_CROSS);
  want("nor when it is called off", o.zone == ZONE_ROWS && s.audio_offset_ms == 1, 1);
  key(OTPV_BTN_CIRCLE);
  key(OTPV_BTN_L);
  want("confirmed it does", (key(OTPV_BTN_CIRCLE) & SETTINGS_CHANGED) && s.audio_offset_ms == 0, 1);
  {
    int steps = 0;
    settings_overlay_input(&o, &s, OTPV_BTN_RIGHT, OTPV_BTN_RIGHT, 0);
    for (int i = 0; i < 60; ++i) steps += settings_overlay_input(&o, &s, 0, OTPV_BTN_RIGHT, 1.0f / 60) != 0;
    settings_overlay_input(&o, &s, 0, 0, 0);
    want("a held key goes on by itself", steps >= 8 && steps <= 14 && s.audio_offset_ms == steps + 1, 1);
  }
  const int rows = o.row_count, moved = s.audio_offset_ms;
  key(OTPV_BTN_DOWN);
  want("under it the automatic one", (key(OTPV_BTN_CIRCLE) & SETTINGS_CHANGED) && s.auto_offset && s.audio_offset_ms == moved, 1);
  key(OTPV_BTN_DOWN);
  key(OTPV_BTN_DOWN);
  key(OTPV_BTN_CIRCLE);
  want("the custom windows bring their rows", o.row_count == rows + 3 && s.judge_custom, 1);
  want("the focus stays on its row", o.row, 3);
  key(OTPV_BTN_LEFT);
  want("left turns it off", !s.judge_custom && o.row_count == rows, 1);
  want("off already", key(OTPV_BTN_LEFT), 0);
  for (int i = 0; i < 4; ++i) key(OTPV_BTN_UP);
  want("past the first row is the rail", o.zone, ZONE_RAIL);

  go(PAGE_SOUND);
  for (int i = 0; i < 3; ++i) key(OTPV_BTN_DOWN);
  want("the drum's volume is heard", key(OTPV_BTN_LEFT) == (SETTINGS_CHANGED | SETTINGS_DRUM) && s.volume[VOLUME_DRUM] == 95, 1);
  key(OTPV_BTN_DOWN);
  key(OTPV_BTN_DOWN);
  want("the voice's too", key(OTPV_BTN_RIGHT) == (SETTINGS_CHANGED | SETTINGS_SPEECH) && s.volume[VOLUME_VOICE] == 105, 1);
  want("and it is the last: nothing evens songs out", o.row == o.row_count - 1 && o.row_count == VOLUMES, 1);

  go(PAGE_PERSONAL);
  key(OTPV_BTN_CIRCLE);
  want("a list opens at its value", o.zone == ZONE_SHEET && o.sheet == 9, 1);
  key(OTPV_BTN_UP);
  key(OTPV_BTN_CIRCLE);
  want("and sets it", o.zone == ZONE_ROWS && s.speed == 9, 1);
  s.speed = 25;
  key(OTPV_BTN_CIRCLE);
  want("a speed between two shows the slower", o.sheet, 19);
  key(OTPV_BTN_DOWN);
  key(OTPV_BTN_DOWN);
  key(OTPV_BTN_CIRCLE);
  want("the last is 4.0", s.speed, 40);
  for (int i = 0; i < 4; ++i) key(OTPV_BTN_DOWN);
  key(OTPV_BTN_CIRCLE);
  for (int i = 0; i < NEIRO_SETS + 3; ++i) key(OTPV_BTN_DOWN);
  key(OTPV_BTN_CIRCLE);
  want("silence is the last sound", s.neiro, NEIRO_MUTE);

  go(PAGE_CONTROLS);
  key(OTPV_BTN_CIRCLE);
  key(OTPV_BTN_CIRCLE);
  want("waits for a button", o.zone, ZONE_CAPTURE);
  key(OTPV_BTN_CROSS);
  want("any is taken, from what had it", (s.keys[KEY_LEFT_DON] & OTPV_BTN_CROSS) && !(s.keys[KEY_RIGHT_DON] & OTPV_BTN_CROSS), 1);
  key(OTPV_BTN_CIRCLE);
  key(OTPV_BTN_DOWN);
  key(OTPV_BTN_CIRCLE);
  want("the first is removed", s.keys[KEY_LEFT_DON] & OTPV_BTN_RIGHT, 0);  // type G's first
  key(OTPV_BTN_CIRCLE);
  for (int i = 0; i < 9; ++i) key(OTPV_BTN_DOWN);
  key(OTPV_BTN_CIRCLE);
  want("all are", s.keys[KEY_LEFT_DON], 0);
  key(OTPV_BTN_CIRCLE);
  key(OTPV_BTN_DOWN);
  key(OTPV_BTN_CIRCLE);
  want("the usual ones are back", s.keys[KEY_LEFT_DON], settings_default_key(KEY_LEFT_DON));
  key(OTPV_BTN_DOWN);
  key(OTPV_BTN_DOWN);
  key(OTPV_BTN_CIRCLE);
  key(OTPV_BTN_CIRCLE);
  want("a stick is waited for too", (key(OTPV_BTN_RS_UP) & SETTINGS_CHANGED) && s.keys[KEY_LEFT_KA] & OTPV_BTN_RS_UP && !(s.keys[KEY_RIGHT_DON] & OTPV_BTN_RS_UP), 1);
  want("the panel itself has no use for one otherwise", key(0xFF << 12) == 0 && o.zone == ZONE_ROWS && o.row == KEY_LEFT_KA, 1);

  // 操作类型, from these keys that are none
  go(PAGE_SCHEME);
  const OtpvSettings own = s;
  want("the schemes and one's own keys, on which it opens", o.row_count == SCHEMES + 1 && o.row == SCHEME_CUSTOM, 1);
  key(OTPV_BTN_UP);
  key(OTPV_BTN_LEFT);
  want("up and left go on to the one before", o.row == SCHEME_F && keyscheme_of(s.keys) == SCHEME_CUSTOM, 1);
  want("it is used once confirmed", (key(OTPV_BTN_CIRCLE) & SETTINGS_CHANGED) && keyscheme_of(s.keys) == SCHEME_F, 1);
  want("in use already", key(OTPV_BTN_CIRCLE), 0);
  key(OTPV_BTN_RIGHT);
  key(OTPV_BTN_RIGHT);
  want("one's own are still there", o.row == SCHEME_CUSTOM && o.row_count == SCHEMES + 1, 1);
  want("the last", key(OTPV_BTN_RIGHT), 0);
  key(OTPV_BTN_CIRCLE);
  want("and come back whole", memcmp(s.keys, own.keys, sizeof s.keys), 0);
  settings_set_key(&s, KEY_PAUSE, OTPV_BTN_CROSS | OTPV_BTN_START);
  settings_overlay_update(&o, &s, 1.0f / 60);
  while (o.row != SCHEME_A) key(OTPV_BTN_UP);
  key(OTPV_BTN_CIRCLE);
  want("a scheme takes what it needs", keyscheme_of(s.keys) == SCHEME_A && s.keys[KEY_PAUSE] == OTPV_BTN_START, 1);
  while (o.row != SCHEME_CUSTOM) key(OTPV_BTN_DOWN);
  key(OTPV_BTN_CIRCLE);
  want("which one's own keys have again", s.keys[KEY_PAUSE], OTPV_BTN_CROSS | OTPV_BTN_START);
  while (o.row != SCHEME_G) key(OTPV_BTN_UP);
  key(OTPV_BTN_CIRCLE);
  want("the keys' page has the type's", s.keys[KEY_LEFT_DON], keyscheme_buttons(SCHEME_G, KEY_LEFT_DON));

  // Closed, written, read and opened again, it is all still there.
  {
    char path[600];
    OtpvSettings before = s, mine;
    snprintf(path, sizeof path, "%s/own.txt", s_dir);
    while (o.open) key(OTPV_BTN_CROSS);
    want("saved in type G", settings_save(&s, path), 1);
    settings_load(&s, path);
    want("read again it is the same", memcmp(&s, &before, sizeof s), 0);
    settings_overlay_open(&o, &s);
    go(PAGE_SCHEME);
    want("one's own keys are there after a restart", o.row_count == SCHEMES + 1 && o.row == SCHEME_G, 1);
    key(OTPV_BTN_DOWN);
    key(OTPV_BTN_CIRCLE);
    memcpy(mine.keys, own.keys, sizeof mine.keys);
    mine.keys[KEY_RIGHT_DON] &= ~OTPV_BTN_CROSS;
    mine.keys[KEY_PAUSE] = OTPV_BTN_CROSS | OTPV_BTN_START;
    want("and all six come back", memcmp(s.keys, mine.keys, sizeof s.keys), 0);

    // A change on the keys' page is a change of one's own.
    go(PAGE_CONTROLS);
    for (int i = 0; i < KEY_RESTART; ++i) key(OTPV_BTN_DOWN);
    key(OTPV_BTN_CIRCLE);
    key(OTPV_BTN_CIRCLE);
    key(OTPV_BTN_RS_DOWN);
    mine.keys[KEY_RIGHT_DON] &= ~OTPV_BTN_RS_DOWN;
    mine.keys[KEY_RESTART] = OTPV_BTN_RS_DOWN;
    want("the restart key bound to a stick", memcmp(s.keys, mine.keys, sizeof s.keys), 0);
    go(PAGE_SCHEME);
    key(OTPV_BTN_UP);
    key(OTPV_BTN_CIRCLE);
    want("type G takes it", keyscheme_of(s.keys) == SCHEME_G && !s.keys[KEY_RESTART] && s.keys[KEY_PAUSE] == OTPV_BTN_START, 1);
    settings_save(&s, path);
    settings_load(&s, path);
    settings_overlay_open(&o, &s);
    go(PAGE_SCHEME);
    key(OTPV_BTN_DOWN);
    key(OTPV_BTN_CIRCLE);
    want("one's own have it again", memcmp(s.keys, mine.keys, sizeof s.keys), 0);
    key(OTPV_BTN_UP);
    key(OTPV_BTN_CIRCLE);
  }
  go(PAGE_CONTROLS);
  key(OTPV_BTN_CIRCLE);
  for (int i = 0; i < 7; ++i) key(OTPV_BTN_DOWN);
  want("six buttons to take away, then the usual ones", o.sheet, 7);
  key(OTPV_BTN_CIRCLE);
  go(PAGE_SCHEME);
  want("the usual ones put back by hand take their place", o.row_count == SCHEMES && o.row == SCHEME_G, 1);
  key(OTPV_BTN_CROSS);
  want("back is the rail", o.zone == ZONE_RAIL && o.pages[o.page] == PAGE_SCHEME, 1);

  go(PAGE_SIDEBAR);
  key(OTPV_BTN_CIRCLE);
  want("a page is hidden, the focus stays", s.hidden_pages == 1 && o.page_count == PAGES - 1 && o.pages[o.page] == PAGE_SIDEBAR && o.row == 0, 1);
  key(OTPV_BTN_CIRCLE);
  want("and shown", !s.hidden_pages && o.page_count == PAGES, 1);
  key(OTPV_BTN_CROSS);
  key(OTPV_BTN_DOWN);
  want("the rail's last closes", (key(OTPV_BTN_CIRCLE) & SETTINGS_CLOSED) && !o.open, 1);

  // Fingers: a row's first gives it the focus; its control acts at once.
  settings_defaults(&s);
  settings_overlay_open(&o, &s);
  rest();
  touch(200, 330);
  want("a page", o.zone == ZONE_RAIL && o.pages[o.page] == PAGE_SCHEME, 1);
  rest();
  want("the console is no row", touch(1300, 500) == 0 && o.zone == ZONE_RAIL, 1);
  want("a scheme is taken at once", (touch(650, 340) & SETTINGS_CHANGED) && o.zone == ZONE_ROWS && keyscheme_of(s.keys) == SCHEME_A, 1);
  rest();
  want("the one there is is not", (touch(650, 340) & SETTINGS_CHANGED) == 0, 1);
  touch(650, 340 + 6 * 87);
  want("down to the last", keyscheme_of(s.keys), SCHEME_G);
  touch(200, 440);  // 操作类型 stands before it now
  want("the next page", o.zone == ZONE_RAIL && o.pages[o.page] == PAGE_PLAY, 1);
  rest();
  touch(1770, 435);
  want("a stepper's arrow", s.audio_offset_ms == 1 && o.row == 0 && o.zone == ZONE_ROWS, 1);
  rest();
  settings_overlay_press(&o, &s, 1770, 435);
  for (int i = 0; i < 60; ++i) settings_overlay_input(&o, &s, 0, 0, 1.0f / 60);
  settings_overlay_release(&o);
  want("held it goes on", s.audio_offset_ms > 8, 1);
  settings_overlay_tap(&o, &s, 1770, 435);
  const int offset = s.audio_offset_ms;
  for (int i = 0; i < 60; ++i) settings_overlay_input(&o, &s, 0, 0, 1.0f / 60);
  want("and stops with the finger", s.audio_offset_ms, offset);
  touch(200, 660);
  want("the volumes", o.pages[o.page], PAGE_SOUND);
  rest();
  settings_overlay_press(&o, &s, 1300, 435);
  settings_overlay_drag(&o, &s, 1690 - 4, 435, 0);
  want("a slider follows the finger", s.volume[VOLUME_MASTER], 200);
  settings_overlay_drag(&o, &s, 1267 + 210, 700, 265);
  want("wherever it goes", s.volume[VOLUME_MASTER], 100);
  settings_overlay_release(&o);
  touch(200, 885);
  touch(200, 885);
  want("the rail's button closes", o.open, 0);
}

static void frame(uint32_t pressed) { game_update(&g, 1.0f / 60, 0, 0, pressed); }
static void at(double ms) { while (g.song_ms < ms) game_update(&g, 0.001f, 0, 0, 0); }

static void play(void) {
  // One measure of dons, 500 ms apart.
  open_chart("", "1111,\n1111,", 0);
  g.settings.judge_custom = 1;
  g.settings.judge_ms[0] = 5;
  g.settings.judge_ms[1] = 10;
  g.settings.judge_ms[2] = 15;
  begin();
  at(8);
  frame(OTPV_BTN_CROSS);  // 咚 in type G, as ○ is 咔
  want("custom windows judge", p1->ok + p1->bad, 1);
  finish_song(&g);
  want("such a play is no record", p1->res_high_diff, 0);

  open_chart("", "1111,\n1111,", 0);
  g.settings.input_delay_ms = 50;
  begin();
  at(-50);
  game_update(&g, 0.001f, 0, 0, OTPV_BTN_CROSS);
  want("a press waits", p1->good, 0);
  at(5);
  want("and is judged as it comes out", p1->good == 1 && fabs(p1->last_offset_ms) < 5, 1);
  game_update(&g, 0.001f, 0, 0, OTPV_BTN_CROSS);
  frame(OTPV_BTN_START);
  want("the pause", g.paused, 1);
  want("drops those that wait", p1->press_count, 0);

  open_chart("", "1111,\n1111,", 0);
  g.settings.timing_display = TIMING_OK;
  settings_set_key(&g.settings, KEY_RIGHT_DON, OTPV_BTN_START);
  settings_set_key(&g.settings, KEY_RESTART, OTPV_BTN_SELECT);
  begin();
  at(0);
  frame(OTPV_BTN_START);
  want("a button does what it is bound to", p1->good == 1 && !g.paused, 1);
  want("a good hit's timing stays out", g.real_ms - p1->timing_ms > 1e6, 1);
  at(530);
  frame(OTPV_BTN_CROSS);
  want("one no longer bound does nothing", p1->ok, 0);
  frame(OTPV_BTN_START);
  want("an ok one's shows", p1->ok == 1 && g.real_ms - p1->timing_ms < 100, 1);
  frame(OTPV_BTN_SELECT);
  want("the restart key", g.cover == 1 && g.cover_to == OTPV_SCREEN_PLAY, 1);

  // The sticks: each a hand of its own.
  open_chart("", "3444,\n1111,", 0);
  begin();
  at(0);
  frame(OTPV_BTN_LS_LEFT | OTPV_BTN_RS_DOWN);
  want("both sticks strike a big don", p1->good == 1 && p1->combo == 1, 1);
  at(500);
  frame(OTPV_BTN_RS_UP);
  want("in type G no side of one is a ka", p1->good, 1);
  keyscheme_apply(&g.settings, SCHEME_E);
  at(1000);
  frame(OTPV_BTN_LS_LEFT | OTPV_BTN_RS_RIGHT);
  want("in type E some are", p1->good, 2);
  frame(OTPV_BTN_START);
  want("paused", g.paused, 1);
  const int focus = g.pause.focus;
  for (int i = 0; i < 30; ++i) frame(0);
  frame(OTPV_BTN_LS_DOWN);
  want("in the pause menu a stick is the directional buttons", g.paused && g.pause.open && g.pause.focus == focus + 1, 1);
  g.held = OTPV_BTN_LS_UP | OTPV_BTN_RS_UP;
  frame(OTPV_BTN_LS_UP | OTPV_BTN_RS_UP);
  want("two of them are one", g.pause.focus, focus);
  g.held = 0;
  frame(OTPV_BTN_START);
  for (int i = 0; i < 120 && g.paused; ++i) frame(0);
  for (int i = 0; i < 90 && !g.paused && g.song_ms < 1000; ++i) frame(0);
  g.held = OTPV_BTN_RS_LEFT;  // struck, and still over as the play is paused
  frame(OTPV_BTN_RS_LEFT);
  frame(OTPV_BTN_START);
  for (int i = 0; i < 30; ++i) frame(0);
  const int stays = g.pause.focus;
  g.held = OTPV_BTN_RS_DOWN;
  frame(OTPV_BTN_RS_DOWN);
  want("one that never went back is none there", g.paused && g.pause.focus == stays, 1);
  g.held = 0;
  frame(0);
  g.held = OTPV_BTN_RS_DOWN;
  frame(OTPV_BTN_RS_DOWN);
  want("once it has, it is", g.pause.focus, stays + 1);
  g.held = 0;

  open_chart("", "1111,\n1111,", 0);
  want("the touch drum is there from the start", g.settings.drum_pad && !g.settings.drum_pad_sides && g.settings.drum_pad_size == 100, 1);
  want("and takes a finger", game_touch_drum(&g, 960, 1000), 1);
  g.settings.drum_pad = 0;
  want("not when it is turned off", game_touch_drum(&g, 960, 1000), 0);

  // PlayerDefaults
  open_chart("", "1111,\n1111,", 0);
  g.screen = OTPV_SCREEN_SELECT;
  g.settings.speed = 15;
  g.settings.neiro = 3;
  frame(0);
  want("other defaults are the next song's options", p1->opt_speed == 15 && p1->opt_neiro == 3, 1);
  p1->opt_speed = 20;
  frame(0);
  want("a change for the song at hand stays", p1->opt_speed, 20);
  begin();
  want("in play too", p1->opt_speed, 20);
  g.screen = OTPV_SCREEN_SELECT;
  frame(0);
  want("back at the songs it is gone", p1->opt_speed, 15);
}

// general.language, the first row of 画面.
static void language(void) {
  char path[600];
  OtpvSettings b;
  snprintf(path, sizeof path, "%s/language.txt", s_dir);
  settings_defaults(&s);
  lang_set_system(LANG_JA);
  lang_choose(s.language);
  settings_overlay_open(&o, &s);
  go(PAGE_DISPLAY);
  rest();
  want("the language comes first, in the console's own", o.row == 0 && !strcmp(o.rows[0].label, "システム言語"), 1);
  want("to have looked picks none", s.language, LANG_SYSTEM);
  lang_set_system(LANG_EN);
  lang_choose(s.language);  // the next start
  settings_overlay_update(&o, &s, 1.0f / 60);
  want("it goes on after the console's", !strcmp(o.rows[0].label, "System Language") && s.language == LANG_SYSTEM, 1);
  key(OTPV_BTN_CIRCLE);
  want("the list opens at the one in use", o.zone == ZONE_SHEET && o.sheet == LANG_EN, 1);
  want("which to pick keeps it", (key(OTPV_BTN_CIRCLE) & SETTINGS_CHANGED) && s.language == LANG_EN, 1);
  lang_set_system(LANG_JA);
  lang_choose(s.language);
  want("whatever the console's is then", lang_now(), LANG_EN);
  key(OTPV_BTN_CIRCLE);
  key(OTPV_BTN_DOWN);
  key(OTPV_BTN_DOWN);
  want("moving in the list changes nothing", lang_now(), LANG_EN);
  want("another is picked", (key(OTPV_BTN_CIRCLE) & SETTINGS_CHANGED) && s.language == LANG_ZH, 1);
  want("and the panel says so at once", lang_now() == LANG_ZH && !strcmp(o.rows[0].label, "系统语言"), 1);
  want("the focus is where it was", o.zone == ZONE_ROWS && o.row == 0 && o.pages[o.page] == PAGE_DISPLAY, 1);
  want("saved", settings_save(&s, path), 1);
  settings_load(&b, path);
  want("and read back", b.language, LANG_ZH);
}

static const char* const IN[LANGUAGES] = {"English", "Japanese", "Chinese"};
static void fits(const char* what, int lang, float end, float limit) {
  char text[96];
  snprintf(text, sizeof text, "%s in %s ends by %g (%g)", what, IN[lang], limit, end);
  want(text, end > 0 && end <= limit, 1);
}

// The lines of buttons with a word beside each, on plates that do not grow.
static void button_lines(const char* fonts) {
  static const char* const FACES[] = {"ui.ttf", "title.ttf", "zh.ttf"};
  static const int SLOTS[] = {GFX_FONT_UI, GFX_FONT_TITLE, GFX_FONT_ZH};
  char path[600];
  for (int i = 0; i < 3; ++i) {
    snprintf(path, sizeof path, "%s/%s", fonts, FACES[i]);
    gfx_font_load(SLOTS[i], path);
  }
  snprintf(path, sizeof path, "%s/faces.bin", fonts);
  ui_font_load_table(path);
  open_chart("", "1111,\n1111,", 0);
  for (int lang = 0; lang < LANGUAGES; ++lang) {
    lang_set((Lang)lang);
    float pause = 0, strip = 0;
    for (int k = 0; k < 2 * 2 * PAUSE_ROWS; ++k) {
      PauseMenu m = {0};
      m.practice = k & 1;
      m.adjusting = k >> 1 & 1;
      m.focus = k >> 2;
      pause = fmaxf(pause, pause_menu_hints_end(&m));
    }
    fits("the pause menu's foot", lang, pause, PAUSE_WIDTH - 12);

    Hint hints[HINTS_MAX];
    g.select_phase = 0;
    for (g.searching = 0; g.searching < 2; ++g.searching)
      for (p1->auto_play = 0; p1->auto_play < 2; ++p1->auto_play) strip = fmaxf(strip, hints_width(hints, hints_wheel(&g, hints)));
    g.searching = p1->auto_play = 0;
    strip = fmaxf(strip, hints_width(hints, hints_entry(&g, hints)));
    g.select_phase = 2;
    g.songs[g.sel_song].num_courses = 2;
    g.songs[g.sel_song].courses[0].course_id = 3;
    g.songs[g.sel_song].courses[1].course_id = 4;
    for (p1->diff_ura = 0; p1->diff_ura < 2; ++p1->diff_ura) {
      float width = 0;
      for (p1->diff_focus = -2; p1->diff_focus < 3; ++p1->diff_focus) {
        const float now = hints_width(hints, hints_courses(&g, hints));
        if (width > 0 && fabsf(now - width) > 0.01f) want("the strip stays while the focus moves", 0, 1);
        width = now;
      }
      p1->diff_focus = 3;
      strip = fmaxf(strip, hints_width(hints, hints_courses(&g, hints)));
    }
    p1->diff_ura = 0;
    p1->option_open = 1;
    for (p1->option_row = 0; p1->option_row < 7; ++p1->option_row) strip = fmaxf(strip, hints_width(hints, hints_courses(&g, hints)));
    p1->option_open = 0;
    fits("the strip along the bottom", lang, 960 + strip * 0.5f, 1662);  // where the frames' panel begins
  }
  lang_set(LANG_ZH);
}

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  s_dir = argv[1];
  kept();
  brought_up_to_date();
  navigate();
  language();
  play();
  button_lines(argv[2]);
  game_fini(&g);
  printf(s_fail ? "settings: FAILED\n" : "settings: all as wanted\n");
  return s_fail;
}
