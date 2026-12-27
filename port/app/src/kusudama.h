// The kusudama two seats strike together (Core/Kusudama.cs).
#ifndef OTPV_KUSUDAMA_H
#define OTPV_KUSUDAMA_H

#include "songlib.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MOJI_BALLOON 9  // NoteMoji.Balloon, as OtpvNote.moji

typedef struct { int seat, note; } BallMember;
typedef struct {
  int from, count;  // of KusudamaBalls.members
  int hits, broken; // of both seats
} KusudamaBall;
typedef struct {
  BallMember* members;
  KusudamaBall* balls;
  int count;
} KusudamaBalls;

// Kusudama.Share: links what the two charts have at the same time. One that has no partner is a balloon from here on,
// in the chart too.
void balls_share(KusudamaBalls* b, OtpvLoadedChart* const charts[2]);
void balls_free(KusudamaBalls* b);
// Which ball the note is of, -1 for none.
int ball_of(const KusudamaBalls* b, int seat, int note);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_KUSUDAMA_H
