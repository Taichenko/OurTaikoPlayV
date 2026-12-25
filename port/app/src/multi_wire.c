#include "multi_wire.h"

#include "pb.h"

static const char* const COURSES[OTPV_MAX_COURSES] = {"Easy", "Normal", "Hard", "Oni", "Edit"};

int multi_course(const char* name, size_t size) {
  for (int i = 0; i < OTPV_MAX_COURSES; ++i)
    if (strlen(COURSES[i]) == size && !memcmp(COURSES[i], name, size)) return i;
  return -1;
}
const char* multi_course_name(int course) { return course >= 0 && course < OTPV_MAX_COURSES ? COURSES[course] : ""; }

// ---- writing ----

static void put_play(PbOut* o, uint32_t field, const MultiPlay* p) {
  const size_t at = pb_begin(o, field);
  pb_int(o, 1, p->score), pb_int(o, 2, p->combo), pb_int(o, 3, p->max_combo);
  pb_int(o, 4, p->good), pb_int(o, 5, p->ok), pb_int(o, 6, p->bad);
  pb_int(o, 7, p->drumroll), pb_int(o, 8, p->gauge), pb_int(o, 9, p->music_time_ms);
  pb_end(o, at);
}

size_t multi_write(const MultiSaid* said, uint8_t* out, size_t room) {
  PbOut o = {out, 0, room, 0};
  if (said->kind == MULTI_SAY_STATUS) return put_play(&o, MULTI_SAY_STATUS, &said->play), o.full ? 0 : o.size;
  const size_t at = pb_begin(&o, (uint32_t)said->kind);
  switch (said->kind) {
    case MULTI_SAY_JOIN:
      if (said->target == MULTI_JOIN_CODE) {  // there though it is empty: it says which of the three it is
        const size_t size = strlen(said->text);
        pb_varint(&o, MULTI_JOIN_CODE << 3 | 2), pb_varint(&o, size), pb_raw(&o, said->text, size);
      } else {
        pb_end(&o, pb_begin(&o, (uint32_t)said->target));
      }
      pb_int(&o, 4, said->number);
      break;
    case MULTI_SAY_PICK_SONG:
      pb_text(&o, 1, said->text), pb_text(&o, 2, said->chart), pb_text(&o, 3, multi_course_name(said->course));
      break;
    case MULTI_SAY_PICK_COURSE: pb_text(&o, 1, multi_course_name(said->course)); break;
    case MULTI_SAY_LOADED: pb_int(&o, 1, said->number), pb_text(&o, 2, said->text); break;
    case MULTI_SAY_FINISH: put_play(&o, 1, &said->play), pb_int(&o, 2, said->number); break;
    case MULTI_SAY_SET_READY: case MULTI_SAY_STAMP: pb_int(&o, 1, said->number); break;
    case MULTI_SAY_PING: pb_int(&o, 1, said->time_ms); break;
    case MULTI_SAY_KICK: pb_text(&o, 1, said->text); break;
    default: break;
  }
  pb_end(&o, at);
  return o.full ? 0 : o.size;
}

// ---- reading: a field of another type than it should have is passed over, as one that is not known ----

static void get_int(const PbField* f, int* out) { if (f->wire == 0) *out = (int32_t)(uint32_t)f->number; }
static void get_long(const PbField* f, int64_t* out) { if (f->wire == 0) *out = (int64_t)f->number; }
static void get_bool(const PbField* f, int* out) { if (f->wire == 0) *out = f->number != 0; }
static void get_course(const PbField* f, int* out) {
  if (f->wire == 2) *out = multi_course((const char*)f->bytes.at, (size_t)(f->bytes.end - f->bytes.at));
}

// How long the character is that begins here, 0 where there is none.
static size_t character(const uint8_t* s, size_t left) {
  static const uint32_t LEAST[5] = {0, 0, 0x80, 0x800, 0x10000};
  const size_t size = s[0] < 0x80 ? 1 : s[0] < 0xC2 ? 0 : s[0] < 0xE0 ? 2 : s[0] < 0xF0 ? 3 : s[0] < 0xF5 ? 4 : 0;
  if (!size || size > left) return 0;
  uint32_t code = size == 1 ? s[0] : s[0] & (0x7Fu >> size);
  for (size_t i = 1; i < size; ++i) {
    if ((s[i] & 0xC0) != 0x80) return 0;
    code = code << 6 | (s[i] & 0x3F);
  }
  return code < LEAST[size] || code > 0x10FFFF || (code >= 0xD800 && code < 0xE000) ? 0 : size;
}

