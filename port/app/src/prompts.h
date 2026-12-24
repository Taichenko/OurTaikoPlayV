// The result screen's question about an online chart (ChartRatingPrompt).
#ifndef OTPV_PROMPTS_H
#define OTPV_PROMPTS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  int open;
  int focus;  // 0 good, 1 skip, 2 bad
  char title[96];
} RatingPrompt;

#define RATING_NONE -2
void rating_open(RatingPrompt* p, const char* song_title);
// The vote chosen (1, 0 for none, -1), or RATING_NONE. `*moved`: the focus did.
int rating_input(RatingPrompt* p, uint32_t pressed, int* moved);
int rating_tap(RatingPrompt* p, int x, int y);
void rating_draw(const RatingPrompt* p);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_PROMPTS_H
