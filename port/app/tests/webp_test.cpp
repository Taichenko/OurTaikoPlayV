// Decodes a WebP picture to w x h of RGBA bytes, or feeds the decoder broken copies of some; webp_test.py
// makes the pictures and compares with libwebp.
//   webp_test <picture> <raw out>        webp_test --broken <times> <picture>...
#include "webp.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

static std::vector<unsigned char> read(const char* path) {
  std::vector<unsigned char> all;
  FILE* f = fopen(path, "rb");
  if (!f) return all;
  unsigned char part[65536];
  for (size_t n; (n = fread(part, 1, sizeof part, f)) > 0;) all.insert(all.end(), part, part + n);
  fclose(f);
  return all;
}

int main(int argc, char** argv) {
  if (argc > 3 && !strcmp(argv[1], "--broken")) {
    for (int i = 3; i < argc; ++i) {
      const std::vector<unsigned char> whole = read(argv[i]);
      if (whole.size() < 32) return 2;
      srand((unsigned)i);
      int taken = 0;
      for (int k = 0; k < atoi(argv[2]); ++k) {
        std::vector<unsigned char> d = whole;
        for (int j = 1 + rand() % 8; j > 0; --j) {  // half of them among the headers
          const size_t span = (j & 1) || d.size() < 240 ? d.size() - 12 : 200;
          d[12 + (size_t)rand() % span] = (unsigned char)rand();
        }
        if (rand() % 4 == 0) d.resize(16 + (size_t)rand() % (d.size() - 16));
        Picture p;
        if (webp_decode(d.data(), d.size(), 4096, &p)) {
          ++taken;
          if (p.px.size() != (size_t)p.w * (size_t)p.h) return 1;
        }
      }
      printf("%s: %d of %s broken copies still a picture\n", argv[i], taken, argv[2]);
    }
    return 0;
  }
  if (argc != 3) return 2;
  const std::vector<unsigned char> d = read(argv[1]);
  Picture p;
  if (!webp_is(d.data(), d.size()) || !webp_decode(d.data(), d.size(), 4096, &p)) return 1;
  FILE* f = fopen(argv[2], "wb");
  if (!f) return 2;
  fwrite(p.px.data(), 4, p.px.size(), f);
  return fclose(f) ? 2 : 0;
}
