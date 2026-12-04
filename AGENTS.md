# DrumDrive project instructions

Keep input mapping, sequencing, MIDI parsing, synthesis and persistence independent of SDL and ImGui. The audio callback must avoid heap allocation, locks and UI access. Send tone requests from the main thread. Preserve support for keyboard-only performance.

Use C++20 and CMake. Run CTest and verify the desktop entry point before committing. Update relevant user docs and the changelog when behaviour changes. Use feature branches for substantial work and descriptive commits. Never commit credentials or imported music. See docs/ARCHITECTURE.md for component boundaries.
