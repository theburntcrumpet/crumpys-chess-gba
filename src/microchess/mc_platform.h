/**
 * mc_platform.h
 *
 * Crumpy's Chess port of MicroChess (https://github.com/ripred/MicroChess).
 *
 * Replaces <Arduino.h> for the engine sources. Everything the engine used from
 * the Arduino core is either provided here or implemented by the host program
 * (GBA front-end or the desktop test harness) through the mc_platform_* hooks.
 */
#ifndef MC_PLATFORM_H
#define MC_PLATFORM_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>

// ---------------------------------------------------------------------------
// Hooks implemented by whoever embeds the engine
// ---------------------------------------------------------------------------

// Milliseconds since an arbitrary epoch.
uint32_t mc_platform_millis();

// Called frequently while the engine is searching. The GBA front-end uses it to
// keep the screen alive (spinner, VBlank) during long searches.
void mc_platform_poll();

// Pseudo random numbers.
void mc_platform_seed(uint32_t seed);
uint32_t mc_platform_rand();

// ---------------------------------------------------------------------------
// Arduino API subset used by the engine
// ---------------------------------------------------------------------------

#define PROGMEM
#define pgm_read_byte(addr)  (*(addr))
#define pgm_read_word(addr)  (*(const uint16_t*)(addr))
#define pgm_read_dword(addr) (*(addr))
#define strcpy_P(dst, src)   strcpy((dst), (src))

#ifndef LOW
#define LOW  0
#define HIGH 1
#endif

inline uint32_t millis() { return mc_platform_millis(); }

inline void randomSeed(uint32_t seed) { mc_platform_seed(seed); }

inline long random(long howbig)
{
    return howbig <= 0 ? 0 : long(mc_platform_rand() % uint32_t(howbig));
}

inline long random(long howsmall, long howbig)
{
    return howsmall >= howbig ? howsmall : howsmall + random(howbig - howsmall);
}

template<typename A, typename B>
inline A mc_min(A a, B b) { return (A(b) < a) ? A(b) : a; }

template<typename A, typename B>
inline A mc_max(A a, B b) { return (A(b) > a) ? A(b) : a; }

#endif // MC_PLATFORM_H
