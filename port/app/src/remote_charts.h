// The digests of both seats' charts (chart_digest.h) on a thread of their own, for remote_play.c.
#ifndef OTPV_REMOTE_CHARTS_H
#define OTPV_REMOTE_CHARTS_H

#include "remote.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  RemoteSetup setup;  // the course, the side, the level and the options
  const int* flipped; // Note.number of those ランダム turned; NULL with a count of 0
  int flipped_count;
} RemoteChart;

// Of 1P's and 2P's chart in the file, whose OFFSET is the server's. 0: no thread. Everything is copied.
int remote_charts_begin(const char* tja_path, double offset_sec, const RemoteChart charts[2]);
// 1: here they are; -1: a chart cannot be read; 0: not yet, or nothing was begun.
int remote_charts_ready(char digests[2][REMOTE_HASH]);
void remote_charts_drop(void);  // waits for the thread

#ifdef __cplusplus
}
#endif

#endif  // OTPV_REMOTE_CHARTS_H
