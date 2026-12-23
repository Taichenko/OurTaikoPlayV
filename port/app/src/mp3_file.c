#include "mp3_file.h"

#include <stdlib.h>
#include <string.h>

#define DECODER_DELAY 529
#define JUNK_LIMIT 65536  // looked through for a frame

static uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t syncsafe(const uint8_t* p) { return (uint32_t)(p[0] & 127) << 21 | (uint32_t)(p[1] & 127) << 14 | (uint32_t)(p[2] & 127) << 7 | (p[3] & 127u); }

// `n` bytes of the file at `at`, NULL where it ends before.
static const uint8_t* peek(Mp3File* m, int64_t at, int n) {
  if (at < m->window_at || at + n > m->window_at + m->window_size) {
    m->window_at = at;
    m->window_size = fseek(m->file, (long)at, SEEK_SET) ? 0 : (int)fread(m->window, 1, sizeof m->window, m->file);
    if (n > m->window_size) return NULL;
  }
  return m->window + (at - m->window_at);
}

typedef struct { int version, rate, channels, bytes; double mean; } Head;

static int read_head(const uint8_t* p, Head* h) {
  static const int KBITS[2][15] = {{0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160},
                                   {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320}};
  static const int RATES[3] = {44100, 48000, 32000};
  const uint32_t v = be32(p);
  const int version = v >> 19 & 3, bits = v >> 12 & 15, rate = v >> 10 & 3;
  if (v >> 21 != 0x7FF || version == 1 || (v >> 17 & 3) != 1 || !bits || bits == 15 || rate == 3) return 0;
  h->version = version;
  h->rate = RATES[rate] >> (version == 3 ? 0 : version == 2 ? 1 : 2);
  h->channels = (v >> 6 & 3) == 3 ? 1 : 2;
  h->mean = (version == 3 ? 144.0 : 72.0) * KBITS[version == 3][bits] * 1000 / h->rate;
  h->bytes = (int)h->mean + (int)(v >> 9 & 1);
  return 1;
}

static int same(const Mp3File* m, const Head* h) { return h->version == m->version && h->rate == m->rate && h->channels == m->channels; }

// The next frame from `at` on, -1 for none. Where there is junk, two in a row make one.
static int64_t find(Mp3File* m, int64_t at, Head* h) {
  for (int64_t from = at; at < from + JUNK_LIMIT; ++at) {
    const uint8_t* p = peek(m, at, 4);
    Head next;
    if (!p) return -1;
    if (!read_head(p, h) || (m->rate && !same(m, h))) continue;
    if (at == from && m->rate) return at;
    p = peek(m, at + h->bytes, 4);
    if (!p || (read_head(p, &next) && next.version == h->version && next.rate == h->rate)) return at;
  }
  return -1;
}

// iTunSMPB in an ID3 tag's comment: hexadecimal, a zero, the delay, the padding, the length.
static void read_itunes(Mp3File* m, int64_t at, int size, int* delay, int64_t* length) {
  char text[512];
  int n = 0;
  if (size > 1024) return;
  const uint8_t* p = peek(m, at, size);
  for (int i = 0; p && i < size && n < (int)sizeof text - 1; ++i) if (p[i]) text[n++] = (char)p[i];
  text[n] = 0;
  const char* s = strstr(text, "iTunSMPB");
  s = s ? strstr(s, " 00000000 ") : NULL;
  if (!s) return;
  char* end;
  const long d = strtol(s + 10, &end, 16);
  strtol(end, &end, 16);
  const long long total = strtoll(end, &end, 16);
  if (d >= 0 && d < 65536 && total > 0) *delay = (int)d, *length = total;
}

// Goes over the ID3 tag at `at`: where it ends, `at` itself for none.
static int64_t read_id3(Mp3File* m, int64_t at, int* delay, int64_t* length) {
  const uint8_t* p = peek(m, at, 10);
  if (!p || memcmp(p, "ID3", 3)) return at;
  const int version = p[3], head = version == 2 ? 6 : 10;
  const int64_t end = at + 10 + syncsafe(p + 6);
  for (at += 10; at + head < end;) {
    p = peek(m, at, head);
    if (!p || !p[0]) break;
    const int64_t size = version == 2 ? (int64_t)p[3] << 16 | p[4] << 8 | p[5] : version == 4 ? (int64_t)syncsafe(p + 4) : (int64_t)be32(p + 4);
    if (!memcmp(p, version == 2 ? "COM" : "COMM", version == 2 ? 3 : 4)) read_itunes(m, at + head, (int)(size < 1 << 20 ? size : 1 << 20), delay, length);
    at += head + size;
  }
  return end;
}

