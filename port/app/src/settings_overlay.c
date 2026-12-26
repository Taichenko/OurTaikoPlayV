#include "settings_overlay.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "draw.h"
#include "game.h"
#include "keyscheme.h"
#include "lang.h"
#include "online.h"
#include "pad_diagram.h"
#include "text.h"

// ---------------------------------------------------------------- SettingsCatalog

enum {
  ID_AUDIO_OFFSET = 1, ID_JUDGE_OFFSET, ID_JUDGE_CUSTOM, ID_JUDGE_GOOD, ID_JUDGE_OK, ID_JUDGE_BAD, ID_INPUT_DELAY,
  ID_DRUM_PAD, ID_DRUM_PAD_SIDES, ID_DRUM_PAD_SIZE,
  ID_FPS_COUNTER, ID_CHARA_3D, ID_PICTURE, ID_LYRICS,
  ID_SERVER_LINE, ID_SIGN_OUT, ID_REFRESH_LIST, ID_REFRESH_LOGIN,
  ID_SPEED, ID_VANISH, ID_INVERSE, ID_RANDOM, ID_NEIRO,
  ID_TABLE_COURSES, ID_TABLE_SCOPE, ID_TIMING_DISPLAY, ID_JUDGE_COUNTER, ID_PRACTICE_REVIEW, ID_LANGUAGE,
  ID_SCHEME = 30,  // and the SCHEME_*
  ID_VOLUME = 40,  // and the VOLUME_* on top
  ID_KEY = 50,     // and the KEY_*
  ID_AUTO_OFFSET = 56, ID_BALANCE,
  ID_SHOW = 60     // and the PAGE_*
};

static const int PAGE_ORDER[PAGES] = {PAGE_CONTROLS, PAGE_SCHEME, PAGE_PLAY, PAGE_DISPLAY, PAGE_SOUND, PAGE_ACCOUNTS, PAGE_PERSONAL, PAGE_SIDEBAR};
static const char* const PAGE_TITLES[PAGES] = {N_("按键"), N_("演奏"), N_("画面"), N_("声音"), N_("账号"), N_("个性化设置"), N_("侧栏"), N_("操作类型")};
static const char* const PAGE_SUBTITLES[PAGES] = {
    N_("演奏时的按键与摇杆"), N_("偏移、判定与触屏"), N_("语言、帧率显示、咚酱与背景"), N_("音量"), N_("加入时登录；这里可以退出登录"),
    N_("可以跟随账号的设置在本机的默认值"), N_("选择要在侧栏中显示的分类。"), N_("按键与摇杆各敲哪一面，一次选好")};

static const char* const LAYOUTS[2] = {N_("中央"), N_("左右两侧")};
static const char* const LINES[3] = {NC_("line", "自动"), N_("源站"), N_("中国大陆")};
static const char* const RANDOMS[3] = {NC_("setting", "关"), N_("随性"), N_("乱来")};
static const char* const COURSES[6] = {N_("魔王 + 里魔王"), N_("简单"), N_("普通"), N_("困难"), N_("魔王"), N_("里魔王")};
static const char* const SCOPES[2] = {N_("当前文件夹"), N_("全部歌曲")};
static const char* const TIMINGS[3] = {N_("良 + 可"), N_("可"), NC_("setting", "关")};
static const char* const JUDGES[3] = {N_("良"), N_("可"), N_("不可")};
static const char* const SPEEDS[22] = {"0.1", "0.2", "0.3", "0.4", "0.5", "0.6", "0.7", "0.8", "0.9", "1.0", "1.1",
                                       "1.2", "1.3", "1.4", "1.5", "1.6", "1.7", "1.8", "1.9", "2.0", "3.0", "4.0"};
static const char* const NEIROS[NEIRO_SETS + 1] = {
    N_("太鼓"), N_("祭典"), N_("猫狗"), N_("豪华太鼓"), N_("架子鼓"), N_("铃鼓"), N_("和田咚"), N_("拍手"), N_("康加鼓"), N_("8 比特太鼓"), N_("嘿哟"),
    N_("机械咚"), N_("船梨精"), N_("说唱"), N_("细贝先生"), N_("朱美酱"), N_("合成鼓"), N_("手里剑"), N_("气泡膜"), N_("电吉他"), N_("鱼"), N_("静音")};
static const char* const KEY_NAMES[KEYS] = {N_("左咚"), N_("右咚"), N_("左咔"), N_("右咔"), NC_("key", "暂停"), NC_("key", "重新开始")};
enum { ALL_BUTTONS = 20, FIRST_STICK = 12 };  // of OTPV_BTN_*
static const char* const BUTTONS[ALL_BUTTONS] = {
    "←", "→", "↑", "↓", "○", "×", "□", "△", "L", "R", "START", "SELECT",
    N_("左摇杆 ←"), N_("左摇杆 →"), N_("左摇杆 ↑"), N_("左摇杆 ↓"), N_("右摇杆 ←"), N_("右摇杆 →"), N_("右摇杆 ↑"), N_("右摇杆 ↓")};
_Static_assert(1u << ALL_BUTTONS == OTPV_BTN_ALL + 1u && 1u << FIRST_STICK == OTPV_BTN_LS_LEFT, "a button without a name");

const char* settings_neiro_name(int set) { return tr(NEIROS[set < 0 || set > NEIRO_SETS ? NEIRO_SETS : set]); }

static int adjustable(const SettingRow* r) { return r->kind == SETTING_CHOICE || r->kind == SETTING_NUMBER || r->kind == SETTING_SLIDER; }
static int speed_of(int choice) { return choice < 20 ? choice + 1 : choice == 20 ? 30 : 40; }

static int* place_of(OtpvSettings* s, int id) {
  switch (id) {
    case ID_AUDIO_OFFSET: return &s->audio_offset_ms;
    case ID_JUDGE_OFFSET: return &s->judge_offset_ms;
    case ID_AUTO_OFFSET: return &s->auto_offset;
    case ID_BALANCE: return &s->balance_loudness;
    case ID_JUDGE_CUSTOM: return &s->judge_custom;
    case ID_JUDGE_GOOD: case ID_JUDGE_OK: case ID_JUDGE_BAD: return &s->judge_ms[id - ID_JUDGE_GOOD];
    case ID_INPUT_DELAY: return &s->input_delay_ms;
    case ID_DRUM_PAD: return &s->drum_pad;
    case ID_DRUM_PAD_SIDES: return &s->drum_pad_sides;
    case ID_DRUM_PAD_SIZE: return &s->drum_pad_size;
    case ID_FPS_COUNTER: return &s->fps_counter;
    case ID_CHARA_3D: return &s->chara_3d;
    case ID_PICTURE: return &s->picture;
    case ID_LYRICS: return &s->lyrics;
    case ID_SERVER_LINE: return &s->server_line;
    case ID_VANISH: return &s->vanish;
    case ID_INVERSE: return &s->inverse;
    case ID_RANDOM: return &s->random;
    case ID_TABLE_COURSES: return &s->table_courses;
    case ID_TABLE_SCOPE: return &s->table_scope;
    case ID_TIMING_DISPLAY: return &s->timing_display;
    case ID_JUDGE_COUNTER: return &s->judge_counter;
    case ID_PRACTICE_REVIEW: return &s->practice_review;
    case ID_LANGUAGE: return &s->language;
    default: return id >= ID_VOLUME && id < ID_VOLUME + VOLUMES ? &s->volume[id - ID_VOLUME] : NULL;
  }
}

static int get(const OtpvSettings* s, const SettingRow* r) {
  if (r->id == ID_SPEED) {
    int i = 21;
    while (i && speed_of(i) > s->speed) --i;
    return i;
  }
  if (r->id == ID_NEIRO) return s->neiro < 0 ? NEIRO_SETS : s->neiro;
  if (r->kind == SETTING_SCHEME) return keyscheme_of(s->keys) == r->id - ID_SCHEME;
  if (r->id == ID_LANGUAGE) return (int)lang_now();  // also of a player who has not picked one
  if (r->id >= ID_SHOW) return !(s->hidden_pages >> (r->id - ID_SHOW) & 1);
  const int* at = place_of((OtpvSettings*)s, r->id);
  return at ? *at : 0;
}

static void set(OtpvSettings* s, const SettingRow* r, int value) {
  if (r->id == ID_SPEED) s->speed = speed_of(value);
  else if (r->id == ID_NEIRO) s->neiro = value == NEIRO_SETS ? NEIRO_MUTE : value;
  else if (r->id >= ID_SHOW) s->hidden_pages = (s->hidden_pages & ~(1 << (r->id - ID_SHOW))) | !value << (r->id - ID_SHOW);
  else if (r->id >= ID_JUDGE_GOOD && r->id <= ID_JUDGE_BAD) settings_set_judge(s, r->id - ID_JUDGE_GOOD, value);
  else if (place_of(s, r->id)) *place_of(s, r->id) = value;
  if (r->id == ID_LANGUAGE) lang_choose(value);
}

static int clamp(const SettingRow* r, int value) { return value < r->least ? r->least : value > r->most ? r->most : value; }
static int step(const SettingRow* r, int value, int delta) { return clamp(r, value + delta * r->step); }

static const char* option(const SettingRow* r, int i) { return trc(r->options[i]); }

static void format(const SettingRow* r, int value, char* out, size_t room) {
  if (r->options) snprintf(out, room, "%s", option(r, clamp(r, value)));
  else if (r->id == ID_AUDIO_OFFSET || r->id == ID_JUDGE_OFFSET) snprintf(out, room, value > 0 ? "+%d ms" : "%d ms", value);
  else if (r->id == ID_INPUT_DELAY && !value) snprintf(out, room, "%s", TRC("setting", "关"));
  else if (r->kind == SETTING_SLIDER) snprintf(out, room, "%d%%", value);
  else snprintf(out, room, "%d ms", value);
}

static SettingRow* add(SettingsOverlay* o, int kind, int id, const char* group, const char* label, const char* text) {
  SettingRow* r = &o->rows[o->row_count++];
  *r = (SettingRow){.id = id, .kind = kind, .group = group, .label = label, .text = text, .step = 1};
  if (kind == SETTING_TOGGLE) r->most = 1;
  return r;
}
static void add_options(SettingsOverlay* o, int kind, int id, const char* group, const char* label, const char* text,
                        const char* const* options, int count) {
  SettingRow* r = add(o, kind, id, group, label, text);
  r->options = options;
  r->most = count - 1;
}
static void add_number(SettingsOverlay* o, int kind, int id, const char* group, const char* label, const char* text, int least,
                       int most, int step, int usual) {
  SettingRow* r = add(o, kind, id, group, label, text);
  r->least = least;
  r->most = most;
  r->step = step;
  r->usual = usual;
}
// Its description is the next row's own.
#define SAY(...) (snprintf(o->texts[o->row_count], SETTINGS_TEXT, __VA_ARGS__), o->texts[o->row_count])

// The schemes, and the player's own keys once there have been any.
static void build_schemes(SettingsOverlay* o, const OtpvSettings* s) {
  for (int i = 0; i < SCHEMES + keyscheme_has_own(s); ++i) add(o, SETTING_SCHEME, ID_SCHEME + i, NULL, keyscheme_name(i), keyscheme_text(i));
}

