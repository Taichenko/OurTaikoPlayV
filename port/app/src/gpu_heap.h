// Textures' memory. libvita2d takes a block of its own from the system for each, and those of the console's
// video memory come in steps of 256 KB: the play screen's 170 pictures, 84 MB, took 112 MB, all there is. Here
// a few large blocks are divided. Only bookkeeping: the memory itself is not touched. One thread's alone.
#ifndef OTPV_GPU_HEAP_H
#define OTPV_GPU_HEAP_H

#include <stdint.h>

typedef struct GpuPiece GpuPiece;

// Another block to divide; the first ones added are used first.
int gpu_heap_add(void* base, uint32_t size);
// NULL when none of the blocks has that much in one piece.
GpuPiece* gpu_heap_take(uint32_t size);
void* gpu_heap_at(const GpuPiece* p);
void gpu_heap_give(GpuPiece* p);
// The base of the last block added if nothing in it is in use, and more than the first would remain: it is
// forgotten. NULL otherwise.
void* gpu_heap_drop(void);
uint32_t gpu_heap_used(void);
uint32_t gpu_heap_size(void);
uint32_t gpu_heap_largest(void);  // the largest piece that is free
void gpu_heap_forget(void);       // all of it

#endif  // OTPV_GPU_HEAP_H
