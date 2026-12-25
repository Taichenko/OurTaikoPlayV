#include "remote_wire.h"

#include "room_wire.h"

static const char* const SIDES[] = {"single", "p1", "p2"};

// ---- writing ----

static size_t varint_size(uint64_t v) {
  size_t n = 1;
  while (v >>= 7) ++n;
  return n;
}

static void put_setup(PbOut* o, uint32_t field, const RemoteSetup* s) {
  const size_t at = pb_begin(o, field);
  pb_text(o, 1, room_course_name(s->course)), pb_text(o, 2, s->side >= 0 && s->side < 3 ? SIDES[s->side] : "");
  pb_int(o, 3, s->block), pb_text(o, 4, s->hash), pb_int(o, 5, s->level);
  pb_int(o, 6, s->speed), pb_int(o, 7, s->inverse), pb_int(o, 8, s->display), pb_int(o, 9, s->random);
  pb_end(o, at);
}

static void put_stats(PbOut* o, uint32_t field, const RemoteStats* s) {
  const size_t at = pb_begin(o, field);
  const int numbers[] = {s->score, s->good, s->ok, s->bad, s->max_combo, s->rolls, s->ad_lib_good, s->ad_lib_ok, s->mines};
  for (uint32_t i = 0; i < 9; ++i) pb_int(o, i + 1, numbers[i]);
  pb_double(o, 10, s->gauge), pb_int(o, 11, s->cleared), pb_int(o, 12, s->crown);
  pb_end(o, at);
}

// A text that says which of several things is meant: there though it is empty.
static void put_present(PbOut* o, uint32_t field, const char* s) {
  const size_t size = strlen(s);
  pb_varint(o, field << 3 | 2), pb_varint(o, size), pb_raw(o, s, size);
}

static void put_join(PbOut* o, const RemoteSaid* said) {
  if (said->target == REMOTE_JOIN_CODE) {
    put_present(o, REMOTE_JOIN_CODE, said->text);
  } else if (said->target != REMOTE_JOIN_SEAT) {
    const size_t at = pb_begin(o, (uint32_t)said->target);
    if (said->target == REMOTE_JOIN_RESUME) pb_text(o, 1, said->text), pb_text(o, 2, said->match), pb_int(o, 3, said->number);
    pb_end(o, at);
  }
  pb_int(o, 5, said->protocol), pb_int(o, 6, REMOTE_RULES);
  if (said->target == REMOTE_JOIN_SEAT) put_present(o, REMOTE_JOIN_SEAT, said->text);
}

static void put_flipped(PbOut* o, uint32_t field, const int* flipped, int count) {
  size_t size = 0;
  for (int i = 0; i < count; ++i) size += varint_size((uint64_t)(int64_t)flipped[i]);
  if (!count) return;
  pb_varint(o, field << 3 | 2), pb_varint(o, size);
  for (int i = 0; i < count; ++i) pb_varint(o, (uint64_t)(int64_t)flipped[i]);
}

size_t remote_said_most(const RemoteSaid* said) {
  return 1024 + (size_t)said->count * (said->kind == REMOTE_SAY_PREPARED ? 10 : said->kind == REMOTE_SAY_INPUTS ? 9 : 0);
}