// One line of whole characters, as much as there is room for; what is none is U+FFFD, as .NET reads it.
static void get_text(const PbField* f, char* out, size_t room) {
  if (f->wire != 2) return;
  size_t n = 0;
  for (const uint8_t* s = f->bytes.at; s < f->bytes.end;) {
    const size_t size = character(s, (size_t)(f->bytes.end - s));
    const void* from = size ? (const void*)s : "\xEF\xBF\xBD";
    const size_t takes = size ? size : 3;
    if (*s >= ' ' && *s != 0x7F) {
      if (n + takes >= room) break;
      memcpy(out + n, from, takes);
      n += takes;
    }
    s += size ? size : 1;
  }
  out[n] = 0;
}
#define TEXT(f, out) get_text(f, out, sizeof out)
// One that is of no use cut short.
#define ADDRESS(f, out) ((f)->bytes.end - (f)->bytes.at < (ptrdiff_t)sizeof out ? TEXT(f, out) : (void)((out)[0] = 0))

#define WITHIN(f, read) if ((f).wire == 2 && !(read)) return 0

static int read_play(PbIn in, MultiPlay* p) {
  int* const fields[] = {&p->score, &p->combo, &p->max_combo, &p->good, &p->ok, &p->bad, &p->drumroll, &p->gauge, &p->music_time_ms};
  for (PbField f; pb_next(&in, &f);)
    if (f.field <= 9) get_int(&f, fields[f.field - 1]);
  return !in.bad;
}

static int read_member(PbIn in, MultiMember* m) {
  for (PbField f; pb_next(&in, &f);) switch (f.field) {
    case 1: TEXT(&f, m->id); break;
    case 2: TEXT(&f, m->name); break;
    case 3: if (f.wire == 2) ADDRESS(&f, m->avatar); break;
    case 4: get_int(&f, &m->slot); break;
    case 5: get_bool(&f, &m->connected); break;
    case 6: get_bool(&f, &m->picked); break;
    case 7: TEXT(&f, m->picked_source); break;
    case 8: TEXT(&f, m->picked_chart); break;
    case 9: get_course(&f, &m->course); break;
    case 10: get_bool(&f, &m->ready); break;
    case 11: get_bool(&f, &m->loaded); break;
    case 12: get_bool(&f, &m->playing); break;
    case 13: get_bool(&f, &m->finished); break;
    case 14: get_bool(&f, &m->away); break;
    default: break;
  }
  return !in.bad;
}

static int read_course(PbIn in, int* course, int* level) {
  for (PbField f; pb_next(&in, &f);) {
    if (f.field == 1) get_course(&f, course);
    else if (f.field == 2) get_int(&f, level);
  }
  return !in.bad;
}

static int read_song(PbIn in, MultiTold* t) {
  MultiSong* s = &t->room.song;
  for (PbField f; pb_next(&in, &f);) switch (f.field) {
    case 1: TEXT(&f, s->source); break;
    case 2: TEXT(&f, s->chart); break;
    case 3: TEXT(&f, s->title); break;
    case 4: TEXT(&f, s->subtitle); break;
    case 5: {
      int course = -1, level = 0;
      WITHIN(f, read_course(f.bytes, &course, &level));
      if (f.wire != 2 || course < 0 || s->course_count == OTPV_MAX_COURSES) break;
      s->courses[s->course_count].course = course;
      s->courses[s->course_count++].level = level;
      break;
    }
    case 6: if (f.wire == 2) t->chart = f.bytes.at, t->chart_size = (size_t)(f.bytes.end - f.bytes.at); break;
    default: break;
  }
  return !in.bad;
}

static int read_player(PbIn in, MultiPlayer* p) {
  for (PbField f; pb_next(&in, &f);) switch (f.field) {
    case 1: TEXT(&f, p->id); break;
    case 2: TEXT(&f, p->name); break;
    case 3: get_course(&f, &p->course); break;
    case 4: get_int(&f, &p->level); break;
    case 5: WITHIN(f, read_play(f.bytes, &p->play)); break;
    case 6: get_int(&f, &p->rank); break;
    case 7: get_int(&f, &p->award); break;
    case 8: get_bool(&f, &p->cleared); break;
    case 9: get_bool(&f, &p->disconnected); break;
    case 10: get_bool(&f, &p->full_combo); break;
    case 11: get_bool(&f, &p->all_good); break;
    case 12: get_int(&f, &p->slot); break;
    case 13: if (f.wire == 2) ADDRESS(&f, p->avatar); break;
    default: break;
  }
  return !in.bad;
}

