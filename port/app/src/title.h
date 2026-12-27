// The start-up picture fades to black, then PresentedScene: the title card, the contributors and the license, each fading in over the one before. The
// last stays until the songs are read, Entry is prepared and the servers' lists are here.
#ifndef OTPV_TITLE_H
#define OTPV_TITLE_H

#define TITLE_PAGES 3
#define TITLE_POSTER_MS 500.0    // not upstream's
#define TITLE_FADE_MS 1200.0
#define TITLE_ANNOUNCE_MS 400.0
#define TITLE_END_MS 9000.0      // the pages' three times 3 s
#define TITLE_ONLINE_MS 15000.0  // no longer than this for the servers; what they still send comes to song select

typedef struct {
  double ms;        // since the scene began
  double held_ms;   // before that: the start-up picture whole, while the card's characters are made
  double poster_ms; // and fading
  int announced;
  int left;         // PresentedScene.HasLeft
  int step;         // how far Entry is prepared: TITLE_* in title.c
  int ahead;        // and how many parts of it have been drawn unseen
  double told_ms;   // when `progress` last changed
  char progress[256];
} TitleScreen;

float title_poster_alpha(double ms);  // since it began to fade
float title_page_alpha(int page, double ms);
int title_still(double ms);  // no page is fading: a frame may take longer
// `ready`: what the console itself does is done; `online`: the servers are still asked.
int title_over(double ms, int ready, int online);
// PersonPosition, from the middle of the block, y down.
void title_person_at(int index, int count, float at[2]);

#endif  // OTPV_TITLE_H