size_t remote_write(const RemoteSaid* said, uint8_t* out, size_t room) {
  PbOut o = {out, 0, room, 0};
  const size_t at = pb_begin(&o, (uint32_t)said->kind);
  switch (said->kind) {
    case REMOTE_SAY_JOIN: put_join(&o, said); break;
    case REMOTE_SAY_PICK_SONG: pb_int(&o, 1, said->round), pb_text(&o, 2, said->text), pb_text(&o, 3, said->match); break;
    case REMOTE_SAY_UNPICK_SONG: pb_int(&o, 1, said->round); break;
    case REMOTE_SAY_SET_SETUP: pb_int(&o, 1, said->round), put_setup(&o, 2, &said->setup), pb_int(&o, 3, said->ok); break;
    case REMOTE_SAY_PREPARED:
      pb_int(&o, 1, said->round), pb_int(&o, 2, said->ok), pb_text(&o, 3, said->text), pb_text(&o, 4, said->hash[0]);
      put_flipped(&o, 5, said->flipped, said->count);
      break;
    case REMOTE_SAY_LOADED:
      pb_int(&o, 1, said->round), pb_int(&o, 2, said->ok), pb_text(&o, 3, said->text);
      pb_text(&o, 4, said->hash[0]), pb_text(&o, 5, said->hash[1]), pb_int(&o, 6, said->lead_ms);
      break;
    case REMOTE_SAY_START_ANSWER: pb_int(&o, 1, said->round), pb_text(&o, 2, said->match), pb_int(&o, 3, said->ok); break;
    case REMOTE_SAY_INPUTS:
      pb_text(&o, 1, said->match), pb_int(&o, 2, said->number);
      if (said->count) {
        pb_varint(&o, 3 << 3 | 2), pb_varint(&o, (uint64_t)said->count * 8);
        for (int i = 0; i < said->count; ++i) pb_fixed(&o, said->inputs[i].ms);
        pb_varint(&o, 4 << 3 | 2), pb_varint(&o, (uint64_t)said->count);
        for (int i = 0; i < said->count; ++i) pb_raw(&o, &(uint8_t){(uint8_t)said->inputs[i].type}, 1);
      }
      pb_double(&o, 5, said->ms);
      break;
    case REMOTE_SAY_FINISH: pb_text(&o, 1, said->match), pb_int(&o, 2, said->number), pb_double(&o, 3, said->ms), put_stats(&o, 4, &said->stats); break;
    case REMOTE_SAY_ABANDON: pb_text(&o, 1, said->match); break;
    case REMOTE_SAY_AGAIN: pb_int(&o, 1, said->round), pb_int(&o, 2, said->ok); break;
    case REMOTE_SAY_CLOCK: pb_int(&o, 1, said->number); break;
    default: break;
  }
  pb_end(&o, at);
  return o.full ? 0 : o.size;
}

// ---- reading ----

static void get_number(const PbField* f, uint32_t* out) { if (f->wire == 0) *out = (uint32_t)f->number; }
static void get_double(const PbField* f, double* out) { if (f->wire == 1) *out = pb_as_double(f->number); }
static void get_seat(const PbField* f, int* out) { if (f->wire == 0) *out = f->number == 2; }  // RemoteSession.SeatIndex
static void get_side(const PbField* f, int* out) {
  if (f->wire != 2) return;
  *out = -1;
  for (int i = 0; i < 3; ++i)
    if ((size_t)(f->bytes.end - f->bytes.at) == strlen(SIDES[i]) && !memcmp(f->bytes.at, SIDES[i], strlen(SIDES[i]))) *out = i;
}

static int read_setup(PbIn in, RemoteSetup* s) {
  for (PbField f; pb_next(&in, &f);) switch (f.field) {
    case 1: get_course(&f, &s->course); break;
    case 2: get_side(&f, &s->side); break;
    case 3: get_long(&f, &s->block); break;
    case 4: TEXT(&f, s->hash); break;
    case 5: get_int(&f, &s->level); break;
    case 6: get_int(&f, &s->speed); break;
    case 7: get_bool(&f, &s->inverse); break;
    case 8: get_bool(&f, &s->display); break;
    case 9: get_int(&f, &s->random); break;
    default: break;
  }
  return !in.bad;
}

static int read_stats(PbIn in, RemoteStats* s) {
  int* const numbers[] = {&s->score, &s->good, &s->ok, &s->bad, &s->max_combo, &s->rolls, &s->ad_lib_good, &s->ad_lib_ok, &s->mines};
  for (PbField f; pb_next(&in, &f);) {
    if (f.field <= 9) get_int(&f, numbers[f.field - 1]);
    else if (f.field == 10) get_double(&f, &s->gauge);
    else if (f.field == 11) get_bool(&f, &s->cleared);
    else if (f.field == 12) get_int(&f, &s->crown);
  }
  return !in.bad;
}

