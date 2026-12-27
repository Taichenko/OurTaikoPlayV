#include "remote_result.h"

#ifdef OTPV_ROOMS

#include <stdio.h>
#include <string.h>

#include "draw.h"
#include "hints.h"
#include "lang.h"
#include "room_result.h"

static const char* const PICTURES[] = {"remote/remote_bg.png", "remote/remote_mark.png", "multi/panel.png", "multi/plate.png", "multi/focus.png", "multi/bar.png",
                                       "multi/crown_clear.png", "multi/crown_fc.png", "multi/crown_dfc.png", "game/lane/lane_difficulty.png",
                                       "result/score/max_combo_ja.png"};
const char* remote_result_picture(int i) { return i >= 0 && i < (int)(sizeof PICTURES / sizeof *PICTURES) ? PICTURES[i] : NULL; }

const char* remote_result_closed(const RemoteOutcome* o, const RemoteState* s) {
  if (s->has_match && s->play.round != o->round) return "";  // that is another room by now, or its next song
  return s->status != REMOTE_OUT ? NULL : s->code;
}

void remote_result_place(Plates* ui, const RemoteOutcome* o, const RemoteState* s, int draining) {
  const RemoteMember* const me = remote_me(s);
  const int closed = remote_result_closed(o, s) != NULL, over = s->has_room && s->room.phase == REMOTE_RESULT, mine = me && me->again;
  plates_begin(ui);
  ui->by_place = 1;
  if (closed) plates_text_button(ui, "find", 440, 104, 480, 940, PLATE_ORANGE, tr("重新找人"), 40, 1);
  else plates_text_button(ui, "again", 440, 104, 480, 940, mine ? PLATE_SLATE : PLATE_ORANGE, mine ? tr("取消等待") : tr("再来一首"), 42, over && !s->leaving && (mine || !draining));
  plates_text_button(ui, "details", 440, 104, 960, 940, PLATE_TEAL, tr("我的成绩详情"), 38, 1);
  if (closed) plates_text_button(ui, "exit", 440, 104, 1440, 940, PLATE_SLATE, tr("返回入口"), 38, 1);
  else plates_text_button(ui, "leave", 440, 104, 1440, 940, PLATE_ROSE, tr("离开房间"), 38, 1);
  plates_settle(ui, closed ? "over" : "room", closed ? "find" : over ? "again" : "details");
}

static void count(ResultWord word, int n, float x, float y) {
  char number[32];
  room_result_word(word, x, y, 40, 240);
  room_number(n, number, sizeof number);
  plate_label(number, 40, x + 150, y - 2, 140, 0, 1);
}

static const char* missing(RemoteRow row) {
  switch (row) {
    case REMOTE_ROW_LEFT: return tr("对方中途离开了");
    case REMOTE_ROW_LOST: return tr("没有收到对方的成绩");
    case REMOTE_ROW_RECONNECTING: return tr("重连中…");
    default: return tr("等待对方结算");
  }
}

static void draw_row(const RemoteOutcome* o, const RemoteState* s, int seat) {
  static const SliceBorder BAR = {12, 0, 12, 0};  // bar.png.meta
  static const char* const CROWNS[] = {NULL, "multi/crown_clear.png", "multi/crown_fc.png", "multi/crown_dfc.png"};
  const float y = REMOTE_ROW_Y(seat);
  const int own = seat == o->seat;
  const RemoteSetup* const played = &o->seats[seat].setup;
  const RemoteStats* const stats = own ? &o->own : o->has_partner ? &o->partner : NULL;
  char number[32];
  plate_panel(960, y, 1800, 250, WHITE);
  sel_sliced("multi/bar.png", 960 - 882, y - 107, 1764, 214, BAR, 32, 24, seat ? OTPV_RGBA(41, 133, 173, 230) : OTPV_RGBA(219, 77, 56, 230));
  plate_course(played->course, played->level, 64, REMOTE_ROW_PLATE_X - 10, y + 66);
  if (!stats) {
    plate_label(missing(remote_row(o->partner_state, 0, remote_result_closed(o, s))), 46, 1170, y - 3, 1080, 0, 0);
    return;
  }
  if (stats->crown > 0 && stats->crown < 4) plate_icon(CROWNS[stats->crown], 742, y, 110, 110);
  else plate_label(tr("未过关"), 28, 742, y, 116, 0, 0);
  room_number(stats->score, number, sizeof number);
  plate_label(number, 74, 1120, y - 6, 306, 0, 1);
  count(WORD_GOOD, stats->good, 1290, y - 56);
  count(WORD_OK, stats->ok, 1290, y);
  count(WORD_BAD, stats->bad, 1290, y + 56);
  count(WORD_COMBO, stats->max_combo, 1640, y - 34);
  count(WORD_ROLLS, stats->rolls, 1640, y + 34);
}

