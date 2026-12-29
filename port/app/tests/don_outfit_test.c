// The looks that accounts choose (Chara3D, DonModels.cs): files as the site has them, made here, are read and drawn,
// what is not there or broken is stood in for as upstream does it, no file however broken does harm, and changing
// clothes while both threads are at work ends in the right ones.
//   don_outfit_test <empty folder> <skin> <stage> [folder of cos_*.glb, body_*.glb ... from the site]
#define DON_AHEAD 1  // as on the console
#include "../src/don3d.c"
#include "../src/gfx_soft.c"

#include <dirent.h>
#include <zlib.h>

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)

static const char* s_dir;
typedef struct { uint8_t* at; size_t n, room; } Bytes;
static void put(Bytes* b, const void* p, size_t n) {
  if (b->n + n > b->room) b->at = realloc(b->at, b->room = 2 * (b->n + n));
  memcpy(b->at + b->n, p, n);
  b->n += n;
}
static void little(Bytes* b, uint32_t v) { put(b, &v, 4); }
static void big(Bytes* b, uint32_t v) { put(b, (uint8_t[4]){v >> 24, v >> 16 & 255, v >> 8 & 255, v & 255}, 4); }

static void chunk(Bytes* b, const char* type, const void* p, size_t n) {
  big(b, (uint32_t)n);
  const size_t at = b->n;
  put(b, type, 4);
  put(b, p, n);
  big(b, (uint32_t)crc32(0, b->at + at, (uInt)(n + 4)));
}
// A sheet of one colour; `hole`: its left half is clear.
static Bytes png(int w, int h, uint32_t color, int hole) {
  Bytes raw = {0}, out = {0}, head = {0};
  for (int y = 0; y < h; ++y) {
    put(&raw, "", 1);
    for (int x = 0; x < w; ++x) {
      const uint32_t c = hole && x < w / 2 ? color & 0xFFFFFF : color;
      put(&raw, &c, 4);
    }
  }
  uLongf n = compressBound(raw.n);
  uint8_t* packed = malloc(n);
  compress(packed, &n, raw.at, raw.n);
  put(&out, "\x89PNG\r\n\x1a\n", 8);
  big(&head, (uint32_t)w);
  big(&head, (uint32_t)h);
  put(&head, (uint8_t[5]){8, 6, 0, 0, 0}, 5);
  chunk(&out, "IHDR", head.at, head.n);
  chunk(&out, "IDAT", packed, n);
  chunk(&out, "IEND", "", 0);
  free(packed);
  free(raw.at);
  free(head.at);
  return out;
}

static void save(const char* path, const void* p, size_t n) {
  FILE* f = fopen(path, "wb");
  CHECK(f && fwrite(p, 1, n, f) == n);
  if (f) fclose(f);
}

// The inverse of a joint's bind pose, column-major as glTF has it; `dx`: of a joint that far to the left.
static void unbind(const float b[12], float dx, float out[16]) {
  const double d = b[0] * (double)(b[5] * b[10] - b[6] * b[9]) - b[1] * (double)(b[4] * b[10] - b[6] * b[8]) + b[2] * (double)(b[4] * b[9] - b[5] * b[8]);
  double r[3][3];
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) {
      const int a = (j + 1) % 3, c = (j + 2) % 3, e = (i + 1) % 3, f = (i + 2) % 3;
      r[i][j] = ((double)b[4 * a + e] * b[4 * c + f] - (double)b[4 * a + f] * b[4 * c + e]) / d;
    }
  memset(out, 0, 16 * sizeof *out);
  out[15] = 1;
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) out[4 * j + i] = (float)r[i][j];
    out[12 + i] = (float)-(r[i][0] * (b[3] - dx) + r[i][1] * b[7] + r[i][2] * b[11]);
  }
}

