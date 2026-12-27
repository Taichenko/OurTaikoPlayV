// Remote two-player play's messages (remote_wire.c) against bytes made by Google's own protobuf from upstream's
// descriptor (remote_vectors.h, by remote_wire_check.py), and against broken ones.
//   remote_wire_test         the checks
//   remote_wire_test talk    for remote_wire_check.py: writes what it is told to, prints what it reads
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/remote_wire.h"
#include "remote_vectors.h"

static int checks, failures;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } } while (0)

static char g_text[1 << 16];
static size_t g_size;
#define SAY(...) (g_size += (size_t)snprintf(g_text + g_size, sizeof g_text - g_size, __VA_ARGS__))

static uint64_t bits_of(double v) { uint64_t bits; memcpy(&bits, &v, 8); return bits; }
static void print_setup(const RemoteSetup* s) {
  SAY(" (%d,%d,%" PRId64 ",%s,%d,%d,%d,%d,%d)", s->course, s->side, s->block, s->hash, s->level, s->speed, s->inverse, s->display, s->random);
}

// Every field that is kept of a message, in one line.
static const char* print(const RemoteTold* t) {
  g_size = 0;
  SAY("%d", t->kind);
  if (t->kind == REMOTE_TOLD_WELCOME) SAY(" [%s] %d [%s] %" PRIu32 " %d", t->text, t->seat, t->token, t->number, t->reconnect_ms);
  if (t->kind == REMOTE_TOLD_ROOM) {
    const RemoteRoom* r = &t->room;
    SAY(" [%s] %d %d %" PRId64 " %" PRId64 " %d [%s] %d %" PRIu32, r->code, r->phase, r->round, r->deadline_ms, r->server_ms, r->chooser, r->match, r->completed, r->stage_seed);
    for (int i = 0; i < r->member_count; ++i) {
      const RemoteMember* m = &r->members[i];
      static int flipped[1024];
      SAY(" M%d[%s][%s][%s] %d %d %d %d %d %d %d", m->seat, m->id, m->name, m->avatar, m->connected, m->ready, m->prepared, m->loaded, m->finished, m->left_play, m->again);
      if (m->has_setup) print_setup(&m->setup);
      const int count = remote_flipped(t->members[i], flipped, 1024);
      SAY(" {");
      for (int k = 0; k < count && k < 1024; ++k) SAY("%s%d", k ? "," : "", flipped[k]);
      SAY("}");
    }
    if (r->has_song) SAY(" S[%s][%s][%s][%s] %.*s", r->song.source, r->song.chart, r->song.title, r->song.subtitle, (int)(t->chart.end - t->chart.at), t->chart.at ? (const char*)t->chart.at : "");
  }
  if (t->kind == REMOTE_TOLD_START_PLAY) SAY(" %d [%s] %016" PRIx64, t->round, t->match, bits_of(t->ms));
  if (t->kind == REMOTE_TOLD_INPUTS) {
    SAY(" [%s] %" PRIu32 " %016" PRIx64 " {", t->match, t->number, bits_of(t->ms));
    for (int i = 0; i < t->time_count && i < t->type_count && i < REMOTE_BATCH_INPUTS; ++i) SAY("%s%016" PRIx64 ":%d", i ? "," : "", bits_of(t->times_ms[i]), t->types[i]);
    SAY("}");
  }
  if (t->kind == REMOTE_TOLD_INPUT_ACK) SAY(" [%s] %" PRIu32, t->match, t->number);
  if (t->kind == REMOTE_TOLD_PARTNER_FINISH) {
    const RemoteStats* s = &t->stats;
    SAY(" [%s] %" PRIu32 " %016" PRIx64 " (%d,%d,%d,%d,%d,%d,%d,%d,%d,%016" PRIx64 ",%d,%d)", t->match, t->number, bits_of(t->ms), s->score, s->good, s->ok, s->bad, s->max_combo, s->rolls,
        s->ad_lib_good, s->ad_lib_ok, s->mines, bits_of(s->gauge), s->cleared, s->crown);
  }
  if (t->kind == REMOTE_TOLD_FINISH_ACK) SAY(" [%s]", t->match);
  if (t->kind == REMOTE_TOLD_CLOCK) SAY(" %" PRIu32 " %016" PRIx64, t->number, bits_of(t->ms));
  if (t->kind == REMOTE_TOLD_NOTICE) SAY(" [%s] %d [%s]", t->text, t->seat, t->message);
  if (t->kind == REMOTE_TOLD_CLOSED) SAY(" [%s] [%s]", t->text, t->message);
  return g_text;
}