// DrawRemoteEnd: the two lines under the rows.
static void draw_end(const RemoteOutcome* o, const RemoteState* s, int draining) {
  const char* const closed = remote_result_closed(o, s);
  const RemoteMember *const me = remote_me(s), *const partner = remote_partner(s);
  char said[256];
  const char *line = said, *more = "";
  if (closed) {
    remote_error_text(closed, said, sizeof said);
    if (closed[0]) more = tr("本局你的成绩已保留。");
    else line = tr("谢谢你和我一起演奏！");
  } else {
    line = me && me->again ? tr("等待对方答复…") : partner && partner->again ? tr("对方想再来一首！") : tr("谢谢你和我一起演奏！");
    more = draining ? tr("服务器即将更新，不能再开始新的一首。") : !s->has_room || s->room.phase != REMOTE_RESULT ? ""
           : remote_is_chooser(s) ? tr("下一首由你来选。") : tr("下一首由对方来选。");
  }
  plate_label(line, 36, 960, 792, 1700, 0, 0);
  plate_label_in(more, 28, 960, 842, 1700, PLATE_GOLD, 1, 0);
}

void remote_result_draw(const Plates* ui, const RemoteOutcome* o, const RemoteState* s, int draining) {
  const Hint hints[HINTS_MAX] = {{HINT_DPAD, HINT_STICK, tr("选择"), 0}, {HINT_CIRCLE, HINT_NONE, tr("确定"), 0}, {HINT_CROSS, HINT_NONE, tr("返回"), 0}};
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGB(13, 13, 31));
  sel_tex("remote/remote_bg.png", 0, 0, 1920, 1080, WHITE);
  plate_icon("remote/remote_mark.png", 92, 76, 104, 104);
  plate_label(tr("演奏结果"), 58, 160, 74, 0, 0, -1);
  plate_label(o->title, 44, 1860, 74, 1000, 0, 1);
  for (int seat = 0; seat < 2; ++seat) draw_row(o, s, seat);
  draw_end(o, s, draining);
  hints_line(hints, 3, 960, 1048, WHITE, 1);
  plates_draw(ui);
}

void remote_result_draw_ahead(void) {
  static const RemoteRow ROWS[] = {REMOTE_ROW_WAITING, REMOTE_ROW_RECONNECTING, REMOTE_ROW_LEFT, REMOTE_ROW_LOST};
  for (int i = 0; i < 4; ++i) plate_label(missing(ROWS[i]), 46, 960, 540, 1080, 0, 0);
  plate_label("0123456789,", 74, 960, 540, 0, 0, 0);
  plate_label("0123456789,", 40, 960, 540, 0, 0, 0);
  const char* const lines[] = {tr("等待对方答复…"), tr("对方想再来一首！")};
  for (int i = 0; i < 2; ++i) plate_label(lines[i], 36, 960, 792, 1700, 0, 0);
  const char* const more[] = {tr("下一首由你来选。"), tr("下一首由对方来选。"), tr("本局你的成绩已保留。")};
  for (int i = 0; i < 3; ++i) plate_label_in(more[i], 28, 960, 842, 1700, PLATE_GOLD, 1, 0);
  plate_label(tr("取消等待"), 42, 480, 940, 400, 1, 0);
  plate_label(tr("重新找人"), 40, 480, 940, 440 - 36, 1, 0);
  plate_label(tr("返回入口"), 38, 1440, 940, 440 - 36, 1, 0);
  const char* const ends[] = {"PARTNER_LEFT", "CONNECTION_LOST", "RESUME_REFUSED", "IDLE"};
  for (int i = 0; i < 4; ++i) {
    char said[256];
    remote_error_text(ends[i], said, sizeof said);
    plate_label(said, 36, 960, 792, 1700, 0, 0);
  }
  room_line_draw_at(LINE_REMOTE_NOTICE, 960, 160, tr("连接中断，正在重连…"));
  room_line_draw_at(LINE_REMOTE_NOTICE, 960, 160, tr("对方连接中断，正在等待对方回来…"));
  room_line_draw(LINE_REMOTE_TOAST, tr("已重新连上。"));
  room_line_draw(LINE_REMOTE_TOAST, tr("再按一次离开房间。"));
}

#endif  // OTPV_ROOMS