static int learn(Mp3File* m, int64_t at) {
  if (m->known == m->room) {
    const int room = m->room ? 2 * m->room : 1024;
    uint32_t* more = (uint32_t*)realloc(m->at, (size_t)room * sizeof *more);
    if (!more) return 0;
    m->at = more;
    m->room = room;
  }
  m->at[m->known++] = (uint32_t)at;
  return 1;
}

int mp3_open(Mp3File* m, FILE* file) {
  memset(m, 0, sizeof *m);
  m->file = file;
  int delay = -1;
  int64_t length = 0, at = 0;
  for (int64_t end; (end = read_id3(m, at, &delay, &length)) > at;) at = end;
  Head h;
  at = find(m, at, &h);
  if (at < 0) return 0;
  m->version = h.version;
  m->rate = h.rate;
  m->channels = h.channels;
  m->samples = h.version == 3 ? 1152 : 576;
  m->skip = DECODER_DELAY;

  int frames = 0;
  const int side = h.version == 3 ? (h.channels == 2 ? 32 : 17) : h.channels == 2 ? 17 : 9;
  const uint8_t* p = peek(m, at, h.bytes);
  if (!p) return 0;
  int cut = 0;
  if (h.bytes >= 4 + side + 8 && (!memcmp(p + 4 + side, "Xing", 4) || !memcmp(p + 4 + side, "Info", 4))) {
    const uint8_t* q = p + 4 + side + 8;
    const uint32_t has = be32(q - 4);
    if (has & 1) frames = (int)be32(q), q += 4;
    if (has & 2) q += 4;
    if (has & 4) q += 100;
    if (has & 8) q += 4;
    if (q + 24 <= p + h.bytes) {
      const int before = q[21] << 4 | q[22] >> 4, behind = (q[22] & 15) << 8 | q[23];
      if (before || behind) {
        delay = -1;
        length = 0;
        m->skip += before;
        cut = behind > DECODER_DELAY ? behind - DECODER_DELAY : 0;
      }
    }
    at += h.bytes;  // it is no music
  } else if (h.bytes >= 36 + 18 && !memcmp(p + 36, "VBRI", 4)) {
    // This one is decoded as well.
    const int before = p[42] << 8 | p[43];
    if (before) m->skip = before;
    frames = (int)be32(p + 50) + 1;
  }
  if (delay >= 0) m->skip = DECODER_DELAY + delay;
  if (!learn(m, at)) return 0;

  if (length <= 0) {
    if (frames <= 0) {
      fseek(file, 0, SEEK_END);
      int64_t end = ftell(file);
      const uint8_t* tag = end > 128 ? peek(m, end - 128, 3) : NULL;
      if (tag && !memcmp(tag, "TAG", 3)) end -= 128;
      frames = (int)((double)(end - at) / h.mean + 0.5);
    }
    length = (int64_t)frames * m->samples - m->skip - cut;
  }
  m->total = length > 0 ? length : 1;
  return 1;
}

void mp3_close(Mp3File* m) {
  free(m->at);
  m->at = NULL;
  if (m->file) fclose(m->file);
  m->file = NULL;
}

// Makes frame `n`'s place known; 0 when there is none.
static int reach(Mp3File* m, int n, Head* h, int64_t* at) {
  for (;;) {
    // The last place known is where a frame may start.
    const int i = n < m->known ? n : m->known - 1;
    *at = find(m, m->at[i], h);
    if (*at < 0 || !peek(m, *at, h->bytes)) return 0;
    m->at[i] = (uint32_t)*at;
    if (i + 1 == m->known && !learn(m, *at + h->bytes)) return 0;
    if (i == n) return 1;
  }
}

int mp3_frame(Mp3File* m, uint8_t* out) {
  Head h;
  int64_t at;
  if (!reach(m, m->next, &h, &at) || h.bytes > MP3_FRAME_BYTES) return 0;
  memcpy(out, peek(m, at, h.bytes), (size_t)h.bytes);
  ++m->next;
  return h.bytes;
}

void mp3_go(Mp3File* m, int frame) {
  Head h;
  int64_t at;
  m->next = frame < 0 ? 0 : frame;
  reach(m, m->next, &h, &at);
}