static void build_play(SettingsOverlay* o, const OtpvSettings* s) {
  static const char* const ORDER[3] = {N_("调到超过可时，可也会一起调大。"), N_("保持在良与不可之间，会带动它们一起移动。"),
                                       N_("超出此范围的击打不计。调到小于可时，可也会一起调小。")};
  static const char* const WINDOWS[3] = {N_("良判定范围"), N_("可判定范围"), N_("不可判定范围")};
  static const int STANDARD[3] = {25, 75, 108};
  add_number(o, SETTING_NUMBER, ID_AUDIO_OFFSET, tr("偏移"), tr("偏移 A（音频）"), tr("相对音乐移动谱面。负数：提前；正数：推迟。"), -9999, 9999, 1, 0);
  add(o, SETTING_TOGGLE, ID_AUTO_OFFSET, NULL, tr("自动校正谱面偏移"),
      tr("加载时测量谱面与音乐的偏差，结果可靠时才移动谱面。偏移 A 仍在其上生效。"));
  add_number(o, SETTING_NUMBER, ID_JUDGE_OFFSET, NULL, tr("偏移 B（判定）"), tr("只移动判定范围。负数：提前；正数：推迟。"), -9999, 9999, 1, 0);
  add(o, SETTING_TOGGLE, ID_JUDGE_CUSTOM, NULL, tr("自定义判定范围"),
      tr("所有难度和模式都使用自定义的良/可/不可判定范围。关：各难度的标准范围。开启期间不保存也不上传成绩。"));
  for (int w = 0; w < 3 && s->judge_custom; ++w)
    add_number(o, SETTING_NUMBER, ID_JUDGE_GOOD + w, NULL, tr(WINDOWS[w]),
               SAY(tr("距离音符前后不超过这么多毫秒的击打判为%s。%s"), tr(JUDGES[w]), tr(ORDER[w])), 1, 300, 1, STANDARD[w]);
  add_number(o, SETTING_NUMBER, ID_INPUT_DELAY, tr("输入"), tr("输入延迟"), tr("像街机一样，在判定、声音和效果之前延迟击鼓输入。"), 0, 100, 1, 0);
  add(o, SETTING_TOGGLE, ID_DRUM_PAD, tr("触屏"), tr("单人游玩触屏鼓"), tr("在单人模式中显示触屏鼓，可以用触摸和点击敲击。"));
  add_options(o, SETTING_CHOICE, ID_DRUM_PAD_SIDES, NULL, tr("触屏鼓布局"),
              tr("中央：屏幕底部中间一面鼓。左右两侧：屏幕底部两角各一面鼓，宽屏上双手拇指更容易够到。鼓面内是咚，鼓面外是咔。"), LAYOUTS, 2);
  add_number(o, SETTING_SLIDER, ID_DRUM_PAD_SIZE, NULL, tr("触屏鼓大小"), tr("触屏鼓的大小。100% 是原始大小，以鼓心为中心放大或缩小。"), 50, 150, 5, 100);
}

static void build_accounts(SettingsOverlay* o) {
  const char* const line = online_enabled() ? trc(LINES[online_line()]) : tr("离线");
  add(o, SETTING_ACTION, ID_SIGN_OUT, "1P", tr("退出登录"), tr("退出 1P 的登录，并把该账号从本机移除。"));
  add_options(o, SETTING_LIST, ID_SERVER_LINE, tr("服务器"), tr("服务器线路"),
              SAY(tr("连接 OurTaikoNET 时使用的地址，「自动」会按所在地区选择。当前使用：%s"), line), LINES, 3);
  add(o, SETTING_ACTION, ID_REFRESH_LIST, NULL, tr("刷新歌曲列表"), tr("重新加载内置服务器的歌曲列表。"));
  add(o, SETTING_ACTION, ID_REFRESH_LOGIN, NULL, tr("刷新登录"), tr("检查账号并重新登录内置服务器。"));
}

static void build_personal(SettingsOverlay* o) {
  const char* const every = tr("本机每首歌开始时使用的%s。已登录的玩家在网站上有自己的设置时以它为准，在演奏选项面板里的改动只对当前这首歌有效。");
  add_options(o, SETTING_LIST, ID_SPEED, tr("默认演奏选项"), tr("速度"), SAY(every, tr("速度")), SPEEDS, 22);
  add(o, SETTING_TOGGLE, ID_VANISH, NULL, tr("隐身"), SAY(every, tr("隐身")));
  add(o, SETTING_TOGGLE, ID_INVERSE, NULL, tr("反转"), SAY(every, tr("反转")));
  add_options(o, SETTING_CHOICE, ID_RANDOM, NULL, tr("随机"), SAY(every, tr("随机")), RANDOMS, 3);
  add_options(o, SETTING_LIST, ID_NEIRO, NULL, tr("音色"), SAY(every, tr("音色")), NEIROS, NEIRO_SETS + 1);
  add_options(o, SETTING_LIST, ID_TABLE_COURSES, tr("成绩统计板"), tr("统计难度"),
              tr("选择本机选曲界面的成绩统计板统计哪个难度。已登录的玩家在网站上有自己的设置时以它为准。它显示统计范围内，最好成绩达到各个评价和各种王冠的谱面数。"),
              COURSES, 6);
  add_options(o, SETTING_CHOICE, ID_TABLE_SCOPE, NULL, tr("统计范围"),
              tr("选择本机选曲界面的成绩统计板只统计当前文件夹（包括其中的子文件夹），还是无论打开哪个文件夹都统计全部歌曲。已登录的玩家在网站上有自己的设置时以它为准。"),
              SCOPES, 2);
  add_options(o, SETTING_CHOICE, ID_TIMING_DISPLAY, tr("击打反馈"), tr("偏差显示"),
              tr("选择哪些击打在轨道旁显示早（蓝）或晚（红）了多少毫秒。不可从不显示。"), TIMINGS, 3);
  add(o, SETTING_TOGGLE, ID_JUDGE_COUNTER, NULL, tr("判定统计"), tr("演奏时在轨道旁显示良、可、不可、连打数和良率。练习模式自己的统计面板始终显示。"));
  add(o, SETTING_TOGGLE, ID_PRACTICE_REVIEW, tr("练习"), tr("练习偏差回顾"), tr("回看暂停或结束的练习时，显示每个音符的偏差和漏打标记。"));
}

static void build_sound(SettingsOverlay* o) {
  static const char* const LABELS[VOLUMES] = {N_("总音量"), "BGM", N_("歌曲"), NC_("volume", "太鼓"), N_("音效"), N_("语音")};
  static const char* const TEXTS[VOLUMES] = {
      N_("整体音量。0% 为静音。"), N_("菜单和成绩画面的音乐。0% 为静音。"), N_("演奏中的歌曲和歌曲试听。0% 为静音。"),
      N_("演奏中的咚和咔。调整时会播放一声咚。0% 为静音。"), N_("菜单操作音、气球破裂和成绩画面的音效。0% 为静音。"),
      N_("开始画面、选曲、连击和成绩画面的语音。0% 为静音。")};
  for (int i = 0; i < VOLUMES; ++i)
    add_number(o, SETTING_SLIDER, ID_VOLUME + i, i ? NULL : tr("音量"), trc(LABELS[i]), tr(TEXTS[i]), 0, 200, 5, 100);
  add(o, SETTING_TOGGLE, ID_BALANCE, NULL, tr("统一歌曲音量"),
      tr("让每首歌以相近的响度播放。关闭时，每首歌按文件允许的最大音量播放。"));
}

static int page_of(const SettingsOverlay* o) { return o->page < o->page_count ? o->pages[o->page] : -1; }

static void list_pages(SettingsOverlay* o, const OtpvSettings* s) {
  o->page_count = 0;
  for (int i = 0; i < PAGES; ++i)
    if (!(s->hidden_pages >> PAGE_ORDER[i] & 1)) o->pages[o->page_count++] = PAGE_ORDER[i];
}

// SettingsNavigator.Refresh: the pages and rows there are now, the focus on the row it was on.
static void refresh(SettingsOverlay* o, OtpvSettings* s) {
  const int page = page_of(o), was = o->row < o->row_count && o->built == page ? o->rows[o->row].id : 0;
  const int closing = o->page == o->page_count && o->page_count;
  keyscheme_keep(s);
  list_pages(o, s);
  int at = -1;
  for (int i = 0; i < o->page_count; ++i)
    if (o->pages[i] == page) at = i;
  o->page = closing ? o->page_count : at;
  if (at < 0 && !closing) {
    o->page = o->row = 0;
    o->zone = ZONE_RAIL;
  }

  const int now = page_of(o);
  int ids[SETTINGS_MAX_ROWS], count = o->built == now ? o->row_count : 0;
  for (int i = 0; i < count; ++i) ids[i] = o->rows[i].id;
  o->row_count = 0;
  switch (now) {
    case PAGE_CONTROLS:
      for (int i = 0; i < KEYS; ++i)
        add(o, SETTING_KEYS, ID_KEY + i, i == 0 ? tr("1P 太鼓") : i == KEY_PAUSE ? tr("菜单") : NULL, trc(KEY_NAMES[i]), tr("已绑定到其他操作的按键会移到这里。"));
      break;
    case PAGE_SCHEME: build_schemes(o, s); break;
    case PAGE_PLAY: build_play(o, s); break;
    case PAGE_DISPLAY:
      // Upstream's General page has it, whose other rows the console has nothing behind.
      add_options(o, SETTING_LIST, ID_LANGUAGE, tr("语言"), tr("系统语言"), tr("菜单、提示以及歌名和副标题的语言。没有翻译的歌曲显示原标题。"), LANG_NAMES, LANGUAGES);
      add(o, SETTING_TOGGLE, ID_FPS_COUNTER, tr("渲染"), tr("帧率显示"), tr("在画面角落显示帧率。"));
      add(o, SETTING_TOGGLE, ID_CHARA_3D, NULL, tr("3D 咚酱"), tr("在轨道旁、选曲、入场和结算画面显示 3D 咚酱。换装请到 net.ourtaiko.org。"));
      add(o, SETTING_TOGGLE, ID_PICTURE, tr("背景"), tr("背景图片"), tr("用谱面的背景图片（BGIMAGE）代替舞台。"));
      add(o, SETTING_TOGGLE, ID_LYRICS, tr("歌词"), tr("歌词"), tr("谱面指定了歌词文件（LYRICS：.lrc、.srt、.vtt、.ass）时显示歌词。"));
      break;
    case PAGE_SOUND: build_sound(o); break;
    case PAGE_ACCOUNTS: build_accounts(o); break;
    case PAGE_PERSONAL: build_personal(o); break;
    case PAGE_SIDEBAR:
      for (int i = 0; i < PAGES; ++i) {
        const int shown = PAGE_ORDER[i];
        if (shown != PAGE_SIDEBAR) add(o, SETTING_TOGGLE, ID_SHOW + shown, i ? NULL : tr("显示的分类"), tr(PAGE_TITLES[shown]), tr(PAGE_SUBTITLES[shown]));
      }
      break;
    default: break;
  }
  int index = -1, same = count == o->row_count;
  for (int i = 0; i < o->row_count; ++i) {
    if (was && o->rows[i].id == was) index = i;
    same = same && ids[i] == o->rows[i].id;
  }
  if (index >= 0) o->row = index;
  else if (o->row >= o->row_count) o->row = o->row_count ? o->row_count - 1 : 0;

  // SettingsCatalog.AccountNotice
  o->banner[0] = 0;
  if (now == PAGE_PERSONAL && o->who[0])
    snprintf(o->banner, sizeof o->banner,
             tr("已登录：1P %s。已登录的玩家使用账号里的设置，建议到 net.ourtaiko.org 的「游戏设置」里修改。本页的设置用于未登录的玩家，以及账号里没有设置的项目。"), o->who);
  if (o->built != now) o->scroll = o->scroll_to = 0;
  if (o->built != now || !same)  // a row just built is where it belongs
    for (int i = 0; i < SETTINGS_MAX_ROWS; ++i) o->expand[i] = o->height[i] = o->knob[i] = -1;
  o->built = now;
}

// ---------------------------------------------------------------- where things are (SettingsOverlayView)

#define PANEL_X 30.0f
#define PANEL_Y 30.0f
#define PANEL_W 1860.0f
#define PANEL_H 1020.0f
#define PANEL_R (PANEL_X + PANEL_W)
#define PANEL_B (PANEL_Y + PANEL_H)
#define HEADER 108.0f
#define FOOTER 90.0f
#define VIEW_TOP (PANEL_Y + HEADER)
#define VIEW_BOTTOM (PANEL_B - FOOTER)
#define VIEW_H (VIEW_BOTTOM - VIEW_TOP)
#define RAIL_W 435.0f
#define RAIL_ITEM 102.0f
#define RAIL_GAP 9.0f
#define RAIL_FADE 36.0f
#define RAIL_X (PANEL_X + 21)
#define RAIL_ITEM_W (RAIL_W - 42)
#define RAIL_TOP (VIEW_TOP + 24)
#define RAIL_H (VIEW_H - 24 - 24 - RAIL_ITEM - RAIL_GAP)
#define CLOSE_Y (VIEW_BOTTOM - 24 - RAIL_ITEM)
#define PAGE_X (PANEL_X + RAIL_W)
#define LIST_X (PAGE_X + 48)
#define LIST_W (PANEL_R - 48 - LIST_X)
#define ROW_H 120.0f
#define ROW_GAP 12.0f
#define GROUP_GAP 39.0f
#define SECTION_H 48.0f
#define DIAGRAM_H 300.0f
#define TEXT_W 760.0f
#define KEYS_TEXT_W 480.0f  // of a row with buttons
#define SCHEMES_W 330.0f  // 操作类型: its rows, and beside them the console
#define SCHEMES_H 600.0f
#define CONSOLE_X (LIST_X + SCHEMES_W + 24)
#define CONSOLE_W (LIST_W - SCHEMES_W - 24)
#define SHEET_W 810.0f
#define SHEET_X (PANEL_R - SHEET_W)
#define OPTION_H 108.0f
#define OPTION_PITCH (OPTION_H + 12.0f)
#define CONTROL_R (LIST_X + LIST_W - 27)
#define SLIDER_X (CONTROL_R - 114 - 18 - 420)
#define LINE_EM (81.75f / 64.0f)                // the UI face's line height
#define WRAPPED_EM (LINE_EM - 0.32f)            // WrappedSpacing
#define BUMP_SEC 0.2f
#define OPEN_SEC 0.18f
#define CLOSE_SEC 0.12f

