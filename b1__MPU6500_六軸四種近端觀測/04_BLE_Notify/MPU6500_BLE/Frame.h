#pragma once
#include <stdint.h>
#include <stddef.h>

inline size_t encodeImuFrame(uint8_t *p, uint32_t sequence, const int16_t *axes) {
  p[0] = 1;  // Schema version.
  p[1] = axes ? 1 : 0;
  for (unsigned i = 0; i < 4; ++i) p[2 + i] = uint8_t(sequence >> (8 * i));
  if (!axes) return 6;
  for (unsigned i = 0; i < 6; ++i) {
    const uint16_t bits = uint16_t(axes[i]);
    p[6 + 2 * i] = uint8_t(bits);
    p[7 + 2 * i] = uint8_t(bits >> 8);
  }
  return 18;
}
