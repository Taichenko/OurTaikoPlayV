#include "remote_flow.h"

#ifdef OTPV_ROOMS

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lang.h"

int remote_is_open(const RemoteState* s) { return s->status != REMOTE_OUT && !s->leaving; }

RemoteView remote_view(const RemoteState* s, int entering_code) {
  if (s->status == REMOTE_OUT) return s->has_met ? REMOTE_VIEW_ENDED : entering_code ? REMOTE_VIEW_CODE : REMOTE_VIEW_MENU;
  if (s->leaving) return REMOTE_VIEW_LEAVING;
  const RemoteMember* me = remote_me(s);
  const int plays = s->has_match && !(me && me->left_play);
  switch (s->has_room ? s->room.phase : REMOTE_NO_PHASE) {
    // Joining by a number stays on its entry until the room has answered: a wrong one is corrected there.
    case REMOTE_NO_PHASE: return entering_code ? REMOTE_VIEW_CODE : REMOTE_VIEW_CONNECTING;
    case REMOTE_WAITING_ROOM: return REMOTE_VIEW_WAITING;
    case REMOTE_SELECT: return REMOTE_VIEW_CHOOSING;
    case REMOTE_SETUP: return REMOTE_VIEW_SETUP;
    case REMOTE_RESULT: return REMOTE_VIEW_OVER;
    case REMOTE_PLAYING: return plays ? REMOTE_VIEW_STARTING : REMOTE_VIEW_PARTNER_PLAYING;
    default: return REMOTE_VIEW_STARTING;
  }
}

RemoteWayOn remote_way_on(RemotePlace at, const RemoteState* s, int picking, int met) {
  const int open = remote_is_open(s), phase = s->has_room ? s->room.phase : REMOTE_NO_PHASE;
  const int choosing = open && phase == REMOTE_SELECT && remote_is_chooser(s);
  switch (at) {
    case REMOTE_AT_ROOM: return choosing && met ? REMOTE_GO_SELECT : REMOTE_STAY;
    case REMOTE_AT_SELECT: return picking && !choosing ? REMOTE_GO_ROOM : REMOTE_STAY;
    case REMOTE_AT_RESULT:  // both have asked for another song: the round is no longer the one whose result this is
      return !open || (phase != REMOTE_SELECT && phase != REMOTE_SETUP) ? REMOTE_STAY : choosing ? REMOTE_GO_SELECT : REMOTE_GO_ROOM;
    default: return REMOTE_STAY;
  }
}

RemoteLoad remote_load_of(const RemoteMember* member, const RemoteMember* other, int own) {
  if (!member || !member->connected) return REMOTE_LOAD_RECONNECTING;
  if (!member->prepared) return REMOTE_LOAD_DOWNLOADING;
  return own && other && !other->prepared ? REMOTE_LOAD_WAITING : REMOTE_LOAD_READY;
}

RemoteRow remote_row(int partner_state, int confirmed, const char* closed) {
  if (confirmed) return REMOTE_ROW_CONFIRMED;
  if (partner_state == REMOTE_PARTNER_LEFT || (closed && !strcmp(closed, "PARTNER_LEFT"))) return REMOTE_ROW_LEFT;
  if (closed) return REMOTE_ROW_LOST;
  return partner_state == REMOTE_PARTNER_AWAY ? REMOTE_ROW_RECONNECTING : REMOTE_ROW_WAITING;
}

// ---------------------------------------------------------------- courses

static const OnlineBlock* block_of(const RemoteState* s, int course) {
  return online_seat_block(s->blocks, s->block_count, course, s->seat, remote_partner(s) != NULL);
}

int remote_courses(const RemoteState* s, int out[OTPV_MAX_COURSES]) {
  int n = 0;
  for (int course = 0; course < OTPV_MAX_COURSES; ++course)
    if (block_of(s, course)) out[n++] = course;
  return n;
}

int remote_start_course(const int* courses, int count, int last) {
  const int wanted = last < 0 ? 3 : last;
  int best = -1;
  for (int i = 0; i < count; ++i) {
    const int off = abs(courses[i] - wanted), least = abs(best - wanted);
    if (best < 0 || off < least || (off == least && courses[i] > best)) best = courses[i];
  }
  return best;
}

int remote_course_of(const RemoteState* s, const RemoteSetup* setup) {
  int courses[OTPV_MAX_COURSES];
  const int n = remote_courses(s, courses);
  if (!setup || !setup->block) return -1;
  for (int i = 0; i < n; ++i)
    if (block_of(s, courses[i])->id == setup->block) return courses[i];
  return -1;
}