#define INK OTPV_RGB(0xF4, 0xF7, 0xFB)
#define MUTED OTPV_RGB(0x9F, 0xB0, 0xCC)
#define SECTION_INK OTPV_RGB(0x84, 0x96, 0xB6)
#define DARK OTPV_RGB(0x0E, 0x16, 0x26)
#define CYAN OTPV_RGB(0x4F, 0xD8, 0xEB)
#define AMBER OTPV_RGB(0xFF, 0xC4, 0x6B)
#define DON_RED OTPV_RGB(0xF2, 0x48, 0x2E)
#define BUTTON OTPV_RGB(0x26, 0x32, 0x4D)
#define SELECTED OTPV_RGB(0x22, 0x30, 0x4D)
#define TRACK_OFF OTPV_RGB(0x3A, 0x47, 0x63)
#define TRACK_ON OTPV_RGB(0x2F, 0xA9, 0xBE)
#define GROOVE OTPV_RGB(0x1D, 0x28, 0x40)
#define SLIDER_TRACK OTPV_RGB(0x2A, 0x37, 0x54)
#define ROW_COLOR OTPV_RGBA(255, 255, 255, 9)
#define ROW_FOCUS OTPV_RGBA(79, 217, 235, 26)
#define LINE_COLOR OTPV_RGBA(255, 255, 255, 18)

enum { GRAB_NOTHING, GRAB_LESS = 1, GRAB_MORE = 2, GRAB_SLIDER = 3, GRAB_SCROLL = 4 };

static float clampf(float v, float least, float most) { return v < least ? least : v > most ? most : v; }
static float toward(float dt, float rate) { return 1.0f - expf(-rate * dt); }

// The next line of a wrapped text: its length in bytes, and where the one after it begins. Any character of
// Chinese ends a line but one that must not stand at the start of the next; a word stays whole.
static int is_wide(const char* s) { return (unsigned char)*s >= 0xE2; }
static int no_start(const char* s) {
  static const char* const MARKS[] = {"，", "。", "：", "；", "）", "」", "、", "？", "！", "”", "…", "·",
                                      "ー", "っ", "ゃ", "ゅ", "ょ", "ッ", "ャ", "ュ", "ョ", "ァ", "ィ", "ェ", "ォ", "々"};  // lang: keep
  for (size_t i = 0; i < sizeof MARKS / sizeof MARKS[0]; ++i)
    if (!strncmp(s, MARKS[i], strlen(MARKS[i]))) return 1;
  return *s == '/' || *s == ',' || *s == '.' || *s == ')' || *s == '%';
}
static int no_end(const char* s) { return !strncmp(s, "（", 3) || !strncmp(s, "「", 3); }
static int char_bytes(const char* s) {
  int n = 1;
  while ((s[n] & 0xC0) == 0x80) ++n;
  return n;
}

static int wrap_line(const char* s, float size, float max_w, int* next) {
  float width = 0;
  int end = 0, break_at = 0, last = 0;
  while (s[end]) {
    const int n = char_bytes(s + end);
    char one[8] = {0};
    memcpy(one, s + end, (size_t)(n < 7 ? n : 7));
    if (end && !no_start(s + end) && (s[end - 1] == ' ' || is_wide(s + end) || is_wide(s + last)) && s[end] != ' ' && !no_end(s + last))
      break_at = end;
    width += sel_text_width(size, one);
    if (width > max_w && end && s[end] != ' ') {
      if (!break_at) break_at = end;
      *next = break_at;
      while (break_at && s[break_at - 1] == ' ') --break_at;
      return break_at;
    }
    last = end;
    end += n;
  }
  *next = end;
  return end;
}

static int count_lines(const char* s, float size, float max_w) {
  // The same few texts every frame, and measuring them takes the console a while.
  static struct { unsigned hash; float size, max_w; int lines; } known[64];
  unsigned hash = 2166136261u;
  for (const char* p = s; *p; ++p) hash = (hash ^ (unsigned char)*p) * 16777619u;
  const unsigned k = (hash ^ (unsigned)size) % 64;
  if (known[k].lines && known[k].hash == hash && known[k].size == size && known[k].max_w == max_w) return known[k].lines;
  int lines = 0;
  while (*s) {
    int next;
    wrap_line(s, size, max_w, &next);
    s += next;
    ++lines;
  }
  known[k].hash = hash;
  known[k].size = size;
  known[k].max_w = max_w;
  known[k].lines = lines;
  return lines;
}
static float wrapped_height(const char* s, float size, float max_w) {
  const int n = count_lines(s, size, max_w);
  return n ? size * (LINE_EM + WRAPPED_EM * (float)(n - 1)) : 0;
}

static int row_focused(const SettingsOverlay* o, int i) { return (o->zone == ZONE_ROWS || o->zone == ZONE_ADJUST) && o->row == i; }
static float choices_width(const SettingRow* r);
static const char* action_label(const SettingRow* r);
static const char* action_status(const SettingsOverlay* o, int id);
// How wide the line under a row's name may be: not under what the row is set with. The Chinese was written to end
// before it.
static float text_room(const SettingsOverlay* o, int i) {
  const SettingRow* r = &o->rows[i];
  float left = CONTROL_R;
  if (lang_now() == LANG_ZH) return TEXT_W;
  if (r->kind == SETTING_KEYS) return KEYS_TEXT_W;
  if (r->kind == SETTING_CHOICE) left -= choices_width(r);
  if (r->kind == SETTING_SLIDER) left = SLIDER_X - 26;
  if (r->kind == SETTING_ACTION) left -= sel_text_width(30, action_label(r)) + 72 + 18 + fminf(520, sel_text_width(28, action_status(o, r->id)));
  return fminf(TEXT_W, left - 18 - (LIST_X + 36));
}
static float row_goal(const SettingsOverlay* o, int i) {
  if (o->rows[i].kind == SETTING_SCHEME) return (SCHEMES_H + ROW_GAP) / (float)o->row_count - ROW_GAP;
  return row_focused(o, i) ? fmaxf(ROW_H, 78 + wrapped_height(o->rows[i].text, 27, text_room(o, i)) + 24) : ROW_H;
}
static float banner_height(const SettingsOverlay* o) {
  return o->banner[0] ? fmaxf(84, wrapped_height(o->banner, 28, LIST_W - 60) + 36) : 0;
}

typedef struct {
  float top[SETTINGS_MAX_ROWS], section[SETTINGS_MAX_ROWS];  // from the list's; -1 without a title
  float diagram;  // -1: none
  float height;
} Places;

// SettingsOverlayView.Layout. `goal`: as the rows will stand once they are as tall as they are to be.
static Places layout(const SettingsOverlay* o, int goal) {
  Places p;
  float y = o->banner[0] ? 198 + banner_height(o) : 168;
  int first = 1;
  p.diagram = -1;
  for (int i = 0; i < o->row_count; ++i) {
    p.section[i] = -1;
    if (o->rows[i].group) {
      if (!first) y += GROUP_GAP - ROW_GAP;
      first = 0;
      p.section[i] = y;
      y += SECTION_H + 14;
    }
    p.top[i] = y;
    y += (goal || o->height[i] < 0 ? row_goal(o, i) : o->height[i]) + ROW_GAP;
    if (o->built == PAGE_PLAY && i + 1 < o->row_count && o->rows[i + 1].id == ID_INPUT_DELAY) {
      p.diagram = y;
      y += DIAGRAM_H + ROW_GAP;
    }
  }
  p.height = y + 36;
  return p;
}
static float row_width(const SettingsOverlay* o, int i) { return o->rows[i].kind == SETTING_SCHEME ? SCHEMES_W : LIST_W; }
static float shown_height(const SettingsOverlay* o, int i) { return o->height[i] < 0 ? row_goal(o, i) : o->height[i]; }
static float row_y(const SettingsOverlay* o, const Places* p, int i) { return VIEW_TOP + p->top[i] - o->scroll; }

static float rail_height(const SettingsOverlay* o) { return fmaxf(RAIL_H, (float)o->page_count * (RAIL_ITEM + RAIL_GAP) - RAIL_GAP); }
static float rail_y(const SettingsOverlay* o, int i) { return RAIL_TOP + (float)i * (RAIL_ITEM + RAIL_GAP) - o->rail_scroll; }

// The sheet's options: a list's, or what can be done to a key's buttons.
static int bound_count(int buttons) {
  int n = 0;
  for (; buttons; buttons &= buttons - 1) ++n;
  return n;
}
static int bound_button(int buttons, int which) {
  for (int i = 0; i < ALL_BUTTONS; ++i)
    if (buttons >> i & 1 && !which--) return i;
  return 0;
}
static int sheet_count(const SettingsOverlay* o, const OtpvSettings* s, int row) {
  const SettingRow* r = &o->rows[row];
  return r->kind == SETTING_KEYS ? 3 + bound_count(s->keys[r->id - ID_KEY]) : r->most + 1;
}
static void sheet_option(const SettingsOverlay* o, const OtpvSettings* s, int row, int i, char* out, size_t room) {
  const SettingRow* r = &o->rows[row];
  if (r->kind != SETTING_KEYS) {
    snprintf(out, room, "%s", option(r, i));
    return;
  }
  const int buttons = s->keys[r->id - ID_KEY], bound = bound_count(buttons);
  if (i && i <= bound) snprintf(out, room, tr("移除 %s"), tr(BUTTONS[bound_button(buttons, i - 1)]));
  else snprintf(out, room, "%s", !i ? tr("添加按键") : i == bound + 1 ? tr("恢复默认") : tr("全部清除"));
}
static float sheet_top(const SettingsOverlay* o, int row) { return VIEW_TOP + 102 + wrapped_height(o->rows[row].text, 27, SHEET_W - 72) + 18; }
static float sheet_view(const SettingsOverlay* o, int row) { return VIEW_BOTTOM - sheet_top(o, row) - 24; }
static float option_y(const SettingsOverlay* o, int i) { return sheet_top(o, o->sheet_row) + 12 + (float)i * OPTION_PITCH - o->sheet_scroll; }
static int sheet_open(const SettingsOverlay* o) { return o->zone == ZONE_SHEET || o->zone == ZONE_CAPTURE; }

static float choice_width(const char* s) { return sel_text_width(30, s) + 60; }
static float choices_width(const SettingRow* r) {
  float w = 6;
  for (int i = 0; i <= r->most; ++i) w += choice_width(option(r, i)) + 6;
  return w;
}
static const char* action_label(const SettingRow* r) { return r->id == ID_SIGN_OUT ? tr("退出登录") : tr("刷新"); }
#define LESS_X (CONTROL_R - 84 - 18 - 210 - 18 - 84)

// ---------------------------------------------------------------- SettingsNavigator, SettingsOverlay

typedef enum { RESULT_NONE, RESULT_MOVED, RESULT_BUMPED, RESULT_ENTERED, RESULT_RETURNED, RESULT_CHANGED, RESULT_ACTION, RESULT_CLOSE } Result;

static Result change(SettingsOverlay* o, OtpvSettings* s, int value, Result unchanged) {
  const SettingRow r = o->rows[o->row];
  value = clamp(&r, value);
  // Picking the language it is already in keeps it, whatever the console's is later.
  if (value == get(s, &r) && !(r.id == ID_LANGUAGE && s->language == LANG_SYSTEM)) return unchanged;
  set(s, &r, value);
  refresh(o, s);
  return RESULT_CHANGED;
}

static Result step_index(int* index, int delta, int count) {
  const int next = *index + delta < 0 ? 0 : *index + delta >= count ? count - 1 : *index + delta;
  if (next == *index) return RESULT_BUMPED;
  *index = next;
  return RESULT_MOVED;
}

