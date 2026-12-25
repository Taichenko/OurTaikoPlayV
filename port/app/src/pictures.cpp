#include "pictures.h"
#include "gfx_cover.h"

#include <pthread.h>

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "asset_io.h"
#include "threads_vita.h"
#include "webp.h"
#include "work.h"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include "third_party/stb_image.h"
#pragma GCC diagnostic pop

namespace {

const int SOURCE_LIMIT = 4096;          // SongJackets.SourceLimit
const long FILE_LIMIT = 16L << 20;      // SongJackets.FileLimit
const size_t KEPT = 12;                 // half of upstream's

struct Entry {
  std::string path;
  int side = 0, disc = 0;
  enum { WANTED, READING, READ, SHOWN, NONE } state = WANTED;
  Picture picture;
  GfxTexture* texture = nullptr;
  unsigned used = 0;
};

std::mutex g_mutex;
std::condition_variable g_wake;
std::vector<Entry*> g_entries;
std::vector<std::pair<void (*)(void*), void*>> g_jobs;
pthread_t g_thread;
bool g_running, g_stop, g_at_once;
unsigned g_clock;

bool decode(const unsigned char* data, size_t size, Picture* out, int most = SOURCE_LIMIT) {
  if (webp_is(data, size)) return webp_decode(data, size, most, out);
  int w = 0, h = 0, channels = 0;
  if (!stbi_info_from_memory(data, (int)size, &w, &h, &channels) || w > most || h > most) return false;
  unsigned char* px = stbi_load_from_memory(data, (int)size, &w, &h, &channels, 4);
  if (!px) return false;
  out->w = w;
  out->h = h;
  out->px.resize((size_t)w * (size_t)h);
  memcpy(out->px.data(), px, out->px.size() * 4);
  stbi_image_free(px);
  return true;
}

bool decode(const std::string& path, Picture* out) {
  FILE* f = asset_open(path.c_str());
  if (!f) return false;
  fseek(f, 0, SEEK_END);
  const long size = ftell(f);
  std::vector<unsigned char> data(size > 0 && size <= FILE_LIMIT ? (size_t)size : 0);
  fseek(f, 0, SEEK_SET);
  const bool read = !data.empty() && fread(data.data(), 1, data.size(), f) == data.size();
  fclose(f);
  return read && decode(data.data(), data.size(), out);
}

// The w x h of `from` at (x0, y0) made to_w x to_h, every new pixel the mean of what it covers.
Picture shrunk(const Picture& from, int x0, int y0, int w, int h, int to_w, int to_h) {
  Picture out;
  out.w = to_w;
  out.h = to_h;
  out.px.resize((size_t)to_w * (size_t)to_h);
  const float sx = (float)w / (float)to_w, sy = (float)h / (float)to_h;
  for (int y = 0; y < to_h; ++y)
    for (int x = 0; x < to_w; ++x) {
      const float l = (float)x * sx, r = l + sx, t = (float)y * sy, b = t + sy;
      float sum[4] = {0}, weight = 0;
      for (int v = (int)t; v < h && (float)v < b; ++v)
        for (int u = (int)l; u < w && (float)u < r; ++u) {
          const float part = (std::min(r, (float)u + 1) - std::max(l, (float)u)) * (std::min(b, (float)v + 1) - std::max(t, (float)v));
          const uint32_t p = from.px[(size_t)(y0 + v) * (size_t)from.w + (size_t)(x0 + u)];
          const float alpha = part * (float)(p >> 24);
          for (int c = 0; c < 3; ++c) sum[c] += alpha * (float)((p >> (8 * c)) & 255);
          sum[3] += alpha;
          weight += part;
        }
      uint32_t p = 0;
      if (sum[3] > 0 && weight > 0) {
        for (int c = 0; c < 3; ++c) p |= (uint32_t)(sum[c] / sum[3] + 0.5f) << (8 * c);
        p |= (uint32_t)(sum[3] / weight + 0.5f) << 24;
      }
      out.px[(size_t)y * (size_t)to_w + (size_t)x] = p;
    }
  return out;
}

bool make(const std::string& path, int side, int disc, Picture* out) {
  Picture whole;
  if (!decode(path, &whole) || whole.w < 1 || whole.h < 1) return false;
  if (disc == PICTURE_CARD) {
    // MultiHudView: the middle square, `side` of the card's height, under inset.png, which leaves a pixel or two free.
    const int middle = std::min(whole.w, whole.h);
    const Picture square = shrunk(whole, (whole.w - middle) / 2, (whole.h - middle) / 2, middle, middle, side, side);
    const int x0 = (side - PICTURE_CARD_W) / 2, y0 = (side - PICTURE_CARD_H) / 2;
    const float FREE = 2, ROUND = 8;
    out->w = PICTURE_CARD_W, out->h = PICTURE_CARD_H;
    out->px.resize((size_t)out->w * (size_t)out->h);
    for (int y = 0; y < out->h; ++y)
      for (int x = 0; x < out->w; ++x) {
        const uint32_t p = square.px[(size_t)(y0 + y) * (size_t)side + (size_t)(x0 + x)];
        const float dx = fabsf((float)x + 0.5f - (float)out->w * 0.5f) - ((float)out->w * 0.5f - FREE - ROUND);
        const float dy = fabsf((float)y + 0.5f - (float)out->h * 0.5f) - ((float)out->h * 0.5f - FREE - ROUND);
        const float past = hypotf(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - ROUND;
        const float cover = std::min(1.0f, std::max(0.0f, 0.5f - past));
        out->px[(size_t)y * (size_t)out->w + (size_t)x] = (p & 0xFFFFFFu) | (uint32_t)((float)(p >> 24) * cover) << 24;
      }
    return true;
  }
  if (disc) {
    const int middle = std::min(whole.w, whole.h);
    *out = shrunk(whole, (whole.w - middle) / 2, (whole.h - middle) / 2, middle, middle, side, side);
    const float radius = (float)side * 0.5f;
    for (int y = 0; y < side; ++y)
      for (int x = 0; x < side; ++x) {
        uint32_t& p = out->px[(size_t)y * (size_t)side + (size_t)x];
        const float cover = std::min(1.0f, std::max(0.0f, radius - hypotf((float)x + 0.5f - radius, (float)y + 0.5f - radius)));
        p = (p & 0xFFFFFFu) | (uint32_t)((float)(p >> 24) * cover) << 24;
      }
    return true;
  }
  const int longest = std::max(whole.w, whole.h);
  if (longest <= side) *out = std::move(whole);
  else *out = shrunk(whole, 0, 0, whole.w, whole.h, std::max(1, (whole.w * side + longest / 2) / longest), std::max(1, (whole.h * side + longest / 2) / longest));
  return true;
}

void* thread_main(void*) {
  thread_be(PRIORITY_COVERS, CORE_HELPERS);
  std::unique_lock<std::mutex> lock(g_mutex);
  while (!g_stop) {
    if (!g_jobs.empty()) {
      const auto job = g_jobs.front();
      g_jobs.erase(g_jobs.begin());
      lock.unlock();
      job.first(job.second);
      lock.lock();
      continue;
    }
    Entry* next = nullptr;  // the one asked for last
    for (Entry* e : g_entries)
      if (e->state == Entry::WANTED && (!next || e->used > next->used)) next = e;
    if (!next) {
      sync_wait(g_wake.native_handle(), g_mutex.native_handle());
      continue;
    }
    next->state = Entry::READING;  // and so it is not let go of
    const std::string path = next->path;
    const int side = next->side, disc = next->disc;
    lock.unlock();
    Picture picture;
    bool made = false;
    try {
      made = make(path, side, disc, &picture);
    } catch (const std::bad_alloc&) {  // too large for what is left
    }
    GfxTexture* const texture = made ? gfx_texture_ahead(picture.px.data(), picture.w, picture.h) : nullptr;
    lock.lock();
    if (texture) next->texture = texture;
    else next->picture = std::move(picture);
    next->state = texture ? Entry::SHOWN : made ? Entry::READ : Entry::NONE;
  }
  return nullptr;
}

// With the mutex held.
void wake() {
  if (!g_running) {
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256 * 1024);
    g_stop = false;
    g_running = pthread_create(&g_thread, &attr, thread_main, nullptr) == 0;
    pthread_attr_destroy(&attr);
  }
  g_wake.notify_all();
}

void let_go(Entry* e) {
  gfx_texture_free(e->texture);
  delete e;
}

}  // namespace