static size_t unhex(const char* s, uint8_t* out) {
  size_t n = 0;
  for (unsigned v; sscanf(s, "%2x", &v) == 1; s += 2) out[n++] = (uint8_t)v;
  return n;
}

// ---- what is to be said, as remote_wire_check.py puts it ----

static char* g_at;
static char* next(char until) {  // of a list's parts, the next
  char* from = g_at;
  char* end = strchr(from, until);
  if (end) *end = 0, g_at = end + 1;
  else g_at = from + strlen(from);
  return from;
}
static int whole(char until) { return (int)strtoll(next(until), NULL, 10); }
static double real(char until) { const uint64_t bits = strtoull(next(until), NULL, 16); double v; memcpy(&v, &bits, 8); return v; }
#define WORD(out) snprintf(out, sizeof out, "%s", next('|'))

static RemoteSaid asked(char* line) {
  static int flipped[1024];
  static OnlineInput inputs[1024];
  RemoteSaid s = {0};
  g_at = line + 1;
  s.kind = whole('|'), s.round = whole('|'), s.target = whole('|'), s.protocol = whole('|'), s.ok = whole('|'), s.lead_ms = whole('|');
  s.number = (uint32_t)strtoul(next('|'), NULL, 10), s.ms = real('|');
  WORD(s.text), WORD(s.match), WORD(s.hash[0]), WORD(s.hash[1]);
  s.setup.course = whole(','), s.setup.side = whole(','), s.setup.block = strtoll(next(','), NULL, 10);
  snprintf(s.setup.hash, sizeof s.setup.hash, "%s", next(','));
  s.setup.level = whole(','), s.setup.speed = whole(','), s.setup.inverse = whole(','), s.setup.display = whole(','), s.setup.random = whole('|');
  RemoteStats* t = &s.stats;
  int* const numbers[] = {&t->score, &t->good, &t->ok, &t->bad, &t->max_combo, &t->rolls, &t->ad_lib_good, &t->ad_lib_ok, &t->mines};
  for (int i = 0; i < 9; ++i) *numbers[i] = whole(',');
  t->gauge = real(','), t->cleared = whole(','), t->crown = whole('|');
  for (; *g_at; ++s.count) {
    if (s.kind == REMOTE_SAY_INPUTS) inputs[s.count].ms = real(':'), inputs[s.count].type = whole(',');
    else flipped[s.count] = whole(',');
  }
  s.flipped = flipped, s.inputs = inputs;
  return s;
}

static RemoteTold g_told;

static int talk(void) {
  static char line[1 << 20];
  static uint8_t bytes[1 << 19];
  while (fgets(line, sizeof line, stdin)) {
    line[strcspn(line, "\n")] = 0;
    if (line[0] == 'R') {
      puts(remote_read(bytes, unhex(line + 1, bytes), &g_told) ? print(&g_told) : "broken");
    } else {
      const RemoteSaid s = asked(line);
      const size_t n = remote_write(&s, bytes, remote_said_most(&s));
      for (size_t i = 0; i < n; ++i) printf("%02x", bytes[i]);
      puts("");
    }
    fflush(stdout);
  }
  return 0;
}

static int read_hex(const char* hex) {
  static uint8_t bytes[4096];
  return remote_read(bytes, unhex(hex, bytes), &g_told);
}

