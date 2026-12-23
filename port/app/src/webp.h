// Still WebP pictures (lossy VP8, lossless VP8L, with or without alpha), which is what the servers
// send covers and account pictures as; upstream has unity.webp for it.
#ifndef OTPV_WEBP_H
#define OTPV_WEBP_H

#include <cstddef>
#include <cstdint>
#include <vector>

struct Picture {
  int w = 0, h = 0;
  std::vector<uint32_t> px;  // OTPV_RGBA, w x h
};

bool webp_is(const unsigned char* data, size_t size);
// False for what is broken, animated, or wider or taller than `limit`.
bool webp_decode(const unsigned char* data, size_t size, int limit, Picture* out);

#endif  // OTPV_WEBP_H
