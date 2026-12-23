// mp3_file.c: where the frames are and where the music begins, as libbass 2.4 has it for such files.
//   mp3_test            files made here
//   mp3_test <file>...  prints what it finds: skip, total and the frames' number and bytes
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mp3_file.h"

static int g_bad, g_checks;
#define CHECK(x) (++g_checks, (x) ? (void)0 : (void)(++g_bad, printf("mp3_test.c:%d: %s\n", __LINE__, #x)))

static unsigned char g_data[1 << 20];
static int g_size;
static void add(const void* p, int n) { memcpy(g_data + g_size, p, (size_t)n); g_size += n; }
static void zeros(int n) { memset(g_data + g_size, 0, (size_t)n); g_size += n; }

// MPEG 1, 128 kbit/s, 44100 Hz, stereo; every third with a byte more.
static int put_frame(int i) {
  const unsigned char head[4] = {0xFF, 0xFB, (unsigned char)(0x90 | (i % 3 == 0) << 1), 0x04};
  const int at = g_size, n = 417 + (i % 3 == 0);
  add(head, 4);
  zeros(n - 4);
  g_data[at + 4] = (unsigned char)i;
  return at;
}
static void frames(int n) { for (int i = 0; i < n; ++i) put_frame(i); }
static void put32(int at, unsigned v) { for (int k = 0; k < 4; ++k) g_data[at + k] = (unsigned char)(v >> (24 - 8 * k)); }
static void info(int count, int delay, int pad, int lame) {
  const int at = put_frame(1) + 4 + 32;
  memcpy(g_data + at - 32, "\0", 1);
  memcpy(g_data + at, "Info", 4);
  put32(at + 4, 1);
  put32(at + 8, (unsigned)count);
  if (!lame) return;
  memcpy(g_data + at + 12, "LAME3.100", 9);
  g_data[at + 33] = (unsigned char)(delay >> 4);
  g_data[at + 34] = (unsigned char)(delay << 4 | pad >> 8);
  g_data[at + 35] = (unsigned char)pad;
}
static void itunes(const char* text) {  // an ID3v2.2 tag, as iTunes writes it
  const int size = 6 + 4 + 9 + (int)strlen(text) + 1;
  const unsigned char head[10] = {'I', 'D', '3', 2, 0, 0, 0, 0, (unsigned char)((size + 100) >> 7), (unsigned char)((size + 100) & 127)};
  const unsigned char frame[6] = {'C', 'O', 'M', 0, 0, (unsigned char)(size - 6)};
  add(head, 10);
  add(frame, 6);
  add("\0eng", 4);
  add("iTunSMPB", 9);
  add(text, (int)strlen(text) + 1);
  zeros(100);
}

static Mp3File* open_it(int* ok) {
  static Mp3File m;
  FILE* f = tmpfile();
  fwrite(g_data, 1, (size_t)g_size, f);
  *ok = mp3_open(&m, f);
  if (!*ok) fclose(f);
  g_size = 0;
  return &m;
}

static void check(int skip, int64_t total, int count, int first) {
  int ok, n = 0;
  unsigned char out[MP3_FRAME_BYTES];
  Mp3File* m = open_it(&ok);
  CHECK(ok);
  if (!ok) return;
  CHECK(m->version == 3 && m->rate == 44100 && m->channels == 2 && m->samples == 1152);
  CHECK(m->skip == skip);
  CHECK(m->total == total);
  if (m->skip != skip || m->total != total) printf("  skip %d total %lld\n", m->skip, (long long)m->total);
  while (mp3_frame(m, out)) {
    if (n >= first) CHECK(out[4] == (unsigned char)(n - first));
    ++n;
  }
  CHECK(n == count);
  static const int TO[] = {50, 3, 0, 99, 98, 1000, 20, -4};
  for (int i = 0; i < 8; ++i) {
    mp3_go(m, TO[i]);
    const int to = TO[i] < 0 ? 0 : TO[i], bytes = mp3_frame(m, out);
    CHECK((bytes > 0) == (to < count));
    if (bytes && to >= first) CHECK(out[4] == (unsigned char)(to - first) && bytes == 417 + ((to - first) % 3 == 0));
  }
  mp3_close(m);
}

int main(int argc, char** argv) {
  for (int i = 1; i < argc; ++i) {
    Mp3File* m = (Mp3File*)malloc(sizeof *m);
    FILE* f = fopen(argv[i], "rb");
    unsigned char out[MP3_FRAME_BYTES];
    if (!f || !mp3_open(m, f)) { printf("- %s\n", argv[i]); if (f) fclose(f); free(m); continue; }
    int n = 0, bytes = 0;
    for (int b; (b = mp3_frame(m, out)); ++n) bytes += b;
    printf("%d %lld %d %d %d %d\t%s\n", m->skip, (long long)m->total, n, bytes, m->rate, m->channels, argv[i]);
    mp3_close(m);
    free(m);
  }
  if (argc > 1) return 0;

  frames(100); check(529, 100 * 1152 - 529, 100, 0);
  info(100, 576, 1000, 1); frames(100); check(1105, 100 * 1152 - 1105 - 471, 100, 0);
  info(100, 576, 100, 1); frames(100); check(1105, 100 * 1152 - 1105, 100, 0);
  info(100, 0, 0, 0); frames(100); check(529, 100 * 1152 - 529, 100, 0);
  itunes(" 00000000 00000210 000007C8 000000000006BAA8 00000000 000602C7"); frames(100); check(1057, 0x6BAA8, 100, 0);
  itunes(" 00000000 00000210 000007C8 000000000006BAA8 00000000"); info(100, 0, 0, 1); frames(100); check(1057, 0x6BAA8, 100, 0);
  itunes(" 00000000 00000210 000007C8 000000000006BAA8 00000000"); info(100, 100, 700, 1); frames(100); check(629, 100 * 1152 - 629 - 171, 100, 0);
  itunes(""); itunes(""); frames(100); check(529, 100 * 1152 - 529, 100, 0);
  {  // VBRI's own frame is decoded too
    const int at = put_frame(1);
    memcpy(g_data + at + 36, "VBRI", 4);
    g_data[at + 42] = 1000 >> 8; g_data[at + 43] = 1000 & 255;
    put32(at + 50, 100);
    frames(100); check(1000, 101 * 1152 - 1000, 101, 1);
  }
  // Junk before, in between and behind.
  for (int i = 0; i < 400; ++i) add("junk\xFF\xFB", 6);
  frames(50);
  for (int i = 0; i < 300; ++i) add("\xFF\xF0\x01", 3);
  for (int i = 50; i < 100; ++i) put_frame(i);
  add("TAG", 3); zeros(125);
  { int ok; Mp3File* m = open_it(&ok); unsigned char out[MP3_FRAME_BYTES]; int n = 0; CHECK(ok); while (mp3_frame(m, out)) { CHECK(out[4] == n); ++n; } CHECK(n == 100); mp3_close(m); }
  {
    int ok;
    open_it(&ok); CHECK(!ok);
    add("RIFFxxxxWAVE", 12); zeros(5000); open_it(&ok); CHECK(!ok);
    add("ID3\3\0\0\x7F\x7F\x7F\x7F", 10); open_it(&ok); CHECK(!ok);
    frames(3); g_size -= 300; Mp3File* m = open_it(&ok); CHECK(ok);
    unsigned char out[MP3_FRAME_BYTES]; int n = 0; while (mp3_frame(m, out)) ++n; CHECK(n == 2); mp3_close(m);
  }
  printf("%d checks, %d bad\n", g_checks, g_bad);
  return g_bad != 0;
}
