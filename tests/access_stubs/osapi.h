#pragma once
// Only an SDK double; tests do not claim entropy or authentication validation.
inline int boardTestEntropyResult = -1; // Preserve entropy failure by default.
inline unsigned char boardTestEntropySeed = 1;
inline int os_get_random(unsigned char *out, unsigned int size) {
  if (boardTestEntropyResult != 0) return boardTestEntropyResult;
  for (unsigned int i = 0; i < size; ++i) out[i] = boardTestEntropySeed + i;
  ++boardTestEntropySeed;
  return 0; // Deterministic fixture only, never evidence for live entropy.
}
