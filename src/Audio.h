// Audio.h
//
// Thin wrapper over Arduino-ESP32's LEDC-backed tone()/noTone() for the CYD's
// onboard speaker amp (BoardConfig::SPEAKER, GPIO26). Named audio::beep (not
// audio::tone) to avoid shadowing the global Arduino tone() function.
//
// Arduino-ESP32's tone() is queue-based / non-blocking on this core, so
// back-to-back beep() calls chain without an explicit delay() between them.
#pragma once

#include <Arduino.h>

#include "BoardConfig.h"

namespace audio {

inline void beep(unsigned freqHz, unsigned long ms)
{
  tone(board::SPEAKER, freqHz, ms);
}

// noTone() enqueues a TONE_END message behind whatever is already queued
// (see cores/esp32/Tone.cpp) — it does not preempt in-flight notes. So
// stop() latency equals however much queued playback remains, e.g. calling
// this right after playStartupSound() can take up to that chime's full
// ~330 ms to actually go silent.
inline void stop()
{
  noTone(board::SPEAKER);
}

// Boot chime: quick upward sweep + arpeggio + confirmation ping.
// Non-blocking — tone() calls queue on the core, so no delay() is needed
// between them; the ISR advances to the next note once the current one ends.
inline void playStartupSound()
{
  for (int f = 220; f <= 880; f += 40) {
    beep((unsigned)f, 8);
  }

  beep(988, 45);   // B5
  beep(1319, 45);  // E6
  beep(1568, 70);  // G6
  beep(1760, 35);  // A6 - confirmation ping
}

}  // namespace audio