enum { SIDE = 7, GRID = SIDE * SIDE, CORNERS = 6 * (SIDE - 1) * (SIDE - 1), WALLS = 4 };
// Four walls, one behind the other: recoloured, blended with holes, a face plate, and one seen from both sides. They
// hang on the joints that the Don has, those `dx` from where they are. As DonFixture.WallBackground without a skin.
static void costume(const char* path, float dx, int skinned) {
  static char json[32768];
  Bytes bin = {0}, sheet = png(16, 16, OTPV_RGBA(200, 20, 20, 255), 0), holes = png(64, 64, OTPV_RGBA(20, 200, 20, 255), 1);
  int n = 0;
  const float z[WALLS] = {0.1f, 0.2f, 0.15f, -0.2f};
#define SAY(...) n += snprintf(json + n, sizeof json - (size_t)n, __VA_ARGS__)
  SAY("{\"asset\":{\"version\":\"2.0\"},\"materials\":["
      "{\"name\":\"body\",\"extras\":{\"shaderType\":\"taikoEffectChangeColors\"},\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0}}},"
      "{\"name\":\"leaf_A_AB\",\"alphaMode\":\"BLEND\",\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":1}}},"
      "{\"name\":\"face\",\"extras\":{\"shaderType\":\"taikoEffectFace\"}},"
      "{\"name\":\"wall_CULLNONE\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[1,0.5,0.25,1]}}],"
      "\"textures\":[{\"source\":0},{\"source\":1}],\"images\":[{\"bufferView\":0},{\"bufferView\":1}],\"nodes\":[");
  for (int k = 0; k < g_joints; ++k) SAY("%s{\"name\":\"%.31s\"}", k ? "," : "", g_bones[k].name);
  SAY("],\"skins\":[{\"inverseBindMatrices\":%d,\"joints\":[", 4 * WALLS + 3);
  for (int k = 0; k < g_joints; ++k) SAY("%s%d", k ? "," : "", k);
  SAY("]}],\"meshes\":[{\"primitives\":[");
  for (int i = 0; i < WALLS; ++i) {
    SAY("%s{\"material\":%d,\"indices\":%d,\"attributes\":{\"POSITION\":%d,\"NORMAL\":%d,\"TEXCOORD_0\":%d", i ? "," : "", i, 4 * WALLS, i, WALLS, WALLS + 1);
    if (skinned) SAY(",\"JOINTS_0\":%d,\"WEIGHTS_0\":%d", 4 * WALLS + 1, 4 * WALLS + 2);
    SAY("}}");
  }
  SAY("]}],\"bufferViews\":[{\"byteOffset\":0,\"byteLength\":%zu},{\"byteOffset\":%zu,\"byteLength\":%zu}", sheet.n, sheet.n, holes.n);
  put(&bin, sheet.at, sheet.n);
  put(&bin, holes.at, holes.n);
  while (bin.n & 3) put(&bin, "", 1);
  const size_t base = bin.n;
  for (int i = 0; i < WALLS; ++i)
    for (int v = 0; v < GRID; ++v) {
      const float s = i == 2 ? 0.2f : 0.5f - 0.1f * (float)i;
      put(&bin, (float[3]){((float)(v % SIDE) / (SIDE - 1) - 0.5f) * s, 0.3f + ((float)(v / SIDE) / (SIDE - 1) - 0.5f) * s, z[i]}, 12);
    }
  const size_t normals = bin.n;
  for (int v = 0; v < GRID; ++v) put(&bin, (float[3]){0, 0, 1}, 12);
  const size_t uvs = bin.n;
  for (int v = 0; v < GRID; ++v) put(&bin, (float[2]){(float)(v % SIDE) / (SIDE - 1), (float)(v / SIDE) / (SIDE - 1)}, 8);
  const size_t corners = bin.n;
  for (int c = 0; c < (SIDE - 1) * (SIDE - 1); ++c) {
    const uint16_t a = (uint16_t)(c / (SIDE - 1) * SIDE + c % (SIDE - 1));
    put(&bin, (uint16_t[6]){a, a + 1, a + SIDE + 1, a, a + SIDE + 1, a + SIDE}, 12);
  }
  const size_t bones = bin.n;
  for (int v = 0; v < GRID; ++v) put(&bin, (uint8_t[4]){1 % g_joints, 2 % g_joints, 0, 0}, 4);
  const size_t weights = bin.n;
  for (int v = 0; v < GRID; ++v) put(&bin, (float[4]){0.75f, 0.25f, 0, 0}, 16);
  const size_t binds = bin.n;
  for (int k = 0; k < g_joints; ++k) {
    float m[16];
    unbind(g_bones[k].bind, dx, m);
    put(&bin, m, sizeof m);
  }
  SAY(",{\"byteOffset\":%zu,\"byteLength\":%zu}],\"accessors\":[", base, bin.n - base);