extern "C" {

void pictures_prepare(void) {
  static bool made;
  if (!made) sync_make(g_mutex.native_handle(), g_wake.native_handle());
  made = true;
}

GfxTexture* pictures_get(const char* path, int side, int disc) {
  if (!path || !*path) return nullptr;
  std::unique_lock<std::mutex> lock(g_mutex);
  ++g_clock;
  Entry* entry = nullptr;
  for (Entry* e : g_entries)
    if (e->side == side && e->disc == disc && e->path == path) entry = e;
  if (!entry) {
    while (g_entries.size() >= KEPT) {
      auto oldest = g_entries.end();
      for (auto it = g_entries.begin(); it != g_entries.end(); ++it)
        if ((*it)->state != Entry::READING && (oldest == g_entries.end() || (*it)->used < (*oldest)->used)) oldest = it;
      if (oldest == g_entries.end()) return nullptr;
      let_go(*oldest);
      g_entries.erase(oldest);
    }
    entry = new Entry;
    entry->path = path;
    entry->side = side;
    entry->disc = disc;
    g_entries.push_back(entry);
    if (g_at_once) {
      entry->state = make(entry->path, side, disc, &entry->picture) ? Entry::READ : Entry::NONE;
    } else {
      wake();
    }
  }
  entry->used = g_clock;
  if (entry->state == Entry::READ) {
    entry->texture = gfx_texture_create(entry->picture.px.data(), entry->picture.w, entry->picture.h);
    entry->picture = Picture();
    entry->state = entry->texture ? Entry::SHOWN : Entry::NONE;
  }
  return entry->texture;
}

void pictures_at_once(void) { g_at_once = true; }
int pictures_are_at_once(void) { return g_at_once; }

uint32_t* pictures_decode(const void* data, int size, int* w, int* h) { return pictures_decode_within(data, size, SOURCE_LIMIT, w, h); }

uint32_t* pictures_decode_within(const void* data, int size, int most, int* w, int* h) {
  Picture picture;
  const struct Work { int was = work_on(WORK_DECODE); ~Work() { work_on(was); } } work;
  if (size <= 0 || !decode((const unsigned char*)data, (size_t)size, &picture, most) || picture.px.empty()) return nullptr;
  uint32_t* px = (uint32_t*)malloc(picture.px.size() * 4);
  if (!px) return nullptr;
  memcpy(px, picture.px.data(), picture.px.size() * 4);
  *w = picture.w;
  *h = picture.h;
  work_did(WORK_DECODE, picture.px.size() * 4);
  return px;
}

int pictures_is_webp(const void* data, int size) { return size > 0 && webp_is((const unsigned char*)data, (size_t)size); }

uint32_t* pictures_webp(const char* path, int* w, int* h) {
  Picture picture;
  FILE* f = fopen(path, "rb");
  unsigned char head[16];
  const bool webp = f && fread(head, 1, sizeof head, f) == sizeof head && webp_is(head, sizeof head);
  if (f) fclose(f);
  if (!webp || !decode(std::string(path), &picture) || picture.px.empty()) return nullptr;
  const int by = std::min(picture.w / OTPV_SCREEN_W, picture.h / 540);
  if (by >= 2) picture = shrunk(picture, 0, 0, picture.w / by * by, picture.h / by * by, picture.w / by, picture.h / by);
  uint32_t* px = (uint32_t*)malloc(picture.px.size() * 4);
  if (px) memcpy(px, picture.px.data(), picture.px.size() * 4);
  *w = picture.w;
  *h = picture.h;
  return px;
}

void pictures_run(void (*job)(void*), void* arg) {
  if (g_at_once) {
    job(arg);
    return;
  }
  std::unique_lock<std::mutex> lock(g_mutex);
  g_jobs.emplace_back(job, arg);
  wake();
}

void pictures_free(void) {
  std::unique_lock<std::mutex> lock(g_mutex);
  for (size_t i = g_entries.size(); i-- > 0;)
    if (g_entries[i]->state != Entry::READING) {
      let_go(g_entries[i]);
      g_entries.erase(g_entries.begin() + (long)i);
    }
}

void pictures_stop(void) {
  {
    std::unique_lock<std::mutex> lock(g_mutex);
    g_stop = true;
    g_wake.notify_all();
  }
  if (g_running) pthread_join(g_thread, nullptr);
  g_running = false;
  for (Entry* e : g_entries) let_go(e);
  g_entries.clear();
  g_jobs.clear();
}

}  // extern "C"