// Repeated numbers come packed in one field, or each in a field of its own, and both may be mixed.
int remote_flipped(PbIn in, int* out, int most) {
  int count = 0;
  for (PbField f; pb_next(&in, &f);) {
    if (f.field != 9 || (f.wire != 0 && f.wire != 2)) continue;
    if (f.wire == 0) {
      if (count < most) out[count] = (int32_t)(uint32_t)f.number;
      ++count;
    }
    while (f.wire == 2 && f.bytes.at < f.bytes.end) {
      const uint64_t v = pb_get(&f.bytes);
      if (count < most) out[count] = (int32_t)(uint32_t)v;
      ++count;
    }
  }
  return count;
}

static int read_member(PbIn in, RemoteMember* m) {
  for (PbField f; pb_next(&in, &f);) switch (f.field) {
    case 1: get_seat(&f, &m->seat); break;
    case 2: TEXT(&f, m->id); break;
    case 3: TEXT(&f, m->name); break;
    case 4: if (f.wire == 2) ADDRESS(&f, m->avatar); break;
    case 5: get_bool(&f, &m->connected); break;
    case 6:
      if (f.wire == 2 && !m->has_setup) m->setup.course = m->setup.side = -1, m->has_setup = 1;
      WITHIN(f, read_setup(f.bytes, &m->setup));
      break;
    case 7: get_bool(&f, &m->ready); break;
    case 8: get_bool(&f, &m->prepared); break;
    case 9:
      while (f.wire == 2 && f.bytes.at < f.bytes.end && !f.bytes.bad) pb_get(&f.bytes);
      if (f.wire == 2 && f.bytes.bad) return 0;
      break;
    case 10: get_bool(&f, &m->loaded); break;
    case 11: get_bool(&f, &m->finished); break;
    case 12: get_bool(&f, &m->left_play); break;
    case 13: get_bool(&f, &m->again); break;
    default: break;
  }
  return !in.bad;
}

static int read_song(PbIn in, RemoteTold* t) {
  for (PbField f; pb_next(&in, &f);) switch (f.field) {
    case 1: TEXT(&f, t->room.song.source); break;
    case 2: TEXT(&f, t->room.song.chart); break;
    case 3: TEXT(&f, t->room.song.title); break;
    case 4: TEXT(&f, t->room.song.subtitle); break;
    case 5: if (f.wire == 2) t->chart = f.bytes; break;
    default: break;
  }
  return !in.bad;
}

static int read_room(PbIn in, RemoteTold* t) {
  RemoteRoom* r = &t->room;
  for (PbField f; pb_next(&in, &f);) switch (f.field) {
    case 1: TEXT(&f, r->code); break;
    case 2: get_int(&f, &r->phase); break;
    case 3: get_int(&f, &r->round); break;
    case 4: get_long(&f, &r->deadline_ms); break;
    case 5: get_long(&f, &r->server_ms); break;
    case 6: get_seat(&f, &r->chooser); break;
    case 7: {
      RemoteMember over, *m = r->member_count < 2 ? &r->members[r->member_count] : &over;
      if (f.wire != 2) break;
      memset(m, 0, sizeof *m);
      if (!read_member(f.bytes, m)) return 0;
      if (m != &over) t->members[r->member_count++] = f.bytes;
      break;
    }
    case 8: WITHIN(f, read_song(f.bytes, t)); r->has_song |= f.wire == 2; break;
    case 9: TEXT(&f, r->match); break;
    case 10: get_int(&f, &r->completed); break;
    case 11: get_number(&f, &r->stage_seed); break;
    default: break;
  }
  return !in.bad;
}

