#include "title.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include "don3d.h"
#include "draw.h"
#include "game_parts.h"
#include "log_vita.h"
#include "online.h"
#include "pictures.h"
#include "skin.h"
#include "text.h"
#include "threads_vita.h"
#include "title_people.h"

#define PAGE_MS 3000.0
#define PEOPLE "title/people.png"
#define POSTER "title/poster.png"  // the console's own start-up picture, pic0.png
#define PER_ROW 5
#define STEP_X 360.0f
#define STEP_Y 300.0f

#define CAPTION OTPV_RGB(200, 200, 200)
#define PROGRESS OTPV_RGB(170, 170, 170)

// What the main thread itself does for Entry, one thing a frame and only while no page fades.
enum { TITLE_TEXTS, TITLE_PICTURES, TITLE_SONGS, TITLE_AHEAD, TITLE_DON, TITLE_READY };

// ---------------------------------------------------------------- the time
static float fade(double ms) { return ms <= 0 ? 0 : (float)fmin(1, ms / TITLE_FADE_MS); }

// Even to the eye: what is drawn is blended in linear light.
float title_poster_alpha(double ms) {
  const double left = fmax(0, 1 - ms / TITLE_POSTER_MS);
  return (float)(left * left);
}

float title_page_alpha(int page, double ms) {
  return fade(ms - page * PAGE_MS) * (page == TITLE_PAGES - 1 ? 1 : 1 - fade(ms - (page + 1) * PAGE_MS));
}

int title_still(double ms) { return ms >= TITLE_PAGES * PAGE_MS || fmod(ms, PAGE_MS) >= TITLE_FADE_MS; }

int title_over(double ms, int ready, int online) { return ready && ms >= (online ? TITLE_ONLINE_MS : TITLE_END_MS); }

void title_person_at(int index, int count, float at[2]) {
  const int row = index / PER_ROW, rows = (count + PER_ROW - 1) / PER_ROW;
  const int in_row = count - row * PER_ROW < PER_ROW ? count - row * PER_ROW : PER_ROW;
  at[0] = ((float)(index % PER_ROW) - (float)(in_row - 1) / 2) * STEP_X;
  at[1] = ((float)row - (float)(rows - 1) / 2) * STEP_Y;
}

// ---------------------------------------------------------------- the thread
// Asks for the servers, reads the Don's files and the songs. Until it is through, nothing else may touch those.
static struct {
  OtpvGame* game;
  void (*also)(void);
  pthread_t thread;
  int running, through;
} s_opening;

static void* open_main(void* arg) {
  (void)arg;
  if (s_opening.also) s_opening.also();
  if (s_opening.game->settings.chara_3d) don3d_read();
  read_library(s_opening.game);
  __atomic_store_n(&s_opening.through, 1, __ATOMIC_RELEASE);
  return NULL;
}

static void* open_on_thread(void* arg) {
  thread_be(PRIORITY_COVERS, CORE_HELPERS);
  return open_main(arg);
}

void title_begin(OtpvGame* g, void (*also)(void)) {
  g->screen = OTPV_SCREEN_TITLE;
  memset(&g->title, 0, sizeof g->title);
  expect_screen(OTPV_SCREEN_TITLE);
  skin_get(POSTER);   // nothing is shown before it is here
  skin_patient(1);
  skin_want(PEOPLE);  // first; and Entry's are asked for before anything moves
  expect_screen(OTPV_SCREEN_ENTRY);
  pictures_prepare();
  s_opening.game = g;
  s_opening.also = also;
  s_opening.through = 0;
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 512 * 1024);
  s_opening.running = !pictures_are_at_once() && !pthread_create(&s_opening.thread, &attr, open_on_thread, NULL);
  pthread_attr_destroy(&attr);
  if (!s_opening.running) open_main(NULL);
}

int title_opened(const OtpvGame* g) { return g->screen != OTPV_SCREEN_TITLE || __atomic_load_n(&s_opening.through, __ATOMIC_ACQUIRE); }

