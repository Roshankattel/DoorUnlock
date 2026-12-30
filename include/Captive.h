#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Reply to one Internet-class DNS question. Drop malformed or compressed
// questions, strip optional records, and return no data for IPv6 queries.
inline size_t captiveAnswer(uint8_t* p, size_t n, size_t capacity) {
  if (n < 17 || n > capacity || (p[2] & 0xf8) || p[4] || p[5] != 1) return 0;
  size_t i = 12;
  while (i < n && p[i]) {
    if (p[i] > 63) return 0;
    i += 1 + p[i];
  }
  if (i > 266 || i + 5 > n || p[i+3] || p[i+4] != 1) return 0;
  bool ipv4 = p[i+1] == 0 && p[i+2] == 1;
  i += 5;
  const uint8_t answer[] = {0xc0,12,0,1,0,1,0,0,0,0,0,4,192,168,4,1};
  if (ipv4 && i + sizeof(answer) > capacity) return 0;
  p[2] = 0x80 | (p[2] & 1);
  p[3] = 0x80;
  memset(p + 6, 0, 6);
  if (!ipv4) return i;
  p[7] = 1;
  memcpy(p+i, answer, sizeof(answer));
  return i + sizeof(answer);
}