static int read_batch(PbIn in, RemoteTold* t) {
  for (PbField f; pb_next(&in, &f);) switch (f.field) {
    case 1: TEXT(&f, t->match); break;
    case 2: get_number(&f, &t->number); break;
    case 3:
      if (f.wire == 1) {
        if (t->time_count < REMOTE_BATCH_INPUTS) t->times_ms[t->time_count] = pb_as_double(f.number);
        ++t->time_count;
      }
      while (f.wire == 2 && f.bytes.at < f.bytes.end) {
        const uint64_t bits = pb_get_fixed(&f.bytes, 8);
        if (f.bytes.bad) return 0;
        if (t->time_count < REMOTE_BATCH_INPUTS) t->times_ms[t->time_count] = pb_as_double(bits);
        ++t->time_count;
      }
      break;
    case 4:
      if (f.wire != 2) break;
      t->type_count = (int)(f.bytes.end - f.bytes.at);
      if (t->type_count) memcpy(t->types, f.bytes.at, (size_t)(t->type_count < REMOTE_BATCH_INPUTS ? t->type_count : REMOTE_BATCH_INPUTS));
      break;
    case 5: get_double(&f, &t->ms); break;
    default: break;
  }
  return !in.bad;
}

static int read_welcome(PbIn in, RemoteTold* t) {
  for (PbField f; pb_next(&in, &f);) switch (f.field) {
    case 1: TEXT(&f, t->text); break;
    case 2: get_seat(&f, &t->seat); break;
    case 3: if (f.wire == 2) ADDRESS(&f, t->token); break;
    case 5: get_number(&f, &t->number); break;
    case 6: get_int(&f, &t->reconnect_ms); break;
    default: break;
  }
  return !in.bad;
}

// The others, each of a few fields.
static int read_small(PbIn in, RemoteTold* t) {
  for (PbField f; pb_next(&in, &f);) switch (t->kind << 4 | (f.field < 15 ? (int)f.field : 15)) {
    case REMOTE_TOLD_START_PLAY << 4 | 1: get_int(&f, &t->round); break;
    case REMOTE_TOLD_START_PLAY << 4 | 2:
    case REMOTE_TOLD_INPUT_ACK << 4 | 1:
    case REMOTE_TOLD_PARTNER_FINISH << 4 | 1:
    case REMOTE_TOLD_FINISH_ACK << 4 | 1: TEXT(&f, t->match); break;
    case REMOTE_TOLD_INPUT_ACK << 4 | 2:
    case REMOTE_TOLD_PARTNER_FINISH << 4 | 2:
    case REMOTE_TOLD_CLOCK << 4 | 1: get_number(&f, &t->number); break;
    case REMOTE_TOLD_START_PLAY << 4 | 3:
    case REMOTE_TOLD_PARTNER_FINISH << 4 | 3:
    case REMOTE_TOLD_CLOCK << 4 | 2: get_double(&f, &t->ms); break;
    case REMOTE_TOLD_PARTNER_FINISH << 4 | 4: WITHIN(f, read_stats(f.bytes, &t->stats)); break;
    case REMOTE_TOLD_NOTICE << 4 | 1:
    case REMOTE_TOLD_CLOSED << 4 | 1: TEXT(&f, t->text); break;
    case REMOTE_TOLD_NOTICE << 4 | 2:
    case REMOTE_TOLD_CLOSED << 4 | 2: TEXT(&f, t->message); break;
    case REMOTE_TOLD_NOTICE << 4 | 3: if (f.wire == 0) t->seat = f.number ? f.number == 2 : -1; break;
    default: break;
  }
  return !in.bad;
}

int remote_read(const void* message, size_t size, RemoteTold* out) {
  PbIn in = pb_in(message, size);
  memset(out, 0, sizeof *out);
  for (PbField f; pb_next(&in, &f);) {
    if (f.wire != 2 || f.field > REMOTE_TOLD_CLOSED) continue;
    // The last of the kinds is the one meant; the same twice is one in two parts.
    if (out->kind != (int)f.field) {
      memset(out, 0, sizeof *out);
      out->kind = (int)f.field;
      if (out->kind == REMOTE_TOLD_NOTICE) out->seat = -1;
    }
    if (!(f.field == REMOTE_TOLD_ROOM ? read_room(f.bytes, out) : f.field == REMOTE_TOLD_INPUTS ? read_batch(f.bytes, out) :
          f.field == REMOTE_TOLD_WELCOME ? read_welcome(f.bytes, out) : read_small(f.bytes, out))) return 0;
  }
  return !in.bad;
}