void title_end(OtpvGame* g) {
  if (!s_opening.running || s_opening.game != g) return;
  pthread_join(s_opening.thread, NULL);
  s_opening.running = 0;
}

// ---------------------------------------------------------------- the frame
static void prepare(OtpvGame* g) {
  TitleScreen* t = &g->title;
  if (t->step == TITLE_TEXTS) {  // title_draw has asked for the pages'
    if (t->ms < 100 || !skin_want(PEOPLE)) return;
    ++t->step;
  } else if (!title_still(t->ms)) {
    return;
  } else if (t->step == TITLE_PICTURES) {
    if (!skin_settle()) ++t->step;
  } else if (t->step == TITLE_SONGS) {
    if (!title_opened(g)) return;
    title_end(g);
    open_library(g);
    log_line("%d songs, %d ms into the title page", g->song_count, (int)t->ms);
    ++t->step;
  } else if (t->step == TITLE_AHEAD) {
    if (++t->ahead > ENTRY_AHEAD_PARTS) ++t->step;  // title_draw asks for one of Entry's
  } else if (t->step == TITLE_DON) {
    if (g->settings.chara_3d) {  // its textures, and once what only its first picture costs
      don3d_place_still();
      don3d_prepare();
    }
    ++t->step;
  }
}

// OnlineManager.Activity, and what else there is to wait for. The songs are counted twice a second.
static void tell(TitleScreen* t, int ready, int online, const char* activity) {
  char now[sizeof t->progress] = "";
  if (online) snprintf(now, sizeof now, "%s", activity);
  else if (t->step <= TITLE_SONGS && songlib_scanned()) snprintf(now, sizeof now, tr("正在读取本地谱面…（%d）"), songlib_scanned());
  else if (t->step <= TITLE_SONGS) snprintf(now, sizeof now, "%s", tr("正在读取本地谱面…"));
  else if (!ready) snprintf(now, sizeof now, "%s", tr("正在准备界面…"));
  if (!strcmp(now, t->progress) || (now[0] && t->progress[0] && t->ms - t->told_ms < 500)) return;
  snprintf(t->progress, sizeof t->progress, "%s", now);
  t->told_ms = t->ms;
}

// The card's characters are made before it fades in, on the thread.
#define CARD_WAIT_MS 3000
static int card_ahead(void) {
  for (int i = 0; i < GFX_FONT_FACES; ++i)
    if (!text_ready(i)) return 0;
  return text_ahead_in(GFX_FONT_UI, DSH(44), 0, "Presented by") & text_ahead_in(GFX_FONT_UI, DSH(150), 0, "OurTaiko");
}

void title_update(OtpvGame* g, float dt_sec) {
  TitleScreen* t = &g->title;
  if (t->ms == 0 && (t->held_ms == 0 || (t->held_ms < CARD_WAIT_MS && !card_ahead()))) {
    t->held_ms += dt_sec * 1000.0;
    return;
  }
  if (t->ms == 0 && t->poster_ms < TITLE_POSTER_MS) {
    t->poster_ms += dt_sec * 1000.0;
    return;
  }
  if (t->ms == 0) skin_evict(POSTER);
  t->ms += dt_sec * 1000.0;
  if (t->left) return;
  if (!t->announced && t->ms >= TITLE_ANNOUNCE_MS) {
    t->announced = 1;
    sfx(g, OTPV_ACT_SFX_VOICE_PRESENTED);
  }
  prepare(g);
  char activity[sizeof t->progress] = "";
  const int ready = t->step == TITLE_READY;
  int online = online_starting(activity, sizeof activity);
  if (title_over(t->ms, ready, online)) {
    log_line("the title page closes after %d ms%s", (int)t->ms, online ? ", without the servers" : "");
    online = 0;
    t->left = 1;
    switch_scene(g, OTPV_SCREEN_ENTRY);
  }
  tell(t, ready, online, activity);
}

