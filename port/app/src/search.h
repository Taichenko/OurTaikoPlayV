// Song select's search: SongSearchQuery, and the dialog that asks for one (SongSearchView).
#ifndef OTPV_SEARCH_H
#define OTPV_SEARCH_H

#include <stdint.h>

#include "songlib.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SEARCH_KEYWORD_BYTES 200

typedef struct {
  char keyword[SEARCH_KEYWORD_BYTES + 1];
  int difficulty;  // 0 all, else the course id + 1
  int level;       // 0 all, 1..10
  int order;       // 0 as listed; 1, 2, 3: what is not cleared, not a full combo, not all 良 first
} SearchQuery;

int search_matches(const SearchQuery* q, const OtpvSongEntry* song);
int search_needs_clear(const SearchQuery* q, const OtpvSongEntry* song);
// The songs found among `from`, those `order` asks for first. Returns how many.
int search_songs(const SearchQuery* q, const OtpvSongEntry* songs, const int* from, int count, int* out);

enum { SEARCH_ROW_KEYWORD, SEARCH_ROW_DIFFICULTY, SEARCH_ROW_LEVEL, SEARCH_ROW_ORDER, SEARCH_ROW_APPLY, SEARCH_ROW_CLOSE, SEARCH_ROWS };

typedef struct {
  int open;
  float shown_sec;
  int row;
  int typing;    // the system's keyboard has the keyword
  int too_long;  // it came back with a keyword over the limit
  SearchQuery query;
} SearchPanel;

// What came of an input: the sound to play, and what the caller is to do.
typedef enum { SEARCH_NOTHING, SEARCH_KA, SEARCH_DON, SEARCH_TYPE, SEARCH_SUBMIT, SEARCH_CLOSE } SearchAct;

void search_panel_open(SearchPanel* p, const SearchQuery* query);
SearchAct search_panel_input(SearchPanel* p, uint32_t pressed);
SearchAct search_panel_tap(SearchPanel* p, int x, int y);
// The keyboard is gone; NULL leaves the keyword as it was.
void search_panel_typed(SearchPanel* p, const char* text);
void search_panel_draw(const SearchPanel* p);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_SEARCH_H
