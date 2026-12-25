// How a song of remote two-player play ended here (RemoteOutcome.cs), for the screen that shows it. The own result is
// final. The partner's comes when it comes: ask every frame, and until `has_partner` say that it is awaited, that they
// left (`partner_state`) or that it did not arrive (`line`), never a count of zero.
//
// The play (remote_play.h) says it once its own result is made, behind the cover that ends it, and keeps it up to date
// while remote_look is asked; it is there until the next song is loaded or the session forgotten. A test or a gallery
// may say one of its own.
#ifndef OTPV_REMOTE_OUTCOME_H
#define OTPV_REMOTE_OUTCOME_H

#include "remote.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  int round;                // RemoteRoom.round of the song
  int seat;                 // the own: 0 1P, above; 1 2P, below
  RemoteSeat seats[2];      // names, courses, levels and options, as both had agreed to them
  char match[REMOTE_ID];    // MatchId: what both scores name
  char title[96], subtitle[96];
  RemoteStats own;
  int own_record;           // whether a server takes the own score as a record

  int line;                 // REMOTE_LINE_*
  int partner_state;        // REMOTE_PARTNER_*
  int has_partner;
  RemoteStats partner;      // as their own game counted it: this is what is shown
  int has_recounted;
  RemoteStats recounted;    // counted here from all they struck, only to compare: not for a screen
} RemoteOutcome;

const RemoteOutcome* remote_outcome(void);           // NULL: none
void remote_outcome_say(const RemoteOutcome* o);     // takes a copy; NULL: there is none any more

// RemoteStats.Differences: "Score 1000/990, Good 9/8", theirs first, "" when they agree. How many there are.
int remote_differences(const RemoteStats* theirs, const RemoteStats* ours, char* out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_REMOTE_OUTCOME_H