static Result move(SettingsOverlay* o, OtpvSettings* s, int delta, int repeat) {
  Result moved;
  switch (o->zone) {
    case ZONE_RAIL:
      moved = step_index(&o->page, delta, o->page_count + 1);
      if (moved == RESULT_MOVED) o->row = 0;
      return moved;
    case ZONE_ROWS:
      moved = step_index(&o->row, delta, o->row_count);
      if (moved != RESULT_BUMPED || repeat) return moved;
      o->zone = ZONE_RAIL;
      return RESULT_RETURNED;
    case ZONE_ADJUST: {
      const int next = step(&o->rows[o->row], o->adjust, delta);
      if (next == o->adjust) return RESULT_BUMPED;
      o->adjust = next;
      return RESULT_MOVED;
    }
    case ZONE_SHEET: return step_index(&o->sheet, delta, sheet_count(o, s, o->row));
    default: return RESULT_NONE;
  }
}

static Result side(SettingsOverlay* o, OtpvSettings* s, int delta) {
  if (o->zone == ZONE_ADJUST) return move(o, s, delta, 0);
  if (o->zone != ZONE_ROWS) return RESULT_NONE;
  const SettingRow* r = &o->rows[o->row];
  if (r->kind == SETTING_SCHEME) return step_index(&o->row, delta, o->row_count);
  if (adjustable(r)) return change(o, s, step(r, get(s, r), delta), RESULT_BUMPED);
  return r->kind == SETTING_TOGGLE ? change(o, s, delta > 0, RESULT_BUMPED) : RESULT_NONE;
}

static Result use_scheme(SettingsOverlay* o, OtpvSettings* s) {
  const int scheme = o->rows[o->row].id - ID_SCHEME;
  if (keyscheme_of(s->keys) == scheme) return RESULT_BUMPED;
  keyscheme_apply(s, scheme);
  return RESULT_CHANGED;
}

static Result edit_keys(SettingsOverlay* o, OtpvSettings* s) {
  const int key = o->rows[o->row].id - ID_KEY, buttons = s->keys[key], bound = bound_count(buttons);
  if (!o->sheet) {
    o->zone = ZONE_CAPTURE;
    return RESULT_ENTERED;
  }
  keyscheme_bind(s, key, o->sheet <= bound        ? buttons & ~(1 << bound_button(buttons, o->sheet - 1))
                         : o->sheet == bound + 1 ? settings_default_key(key) : 0);
  o->zone = ZONE_ROWS;
  return RESULT_CHANGED;
}

static Result confirm(SettingsOverlay* o, OtpvSettings* s) {
  const SettingRow* r = &o->rows[o->row];
  switch (o->zone) {
    case ZONE_RAIL:
      if (o->page == o->page_count) return RESULT_CLOSE;
      refresh(o, s);
      o->zone = ZONE_ROWS;
      o->row = page_of(o) == PAGE_SCHEME ? keyscheme_of(s->keys) : 0;
      return RESULT_ENTERED;
    case ZONE_ROWS:
      if (r->kind == SETTING_TOGGLE) return change(o, s, !get(s, r), RESULT_BUMPED);
      if (r->kind == SETTING_ACTION) return RESULT_ACTION;
      if (r->kind == SETTING_SCHEME) return use_scheme(o, s);
      if (adjustable(r)) {
        o->zone = ZONE_ADJUST;
        o->adjust = get(s, r);
      } else {
        o->zone = ZONE_SHEET;
        o->sheet = r->kind == SETTING_LIST ? get(s, r) : 0;
        o->sheet_row = o->row;
        o->sheet_scroll = o->sheet_scroll_to = 0;
      }
      return RESULT_ENTERED;
    case ZONE_ADJUST:
      o->zone = ZONE_ROWS;
      return change(o, s, o->adjust, RESULT_RETURNED);
    case ZONE_SHEET:
      if (r->kind == SETTING_KEYS) return edit_keys(o, s);
      o->zone = ZONE_ROWS;
      return change(o, s, o->sheet, RESULT_RETURNED);
    default: return RESULT_NONE;
  }
}

static Result back(SettingsOverlay* o) {
  if (o->zone == ZONE_RAIL) return RESULT_CLOSE;
  o->zone = o->zone == ZONE_ROWS ? ZONE_RAIL : o->zone == ZONE_CAPTURE ? ZONE_SHEET : ZONE_ROWS;
  return RESULT_RETURNED;
}

static Result tap_page(SettingsOverlay* o, OtpvSettings* s, int index) {
  if (o->zone == ZONE_RAIL && index == o->page) return confirm(o, s);
  if (index != o->page) o->row = 0;
  o->zone = ZONE_RAIL;
  o->page = index;
  return RESULT_MOVED;
}
static Result tap_row(SettingsOverlay* o, OtpvSettings* s, int index, int opens) {
  if (o->zone == ZONE_ROWS && index == o->row) return confirm(o, s);
  o->zone = ZONE_ROWS;
  o->row = index;
  return opens ? confirm(o, s) : RESULT_MOVED;
}
static Result set_row(SettingsOverlay* o, OtpvSettings* s, int index, int value) {
  o->zone = ZONE_ROWS;
  o->row = index;
  return change(o, s, value, RESULT_BUMPED);
}

static void run_action(SettingsOverlay* o, int id) {
  const int task = id == ID_SIGN_OUT ? ONLINE_TASK_SIGN_OUT : id == ID_REFRESH_LIST ? ONLINE_TASK_LIST : ONLINE_TASK_LOGIN;
  if (o->running || !online_begin_task(task)) {
    snprintf(o->status, sizeof o->status, "%s", online_enabled() ? tr("上一个请求仍在进行中。") : tr("联网功能没有启动。"));
    return;
  }
  o->running = task;
}

static int focus_of(const SettingsOverlay* o) {
  return o->zone == ZONE_RAIL ? -1 - o->page : o->zone == ZONE_SHEET ? 1000 + o->sheet : o->zone == ZONE_CAPTURE ? 2000 : o->row;
}

// SettingsOverlay.Handle
static int handle(SettingsOverlay* o, OtpvSettings* s, Result result, SettingsZone from) {
  if (result != RESULT_NONE && result != RESULT_ACTION) o->status[0] = 0;
  int out = 0;
  switch (result) {
    case RESULT_NONE: return 0;
    case RESULT_BUMPED:
      o->bump_sec = 0;
      o->bump = o->zone == ZONE_RAIL    ? (o->page ? 1 : -1)
                : o->zone == ZONE_SHEET ? (o->sheet ? 1 : -1)
                : o->zone == ZONE_ROWS && !adjustable(&o->rows[o->row]) ? (o->row ? 1 : -1) : 0;
      break;
    case RESULT_MOVED: out = SETTINGS_KA; break;
    case RESULT_CHANGED: {
      const SettingRow* r = &o->rows[o->row];
      out = SETTINGS_CHANGED | (r->id == ID_VOLUME + VOLUME_DRUM    ? SETTINGS_DRUM
                                : r->id == ID_VOLUME + VOLUME_VOICE ? SETTINGS_SPEECH
                                : r->kind == SETTING_SLIDER || (from == ZONE_ROWS && adjustable(r)) ? SETTINGS_KA : SETTINGS_DON);
      break;
    }
    case RESULT_ACTION:
      run_action(o, o->rows[o->row].id);
      out = SETTINGS_DON;
      break;
    case RESULT_CLOSE:
      o->open = 0;
      o->fade_sec = 0;
      o->running = 0;
      online_forget_task();
      return SETTINGS_DON | SETTINGS_CLOSED;
    default: out = SETTINGS_DON; break;
  }
  refresh(o, s);
  const int focus = focus_of(o);
  if (focus != o->last_focus) o->following = o->rail_follows = 1;
  o->last_focus = focus;
  return out;
}

static void ask_account(SettingsOverlay* o) {
  OnlineAccount who;
  o->who[0] = 0;
  if (online_current(&who)) snprintf(o->who, sizeof o->who, "%s", who.nickname[0] ? who.nickname : who.username);
}

void settings_overlay_open(SettingsOverlay* o, OtpvSettings* s) {
  memset(o, 0, sizeof *o);
  o->open = o->visible = 1;
  o->bump_sec = BUMP_SEC;
  o->sheet_out = 1;
  o->following = o->rail_follows = 1;
  o->built = -1;
  o->last_focus = -1;
  list_pages(o, s);
  ask_account(o);
  refresh(o, s);
}

// SettingsOverlay.Press: a held key repeats from 0.35 s on, faster the longer it is held.
static int repeats(SettingsOverlay* o, float dt_sec) {
  o->held_sec += dt_sec;
  if (o->held_sec < o->repeat_at) return 0;
  o->repeat_at = o->held_sec + (o->held_sec > 1.5f ? 0.025f : o->held_sec > 0.8f ? 0.05f : 0.09f);
  return 1;
}
static void hold(SettingsOverlay* o) {
  o->held_sec = 0;
  o->repeat_at = 0.35f;
}

// SettingsOverlay.EnterCode. ○ and × are where a pad has the A and B of upstream's keyboard.
static int enter_code(SettingsOverlay* o, OtpvSettings* s, uint32_t pressed, int* out) {
  static const uint32_t PRESSES[] = {OTPV_BTN_UP, OTPV_BTN_DOWN, OTPV_BTN_LEFT, OTPV_BTN_RIGHT, OTPV_BTN_CIRCLE, OTPV_BTN_CROSS};  // CODE_*
  if (o->zone != ZONE_RAIL) {
    mode_codes_reset(&o->codes);
    return 0;
  }
  int press = 0;
  while (press <= CODE_B && !(pressed & PRESSES[press])) ++press;
  if (press > CODE_B) return 0;
  const char* said;
  const int taken = mode_codes_enter(&o->codes, s, press, &said);
  *out = 0;
  if (said) {
    snprintf(o->status, sizeof o->status, "%s", said);
    *out = SETTINGS_CHANGED | SETTINGS_DON;
  }
  return taken;
}

int settings_overlay_input(SettingsOverlay* o, OtpvSettings* s, uint32_t pressed, uint32_t held, float dt_sec) {
  const SettingsZone from = o->zone;
  int done;
  if (!o->open) return 0;
  if (enter_code(o, s, pressed, &done)) return done;
  if (o->zone == ZONE_CAPTURE) {
    if (!pressed) return 0;
    const int key = o->rows[o->row].id - ID_KEY;
    keyscheme_bind(s, key, s->keys[key] | (int)(pressed & -pressed));
    o->zone = ZONE_ROWS;
    return handle(o, s, RESULT_CHANGED, from);
  }
  if ((o->grabbed == GRAB_LESS || o->grabbed == GRAB_MORE) && o->grabbed_row < o->row_count && repeats(o, dt_sec)) {
    const SettingRow* r = &o->rows[o->grabbed_row];
    return handle(o, s, set_row(o, s, o->grabbed_row, step(r, get(s, r), o->grabbed == GRAB_MORE ? 1 : -1)), from);
  }
  if (pressed & (OTPV_BTN_CIRCLE | OTPV_BTN_START)) return handle(o, s, confirm(o, s), from);
  if (pressed & OTPV_BTN_CROSS) return handle(o, s, back(o), from);
  static const struct { uint32_t button; int side, delta; } KEYS_OF[6] = {
      {OTPV_BTN_L, 0, -1}, {OTPV_BTN_UP, 0, -1}, {OTPV_BTN_R, 0, 1}, {OTPV_BTN_DOWN, 0, 1}, {OTPV_BTN_LEFT, 1, -1}, {OTPV_BTN_RIGHT, 1, 1}};
  if (o->held_key && !(held & o->held_key)) o->held_key = 0;
  for (int i = 0; i < 6; ++i) {
    const uint32_t button = KEYS_OF[i].button;
    const int fresh = (pressed & button) != 0;
    if (fresh) {
      o->held_key = button;
      hold(o);
    } else if (o->held_key != button || !repeats(o, dt_sec)) {
      continue;
    }
    return handle(o, s, KEYS_OF[i].side ? side(o, s, KEYS_OF[i].delta) : move(o, s, KEYS_OF[i].delta, !fresh), from);
  }
  return 0;
}

// The row at a point of the page, -1 for none; `y` is its middle.
static int row_at(const SettingsOverlay* o, int x, int y, float* middle) {
  if (!panel_hit(x, y, LIST_X, VIEW_TOP, LIST_W, VIEW_H)) return -1;
  const Places p = layout(o, 0);
  for (int i = 0; i < o->row_count; ++i) {
    const float top = row_y(o, &p, i), h = shown_height(o, i);
    if ((float)y < top || (float)y >= top + h || (float)x >= LIST_X + row_width(o, i)) continue;
    *middle = top + h * 0.5f;
    return i;
  }
  return -1;
}

