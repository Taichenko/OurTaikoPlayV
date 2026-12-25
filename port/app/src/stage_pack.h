// An .otanim as the memory card keeps a fetched one: its picture at half its size, as every one the port draws, and
// packed the way that is quickest to read. "TEXR", a PNG, becomes "TEXH" (width, height, and where the picture ends in
// it: two u32, two f32) and "TEXD"s that follow each other, together the rows of RGBA in one raw deflate stream; all
// else stays as it is.
#ifndef OTPV_STAGE_PACK_H
#define OTPV_STAGE_PACK_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define STAGE_PICTURE_MOST 4096  // of a side, as the console's GPU has it

// It is packed as it comes, on the thread that brings it, with some 400 KB of memory.
typedef struct StagePacker StagePacker;
StagePacker* stage_packer_new(int (*write)(void* user, const void* data, size_t n), void* user);
int stage_packer_feed(StagePacker* p, const void* data, size_t n);  // 0: it is no such file, or cannot be written
int stage_packer_end(StagePacker* p);  // 1: it was whole, and all of it is written
void stage_packer_free(StagePacker* p);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_STAGE_PACK_H