#define ACCESSOR(at, type, width, many) SAY("%s{\"bufferView\":2,\"byteOffset\":%zu,\"componentType\":%d,\"type\":\"" width "\",\"count\":%d}", json[n - 1] == '[' ? "" : ",", (at) - base, type, many)
  for (int i = 0; i < WALLS; ++i) ACCESSOR(base + (size_t)i * GRID * 12, 5126, "VEC3", GRID);
  ACCESSOR(normals, 5126, "VEC3", GRID);
  ACCESSOR(uvs, 5126, "VEC2", GRID);
  for (int i = WALLS + 2; i < 4 * WALLS; ++i) ACCESSOR(uvs, 5126, "VEC2", GRID);
  ACCESSOR(corners, 5123, "SCALAR", CORNERS);
  ACCESSOR(bones, 5121, "VEC4", GRID);
  ACCESSOR(weights, 5126, "VEC4", GRID);
  ACCESSOR(binds, 5126, "MAT4", g_joints);
  SAY("]}");
  while (n & 3) json[n++] = ' ';
  Bytes out = {0};
  little(&out, 0x46546C67);
  little(&out, 2);
  little(&out, (uint32_t)(28 + (size_t)n + bin.n));
  little(&out, (uint32_t)n);
  little(&out, 0x4E4F534A);
  put(&out, json, (size_t)n);
  little(&out, (uint32_t)bin.n);
  little(&out, 0x004E4942);
  put(&out, bin.at, bin.n);
  save(path, out.at, out.n);
  free(out.at);
  free(bin.at);
  free(sheet.at);
  free(holes.at);
}

