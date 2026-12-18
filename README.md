# VIPIN'S LIVE VOICE
Developer: Professor Vipin Vishwakarma

## Status
- Done: shared DSP core (gain, high-pass, gate, 10-band EQ, compressor, limiter, Classroom Clear).
- Written, not yet compiled: Android app (wired output). See docs/.
- Not started: Bluetooth, Windows app, noise reduction, feedback suppression, voice effects, saved presets.
- Not tested on any hardware; latency not measured.

## Test
    cmake -S . -B build && cmake --build build && ctest --test-dir build