static Result slide(SettingsOverlay* o, OtpvSettings* s, int x) {
  const SettingRow* r = &o->rows[o->grabbed_row];
  const float t = clampf(((float)x - SLIDER_X) / 420, 0, 1);
  const int steps = (int)(t * (float)(r->most - r->least) / (float)r->step + 0.5f), value = r->least + steps * r->step;
  return value == get(s, r) && row_focused(o, o->grabbed_row) ? RESULT_NONE : set_row(o, s, o->grabbed_row, value);
}

int settings_overlay_press(SettingsOverlay* o, OtpvSettings* s, int x, int y) {
  const SettingsZone from = o->zone;
  float middle;
  o->grabbed = GRAB_NOTHING;
  if (!o->open || sheet_open(o)) return 0;
  const int i = row_at(o, x, y, &middle);
  if (i < 0) return 0;
  const SettingRow* r = &o->rows[i];
  o->grabbed_row = i;
  if (r->kind == SETTING_SLIDER && panel_hit(x, y, SLIDER_X - 6, middle - 33, 432, 66)) {
    o->grabbed = GRAB_SLIDER;
    return handle(o, s, slide(o, s, x), from);
  }
  if (r->kind != SETTING_NUMBER) return 0;
  const int more = panel_hit(x, y, CONTROL_R - 84, middle - 42, 84, 84);
  if (!more && !panel_hit(x, y, LESS_X, middle - 42, 84, 84)) return 0;
  o->grabbed = more ? GRAB_MORE : GRAB_LESS;
  hold(o);
  return handle(o, s, set_row(o, s, i, step(r, get(s, r), more ? 1 : -1)), from);
}

int settings_overlay_drag(SettingsOverlay* o, OtpvSettings* s, int x, int y, int dy) {
  float middle;
  if (!o->open) return 0;
  if (o->grabbed == GRAB_SLIDER) return handle(o, s, slide(o, s, x), o->zone);
  if (o->grabbed == GRAB_LESS || o->grabbed == GRAB_MORE) {  // SettingsRepeatPress.OnPointerExit
    const int on = row_at(o, x, y, &middle) == o->grabbed_row &&
                   panel_hit(x, y, o->grabbed == GRAB_MORE ? CONTROL_R - 84 : LESS_X, middle - 42, 84, 84);
    if (!on) o->grabbed = GRAB_SCROLL;
    return 0;
  }
  o->grabbed = GRAB_SCROLL;
  if (o->zone == ZONE_CAPTURE) return 0;
  if (o->zone == ZONE_SHEET && (float)x >= SHEET_X) {
    const float most = fmaxf(0, (float)sheet_count(o, s, o->sheet_row) * OPTION_PITCH - 12 - sheet_view(o, o->sheet_row));
    o->sheet_scroll = o->sheet_scroll_to = clampf(o->sheet_scroll - (float)dy, 0, most);
    o->following = 0;
  } else if ((float)x < PAGE_X) {
    o->rail_follows = 0;
    o->rail_scroll = clampf(o->rail_scroll - (float)dy, 0, rail_height(o) - RAIL_H);
  } else if (o->zone != ZONE_SHEET) {
    o->following = 0;
    o->scroll = o->scroll_to = clampf(o->scroll - (float)dy, 0, fmaxf(0, layout(o, 1).height - VIEW_H));
  }
  return 0;
}

void settings_overlay_release(SettingsOverlay* o) {
  if (o->grabbed == GRAB_LESS || o->grabbed == GRAB_MORE || o->grabbed == GRAB_SLIDER) o->grabbed = GRAB_SCROLL;
}

int settings_overlay_tap(SettingsOverlay* o, OtpvSettings* s, int x, int y) {
  const SettingsZone from = o->zone;
  const int used = o->grabbed != GRAB_NOTHING;
  float middle;
  o->grabbed = GRAB_NOTHING;
  if (!o->open || used) return 0;
  if (o->zone == ZONE_CAPTURE) return panel_hit(x, y, 450, 330, 1020, 420) ? 0 : handle(o, s, back(o), from);
  if (panel_hit(x, y, RAIL_X, CLOSE_Y, RAIL_ITEM_W, RAIL_ITEM)) return handle(o, s, tap_page(o, s, o->page_count), from);
  if (panel_hit(x, y, RAIL_X, RAIL_TOP, RAIL_ITEM_W, RAIL_H)) {
    for (int i = 0; i < o->page_count; ++i)
      if ((float)y >= rail_y(o, i) && (float)y < rail_y(o, i) + RAIL_ITEM) return handle(o, s, tap_page(o, s, i), from);
    return 0;
  }
  if (!panel_hit(x, y, PAGE_X, VIEW_TOP, PANEL_R - PAGE_X, VIEW_H)) return 0;
  if (o->zone == ZONE_SHEET) {
    if ((float)x < SHEET_X) return handle(o, s, back(o), from);
    if ((float)x < SHEET_X + 36 || (float)x >= PANEL_R - 36 || (float)y < sheet_top(o, o->sheet_row)) return 0;
    for (int i = 0; i < sheet_count(o, s, o->sheet_row); ++i) {
      if ((float)y < option_y(o, i) || (float)y >= option_y(o, i) + OPTION_H) continue;
      o->sheet = i;
      return handle(o, s, confirm(o, s), from);
    }
    return 0;
  }
  const int i = row_at(o, x, y, &middle);
  if (i < 0) return 0;
  const SettingRow* r = &o->rows[i];
  int opens = 0;
  if (r->kind == SETTING_TOGGLE && panel_hit(x, y, CONTROL_R - 114, middle - 33, 114, 66)) return handle(o, s, set_row(o, s, i, !get(s, r)), from);
  if (r->kind == SETTING_CHOICE) {
    float left = CONTROL_R - choices_width(r) + 6;
    for (int k = 0; k <= r->most; ++k) {
      const float w = choice_width(option(r, k));
      if (panel_hit(x, y, left, middle - 39, w, 78)) return handle(o, s, set_row(o, s, i, k), from);
      left += w + 6;
    }
  }
  if (r->kind == SETTING_LIST) opens = panel_hit(x, y, CONTROL_R - 300, middle - 42, 300, 84);
  if (r->kind == SETTING_SCHEME) opens = !get(s, r);
  if (r->kind == SETTING_KEYS) opens = panel_hit(x, y, CONTROL_R - 84, middle - 42, 84, 84);
  if (r->kind == SETTING_ACTION) {
    const float w = sel_text_width(30, action_label(r)) + 72;
    opens = panel_hit(x, y, CONTROL_R - w, middle - 42, w, 84);
  }
  return handle(o, s, tap_row(o, s, i, opens), from);
}

// FocusTarget; 0 when there is nothing to put the ring around.
static int focus_rect(const SettingsOverlay* o, float out[4]) {
  if (o->zone == ZONE_RAIL) {
    if (o->page < o->page_count && !o->rail_follows) return 0;
    const float rect[4] = {RAIL_X, o->page == o->page_count ? CLOSE_Y : rail_y(o, o->page), RAIL_ITEM_W, RAIL_ITEM};
    memcpy(out, rect, sizeof rect);
  } else if (o->zone == ZONE_SHEET) {
    const float rect[4] = {SHEET_X + 36 + o->sheet_out * (SHEET_W + 60), option_y(o, o->sheet), SHEET_W - 72, OPTION_H};
    memcpy(out, rect, sizeof rect);
  } else if (o->zone != ZONE_CAPTURE && o->row_count) {
    const Places p = layout(o, 0);
    const float rect[4] = {LIST_X, row_y(o, &p, o->row), row_width(o, o->row), shown_height(o, o->row)};
    memcpy(out, rect, sizeof rect);
  } else {
    return 0;
  }
  return 1;
}

void settings_overlay_update(SettingsOverlay* o, OtpvSettings* s, float dt_sec) {
  if (!o->visible) return;
  o->fade_sec += dt_sec;
  o->clock += dt_sec;
  o->bump_sec += dt_sec;
  if (!o->open && o->fade_sec >= CLOSE_SEC) {
    o->visible = 0;
    return;
  }
  if (o->open) {
    pad_diagram_prepare();
    ask_account(o);
    if (o->running) {
      OnlineTask task;
      online_task(&task);
      if (task.text[0]) snprintf(o->status, sizeof o->status, "%s", task.text);
      if (!task.running) {
        o->done |= 1 << o->running;
        o->running = 0;
      }
    }
    refresh(o, s);
  }

  // Follow, PositionRail
  const float k = toward(dt_sec, 22);
  if (o->rail_follows && o->zone == ZONE_RAIL && o->page < o->page_count) {
    const float top = (float)o->page * (RAIL_ITEM + RAIL_GAP);
    o->rail_scroll = clampf(o->rail_scroll, top + RAIL_ITEM + RAIL_FADE - RAIL_H, top - RAIL_FADE);
  }
  o->rail_scroll = clampf(o->rail_scroll, 0, rail_height(o) - RAIL_H);
  const Places goal = layout(o, 1);
  if (o->following && (o->zone == ZONE_ROWS || o->zone == ZONE_ADJUST) && o->row_count) {
    const float top = o->row ? goal.top[o->row] : 0, bottom = goal.top[o->row] + row_goal(o, o->row);
    if (top - o->scroll_to < 48) o->scroll_to = top - 48;
    if (bottom - o->scroll_to > VIEW_H - 48) o->scroll_to = bottom - VIEW_H + 48;
  }
  o->scroll_to = clampf(o->scroll_to, 0, fmaxf(0, goal.height - VIEW_H));
  o->scroll += (o->scroll_to - o->scroll) * k;
  if (fabsf(o->scroll - o->scroll_to) < 0.2f) o->scroll = o->scroll_to;

  if (sheet_open(o)) {
    const float view = sheet_view(o, o->sheet_row), top = (float)o->sheet * OPTION_PITCH;
    if (o->following) {
      if (top < o->sheet_scroll_to) o->sheet_scroll_to = top;
      if (top + OPTION_H - o->sheet_scroll_to > view) o->sheet_scroll_to = top + OPTION_H - view;
    }
    o->sheet_scroll_to = clampf(o->sheet_scroll_to, 0, fmaxf(0, (float)sheet_count(o, s, o->sheet_row) * OPTION_PITCH - 12 - view));
  }
  o->sheet_out += ((sheet_open(o) ? 0.0f : 1.0f) - o->sheet_out) * toward(dt_sec, 24);
  if (o->sheet_out < 0.001f) o->sheet_out = 0;
  o->sheet_scroll += (o->sheet_scroll_to - o->sheet_scroll) * k;
  if (fabsf(o->sheet_scroll - o->sheet_scroll_to) < 0.2f) o->sheet_scroll = o->sheet_scroll_to;

  // RowView.Show, Animate
  for (int i = 0; i < o->row_count; ++i) {
    const SettingRow* r = &o->rows[i];
    const float lit = row_focused(o, i) ? 1.0f : 0.0f, height = row_goal(o, i), rate = toward(dt_sec, 20);
    const int value = row_focused(o, i) && o->zone == ZONE_ADJUST ? o->adjust : get(s, r);
    const float knob = r->kind == SETTING_TOGGLE ? (value ? 48 : 0) : r->most > r->least ? 420 * (float)(value - r->least) / (float)(r->most - r->least) : 0;
    if (o->height[i] < 0) {
      o->expand[i] = lit;
      o->height[i] = height;
      o->knob[i] = knob;
      continue;
    }
    o->expand[i] = fabsf(o->expand[i] - lit) < 0.002f ? lit : o->expand[i] + (lit - o->expand[i]) * rate;
    o->height[i] = fabsf(o->height[i] - height) < 0.5f ? height : o->height[i] + (height - o->height[i]) * rate;
    o->knob[i] += (knob - o->knob[i]) * toward(dt_sec, r->kind == SETTING_TOGGLE ? 26 : 40);
  }

  float rect[4];
  if (!focus_rect(o, rect)) return;
  const float ring = o->ring_placed ? toward(dt_sec, 30) : 1;
  o->ring_placed = 1;
  for (int i = 0; i < 4; ++i) o->ring[i] += (rect[i] - o->ring[i]) * ring;
}

// ---------------------------------------------------------------- drawing

