// マルチ演奏's messages (multi_wire.c) against bytes made by Google's own protobuf from upstream's descriptor
// (multi_vectors.h, by multi_wire_check.py), and against broken ones.
//   multi_wire_test         the checks
//   multi_wire_test talk    for multi_wire_check.py: writes what it is told to, prints what it reads
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/multi_wire.h"
#include "../src/room_wire.h"
#include "multi_vectors.h"

static int checks, failures;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } } while (0)

static char g_text[1 << 16];
static size_t g_size;
#define SAY(...) (g_size += (size_t)snprintf(g_text + g_size, sizeof g_text - g_size, __VA_ARGS__))

static void print_play(const MultiPlay* p) {
  SAY(" %d,%d,%d,%d,%d,%d,%d,%d,%d", p->score, p->combo, p->max_combo, p->good, p->ok, p->bad, p->drumroll, p->gauge, p->music_time_ms);
}

// Every field that is kept of a message, in one line.
static const char* print(const MultiTold* t) {
  g_size = 0;
  SAY("%d", t->kind);
  if (t->kind == MULTI_TOLD_ROOM) {
    const MultiRoom* r = &t->room;
    SAY(" [%s] %d %d %" PRId64 " %" PRId64 " [%s] %d %d %d", r->code, r->is_public, r->phase, r->deadline_ms, r->server_ms, r->host, r->max_members, r->round, r->min_players);
    for (int i = 0; i < r->member_count; ++i) {
      const MultiMember* m = &r->members[i];
      SAY(" M[%s][%s][%s] %d %d %d [%s][%s] %d %d %d %d %d %d", m->id, m->name, m->avatar, m->slot, m->connected, m->picked, m->picked_source, m->picked_chart,
          m->course, m->ready, m->loaded, m->playing, m->finished, m->away);
    }
    if (r->has_song) {
      SAY(" S[%s][%s][%s][%s]", r->song.source, r->song.chart, r->song.title, r->song.subtitle);
      for (int i = 0; i < r->song.course_count; ++i) SAY(" %d:%d", r->song.courses[i].course, r->song.courses[i].level);
      SAY(" (%.*s)", (int)t->chart_size, t->chart ? (const char*)t->chart : "");
    }
    SAY(" [%s]", r->picked_by);
    if (t->has_result) {
      const MultiResult* e = &t->result;
      SAY(" R%d %" PRId64 " [%s][%s][%s]", e->round, e->team_score, e->source, e->chart, e->title);
      for (int i = 0; i < e->player_count; ++i) {
        const MultiPlayer* p = &e->players[i];
        SAY(" P[%s][%s][%s] %d %d", p->id, p->name, p->avatar, p->course, p->level);
        print_play(&p->play);
        SAY(" %d %d %d %d %d %d %d", p->rank, p->award, p->cleared, p->disconnected, p->full_combo, p->all_good, p->slot);
      }
    }
  } else if (t->kind == MULTI_TOLD_STATUSES) {
    for (int i = 0; i < t->status_count; ++i) {
      SAY(" T[%s]", t->statuses[i].id);
      print_play(&t->statuses[i].play);
      SAY(" %d %d", t->statuses[i].connected, t->statuses[i].finished);
    }
  } else {
    SAY(" [%s] %d [%s]", t->text, t->number, t->message);
  }
  return g_text;
}

static size_t unhex(const char* s, uint8_t* out) {
  size_t n = 0;
  for (unsigned v; sscanf(s, "%2x", &v) == 1; s += 2) out[n++] = (uint8_t)v;
  return n;
}

static MultiTold g_told;

static int talk(void) {
  static char line[1 << 20];
  static uint8_t bytes[1 << 19];
  while (fgets(line, sizeof line, stdin)) {
    line[strcspn(line, "\n")] = 0;
    if (line[0] == 'R') {
      puts(multi_read(bytes, unhex(line + 1, bytes), &g_told) ? print(&g_told) : "broken");
    } else {
      MultiSaid s = {0};
      MultiPlay* p = &s.play;
      int at = 0;
      sscanf(line + 1, "%d %d %d %d %" SCNd64 " %d %d %d %d %d %d %d %d %d%n", &s.kind, &s.target, &s.number, &s.course, &s.time_ms, &p->score, &p->combo, &p->max_combo,
             &p->good, &p->ok, &p->bad, &p->drumroll, &p->gauge, &p->music_time_ms, &at);
      sscanf(line + 1 + at, " [%39[^]]", s.text);
      const char* chart = strchr(line, '|');
      if (chart) snprintf(s.chart, sizeof s.chart, "%s", chart + 1);
      const size_t n = multi_write(&s, bytes, MULTI_SAID_MOST);
      for (size_t i = 0; i < n; ++i) printf("%02x", bytes[i]);
      puts("");
    }
    fflush(stdout);
  }
  return 0;
}

static int read_hex(const char* hex) {
  static uint8_t bytes[4096];
  return multi_read(bytes, unhex(hex, bytes), &g_told);
}