// Everything here is in Han Rounded whatever its script (UiFonts.Pin), without an outline. `spacing` in ems.
static void line(float cx, float cy, float size, float spacing, uint32_t color, const char* s) {
  int n = -1;
  for (const char* p = s; *p; ++p) n += (*p & 0xC0) != 0x80;
  const float px = DSH(size), gap = spacing * px;
  text_draw_spaced_in(GFX_FONT_UI, DSX(cx) - (text_width_in(GFX_FONT_UI, px, s) + gap * (float)n) * 0.5f, DSY(cy), px, gap, color, 0, s);
}

static void draw_page(int page, float alpha) {
  const uint32_t white = white_a(alpha), caption = with_alpha(CAPTION, alpha);
  if (page == 0) {
    line(960, 410.8f, 44, 0.12f, caption, "Presented by");
    line(960, 575, 150, 0, white, "OurTaiko");
  } else if (page == 1) {
    line(960, 290.8f, 44, 0.12f, caption, tr("贡献者"));
    for (int i = 0; i < TITLE_PEOPLE_COUNT; ++i) {
      float at[2];
      title_person_at(i, TITLE_PEOPLE_COUNT, at);
      const float x = 960 + at[0], y = 590 + at[1];
      GfxTexture* faces = TITLE_PEOPLE[i].cell < 0 ? NULL : skin_get(PEOPLE);
      if (faces) {
        const int cell = TITLE_PEOPLE[i].cell, pitch = TITLE_FACE + 2;
        gfx_texture_draw_uv(faces, (float)(cell % TITLE_FACE_COLUMNS * pitch + 1), (float)(cell / TITLE_FACE_COLUMNS * pitch + 1),
                            TITLE_FACE, TITLE_FACE, DSX(x) - TITLE_FACE * 0.5f, DSY(y - 40) - TITLE_FACE * 0.5f, TITLE_FACE, TITLE_FACE, white);
      }
      const float width = text_width_in(GFX_FONT_UI, 32, TITLE_PEOPLE[i].name);
      line(x, y + 98, width > 340 ? fmaxf(20, 32 * 340 / width) : 32, 0, white, TITLE_PEOPLE[i].name);
    }
  } else {
    static const char* const LICENSE[] = {N_("本项目以 GNU GPL v3 协议开源。"), N_("欢迎任何有想法的同好参与开发、贡献力量，"),
                                          N_("一起建造 OurTaiko Community！"), "", "github.com/OurTaiko"};
    line(960, 290.8f, 44, 0.12f, caption, tr("开源协议"));
    for (int i = 0; i < 5; ++i) line(960, 408.96f + 65.92f * (float)i, 40, 0, white, tr(LICENSE[i]));
    line(960, 810, 28, 0, caption, tr("联机使用 nghttp2（MIT 许可），全文见安装包内的 data/licenses/nghttp2.txt"));  // the port's own
  }
}

void title_draw(const OtpvGame* g) {
  const TitleScreen* t = &g->title;
  if (t->step == TITLE_TEXTS && t->poster_ms + t->ms > 0) {  // the card's have been first
    text_only_asked(1);
    for (int page = 0; page < TITLE_PAGES; ++page) draw_page(page, 1);
    text_only_asked(0);
  } else if (t->step == TITLE_AHEAD && t->ahead) {
    draw_entry_ahead(g, t->ahead - 1);
  }
  gfx_rect(0, 0, 960, 544, OTPV_RGB(0, 0, 0));
  if (t->ms == 0) {  // the first frame is, pixel for pixel, what the console showed until now
    GfxTexture* poster = t->poster_ms < TITLE_POSTER_MS ? skin_get(POSTER) : NULL;
    gfx_whole_screen();
    if (poster) gfx_texture_draw_uv(poster, 0, 0, 960, 544, 0, 0, 960, 544, white_a(title_poster_alpha(t->poster_ms)));
    return;
  }
  for (int page = 0; page < TITLE_PAGES; ++page) {
    const float alpha = title_page_alpha(page, t->ms);
    if (alpha > 0) draw_page(page, alpha);
  }
  if (text_ahead_in(GFX_FONT_UI, DSH(30), 0, t->progress)) line(960, 951, 30, 0, PROGRESS, t->progress);
}