// The panel grows into its place about the middle of the screen, and all of it fades; everything on it is
// placed through these.
static float s_grown = 1.0f, s_alpha = 1.0f;
static float at_x(float x) { return 960.0f + (x - 960.0f) * s_grown; }
static float at_y(float y) { return 540.0f + (y - 540.0f) * s_grown; }
static uint32_t faded(uint32_t color) { return with_alpha(color, s_alpha); }
static void box(float x, float y, float w, float h, float radius, uint32_t color) {
  panel_box(at_x(x), at_y(y), w * s_grown, h * s_grown, radius * s_grown, faded(color));
}
static void rect(float x, float y, float w, float h, uint32_t color) {
  gfx_rect(DSX(at_x(x)), DSY(at_y(y)), DSW(w * s_grown), DSH(h * s_grown), faded(color));
}
static void rim(float x, float y, float w, float h, float radius, uint32_t color) {
  panel_rim(at_x(x), at_y(y), w * s_grown, h * s_grown, radius * s_grown, faded(color));
}
static void dot(float cx, float cy, float size, uint32_t color) { panel_dot(at_x(cx), at_y(cy), size * s_grown, size * s_grown, faded(color)); }
static void ring_dot(float cx, float cy, float size, uint32_t color) { panel_ring(at_x(cx), at_y(cy), size * s_grown, size * s_grown, faded(color)); }
// SettingsOverlayView.Recolor: light text has the shared black outline.
static int outlined(uint32_t c) {
  return 0.2126f * (float)(c & 255) + 0.7152f * (float)(c >> 8 & 255) + 0.0722f * (float)(c >> 16 & 255) >= 0.3f * 255;
}
static void words(float cx, float cy, float size, float max_w, uint32_t color, const char* s) {
  if (*s) sel_text_fit(at_x(cx), at_y(cy), size * s_grown, max_w * s_grown, faded(color), outlined(color), s);
}
// From x on, or with its end there. What is wider than max_w is drawn smaller.
static float words_left(float x, float cy, float size, float max_w, uint32_t color, const char* s) {
  const float w = fminf(max_w, sel_text_width(size, s));
  words(x + w * 0.5f, cy, size, max_w, color, s);
  return w;
}
static void words_right(float x, float cy, float size, float max_w, uint32_t color, const char* s) {
  words(x - fminf(max_w, sel_text_width(size, s)) * 0.5f, cy, size, max_w, color, s);
}
static void paragraph(float x, float top, float size, float max_w, uint32_t color, const char* s) {
  for (float cy = top + size * LINE_EM * 0.5f; *s; cy += size * WRAPPED_EM) {
    char line[SETTINGS_TEXT];
    int next;
    const int n = wrap_line(s, size, max_w, &next);
    snprintf(line, sizeof line, "%.*s", n, s);
    words_left(x, cy, size, max_w + size, color, line);
    s += next;
  }
}
static void clip(float top, float bottom) { gfx_clip(DSY(at_y(top)), DSY(at_y(bottom))); }

static uint32_t mix(uint32_t a, uint32_t b, float t) {
  uint32_t out = 0;
  for (int k = 0; k < 32; k += 8) {
    const float from = (float)((a >> k) & 255), to = (float)((b >> k) & 255);
    out |= (uint32_t)(from + (to - from) * t + 0.5f) << k;
  }
  return out;
}

// A button's name, those with a sign on them by that: the font's own are hairlines at a keycap's size. A stick
// is a ring with its hand's letter, then the arrow; all four sides of one are one cap, the ring amid arrowheads.
enum { WHOLE_STICK = ALL_BUTTONS };  // and 1 for the right one
static float key_width(int button, float size) {
  return button < 8 ? size : button < FIRST_STICK ? sel_text_width(size, BUTTONS[button]) : button < WHOLE_STICK ? size * 7 / 3 : size * 31 / 15;
}
static void draw_key(float cx, float cy, float size, int button) {
  const float thick = size * 0.13f, r = size * 0.36f;
#define STROKE(x, y, length, degrees) \
  panel_stroke(at_x(cx + (x)), at_y(cy + (y)), (length) * s_grown, thick * s_grown, degrees, faded(DARK))
  if (button >= FIRST_STICK) {
    const int whole = button >= WHOLE_STICK;
    const float x = whole ? cx : cx - size * 8 / 15, ring = size * 1.4f;
    ring_dot(x, cy, ring, DARK);
    words(x, cy, size * 0.8f, ring, DARK, (whole ? button - WHOLE_STICK : button >= FIRST_STICK + 4) ? "R" : "L");
    if (!whole) {
      draw_key(cx + size * 11 / 15, cy, size * 0.85f, (button - FIRST_STICK) % 4);
      return;
    }
    for (int i = 0; i < 4; ++i) {
      const float a = 90.0f * (float)i, c = cosf(a * 0.01745329f), s = sinf(a * 0.01745329f), tip = size * 1.12f, side = size * 0.3f;
      panel_stroke(at_x(x + c * tip), at_y(cy + s * tip), side * s_grown, thick * s_grown, a + 140, faded(DARK));
      panel_stroke(at_x(x + c * tip), at_y(cy + s * tip), side * s_grown, thick * s_grown, a - 140, faded(DARK));
    }
  } else if (button < 4) {  // an arrow: its shaft, then its head
    static const float TURN[4] = {180, 0, 270, 90};
    const float a = TURN[button] * 0.01745329f, c = cosf(a), s = sinf(a);
    STROKE(-c * r, -s * r, 2 * r, TURN[button]);
    STROKE(c * r * 1.15f, s * r * 1.15f, r, TURN[button] + 140);
    STROKE(c * r * 1.15f, s * r * 1.15f, r, TURN[button] - 140);
  } else if (button == 4) {
    ring_dot(cx, cy, size * 0.95f, DARK);
    ring_dot(cx, cy, size * 0.88f, DARK);
  } else if (button == 5) {
    STROKE(-r, -r, 2.828f * r, 45);
    STROKE(-r, r, 2.828f * r, -45);
  } else if (button == 6) {
    STROKE(-r - thick * 0.5f, -r, 2 * r + thick, 0);
    STROKE(-r - thick * 0.5f, r, 2 * r + thick, 0);
    STROKE(-r, -r, 2 * r, 90);
    STROKE(r, -r, 2 * r, 90);
  } else if (button == 7) {
    STROKE(-r * 1.15f - thick * 0.4f, r * 0.85f, 2.3f * r + thick * 0.8f, 0);
    STROKE(-r * 1.15f, r * 0.85f, 2.3f * r, -60);
    STROKE(r * 1.15f, r * 0.85f, 2.3f * r, -120);
  } else {
    words(cx, cy, size, 400, DARK, BUTTONS[button]);
  }
#undef STROKE
}

// What an action is bound to, from the right on up to its "+": as large as there is room beside the row's text,
// and in two lines before they are too small to tell apart.
#define CAPS_ROOM (LIST_W - 27 - 84 - 36 - KEYS_TEXT_W)
static void draw_caps(int buttons, float right, float cy) {
  int caps[ALL_BUTTONS], count = 0;
  for (int i = 0; i < ALL_BUTTONS; ++i) {
    const int stick = i - FIRST_STICK;
    if (stick >= 0 && stick % 4 == 0 && (buttons >> i & 0xF) == 0xF) {
      caps[count++] = WHOLE_STICK + stick / 4;
      i += 3;
    } else if (buttons >> i & 1) {
      caps[count++] = i;
    }
  }
#define CAP_W(cap) fmaxf(78, key_width(cap, 30) + 36)
  int lines = 1, first = count;  // where the second line begins
  float width[2] = {0, 0}, scale;
  for (int i = 0; i < count; ++i) width[0] += 18 + CAP_W(caps[i]);
  scale = fminf(1, CAPS_ROOM / fmaxf(1, width[0]));
  if (scale < 0.6f) {
    lines = 2;
    first = (count + 1) / 2;
    width[0] = 0;
    for (int i = 0; i < count; ++i) width[i >= first] += 18 + CAP_W(caps[i]);
    scale = fminf(0.62f, CAPS_ROOM / fmaxf(width[0], width[1]));
  }
  float x = right;
  for (int i = count - 1; i >= 0; --i) {
    const int line = i >= first;
    if (i == first - 1) x = right;
    const float w = CAP_W(caps[i]) * scale, h = 78 * scale, y = lines == 1 ? cy : cy + (line ? 0.5f : -0.5f) * (h + 6);
    x -= 18 * scale + w;
    box(x, y - h * 0.5f, w, h, 15 * scale, INK);
    draw_key(x + w * 0.5f, y, 30 * scale, caps[i]);
  }
#undef CAP_W
}

static void draw_header(const SettingsOverlay* o) {
  const float cy = PANEL_Y + HEADER * 0.5f;
  const float w = words_left(PANEL_X + 36, cy, 36, 220, INK, tr("设置"));
  char text[96];
  if (o->page < o->page_count) {
    snprintf(text, sizeof text, "›  %s", tr(PAGE_TITLES[page_of(o)]));
    words_left(PANEL_X + 36 + w + 21, cy, 27, 700, SECTION_INK, text);
  }
  const float x = PANEL_R - 36 - 330;
  box(x, cy - 36, 330, 72, 36, OTPV_RGBA(255, 255, 255, 15));
  dot(x + 35.5f, cy, 51, DON_RED);
  words(x + 35.5f, cy, 21, 51, INK, "1P");
  words_left(x + 76, cy, 25, 238, o->who[0] ? INK : MUTED, o->who[0] ? o->who : tr("未登录"));
  rect(PANEL_X, VIEW_TOP - 1, PANEL_W, 1, LINE_COLOR);
}

static void draw_rail_item(float y, int selected, const char* label) {
  if (selected) box(RAIL_X, y, RAIL_ITEM_W, RAIL_ITEM, 24, SELECTED);
  words_left(RAIL_X + 30, y + RAIL_ITEM * 0.5f, 33, RAIL_ITEM_W - 48, selected ? INK : MUTED, label);
}

static void draw_rail(const SettingsOverlay* o) {
  rect(PANEL_X, VIEW_TOP, RAIL_W, VIEW_H, OTPV_RGBA(8, 13, 26, 115));
  rect(PANEL_X + RAIL_W - 1, VIEW_TOP, 1, VIEW_H, LINE_COLOR);
  clip(RAIL_TOP, RAIL_TOP + RAIL_H);
  for (int i = 0; i < o->page_count; ++i) {
    const float y = rail_y(o, i);
    if (y > RAIL_TOP - RAIL_ITEM && y < RAIL_TOP + RAIL_H) draw_rail_item(y, i == o->page, tr(PAGE_TITLES[o->pages[i]]));
  }
  for (int i = 0; i < 18; ++i) {  // RailScrollFade
    const uint32_t color = with_alpha(OTPV_RGB(0x0D, 0x14, 0x24), 1.0f - ((float)i + 0.5f) / 18);
    if (o->rail_scroll > 0.5f) rect(PANEL_X, RAIL_TOP + 2 * (float)i, RAIL_W, 2, color);
    if (rail_height(o) - RAIL_H - o->rail_scroll > 0.5f) rect(PANEL_X, RAIL_TOP + RAIL_H - 2 * (float)(i + 1), RAIL_W, 2, color);
  }
  gfx_clip_off();
  draw_rail_item(CLOSE_Y, o->page == o->page_count, tr("关闭"));
}

static const char* action_status(const SettingsOverlay* o, int id) {
  static char text[96];
  const int task = id == ID_SIGN_OUT ? ONLINE_TASK_SIGN_OUT : id == ID_REFRESH_LIST ? ONLINE_TASK_LIST : ONLINE_TASK_LOGIN;
  if (o->running == task) return tr("处理中…");
  if (id != ID_SIGN_OUT) return o->done >> task & 1 ? tr("完成") : "";
  if (!o->who[0]) return tr("未登录");
  snprintf(text, sizeof text, tr("已登录：%s"), o->who);
  return text;
}