static uint8_t* load(const char* path, size_t* n) {
  FILE* f = fopen(path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  *n = (size_t)ftell(f);
  rewind(f);
  uint8_t* p = malloc(*n + 1);
  *n = fread(p, 1, *n, f);
  fclose(f);
  return p;
}

static DonDress dress_of(const char* model, const char* head, const char* paint, const char* back, const char* puchi) {
  static const DonLook DEFAULT = DON_LOOK_DEFAULT;
  DonDress d;
  memset(&d, 0, sizeof d);
  d.look = DEFAULT;
  d.look.costume = !head;
  if (head) d.look.body = d.look.head = 7;
  else d.look.cos = model ? 7 : 0;
  d.look.paint = paint ? 7 : 0;
  d.look.background = back ? 7 : 0;
  d.look.puchi = puchi ? 7 : 0;
  const char* const names[DON_FILES] = {[DON_FILE_MODEL] = model, [DON_FILE_HEAD] = head, [DON_FILE_PAINT] = paint, [DON_FILE_BACKGROUND] = back, [DON_FILE_PUCHI] = puchi};
  for (int i = 0; i < DON_FILES; ++i)
    if (names[i] && *names[i]) snprintf(d.path[i], sizeof d.path[i], "%s%s%s", *names[i] == '/' ? "" : s_dir, *names[i] == '/' ? "" : "/", names[i]);
  return d;
}
static DonOutfit* read_outfit(const DonDress* d) { return don_outfit_read(d, &g_plain, g_bones, g_joints); }

// All that is done with an outfit in a play, for one that was read from a broken file.
static void wear_it(const DonDress* d) {
  static double now = 1e6;
  don3d_wear(d);
  for (int i = 0; i < 4000 && !don3d_dressed(); ++i) {
    don3d_prepare();
    usleep(200);
  }
  CHECK(don3d_dressed());
  for (int i = 0; i < 12; ++i) {
    now += 50;
    don3d_drive(now, 150, now / 400, i & 1, i & 1, 1, i, 0, 0);
    don3d_prepare();
    gfx_soft_clear(0);
    don3d_draw();
  }
}

static void reads(void) {
  DonDress d = dress_of("good.glb", NULL, NULL, NULL, NULL);
  d.look.color[0][0] = 10, d.look.color[0][1] = 20, d.look.color[0][2] = 30;
  DonOutfit* o = read_outfit(&d);
  CHECK(o && o->model.nprim == WALLS && o->model.parts == 1 && o->model.nsheet == WALLS);
  if (!o) return;
  const DonModel* const m = &o->model;
  CHECK(m->prim[0].stage == DON_OPAQUE && m->prim[1].stage == DON_BLEND && m->prim[2].stage == DON_FACE && m->prim[3].stage == DON_OPAQUE);
  CHECK(!m->prim[0].two_sided && !m->prim[1].two_sided && m->prim[3].two_sided);
  CHECK(m->prim[0].solid == CORNERS && m->prim[0].icount == CORNERS && !m->prim[0].mids && !m->prim[0].alpha);
  // of the one with holes nothing is left of what is clear, and what is half clear is cut up
  CHECK(m->prim[1].solid > 0 && m->prim[1].icount > m->prim[1].solid && m->prim[1].mids > 0 && m->prim[1].alpha && m->prim[1].icount < 5 * CORNERS / 2);
  CHECK(m->prim[2].solid == 0 && m->faces == m->sheet[m->prim[2].sheet].h / m->sheet[m->prim[2].sheet].w);
  // its joints are the Don's, bound where the Don's are
  int moved = 0;
  for (int k = 0; k < m->njoint; ++k) moved += m->joint[k].moved;
  CHECK(!moved && don_outfit_ready(o) == 1);
  const uint32_t body = m->sheet[m->prim[0].sheet].tex[0]->px[0], dark = m->sheet[m->prim[0].sheet].tex[1]->px[0], wall = m->sheet[m->prim[3].sheet].tex[0]->px[0];
  CHECK(body == OTPV_RGBA(10, 20, 30, 255) && (dark & 255) < 10 && (wall & 255) == 255 && (wall >> 8 & 255) < 255 && (wall >> 16 & 255) < (wall >> 8 & 255));
  don_outfit_free(o);

  d = dress_of("moved.glb", NULL, NULL, NULL, NULL);
  o = read_outfit(&d);
  moved = 0;
  for (int k = 0; o && k < o->model.njoint; ++k) moved += o->model.joint[k].moved;
  CHECK(moved > 0);
  don_outfit_free(o);
  // a head's plate is made upstream's size, a body's only if it is larger
  d = dress_of("good.glb", "good.glb", NULL, "wall.glb", "puchi.png");
  o = read_outfit(&d);
  CHECK(o && o->model.parts == 2 && o->model.nprim == 2 * WALLS && o->back.nprim == WALLS && o->puchi.w == 32 && o->puchi.h == 64);
  don_outfit_free(o);
}

// What stands in for what is not there (Chara3D's constructor, SetPaint, DonLibrary.Part).
static void stands_in(void) {
  const struct { const char *model, *head, *paint, *back, *puchi; int parts, prims, backs, plain; } CASES[] = {
      {NULL, NULL, NULL, NULL, NULL, 0, 0, 0, 1},
      {"none.glb", NULL, NULL, NULL, NULL, 0, 0, 0, 1},   // a costume that is not here: cos/0
      {"broken.glb", NULL, NULL, NULL, NULL, 0, 0, 0, 1},
      {"", NULL, NULL, NULL, NULL, 0, 0, 0, 1},
      {"good.glb", "broken.glb", NULL, NULL, NULL, 1, WALLS, 0, 0},  // a body without its head, and a head without its body
      {"broken.glb", "good.glb", NULL, NULL, NULL, 2, WALLS + 2, 0, 0},
      {"", "good.glb", NULL, NULL, NULL, 2, WALLS + 2, 0, 0},     // (the plain Don's body stands in, which upstream lacks)
      {"none.glb", "broken.glb", NULL, NULL, NULL, 2, 3, 0, 0},   // and neither: the plain Don's both
      {"", "", NULL, NULL, NULL, 2, 3, 0, 0},
      {"good.glb", NULL, "broken.glb", "broken.glb", "broken.glb", 1, WALLS, 0, 0},
      {"good.glb", NULL, "face.png", "none.glb", "none.png", 1, WALLS, 0, 0},
      {NULL, NULL, NULL, "wall.glb", NULL, 0, 0, WALLS, 1},
  };
  for (size_t i = 0; i < sizeof CASES / sizeof *CASES; ++i) {
    const DonDress d = dress_of(CASES[i].model, CASES[i].head, CASES[i].paint, CASES[i].back, CASES[i].puchi);
    DonOutfit* o = read_outfit(&d);
    CHECK(o != NULL);
    if (!o) continue;
    const int right = o->model.nprim == (CASES[i].plain ? g_plain.nprim : CASES[i].prims) && (CASES[i].plain || o->model.parts == CASES[i].parts) &&
                      o->back.nprim == CASES[i].backs && !o->puchi.w && !o->puchi_anim;
    if (!right) printf("case %zu: %d primitives, %d behind\n", i, o->model.nprim, o->back.nprim);
    CHECK(right);
    if (CASES[i].paint && !strcmp(CASES[i].paint, "face.png")) CHECK(o->model.faces == 3);
    don_outfit_free(o);
  }
}

static uint32_t s_random = 7;
static uint32_t any(uint32_t below) {
  s_random = s_random * 1103515245u + 12345u;
  return (s_random >> 8) % below;
}

// Cut short, and with something changed: `as` says where it goes in the dress.
static int s_times = 1;  // OTPV_FUZZ: so many times as many
static void breaks(const char* name, const uint8_t* file, size_t n, int as, int cuts, int changes, int worn) {
  cuts *= s_times;
  changes *= s_times;
  worn *= s_times;
  char path[600];
  snprintf(path, sizeof path, "%s/fuzz.bin", s_dir);
  uint8_t* p = malloc(n + 1);
  int read = 0;
  for (int i = 0; i < cuts + changes; ++i) {
    size_t size = n;
    memcpy(p, file, n);
    if (i < cuts) {
      size = i < 40 ? (size_t)i : (size_t)any((uint32_t)n);
    } else {
      static const uint32_t EXTREME[] = {0, 1, 0x7F, 0xFF, 0x7FFF, 0xFFFF, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0x7FC00000, 0x7F800000, 0x7F7FFFFF, 0x00010000};
      // The parts at the front say how the rest is read.
      const uint32_t within = any(3) ? (uint32_t)(n < 6000 ? n : 6000) : (uint32_t)n;
      for (int k = 1 + (int)any(4); k > 0; --k) {
        const size_t at = any(within);
        const uint32_t v = EXTREME[any(sizeof EXTREME / sizeof *EXTREME)];
        switch (any(3)) {
          case 0: p[at] = (uint8_t)any(256); break;
          case 1: if (at + 4 <= n) memcpy(p + at, &v, 4); break;
          default:  // a number of the text becomes another
            for (size_t c = at; c < n && c < at + 400; ++c)
              if (p[c] >= '0' && p[c] <= '9') { p[c] = (uint8_t)("0123456789-e."[any(13)]); break; }
        }
      }
    }
    save(path, p, size);
    DonDress d = as == DON_FILE_PUCHI ? dress_of("good.glb", NULL, NULL, NULL, path) : as == DON_FILE_PAINT ? dress_of("good.glb", NULL, path, NULL, NULL)
               : as == DON_FILE_BACKGROUND ? dress_of("good.glb", NULL, NULL, path, NULL) : dress_of(path, NULL, NULL, NULL, NULL);
    if (i >= cuts && i - cuts < worn) {
      wear_it(&d);
      continue;
    }
    DonOutfit* o = read_outfit(&d);
    CHECK(o && o->model.nprim);  // cos/0 at least
    if (o) {
      read += as == DON_FILE_PUCHI ? o->puchi_anim || o->puchi.w : as == DON_FILE_BACKGROUND ? o->back.nprim > 0 : o->model.nprim != g_plain.nprim;
      for (int k = 0; k < 40 && !don_outfit_ready(o); ++k) {}
    }
    don_outfit_free(o);
  }
  printf("%s: %d broken ones, %d of them could still be read\n", name, cuts + changes, read);
  free(p);
}

// The Don and what it stands in; the puchichara goes by the clock.
static uint32_t picture(void) {
  uLong of = crc32(0, NULL, 0);
  if (g_mcomp[0]) of = crc32(of, (const Bytef*)g_mcomp[0], MODEL_COMP * MODEL_COMP * 4);
  if (don->back.ready) of = crc32(of, (const Bytef*)g_mcomp[DON3D_BACK], MODEL_COMP * MODEL_COMP * 4);
  return (uint32_t)of;
}
static uint32_t held(int anim, int frame) {
  don3d_place(960, 900, 1, anim);
  don3d_pose(anim, frame);
  for (int i = 0; i < 300; ++i) {  // the thread may have to come to it
    don3d_prepare();
    usleep(100);
  }
  return picture();
}
static int until_dressed(void) {
  for (int i = 0; i < 5000; ++i) {
    don3d_prepare();
    if (don3d_dressed()) return 1;
    usleep(500);
  }
  return 0;
}

// 2P's Don is 1P's seen in a glass, in every frame of its motion.
static void looks_the_other_way(void) {
  static uint8_t shape[OTPV_SCREEN_H][OTPV_SCREEN_W];
  int most = 0, least = 1 << 30;
  for (int frame = 0; frame < don3d_frames(DON_ANIM_ENTRY_LOOP); frame += 7) {
    int drawn = 0, apart = 0;
    for (int mirror = 0; mirror < 2; ++mirror) {
      don3d_place(960, 900, 1, DON_ANIM_ENTRY_LOOP);
      if (mirror) don3d_mirror();
      don3d_pose(DON_ANIM_ENTRY_LOOP, frame);
      for (int i = 0; i < 300 && !(don->shown_ready && don->shown_pose.frame == frame && don->shown_pose.mirror == mirror); ++i) don3d_prepare(), usleep(100);
      gfx_soft_clear(0);
      don3d_draw();
      for (int y = 0; y < OTPV_SCREEN_H; ++y)
        for (int x = 0; x < OTPV_SCREEN_W; ++x) {
          const int is = g_fb[y * OTPV_SCREEN_W + x][0] + g_fb[y * OTPV_SCREEN_W + x][1] + g_fb[y * OTPV_SCREEN_W + x][2] > 0.1f;
          if (!mirror) shape[y][x] = (uint8_t)is, drawn += is;
          else apart += is != shape[y][OTPV_SCREEN_W - 1 - x];
        }
    }
    if (apart > most) most = apart;
    if (drawn < least) least = drawn;
  }
  printf("2P's side: %d pixels at least, %d of them apart at most\n", least, most);
  CHECK(least > 10000 && most < least / 50);  // the outline's edge
  don3d_reset();
}

static DonDress s_wardrobe[5];
static int still_dress(const char* who, DonDress* out) {
  if (*who == 'x') return 0;
  *out = s_wardrobe[*who - '0'];
  return 1;
}

// Clothes are changed at any moment while the threads read and pose, and in the end it wears the last ones.
static void changes_clothes(void) {
  s_wardrobe[0] = dress_of(NULL, NULL, NULL, NULL, NULL);
  s_wardrobe[1] = dress_of("good.glb", NULL, NULL, NULL, "puchi.png");
  s_wardrobe[2] = dress_of("moved.glb", "good.glb", "face.png", "wall.glb", NULL);
  s_wardrobe[3] = dress_of("broken.glb", NULL, NULL, "wall.glb", NULL);
  s_wardrobe[4] = dress_of("none.glb", "none.glb", NULL, NULL, "puchi.png");
  don3d_wear(NULL);
  CHECK(until_dressed());
  uint32_t of[5];
  for (int i = 0; i < 5; ++i) {
    don3d_wear(&s_wardrobe[i]);
    CHECK(until_dressed());
    of[i] = held(DON_ANIM_NORMAL, 6);
  }
  don3d_wear(&s_wardrobe[2]);
  CHECK(until_dressed() && don3d_look_bytes() >= GFX_MODEL_PICTURE_BYTES);
  const unsigned standing = don3d_look_bytes();
  don3d_wear(&s_wardrobe[1]);
  CHECK(until_dressed() && don3d_look_bytes() > 0);
  printf("look bytes: %u with a wall, %u with a puchichara\n", standing, don3d_look_bytes());
  don3d_wear(NULL);
  CHECK(until_dressed() && don3d_look_bytes() == 0);
  CHECK(of[1] != of[0] && of[2] != of[0] && of[2] != of[1] && of[3] != of[0]);
  CHECK(of[4] == of[0]);  // a head and a body whose files are not there are the plain Don's, to the pixel
  // and in the colours that the account chose, as cos/0 is in them
  DonDress painted[2] = {s_wardrobe[0], dress_of("none.glb", "none.glb", NULL, NULL, NULL)};
  uint32_t in[2];
  for (int i = 0; i < 2; ++i) {
    static const unsigned char COLORS[3][3] = {{0x80, 0x40, 0xC0}, {0x30, 0xB0, 0x40}, {0xF0, 0xD0, 0x20}};
    memcpy(painted[i].look.color, COLORS, sizeof COLORS);
    don3d_wear(&painted[i]);
    CHECK(until_dressed());
    in[i] = held(DON_ANIM_NORMAL, 6);
  }
  CHECK(in[0] == in[1] && in[0] != of[0]);
  don3d_reset();
  double now = 2e6;
  int changes = 0;
  for (int i = 0; i < 1500; ++i) {
    if (!any(i % 300 < 150 ? 4 : 60)) {
      don3d_wear(any(4) ? &s_wardrobe[any(5)] : NULL);
      ++changes;
    }
    if (i % 200 > 100)
      for (int k = 0; k < DON3D_STILLS; ++k) don3d_still_of(k, k ? (const char*[]){"0", "1", "2", "3", "4", "x"}[any(100) ? k - 1 : any(6)] : "", still_dress);
    else if (i % 200 == 0 || i % 200 == 60) don3d_stills_over();
    now += 1000.0 / 60;
    don3d_drive(now, 150, now / 400, i / 100 & 1, i / 200 & 1, 1, i / 50 % 9, 0, 0);
    don3d_prepare();
    if (i % 5 == 0) {
      gfx_soft_clear(0);
      don3d_draw();
      for (int k = 0; k < DON3D_STILLS; ++k) don3d_still(k, 200 + 200 * (float)k, 600, 0.5f, 1);
    }
    usleep(200);
  }
  printf("%d changes of clothes, the right ones in the end\n", changes);
  for (int i = 4; i >= 0; --i) {
    don3d_wear(&s_wardrobe[(i + 2) % 5]);
    don3d_prepare();
    don3d_wear(&s_wardrobe[i]);
    CHECK(until_dressed() && held(DON_ANIM_NORMAL, 6) == of[i]);
  }
  don3d_wear(NULL);
  CHECK(until_dressed() && held(DON_ANIM_NORMAL, 6) == of[0]);
}

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  setvbuf(stdout, NULL, _IOLBF, BUFSIZ);
  s_dir = argv[1];
  if (getenv("OTPV_FUZZ")) s_times = atoi(getenv("OTPV_FUZZ"));
  skin_set_root(argv[2]);
  don3d_set_root(argv[2]);
  don3d_reset();
  don3d_read();
  CHECK(don3d_ready() && g_bones);
  if (failures) return 1;
  char path[600];
#define NAMED(name) (snprintf(path, sizeof path, "%s/%s", s_dir, name), path)
  costume(NAMED("good.glb"), 0, 1);
  costume(NAMED("moved.glb"), 0.05f, 1);
  costume(NAMED("wall.glb"), 0, 0);
  save(NAMED("broken.glb"), "glTF, it says", 13);
  Bytes picture_file = png(32, 64, OTPV_RGBA(90, 20, 200, 255), 1);
  save(NAMED("puchi.png"), picture_file.at, picture_file.n);
  free(picture_file.at);
  picture_file = png(32, 96, OTPV_RGBA(250, 200, 200, 255), 1);
  save(NAMED("face.png"), picture_file.at, picture_file.n);

  const uint32_t before = held(DON_ANIM_SABI, 11);
  reads();
  stands_in();
  changes_clothes();

  size_t n = 0;
  uint8_t* file = load(NAMED("good.glb"), &n);
  breaks("a costume", file, n, DON_FILE_MODEL, 100, 500, 20);
  breaks("a background", file, n, DON_FILE_BACKGROUND, 40, 100, 10);
  free(file);
  breaks("a makeup", picture_file.at, picture_file.n, DON_FILE_PAINT, 40, 80, 5);
  free(picture_file.at);
  snprintf(path, sizeof path, "%s/renda/common_0.otanim", argv[3]);
  file = load(path, &n);
  CHECK(file != NULL);
  if (file) breaks("a puchichara", file, n, DON_FILE_PUCHI, 80, 300, 20);
  free(file);

  // the site's own, where there are some: each can be read, and none does harm when broken
  DIR* samples = argc > 4 ? opendir(argv[4]) : NULL;
  for (const struct dirent* e; samples && (e = readdir(samples));) {
    const int as = !strncmp(e->d_name, "puchi", 5) ? DON_FILE_PUCHI : !strncmp(e->d_name, "paint", 5) ? DON_FILE_PAINT : DON_FILE_MODEL;
    snprintf(path, sizeof path, "%s/%s", argv[4], e->d_name);
    if (e->d_name[0] == '.' || !(file = load(path, &n))) continue;
    const DonDress d = as == DON_FILE_PUCHI ? dress_of(NULL, NULL, NULL, NULL, path) : as == DON_FILE_PAINT ? dress_of(NULL, NULL, path, NULL, NULL) : dress_of(path, NULL, NULL, NULL, NULL);
    DonOutfit* o = read_outfit(&d);
    CHECK(o && (as == DON_FILE_PUCHI ? o->puchi.w || o->puchi_anim : as == DON_FILE_PAINT ? o->model.nprim > 0 : o->model.prim[0].verts != g_plain.prim[0].verts));
    don_outfit_free(o);
    breaks(e->d_name, file, n, as, 10, 40, 5);
    free(file);
  }
  if (samples) closedir(samples);

  don3d_wear(NULL);
  CHECK(until_dressed() && held(DON_ANIM_SABI, 11) == before);
  looks_the_other_way();
  // the end comes while something is read
  don3d_wear(&s_wardrobe[2]);
  don3d_prepare();
  don3d_still_of(1, "2", still_dress);
  don3d_prepare();
  don3d_shutdown();
  pictures_stop();
  printf("don_outfit_test: %d checks, %d failed\n", checks, failures);
  return failures != 0;
}