static int read_result(PbIn in, MultiResult* r) {
  for (PbField f; pb_next(&in, &f);) switch (f.field) {
    case 1: get_int(&f, &r->round); break;
    case 2: get_long(&f, &r->team_score); break;
    case 3: {
      MultiPlayer over, *p = r->player_count < MULTI_MEMBERS ? &r->players[r->player_count] : &over;
      if (f.wire != 2) break;
      memset(p, 0, sizeof *p);
      p->course = -1;
      if (!read_player(f.bytes, p)) return 0;
      if (p != &over) ++r->player_count;
      break;
    }
    case 4: TEXT(&f, r->source); break;
    case 5: TEXT(&f, r->chart); break;
    case 6: TEXT(&f, r->title); break;
    default: break;
  }
  return !in.bad;
}

static int read_room(PbIn in, MultiTold* t) {
  MultiRoom* r = &t->room;
  for (PbField f; pb_next(&in, &f);) switch (f.field) {
    case 1: TEXT(&f, r->code); break;
    case 2: get_bool(&f, &r->is_public); break;
    case 3: get_int(&f, &r->phase); break;
    case 4: get_long(&f, &r->deadline_ms); break;
    case 5: get_long(&f, &r->server_ms); break;
    case 6: TEXT(&f, r->host); break;
    case 7: {
      MultiMember over, *m = r->member_count < MULTI_MEMBERS ? &r->members[r->member_count] : &over;
      if (f.wire != 2) break;
      memset(m, 0, sizeof *m);
      m->course = -1;
      if (!read_member(f.bytes, m)) return 0;
      if (m != &over) ++r->member_count;
      break;
    }
    case 8: get_int(&f, &r->max_members); break;
    case 9: get_int(&f, &r->round); break;
    case 10: WITHIN(f, read_song(f.bytes, t)); r->has_song |= f.wire == 2; break;
    case 11: TEXT(&f, r->picked_by); break;
    case 12: WITHIN(f, read_result(f.bytes, &t->result)); t->has_result |= f.wire == 2; break;
    case 13: get_int(&f, &r->min_players); break;
    default: break;
  }
  return !in.bad;
}

static int read_statuses(PbIn in, MultiTold* t) {
  for (PbField f; pb_next(&in, &f);) {
    if (f.field != 1 || f.wire != 2) continue;
    MultiStatus over, *s = t->status_count < MULTI_MEMBERS ? &t->statuses[t->status_count] : &over;
    memset(s, 0, sizeof *s);
    PbIn one = f.bytes;
    for (PbField m; pb_next(&one, &m);) switch (m.field) {
      case 1: TEXT(&m, s->id); break;
      case 2: WITHIN(m, read_play(m.bytes, &s->play)); break;
      case 3: get_bool(&m, &s->connected); break;
      case 4: get_bool(&m, &s->finished); break;
      default: break;
    }
    if (one.bad) return 0;
    if (s != &over) ++t->status_count;
  }
  return !in.bad;
}

// Welcome, StartPlay, StampSent, Notice, Closed: a text and a number, by the kind.
static int read_small(PbIn in, MultiTold* t) {
  for (PbField f; pb_next(&in, &f);) {
    if (t->kind == MULTI_TOLD_START_PLAY) { if (f.field == 1) get_int(&f, &t->number); continue; }
    if (f.field == 1) TEXT(&f, t->text);
    else if (f.field == 2 && t->kind == MULTI_TOLD_STAMP) get_int(&f, &t->number);
    else if (f.field == 2 && t->kind != MULTI_TOLD_WELCOME) TEXT(&f, t->message);
    else if (f.field == 3 && t->kind == MULTI_TOLD_WELCOME) get_int(&f, &t->number);
  }
  return !in.bad;
}

int multi_read(const void* message, size_t size, MultiTold* out) {
  PbIn in = pb_in(message, size);
  memset(out, 0, sizeof *out);
  for (PbField f; pb_next(&in, &f);) {
    if (f.wire != 2 || f.field > MULTI_TOLD_CLOSED) continue;
    // The last of the kinds is the one meant; the same twice is one in two parts.
    if (out->kind != (int)f.field) memset(out, 0, sizeof *out), out->kind = (int)f.field;
    if (f.field == MULTI_TOLD_PONG) continue;
    if (!(f.field == MULTI_TOLD_ROOM ? read_room(f.bytes, out) : f.field == MULTI_TOLD_STATUSES ? read_statuses(f.bytes, out) : read_small(f.bytes, out))) return 0;
  }
  return !in.bad;
}