// ---------------------------------------------------------------- words

typedef struct { const char *code, *text; } Said;

static void unknown(const char* code, char* out, size_t size) { snprintf(out, size, tr("出错了（%s）。"), code); }

void remote_error_text(const char* code, char* out, size_t size) {
  static const Said TEXTS[] = {
      {"PARTNER_LEFT", N_("对方已离开。")},
      {"ROOM_NOT_FOUND", N_("没有这个号码的房间，请检查号码。")},
      {"BAD_ROOM_CODE", N_("房间号码是 5 位数字。")},
      {"ROOM_FULL", N_("这个房间已经满了。")},
      {"SAME_ACCOUNT", N_("两边不能用同一个账号。")},
      {"RULES_MISMATCH", N_("对方的游戏版本不同，请两边都更新到最新版。")},
      {"UPDATE_REQUIRED", N_("请更新游戏后再使用远程双人。")},
      {"RESUME_REFUSED", N_("离开太久，已退出房间。")},
      {"REPLACED", NC_("remote", "这个账号在别处进入了房间。")},
      {"IDLE", N_("太久没有操作，房间已关闭。")},
      {"DRAINING", N_("服务器正在更新，请过几分钟再试。")},
      {"PROTOCOL_ERROR", N_("通信出现问题，请重试。")},
      {"NOT_AVAILABLE", N_("远程双人暂未开放。")},
      {"SIGN_IN_REQUIRED", N_("远程双人需要 OurTaiko 账号，再选一次即可登录。")},
      {"AUTH_REQUIRED", N_("登录已过期，再选一次即可重新登录。")},
      {"AUTH_UNAVAILABLE", N_("无法连接账号中心，请稍后再试。")},
      {"BANNED", N_("该账号无法使用远程双人。")},
      {"SERVER_UNREACHABLE", N_("无法连接服务器。")},
      {"TIMEOUT", N_("服务器没有响应。")},
      {"SERVER_FULL", N_("服务器已满，请稍后再试。")},
      {"CONNECTION_LOST", N_("与房间的连接已中断。")},
      {"TOO_MANY_MESSAGES", N_("请求过多，连接已断开。")}};
  out[0] = 0;
  if (!code[0] || !strcmp(code, "LEFT")) return;
  for (size_t i = 0; i < sizeof TEXTS / sizeof *TEXTS; ++i)
    if (!strcmp(TEXTS[i].code, code)) {
      snprintf(out, size, "%s", trc(TEXTS[i].text));
      return;
    }
  unknown(code, out, size);
}

void remote_notice_text(const RemoteEvent* e, int own_seat, char* out, size_t size) {
  static const Said TEXTS[] = {
      {"DRAINING", N_("服务器即将更新，不能再开始新的一首。")},
      {"LOAD_FAILED", N_("歌曲下载或读取失败，请重试或换一首。")},
      {"AUDIO_MISMATCH", N_("两边的音频文件不一致，请换一首。")},
      {"CHART_MISMATCH", N_("两边的谱面不一致，请换一首。")},
      {"LOAD_TIMEOUT", N_("加载超时，请重新准备。")},
      {"START_VOIDED", N_("开始信号没能同时到达两边，请重新准备。")},
      {"SONG_UNAVAILABLE", N_("这首歌不能一起演奏，请换一首。")},
      {"NOT_CHOOSER", N_("现在轮到对方选歌。")}};
  const char* who = e->seat == own_seat ? tr("你") : tr("对方");
  if (e->seat >= 0 && !strcmp(e->code, "LOAD_FAILED")) {
    snprintf(out, size, tr("%s没能下载或读取歌曲，请重试或换一首。"), who);
    return;
  }
  if (e->seat >= 0 && !strcmp(e->code, "LOAD_TIMEOUT")) {
    snprintf(out, size, tr("%s加载超时，请重新准备。"), who);
    return;
  }
  for (size_t i = 0; i < sizeof TEXTS / sizeof *TEXTS; ++i)
    if (!strcmp(TEXTS[i].code, e->code)) {
      snprintf(out, size, "%s", tr(TEXTS[i].text));
      return;
    }
  unknown(e->code, out, size);
}

const char* remote_load_text(RemoteLoad load) {
  switch (load) {
    case REMOTE_LOAD_DOWNLOADING: return tr("下载中");
    case REMOTE_LOAD_WAITING: return tr("等待对方");
    case REMOTE_LOAD_RECONNECTING: return tr("重连中…");
    default: return tr("准备好");
  }
}

#endif  // OTPV_ROOMS