int main(int argc, char** argv) {
  if (argc > 1 && !strcmp(argv[1], "talk")) return talk();
  static uint8_t bytes[4096];

  for (size_t i = 0; i < sizeof SAID / sizeof *SAID; ++i) {
    static char hex[8192], line[8192];
    snprintf(line, sizeof line, "%s", SAID[i].ask);
    const RemoteSaid said = asked(line);
    const size_t n = remote_write(&said, bytes, remote_said_most(&said));
    hex[0] = 0;
    for (size_t k = 0; k < n; ++k) snprintf(hex + 2 * k, 3, "%02x", bytes[k]);
    ++checks;
    if (strcmp(hex, SAID[i].hex)) ++failures, printf("said %zu: %s, not %s\n", i, hex, SAID[i].hex);
    for (size_t room = 0; room < n; ++room) CHECK(remote_write(&said, bytes, room) == 0);
  }
  for (size_t i = 0; i < sizeof TOLD / sizeof *TOLD; ++i) {
    ++checks;
    if (!read_hex(TOLD[i].hex) || strcmp(print(&g_told), TOLD[i].text)) ++failures, printf("told %zu:\n  %s\nnot\n  %s\n", i, g_text, TOLD[i].text);
    // Cut anywhere and with any byte another: read or refused, and nothing beyond its end looked at.
    const size_t n = unhex(TOLD[i].hex, bytes);
    for (size_t cut = 0; cut < n; ++cut) {
      uint8_t* part = malloc(cut + 1);  // AddressSanitizer watches its end
      memcpy(part + 1, bytes, cut);
      if (remote_read(part + 1, cut, &g_told)) print(&g_told);
      free(part);
      uint8_t* whole_one = malloc(n);
      for (int with = 0; with < 256; with += 17) {
        memcpy(whole_one, bytes, n);
        whole_one[cut] ^= (uint8_t)with;
        if (remote_read(whole_one, n, &g_told)) print(&g_told);
      }
      free(whole_one);
    }
  }

  CHECK(remote_read(NULL, 0, &g_told) && g_told.kind == 0);
  CHECK(!read_hex("00") && !read_hex("12") && !read_hex("1205") && !read_hex("12021005ff"));
  CHECK(read_hex("5a020801") && g_told.kind == 0);  // a kind of a later server
  CHECK(read_hex("0a020a001a020807") && g_told.kind == REMOTE_TOLD_START_PLAY && g_told.round == 7);  // two kinds: the last
  CHECK(read_hex("1a030a0141") && g_told.round == 0);  // a round that is a text: passed over
  // A batch whose times come each in a field of its own, and a last one packed.
  CHECK(read_hex("22" "21" "19000000000000f03f" "190000000000000040" "1a080000000000000840" "2203000102") && g_told.time_count == 3 && g_told.type_count == 3 && g_told.times_ms[0] == 1 &&
        g_told.times_ms[1] == 2 && g_told.times_ms[2] == 3 && g_told.types[2] == 2);
  CHECK(!read_hex("22091a07000000000000f0"));  // no whole number of them
  // Notes turned over, packed and not; and a number that never ends.
  CHECK(read_hex("120a3a084a04010280024805") && remote_flipped(g_told.members[0], NULL, 0) == 4);
  int some[4];
  CHECK(remote_flipped(g_told.members[0], some, 2) == 4 && some[0] == 1 && some[1] == 2);
  CHECK(remote_flipped(g_told.members[0], some, 4) == 4 && some[2] == 256 && some[3] == 5);
  CHECK(!read_hex("12063a044a020180"));
  // A third member is none of the two.
  CHECK(read_hex("120f3a031201613a031201623a03120163") && g_told.room.member_count == 2 && !strcmp(g_told.room.members[1].id, "b"));

  // More strikes than a batch may have: counted, and not kept.
  static uint8_t many[8192];
  PbOut o = {many, 0, sizeof many, 0};
  const size_t at = pb_begin(&o, REMOTE_TOLD_INPUTS);
  pb_varint(&o, 3 << 3 | 2), pb_varint(&o, 300 * 8);
  for (int i = 0; i < 300; ++i) pb_fixed(&o, i);
  static const uint8_t types[300];
  pb_bytes(&o, 4, types, 300);
  pb_end(&o, at);
  CHECK(!o.full && remote_read(many, o.size, &g_told) && g_told.time_count == 300 && g_told.type_count == 300 && g_told.times_ms[255] == 255);

  // A token that is too long is none.
  o = (PbOut){many, 0, sizeof many, 0};
  const size_t welcome = pb_begin(&o, REMOTE_TOLD_WELCOME);
  char token[REMOTE_TOKEN + 1];
  memset(token, 'x', sizeof token), token[REMOTE_TOKEN] = 0;
  pb_text(&o, 3, token);
  pb_end(&o, welcome);
  CHECK(remote_read(many, o.size, &g_told) && !g_told.token[0]);

  printf("%d checks, %d failures\n", checks, failures);
  return failures != 0;
}