static void draw_control(const SettingsOverlay* o, const OtpvSettings* s, int i, float cy) {
  const SettingRow* r = &o->rows[i];
  const int value = row_focused(o, i) && o->zone == ZONE_ADJUST ? o->adjust : get(s, r);
  char text[64];
  switch (r->kind) {
    case SETTING_TOGGLE:
      box(CONTROL_R - 114, cy - 33, 114, 66, 21, value ? TRACK_ON : TRACK_OFF);
      dot(CONTROL_R - 57 - 24 + o->knob[i], cy, 51, WHITE);
      break;
    case SETTING_CHOICE: {
      const float w = choices_width(r);
      float x = CONTROL_R - w + 6;
      box(CONTROL_R - w, cy - 45, w, 90, 24, GROOVE);
      for (int k = 0; k <= r->most; ++k) {
        const float each = choice_width(option(r, k));
        if (k == value) box(x, cy - 39, each, 78, 21, INK);
        words(x + each * 0.5f, cy, 30, each, k == value ? DARK : OTPV_RGB(0xB7, 0xC4, 0xDA), option(r, k));
        x += each + 6;
      }
      break;
    }
    case SETTING_NUMBER:
      format(r, value, text, sizeof text);
      box(CONTROL_R - 84, cy - 42, 84, 84, 21, BUTTON);
      words(CONTROL_R - 42, cy, 48, 84, INK, "›");
      words(CONTROL_R - 84 - 18 - 105, cy, 36, 210, INK, text);
      box(LESS_X, cy - 42, 84, 84, 21, BUTTON);
      words(LESS_X + 42, cy, 48, 84, INK, "‹");
      break;
    case SETTING_SLIDER:
      format(r, value, text, sizeof text);
      words_right(CONTROL_R, cy, 36, 114, INK, text);
      box(SLIDER_X, cy - 9, 420, 18, 9, SLIDER_TRACK);
      box(SLIDER_X, cy - 9, fmaxf(18, o->knob[i]), 18, 9, CYAN);
      dot(SLIDER_X + o->knob[i], cy, 51, WHITE);
      break;
    case SETTING_LIST:
      format(r, value, text, sizeof text - 8);
      strcat(text, "  ›");
      box(CONTROL_R - 300, cy - 42, 300, 84, 21, BUTTON);
      words_right(CONTROL_R - 30, cy, 30, 246, INK, text);
      break;
    case SETTING_KEYS: {
      const int buttons = s->keys[r->id - ID_KEY];
      const float x = CONTROL_R - 84;
      box(x, cy - 42, 84, 84, 21, BUTTON);
      words(x + 42, cy, 42, 84, INK, "+");
      if (buttons) draw_caps(buttons, x, cy);
      else words_right(x - 18, cy, 30, 200, MUTED, tr("未绑定"));
      break;
    }
    case SETTING_ACTION: {
      const float w = sel_text_width(30, action_label(r)) + 72;
      box(CONTROL_R - w, cy - 42, w, 84, 21, INK);
      words(CONTROL_R - w * 0.5f, cy, 30, w, DARK, action_label(r));
      words_right(CONTROL_R - w - 18, cy, 28, 520, MUTED, action_status(o, r->id));
      break;
    }
    default: break;
  }
}

// JudgeWindowDiagram, JudgeDiagramState: the windows about the note, moved by offset B, as they would be with
// the value being adjusted.
static void draw_diagram(const SettingsOverlay* o, const OtpvSettings* s, float top) {
  static const uint32_t BANDS[3] = {OTPV_RGB(0xFF, 0xE3, 0x6B), OTPV_RGB(0xF0, 0x8A, 0x3C), OTPV_RGB(0x5A, 0xA6, 0xF0)};
  static const float SHARE[3] = {1, 0.75f, 0.55f};
  OtpvSettings now = *s;
  if (o->zone == ZONE_ADJUST) set(&now, &o->rows[o->row], o->adjust);
  double half[3] = {25.025, 75.075, 108.442};
  for (int i = 0; i < 3 && now.judge_custom; ++i) half[i] = now.judge_ms[i];
  const double offset = now.judge_offset_ms;
  const double range = fmin(1000, fmax(150, ceil((fabs(offset) + half[2]) * 1.1 / 50) * 50));
  const float x0 = LIST_X + 60, w = LIST_W - 120, y0 = top + 108;
#define AXIS(ms) (x0 + w * clampf((float)(((ms) + range) / (2 * range)), 0, 1))
  char text[64];
  box(LIST_X, top, LIST_W, DIAGRAM_H, 24, ROW_COLOR);
  float x = LIST_X + 36;
  for (int i = 0; i < 3; ++i) {
    x += words_left(x, top + 44, 30, 200, BANDS[i], tr(JUDGES[i])) + 30 * 0.5f;
    snprintf(text, sizeof text, "%d ms", (int)round(half[i]));
    x += words_left(x, top + 44, 30, 200, INK, text) + 30 * 1.5f;
  }
  if (offset != 0) {
    snprintf(text, sizeof text, tr("偏移 B  %+d ms"), now.judge_offset_ms);
    words_left(x, top + 44, 30, 400, INK, text);
  }
  words(x0 + w * 0.5f, top + 104 - 22 * LINE_EM * 0.5f, 22, 200, MUTED, tr("音符"));
  box(x0, y0, w, 90, 10, GROOVE);
  for (int i = 2; i >= 0; --i) {
    const float inset = 12 * (float)(2 - i), from = AXIS(offset - half[i]), to = AXIS(offset + half[i]);
    if (to > from) box(from, y0 + inset, to - from, 90 - 2 * inset, 8, with_alpha(BANDS[i], SHARE[i]));
  }
  for (int i = 0; i < 5; ++i) {
    const double ms = range * (i - 2) / 2;
    if (i != 2) rect(AXIS(ms) - 1, y0, 2, 90, OTPV_RGBA(255, 255, 255, 31));
    const int rounded = (int)round(ms);
    snprintf(text, sizeof text, !i ? tr("早  %d ms") : i == 4 ? tr("+%d ms  晚") : rounded > 0 ? "+%d ms" : "%d ms", rounded);
    const float ty = top + 206 + 22 * LINE_EM * 0.5f;
    if (!i) words_left(x0, ty, 22, 260, MUTED, text);
    else if (i == 4) words_right(x0 + w, ty, 22, 260, MUTED, text);
    else words(AXIS(ms), ty, 22, 260, MUTED, text);
  }
  rect(x0 + w * 0.5f - 2, y0 - 10, 4, 110, INK);
  words_left(LIST_X + 36, top + 266, 24, LIST_W - 72, now.judge_custom ? AMBER : MUTED,
             now.judge_custom ? tr("所有难度使用自定义判定范围  ·  不保存也不上传成绩") : tr("魔王与里魔王的标准判定范围。简单和普通更宽：42 / 108 / 125 ms。"));
#undef AXIS
}

// Beside the schemes' rows: the console, as the one the focus is on has it, or the keys there are.
static void draw_scheme(const SettingsOverlay* o, const OtpvSettings* s, float top) {
  static const struct { const char* name; uint32_t color; } FACES[2] = {{N_("咚"), PAD_DIAGRAM_DON}, {N_("咔"), PAD_DIAGRAM_KA}};
  const int scheme = o->zone == ZONE_ROWS && o->row < o->row_count ? o->rows[o->row].id - ID_SCHEME : keyscheme_of(s->keys);
  const float cx = CONSOLE_X + CONSOLE_W * 0.5f, x = 2 * roundf((cx - PAD_DIAGRAM_W * 0.5f) * 0.5f), y = 2 * roundf((top + 82) * 0.5f);
  int keys[KEYS] = {0};
  if (scheme == SCHEME_CUSTOM) memcpy(keys, s->own_keys, sizeof keys);
  else for (int face = KEY_LEFT_DON; face <= KEY_RIGHT_KA; ++face) keys[face] = keyscheme_buttons(scheme, face);
  box(CONSOLE_X, top, CONSOLE_W, SCHEMES_H, 24, ROW_COLOR);
  words(cx, top + 42, 30, CONSOLE_W - 72, INK, keyscheme_text(scheme));
  pad_diagram_draw(at_x(x), at_y(y), s_grown, s_alpha, keys);
  words(cx, y + PAD_DIAGRAM_SCREEN_Y, 63, PAD_DIAGRAM_SCREEN_W - 48, INK, keyscheme_name(scheme));
  for (int i = 0; i < 2; ++i) {
    const float left = cx + (i ? 15.0f : -195.0f), cy = top + SCHEMES_H - 48;
    box(left - 4, cy - 34, 188, 68, 34, INK);
    box(left, cy - 30, 180, 60, 30, FACES[i].color);
    words(left + 90, cy, 36, 160, INK, tr(FACES[i].name));
  }
}

static void draw_scheme_row(const SettingsOverlay* o, const OtpvSettings* s, int i, float y) {
  const SettingRow* r = &o->rows[i];
  const float h = shown_height(o, i), cy = y + h * 0.5f, lit = o->expand[i] < 0 ? (float)row_focused(o, i) : o->expand[i];
  const int used = get(s, r);
  box(LIST_X, y, SCHEMES_W, h, 21, mix(ROW_COLOR, ROW_FOCUS, lit));
  ring_dot(LIST_X + 42, cy, 39, used ? CYAN : SECTION_INK);
  if (used) dot(LIST_X + 42, cy, 18, CYAN);
  text_moving(o->scroll != o->scroll_to || s_grown != 1.0f);
  const float label = words_left(LIST_X + 78, cy, 33, 150, INK, r->label);
  if (r->id != ID_SCHEME + SCHEME_DEFAULT) return;
  const char* const usual = tr("默认");
  const float w = fminf(SCHEMES_W - 21 - 78 - label - 9, fmaxf(69, sel_text_width(24, usual) + 21));  // what the name leaves
  box(LIST_X + SCHEMES_W - 21 - w, cy - 19.5f, w, 39, 12, BUTTON);
  words(LIST_X + SCHEMES_W - 21 - w * 0.5f, cy, 24, w - 6, OTPV_RGB(0xB7, 0xC4, 0xDA), usual);
}

static void draw_row(const SettingsOverlay* o, const OtpvSettings* s, int i, float y) {
  const SettingRow* r = &o->rows[i];
  if (r->kind == SETTING_SCHEME) {
    draw_scheme_row(o, s, i, y);
    return;
  }
  const float h = shown_height(o, i), lit = o->expand[i] < 0 ? (float)row_focused(o, i) : o->expand[i], e = lit * lit * (3 - 2 * lit);
  box(LIST_X, y, LIST_W, h, 24, mix(ROW_COLOR, ROW_FOCUS, e));
  text_moving(o->scroll != o->scroll_to || (lit > 0 && lit < 1) || s_grown != 1.0f);
  words_left(LIST_X + 36, y + 33 + (24 - 33) * e + 27, 36, 760, INK, r->label);
  const float seen = clampf((lit - 0.3f) / 0.7f, 0, 1);
  if (seen > 0) {  // cut at the row's edge while it grows
    clip(fmaxf(VIEW_TOP, y), fminf(VIEW_BOTTOM, y + h));
    paragraph(LIST_X + 36, y + 62 + 16 * e, 27, text_room(o, i), with_alpha(OTPV_RGB(0xA9, 0xB8, 0xD1), seen), r->text);
    clip(VIEW_TOP, VIEW_BOTTOM);
  }
  draw_control(o, s, i, y + h * 0.5f);
}

static void draw_page(const SettingsOverlay* o, const OtpvSettings* s) {
  const int page = page_of(o);
  if (page < 0 || o->built != page) return;
  const Places p = layout(o, 0);
  const float top = VIEW_TOP - o->scroll;
  clip(VIEW_TOP, VIEW_BOTTOM);
  text_moving(o->scroll != o->scroll_to || s_grown != 1.0f);
  words_left(LIST_X, top + 36 + 54 * LINE_EM * 0.5f, 54, LIST_W, INK, tr(PAGE_TITLES[page]));
  words_left(LIST_X, top + 102 + 27 * LINE_EM * 0.5f, 27, LIST_W, MUTED, tr(PAGE_SUBTITLES[page]));
  if (o->banner[0]) {
    const float h = banner_height(o), text = wrapped_height(o->banner, 28, LIST_W - 60);
    box(LIST_X, top + 168, LIST_W, h, 24, OTPV_RGBA(255, 255, 255, 13));
    paragraph(LIST_X + 30, top + 168 + (h - text) * 0.5f, 28, LIST_W - 60, INK, o->banner);
  }
  for (int i = 0; i < o->row_count; ++i) {
    const float y = row_y(o, &p, i);
    if (p.section[i] >= 0 && top + p.section[i] + SECTION_H > VIEW_TOP && top + p.section[i] < VIEW_BOTTOM) {
      const float cy = top + p.section[i] + SECTION_H - 24 * LINE_EM * 0.5f;
      float x = LIST_X + 6;
      text_moving(o->scroll != o->scroll_to || s_grown != 1.0f);
      for (const char* c = o->rows[i].group; *c; c += char_bytes(c)) {  // characterSpacing 8
        char one[8] = {0};
        memcpy(one, c, (size_t)char_bytes(c));
        words_left(x, cy, 24, 100, SECTION_INK, one);
        x += sel_text_width(24, one) + 1.92f;
      }
    }
    if (y + shown_height(o, i) > VIEW_TOP && y < VIEW_BOTTOM) draw_row(o, s, i, y);
  }
  if (p.diagram >= 0 && top + p.diagram + DIAGRAM_H > VIEW_TOP && top + p.diagram < VIEW_BOTTOM) {
    text_moving(o->scroll != o->scroll_to || s_grown != 1.0f);
    draw_diagram(o, s, top + p.diagram);
  }
  if (page == PAGE_SCHEME) {
    text_moving(o->scroll != o->scroll_to || s_grown != 1.0f);
    draw_scheme(o, s, top + p.top[0]);
  }
  gfx_clip_off();
}

