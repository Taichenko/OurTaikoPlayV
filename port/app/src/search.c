#include "search.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "draw.h"
#include "game.h"
#include "lang.h"

// ---------------------------------------------------------------- SongSearchQuery

static int course_matches(const SearchQuery* q, const OtpvCourseInfo* c) {
  return (!q->difficulty || c->course_id == q->difficulty - 1) && (!q->level || (int)c->level == q->level);
}

static int char_bytes(const char* s) {
  int n = 1;
  while ((s[n] & 0xC0) == 0x80) ++n;
  return n;
}

static int fold(unsigned char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

// `text` up to `end` holds `like`: % is anything, _ one character, \ takes the next one as it is.
// ASCII letters match either case.
static int contains(const char* text, const char* end, const char* like) {
  const char *t = text, *p = like, *star = like, *star_t = text;  // as if a % came first
  for (;;) {
    while (*p == '%') { star = ++p; star_t = t; }
    if (!*p) return 1;  // and one last
    if (t >= end) return 0;
    const char* q = p;
    int same;
    if (*q == '_') {
      same = 1;
      t += char_bytes(t);
      ++q;
    } else {
      if (*q == '\\' && q[1]) ++q;
      same = fold((unsigned char)*t) == fold((unsigned char)*q);
      ++t;
      ++q;
    }
    if (same) { p = q; continue; }
    p = star;
    star_t += char_bytes(star_t);
    t = star_t;
    if (t >= end) return 0;
  }
}

int search_matches(const SearchQuery* q, const OtpvSongEntry* song) {
  int course = 0;
  for (int i = 0; i < song->num_courses; ++i) course |= course_matches(q, &song->courses[i]);
  if (!course) return 0;
  if (!q->keyword[0]) return 1;
  char* rest;
  long number = strtol(q->keyword, &rest, 10);
  if (*rest || number < 0) number = 0;
  for (const char* line = song->search; line && *line;) {
    const char* end = strchr(line, '\n');
    if (!end) end = line + strlen(line);
    if (*line == '#' && song->server) {
      if (number && strtol(line + 1, NULL, 10) == number) return 1;
    } else if (contains(line, end, q->keyword)) {
      return 1;
    }
    line = *end ? end + 1 : end;
  }
  return 0;
}

int search_needs_clear(const SearchQuery* q, const OtpvSongEntry* song) {
  if (!q->order) return 0;
  for (int i = 0; i < song->num_courses; ++i)
    if (course_matches(q, &song->courses[i]) && song->courses[i].best_crown < q->order) return 1;
  return 0;
}

int search_songs(const SearchQuery* q, const OtpvSongEntry* songs, const int* from, int count, int* out) {
  int n = 0;
  for (int first = 1; first >= 0; --first)
    for (int i = 0; i < count; ++i) {
      const OtpvSongEntry* s = &songs[from[i]];
      if (search_needs_clear(q, s) == first && search_matches(q, s)) out[n++] = from[i];
    }
  return n;
}

// ---------------------------------------------------------------- SongSearchView

static const float ROW_Y[4] = {340, 458, 576, 694};

void search_panel_open(SearchPanel* p, const SearchQuery* query) {
  memset(p, 0, sizeof *p);
  p->query = *query;
  p->open = 1;
  p->row = SEARCH_ROW_DIFFICULTY;
}

static SearchAct move_row(SearchPanel* p, int delta, SearchAct sound) {
  p->row = (p->row + delta + SEARCH_ROWS) % SEARCH_ROWS;
  return sound;
}

static SearchAct change(SearchPanel* p, int row, int delta) {
  p->row = row;
  p->too_long = 0;
  if (row == SEARCH_ROW_DIFFICULTY) p->query.difficulty = (p->query.difficulty + delta + 6) % 6;
  if (row == SEARCH_ROW_LEVEL) p->query.level = (p->query.level + delta + 11) % 11;
  if (row == SEARCH_ROW_ORDER) p->query.order = (p->query.order + delta + 4) % 4;
  return SEARCH_KA;
}

static SearchAct type_keyword(SearchPanel* p) {
  p->typing = 1;
  p->too_long = 0;
  return SEARCH_TYPE;
}

static SearchAct ka(SearchPanel* p, int delta) {
  if (p->row >= SEARCH_ROW_DIFFICULTY && p->row <= SEARCH_ROW_ORDER) return change(p, p->row, delta);
  return move_row(p, delta, SEARCH_KA);
}

SearchAct search_panel_input(SearchPanel* p, uint32_t pressed) {
  if (!p->open || p->typing) return SEARCH_NOTHING;
  if (pressed & OTPV_BTN_CROSS) return SEARCH_CLOSE;
  if (pressed & OTPV_BTN_UP) return move_row(p, -1, SEARCH_KA);
  if (pressed & OTPV_BTN_DOWN) return move_row(p, 1, SEARCH_KA);
  if (pressed & (OTPV_BTN_L | OTPV_BTN_LEFT)) return ka(p, -1);
  if (pressed & (OTPV_BTN_R | OTPV_BTN_RIGHT)) return ka(p, 1);
  if (!(pressed & (OTPV_BTN_CIRCLE | OTPV_BTN_START))) return SEARCH_NOTHING;
  if (p->row == SEARCH_ROW_KEYWORD) return type_keyword(p);
  if (p->row == SEARCH_ROW_APPLY) return SEARCH_SUBMIT;
  if (p->row == SEARCH_ROW_CLOSE) return SEARCH_CLOSE;
  return move_row(p, 1, SEARCH_DON);
}

SearchAct search_panel_tap(SearchPanel* p, int x, int y) {
  if (!p->open || p->typing) return SEARCH_NOTHING;
  for (int row = SEARCH_ROW_DIFFICULTY; row <= SEARCH_ROW_ORDER; ++row) {
    if (abs(y - (int)ROW_Y[row]) > 38) continue;
    if (abs(x - 795) <= 38) return change(p, row, -1);
    if (abs(x - 1445) <= 38) return change(p, row, 1);
  }
  if (panel_hit(x, y, 750, 302, 740, 76)) {
    if (p->row == SEARCH_ROW_KEYWORD) return type_keyword(p);
    p->row = SEARCH_ROW_KEYWORD;
    return SEARCH_KA;
  }
  if (panel_hit(x, y, 415, 782, 500, 76)) return SEARCH_SUBMIT;
  if (panel_hit(x, y, 1005, 782, 500, 76)) return SEARCH_CLOSE;
  return SEARCH_NOTHING;
}

void search_panel_typed(SearchPanel* p, const char* text) {
  p->typing = 0;
  if (!text) return;
  while (*text == ' ') ++text;
  size_t n = strlen(text);
  while (n && text[n - 1] == ' ') --n;
  if (n > SEARCH_KEYWORD_BYTES) { p->too_long = 1; return; }
  memcpy(p->query.keyword, text, n);
  p->query.keyword[n] = 0;
}

void search_panel_draw(const SearchPanel* p) {
  static const char* const LABELS[4] = {N_("关键词"), N_("难度"), N_("星级"), N_("排序")};
  static const char* const DIFFICULTIES[6] = {N_("全部"), N_("简单"), N_("普通"), N_("困难"), N_("魔王"), N_("里魔王")};
  static const char* const ORDERS[4] = {N_("通常"), N_("未通关优先"), N_("未全连优先"), N_("未全良优先")};
  const float a = fminf(1.0f, p->shown_sec / PANEL_FADE_SEC);
  const uint32_t ink = with_alpha(GLASS_INK, a), muted = with_alpha(GLASS_MUTED, a);
  panel_glass(320, 140, 1280, 800, a);
  sel_text_fit(960, 208, 48, 1100, ink, 0, tr("歌曲搜索"));
  if (p->too_long) sel_text_fit(960, 263, 24, 1100, muted, 0, tr("Keyword 过长（最多 200 字节）。"));
  if (p->row <= SEARCH_ROW_ORDER) {
    panel_box(360, ROW_Y[p->row] - 48, 1200, 96, 24, with_alpha(GLASS_LIT, a));
    panel_rim(360, ROW_Y[p->row] - 48, 1200, 96, 24, with_alpha(GLASS_ACCENT, a));
  }
  for (int row = 0; row < 4; ++row) {
    const float y = ROW_Y[row];
    sel_text_fit(560, y, 36, 300, ink, 0, tr(LABELS[row]));
    panel_box(750, y - 38, 740, 76, 38, with_alpha(row ? GLASS_FAINT : OTPV_RGBA(0, 0, 0, 77), a));
    if (!row) {
      if (p->query.keyword[0]) panel_text_left(780, y, 36, 680, ink, p->query.keyword);
      else panel_text_left(780, y, 30, 680, with_alpha(muted, 0.7f), tr("曲名 / 副标题 / 谱师"));
      continue;
    }
    char stars[16];
    snprintf(stars, sizeof stars, "★ %d", p->query.level);
    sel_text_fit(1120, y, 36, 540, ink, 0,
                 row == SEARCH_ROW_DIFFICULTY ? tr(DIFFICULTIES[p->query.difficulty])
                 : row == SEARCH_ROW_ORDER    ? tr(ORDERS[p->query.order])
                 : p->query.level             ? stars
                                              : tr("全部"));
    panel_dot(795, y, 56, 56, with_alpha(GLASS_LIT, a));
    panel_dot(1445, y, 56, 56, with_alpha(GLASS_LIT, a));
    sel_text_c(795, y, 60, ink, 0, "‹");
    sel_text_c(1445, y, 60, ink, 0, "›");
  }
  panel_box(415, 782, 500, 76, 38, with_alpha(GLASS_ACCENT, p->row == SEARCH_ROW_APPLY ? a : 0.5f * a));
  panel_box(1005, 782, 500, 76, 38, with_alpha(p->row == SEARCH_ROW_CLOSE ? OTPV_RGBA(255, 255, 255, 92) : GLASS_LIT, a));
  sel_text_fit(665, 820, 36, 460, ink, 0, tr("搜索"));
  sel_text_fit(1255, 820, 36, 460, ink, 0, tr("返回"));
  sel_text_fit(960, 899, 24, 1100, muted, 0,
               p->typing                       ? tr("收起键盘，结束输入")
               : p->row == SEARCH_ROW_KEYWORD ? tr("按 ○ 或再次点按关键词，开始输入")
                                               : tr("↑↓ 选择 · ←→ 调整 · ○ 确认 · 点按箭头调整筛选"));
}
