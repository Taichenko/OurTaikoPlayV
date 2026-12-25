// The play on the second lane: a recording's (GhostMode.cs), or that of a player at another console (RemoteMode.cs). No
// button of this console strikes it. The mode says here who sits there and how they are struck, and game.c asks for
// nothing else: whatever tells one mode from the other is one of these.
#ifndef OTPV_SECOND_SEAT_H
#define OTPV_SECOND_SEAT_H

#include "don_outfit.h"
#include "game.h"
#include "online.h"

#ifdef __cplusplus
extern "C" {
#endif

struct SecondSeat {
  const char* name;          // on their nameplate
  const OnlinePlate* plate;  // what that is made of (online_plate); NULL: of a name alone
  const DonDress* dress;     // what their Don wears; NULL: DonLook.Default of its lane
  int own_below;             // PlayerLane.Place: the player's own lane is the lower one

  // The song both play when it is not the one chosen on the wheel (g->sel_song), whose lists need not have it: a server's,
  // whose files are written into it here. NULL: the wheel's.
  OtpvSongEntry* song;
  // Both charts are of that song: a course of its list, and a side as songlib_load_side has it, or -1 for the chart that a
  // play alone has. The player's course is seats[0].sel_course.
  int course, side, own_side;

  int shares;   // PlayMode.JoinsSeats: a kusudama of both charts is one ball that both strike; else each pops their own,
                // which looks like a balloon
  int muted;    // PlayerLane.Muted: neither their drum nor anything else of theirs sounds. What is seen stays
  int behind;   // PlayerLane.Remote: they are judged behind the chart (OtpvSeat.judged_ms), which is drawn as it is
  int timing;   // how early or late they were may be shown (the settings say whether it is)
  float fade;   // PlayerLane.PartnerFade: their notes fade out over so many design px before the judge; 0: not
  int stays;    // the play is neither stopped nor begun again: there is no button for it, and the keys do nothing
  int both;     // ResultScene.boards: the result shows both plays, the upper lane's on the left. Else the player's alone
  const char* activity;  // PresenceTracker: the mode friends see; NULL: one player's
  OtpvScreen back;  // where the way out of the pause menu, of the result and of a song that cannot be read, leads

  void* of;  // the mode's own, for the functions. All of them but `play` may be NULL
  // A chart was just read, as it is written: sets the options it is played with (seat->opt_*, auto_play), of the
  // player's seat (`second` 0) and of theirs. The player's own come back with the next song that is chosen.
  // 1: it has turned the notes' colours as well (replay_apply); 0: they are turned by the options.
  int (*prepare)(void* of, OtpvSeat* seat, int second);
  void (*begin)(void* of, OtpvGame* g, OtpvSeat* seat);  // a play begins, for the first time or again
  // Once a frame, and on under the ending: strikes what is due (strike_at) and takes the seat to where it has got
  // (advance_to), which is g->song_ms, or before it if `behind`.
  void (*play)(void* of, OtpvGame* g, OtpvSeat* seat);
  // RemoteMode.PlaysEnding: whether their play has got to its end now that the song is over; without that they have no
  // ending. NULL: it has.
  int (*ends)(void* of, const OtpvGame* g, const OtpvSeat* seat);
  // The ending is through: goes on to a scene of the mode's own (switch_scene), whose beginning calls finish_seats for
  // what came of both. NULL: the result.
  void (*over)(void* of, OtpvGame* g);
  void (*seen)(void* of, OtpvGame* g);  // the result is left for `back`
  void (*leave)(void* of);  // nothing of this is read any more
};

// The songs played from now on have a second seat, until another scene than the play, its loading and its result has
// opened, or this is called with NULL. `second` is the mode's and stays where it is until `leave`. Not during a play.
void play_with(OtpvGame* g, const SecondSeat* second);
// Behind the cover that ends a play: both seats' results, res_* of each, and the player's play goes where it is kept.
// 1: a server has it as a record.
int finish_seats(OtpvGame* g);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_SECOND_SEAT_H
