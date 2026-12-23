#include "lumen.h"

#include <stddef.h>

float lumen_sample(const OtpvLumen* c, float f, float def) {
  (void)def;
  if (!c || !c->keys || c->n <= 0) return 1.0f;
  if (f <= c->first) return c->keys[1];
  const int lasti = (c->n - 1) * 2;
  if (f >= c->last) return c->keys[lasti + 1];
  int i = 0;
  while (2 * i + 2 < lasti && c->keys[2 * i + 2] <= f) i += 1;
  const float f0 = c->keys[2 * i], v0 = c->keys[2 * i + 1];
  const float f1 = c->keys[2 * i + 2], v1 = c->keys[2 * i + 3];
  return f1 > f0 ? v0 + (v1 - v0) * (f - f0) / (f1 - f0) : v0;
}
