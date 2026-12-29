#include "don_look.h"

#include <string.h>

int don_look_same(const DonLook* a, const DonLook* b) {
  return a->costume == b->costume && a->cos == b->cos && a->head == b->head && a->body == b->body && a->puchi == b->puchi &&
         a->paint == b->paint && a->background == b->background && !memcmp(a->color, b->color, sizeof a->color);
}

int don_look_needs(const DonLook* look, int file) {
  int id;
  don_look_kind(look, file, &id);
  return id > 0 || (!id && !look->costume && (file == DON_FILE_MODEL || file == DON_FILE_HEAD));
}

const char* don_look_kind(const DonLook* look, int file, int* id) {
  switch (file) {
    case DON_FILE_MODEL: *id = look->costume ? look->cos : look->body; return look->costume ? "cos" : "body";
    case DON_FILE_HEAD: *id = look->costume ? 0 : look->head; return "head";
    case DON_FILE_PUCHI: *id = look->puchi; return "puchi";
    case DON_FILE_PAINT: *id = look->paint; return "paint";
    default: *id = look->background; return "background";
  }
}
