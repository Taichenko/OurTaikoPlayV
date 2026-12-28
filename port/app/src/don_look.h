// What a seat's Don wears (DonLook, DonDownloads.cs): the numbers that the site's answer names, and the seat's colours.
#ifndef OTPV_DON_LOOK_H
#define OTPV_DON_LOOK_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  int costume;  // whole, or a head and a body
  int cos, head, body, puchi, paint, background;
  unsigned char color[3][3];  // the body's, the face's, the rim's
} DonLook;

// DonLook.Default of the first seat.
#define DON_LOOK_DEFAULT {1, 0, 0, 0, 0, 0, 0, {{104, 191, 192}, {249, 71, 40}, {249, 240, 225}}}

// And of the second.
#define DON_LOOK_SECOND {1, 0, 0, 0, 0, 0, 0, {{249, 71, 40}, {104, 191, 192}, {249, 240, 225}}}

int don_look_same(const DonLook* a, const DonLook* b);

// The files a look is of.
enum { DON_FILE_MODEL, DON_FILE_HEAD, DON_FILE_PUCHI, DON_FILE_PAINT, DON_FILE_BACKGROUND, DON_FILES };
// "cos", "body", "head", "puchi", "paint", "background": which kind that is of this look, and its number.
const char* don_look_kind(const DonLook* look, int file, int* id);
// Whether the look has a file of the site's there. Number 0 is none, or cos/0, which the game has itself. But a body and
// a head that are worn apart have theirs for 0 too: the plain Don's body under any head is body/0.
int don_look_needs(const DonLook* look, int file);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_DON_LOOK_H