int main(int argc, char** argv) {
  if (argc > 1 && !strcmp(argv[1], "talk")) return talk();
  static uint8_t bytes[4096];

  for (size_t i = 0; i < sizeof SAID / sizeof *SAID; ++i) {
    char hex[2 * MULTI_SAID_MOST + 1] = "";
    const size_t n = multi_write(&SAID[i].said, bytes, MULTI_SAID_MOST);
    for (size_t k = 0; k < n; ++k) snprintf(hex + 2 * k, 3, "%02x", bytes[k]);
    ++checks;
    if (strcmp(hex, SAID[i].hex)) ++failures, printf("said %zu: %s, not %s\n", i, hex, SAID[i].hex);
    for (size_t room = 0; room < n; ++room) CHECK(multi_write(&SAID[i].said, bytes, room) == 0);
  }
  for (size_t i = 0; i < sizeof TOLD / sizeof *TOLD; ++i) {
    ++checks;
    if (!read_hex(TOLD[i].hex) || strcmp(print(&g_told), TOLD[i].text)) ++failures, printf("told %zu:\n  %s\nnot\n  %s\n", i, g_text, TOLD[i].text);
    // Cut anywhere and with any byte another: read or refused, and nothing beyond its end looked at.
    const size_t n = unhex(TOLD[i].hex, bytes);
    for (size_t cut = 0; cut < n; ++cut) {
      uint8_t* part = malloc(cut + 1);  // AddressSanitizer watches its end
      memcpy(part + 1, bytes, cut);
      multi_read(part + 1, cut, &g_told);
      free(part);
      uint8_t* whole = malloc(n);
      for (int with = 0; with < 256; with += 17) {
        memcpy(whole, bytes, n);
        whole[cut] ^= (uint8_t)with;
        if (multi_read(whole, n, &g_told)) print(&g_told);
      }
      free(whole);
    }
  }

  CHECK(multi_read(NULL, 0, &g_told) && g_told.kind == 0);
  CHECK(!read_hex("00"));            // field 0
  CHECK(!read_hex("12"));            // no length
  CHECK(!read_hex("1205"));          // longer than there is
  CHECK(!read_hex("12021005ff"));    // an end that is no field
  CHECK(!read_hex("1a0b08ffffffffffffffffffff01"));  // a number without an end
  CHECK(read_hex("4a020801") && g_told.kind == 0);   // a kind of a later server
  CHECK(read_hex("1a0208071a020809") && g_told.kind == MULTI_TOLD_START_PLAY && g_told.number == 9);
  CHECK(read_hex("1a0208073a0403414243") == 0);
  CHECK(read_hex("0a020a001a020807") && g_told.kind == MULTI_TOLD_START_PLAY && g_told.number == 7);  // two kinds: the last
  CHECK(read_hex("1a030a0141") && g_told.number == 0);  // a round that is a text: passed over
  // A text of bytes that are no UTF-8, with a line's end in it.
  CHECK(read_hex("3a090a0741ff0ac3e38142") && !strcmp(g_told.text, "A\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD" "B"));
  CHECK(room_course("Oni", 3) == 3 && room_course("Edit", 4) == 4 && room_course("Tower", 5) == -1 && room_course("", 0) == -1);
  CHECK(!strcmp(room_course_name(0), "Easy") && !strcmp(room_course_name(-1), "") && !strcmp(room_course_name(5), ""));

  // More members than are kept, the last of them broken.
  size_t n = 0;
  uint8_t many[256];
  for (int i = 0; i < 12; ++i) n += (size_t)snprintf((char*)many + n, sizeof many - n, "\x3a\x03\x0a\x01%c", 'a' + i);
  bytes[0] = 0x12, bytes[1] = (uint8_t)n;
  memcpy(bytes + 2, many, n);
  CHECK(multi_read(bytes, n + 2, &g_told) && g_told.room.member_count == MULTI_MEMBERS && !strcmp(g_told.room.members[MULTI_MEMBERS - 1].id, "h"));
  bytes[2 + n - 2] = 9;
  CHECK(!multi_read(bytes, n + 2, &g_told));

  // Names and addresses that are too long: whole characters, and no address at all.
  n = 0;
  uint8_t member[1024];
  member[n++] = 0x12, member[n++] = 0x96, member[n++] = 0x01;  // 150 bytes
  for (int i = 0; i < 50; ++i) memcpy(member + n, "\xE3\x81\x82", 3), n += 3;
  member[n++] = 0x1a, member[n++] = 0xac, member[n++] = 0x02;  // 300
  memset(member + n, 'x', 300), n += 300;
  size_t at = 0;
  bytes[at++] = 0x12, bytes[at++] = (uint8_t)((n + 3) | 128), bytes[at++] = (uint8_t)((n + 3) >> 7);
  bytes[at++] = 0x3a, bytes[at++] = (uint8_t)(n | 128), bytes[at++] = (uint8_t)(n >> 7);
  memcpy(bytes + at, member, n);
  CHECK(multi_read(bytes, at + n, &g_told) && strlen(g_told.room.members[0].name) == 93 && !g_told.room.members[0].avatar[0]);

  printf("%d checks, %d failures\n", checks, failures);
  return failures != 0;
}