static float draw_hint(float x, const char* label, int key, int other) {
  const float cy = PANEL_B - FOOTER * 0.5f, w = other < 0 ? 48 : 78;
  words_left(x - 130, cy, 27, 130, INK, label);
  box(x - 142 - w, cy - 21, w, 42, 10, INK);
  draw_key(x - 142 - w * 0.5f - (other < 0 ? 0 : 15), cy, 23, key);
  if (other >= 0) draw_key(x - 142 - w * 0.5f + 15, cy, 23, other);
  return x - 154 - w - 30;
}

// What using a scheme does to the other two keys is said before it is used, and while it is.
static void scheme_hint(const OtpvSettings* s, const SettingRow* r, char* out, size_t room) {
  const int scheme = r->id - ID_SCHEME, used = get(s, r);
  const int pause = keyscheme_takes(s, scheme, KEY_PAUSE) != 0, restart = keyscheme_takes(s, scheme, KEY_RESTART) != 0;
  if (pause || restart)
    snprintf(out, room, "%s  ·  %s", r->label,
             !used ? (!restart ? tr("按 ○ 使用，会占用「暂停」的按键，换回原来的类型即恢复")
                      : !pause ? tr("按 ○ 使用，会占用「重新开始」的按键，换回原来的类型即恢复")
                               : tr("按 ○ 使用，会占用「暂停」和「重新开始」的按键，换回原来的类型即恢复"))
             : !restart ? tr("正在使用，占用了「暂停」的按键，换回原来的类型即恢复")
             : !pause   ? tr("正在使用，占用了「重新开始」的按键，换回原来的类型即恢复")
                        : tr("正在使用，占用了「暂停」和「重新开始」的按键，换回原来的类型即恢复"));
  else
    snprintf(out, room, "%s  ·  %s", r->label, used ? tr("正在使用，可在「按键」中逐个更改")
             : scheme == SCHEME_CUSTOM ? tr("按 ○ 使用，六项操作都恢复为自己的按键") : tr("按 ○ 使用，会替换「按键」中的咚和咔"));
}

static void draw_footer(const SettingsOverlay* o, const OtpvSettings* s) {
  const float top = PANEL_B - FOOTER;
  const SettingRow* r = o->row < o->row_count ? &o->rows[o->row] : NULL;
  char hint[400] = "", usual[32];
  if (o->status[0]) {
    snprintf(hint, sizeof hint, "%s", o->status);
  } else if (o->zone == ZONE_RAIL) {
    snprintf(hint, sizeof hint, "%s", o->page < o->page_count ? tr(PAGE_SUBTITLES[page_of(o)]) : tr("关闭设置"));
  } else if (o->zone == ZONE_ADJUST) {
    snprintf(hint, sizeof hint, tr("%s  ·  方向键调整，○ 确定，× 取消"), r->label);
  } else if (r && (r->kind == SETTING_NUMBER || r->kind == SETTING_SLIDER)) {
    format(r, r->usual, usual, sizeof usual);
    snprintf(hint, sizeof hint, tr("%s  ·  默认 %s  ·  步长 %d%s"), r->label, usual, r->step, r->kind == SETTING_SLIDER ? "%" : " ms");
  } else if (r && r->kind == SETTING_KEYS) {
    snprintf(hint, sizeof hint, "%s  ·  %s", r->label, r->id == ID_KEY + KEY_PAUSE ? tr("未绑定时按 START 也会暂停") : tr("只在演奏时起作用，菜单的按键不变"));
  } else if (r && r->kind == SETTING_SCHEME) {
    scheme_hint(s, r, hint, sizeof hint);
  } else if (r) {
    snprintf(hint, sizeof hint, "%s", r->label);
  }
  rect(PANEL_X, top, PANEL_W, FOOTER, OTPV_RGBA(8, 13, 26, 140));
  rect(PANEL_X, top, PANEL_W, 1, LINE_COLOR);
  words_left(PANEL_X + 36, top + FOOTER * 0.5f, 27, PANEL_W - 36 - 760, MUTED, hint);
  const char* don = o->zone == ZONE_RAIL     ? (o->page == o->page_count ? tr("关闭") : tr("打开"))
                    : o->zone == ZONE_ADJUST ? TRC("setting", "确定")
                    : o->zone == ZONE_SHEET || !r ? TRC("setting", "选择")
                    : r->kind == SETTING_TOGGLE   ? TRC("setting", "切换")
                    : adjustable(r)               ? tr("调整")
                    : r->kind == SETTING_ACTION   ? tr("执行")
                    : r->kind == SETTING_SCHEME   ? tr("使用") : TRC("setting", "选择");
  float x = PANEL_R - 36;
  x = draw_hint(x, tr("返回"), 5, -1);
  x = draw_hint(x, don, 4, -1);
  draw_hint(x, tr("移动"), 2, 3);
}

static void draw_sheet(const SettingsOverlay* o, const OtpvSettings* s) {
  if (o->sheet_out > 0.99f || o->sheet_row >= o->row_count) return;
  const SettingRow* r = &o->rows[o->sheet_row];
  if (r->kind != SETTING_LIST && r->kind != SETTING_KEYS) return;
  const float x = SHEET_X + o->sheet_out * (SHEET_W + 60), top = sheet_top(o, o->sheet_row);
  rect(PAGE_X, VIEW_TOP, PANEL_R - PAGE_X, VIEW_H, with_alpha(OTPV_RGB(5, 9, 18), 0.6f * (1 - o->sheet_out)));
  rect(x, VIEW_TOP, SHEET_W, VIEW_H, OTPV_RGB(0x12, 0x1B, 0x2F));
  text_moving(o->sheet_out > 0 || s_grown != 1.0f);
  words_left(x + 36, VIEW_TOP + 36 + 45 * LINE_EM * 0.5f, 45, SHEET_W - 72, INK, r->label);
  paragraph(x + 36, VIEW_TOP + 102, 27, SHEET_W - 72, MUTED, r->text);
  text_moving(o->sheet_out > 0 || o->sheet_scroll != o->sheet_scroll_to || s_grown != 1.0f);
  clip(top, VIEW_BOTTOM);
  const int current = r->kind == SETTING_LIST ? get(s, r) : -1;
  for (int i = 0; i < sheet_count(o, s, o->sheet_row); ++i) {
    const float y = option_y(o, i), cy = y + OPTION_H * 0.5f;
    char text[64];
    if (y + OPTION_H <= top || y >= VIEW_BOTTOM) continue;
    box(x + 36, y, SHEET_W - 72, OPTION_H, 24, i == o->sheet ? ROW_FOCUS : ROW_COLOR);
    if (r->kind == SETTING_LIST) {
      ring_dot(x + 36 + 51, cy, 42, i == current ? CYAN : SECTION_INK);
      if (i == current) dot(x + 36 + 51, cy, 20, CYAN);
    }
    sheet_option(o, s, o->sheet_row, i, text, sizeof text);
    words_left(x + 36 + (r->kind == SETTING_LIST ? 102 : 30), cy, 36, SHEET_W - 72 - 132, INK, text);
  }
  gfx_clip_off();
}

static void draw_ring(const SettingsOverlay* o) {
  float unused[4];
  if (!o->ring_placed || !focus_rect(o, unused)) return;
  const uint32_t color = o->zone == ZONE_ADJUST ? AMBER : CYAN;
  const float pulse = 0.5f + 0.5f * sinf(o->clock * 6.2831853f / 1.3f), b = o->bump_sec / BUMP_SEC;
  const float bump = b < 1.0f ? (float)o->bump * 14.0f * sinf(b * 3.14159265f) * (1.0f - b) : 0.0f;
  const float x = o->ring[0] - 6, y = o->ring[1] - 6 + bump, w = o->ring[2] + 12, h = o->ring[3] + 12, spread = 6 + 9 * (1 - pulse);
  rim(x - spread, y - spread, w + 2 * spread, h + 2 * spread, 30 + spread, with_alpha(color, 0.28f * (1 - pulse)));
  rim(x, y, w, h, 30, mix(color, WHITE, 0.35f * pulse));
}

void settings_overlay_draw(const SettingsOverlay* o, const OtpvSettings* s) {
  const float left = 1.0f - fminf(1.0f, o->fade_sec / (o->open ? OPEN_SEC : CLOSE_SEC)), eased = 1.0f - left * left * left;
  s_alpha = o->open ? eased : 1.0f - eased;
  if (s_alpha <= 0.0f) return;
  s_grown = o->open ? 0.975f + 0.025f * eased : 1.0f - 0.015f * eased;
  panel_shaded_box(faded(OTPV_RGBA(7, 12, 24, 158)), at_x(PANEL_X), at_y(PANEL_Y), PANEL_W * s_grown, PANEL_H * s_grown, 36 * s_grown,
                   faded(OTPV_RGBA(13, 20, 36, 240)));
  text_moving(left > 0 ? 2 : 0);
  draw_header(o);
  draw_rail(o);
  draw_page(o, s);
  text_moving(left > 0 ? 2 : 0);
  draw_footer(o, s);
  draw_sheet(o, s);
  text_moving(left > 0 ? 2 : 0);
  if (o->zone == ZONE_CAPTURE) {
    char text[96];
    rect(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, OTPV_RGBA(5, 9, 18, 179));
    box(450, 330, 1020, 420, 36, OTPV_RGB(0x16, 0x21, 0x3A));
    snprintf(text, sizeof text, tr("请按下 %s 的按键"), o->rows[o->row].label);
    words_left(504, 378 + 45 * LINE_EM * 0.5f, 45, 912, INK, text);
    paragraph(504, 468, 27, 912, MUTED, tr("任何按键都会被添加，包括 START、SELECT 和摇杆的四个方向。点击卡片外部可取消。"));
  } else {
    draw_ring(o);
  }
  text_moving(0);
  // DrumPadPreview: over it all while the focus is on a row that shapes the drum.
  if ((o->zone == ZONE_ROWS || o->zone == ZONE_ADJUST) && o->row < o->row_count) {
    OtpvSettings now = *s;
    const SettingRow* r = &o->rows[o->row];
    if (r->id != ID_DRUM_PAD_SIDES && r->id != ID_DRUM_PAD_SIZE) return;
    if (o->zone == ZONE_ADJUST) set(&now, r, o->adjust);
    settings_draw_drum_pad(now.drum_pad_sides, now.drum_pad_size, 1, 1);
  }
}

// ---------------------------------------------------------------- DrumPad

// Stage: optimize_assets.py keeps what is drawn of the 1920x1080 picture.
#define DRUM_X 396.0f
#define DRUM_Y 614.0f
#define DRUM_W 1128.0f
#define DRUM_H 466.0f

void settings_draw_drum_pad(int sides, int percent, float left_scale, float right_scale) {
  for (int i = 0; i <= sides; ++i) {
    const float centre = sides ? (i ? 1920.0f : 0.0f) : 960.0f, k = (float)percent / 100.0f * (i ? right_scale : left_scale);
    sel_tex("global/overlay/touch_drum.png", centre + (DRUM_X - 960) * k, 1080 + (DRUM_Y - 1080) * k, DRUM_W * k, DRUM_H * k, white_a(0.5f));
  }
}

int settings_drum_pad_zone(int sides, int percent, int x, int y) {
  const int right = x >= 960;
  const float centre = sides ? (right ? 1920.0f : 0.0f) : 960.0f, scale = 1920.0f * (float)percent / 100.0f;
  const float nx = ((float)x - centre) / (0.262f * scale), ny = (1080.0f - (float)y) / (0.242f * scale);
  return (nx * nx + ny * ny <= 1 ? KEY_LEFT_DON : KEY_LEFT_KA) + right;
}
