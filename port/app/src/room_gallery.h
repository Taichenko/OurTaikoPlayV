// The parts of plates.h and room_parts.h one after another, with people nobody knows: for the tests, and for a bench
// build's script (bench_vita.h). Nothing of the game leads here, and the console's build leaves it out.
//   triangle / select   the next page, the one before
//   square              the page's next state
// All else is what the parts themselves do with the buttons and with a finger.
#ifndef OTPV_ROOM_GALLERY_H
#define OTPV_ROOM_GALLERY_H

#include "room_parts.h"

#if defined(OTPV_BENCH) || !defined(__vita__)

typedef enum { GALLERY_PLATES, GALLERY_CODE, GALLERY_MEMBERS, GALLERY_STAMPS, GALLERY_ROSTER, GALLERY_LINES, GALLERY_CONFIRM, GALLERY_PAGES } GalleryPage;
int room_gallery_states(GalleryPage page);

void room_gallery_open(GalleryPage page, int state);
void room_gallery_picture(const char* path);  // the second member's, from then on
void room_gallery_update(float dt_sec, uint32_t pressed);
void room_gallery_tap(int x, int y);
void room_gallery_draw(void);

// For the tests.
GalleryPage room_gallery_page(void);
const Plates* room_gallery_plates(void);
const char* room_gallery_code(void);
const char* room_gallery_toast(void);
const char* room_gallery_did(void);  // the last thing the parts asked for: "join 12345", "stamp 3", "kick", "leave", "blocked"

#endif
#endif  // OTPV_ROOM_GALLERY_H
