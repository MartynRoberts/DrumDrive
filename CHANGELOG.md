# Changelog

## 0.4.0

- Made Play Together the default. Any assigned pad advances one shared beat across the full arrangement.
- Added a VGM beat tempo and tap tempo, plus beat-aware playback that preserves native VGM chip state and MIDI note timing.
- Kept the individual-pad playback modes selectable. Older sessions keep their saved modes and assignments.

## 0.3.1

- Fixed a Linux link failure in the native YM2612 channel output taps.

## 0.3.0

- Added native VGM/VGZ register playback, original loop points and YM2612 DAC banks, seeks and streams.
- Added stereo mixing, SoundFont stereo, mono output, clipping meters, channel mute, solo, gain and preview.
- Added authentic register-based pad performance, local DAC sample extraction, and a stereo WAV diagnostic renderer.
- Added session version 3 with mixer and per-pad audition options. Older sessions and mappings remain readable.

## 0.2.1

- The main Import song picker opens MIDI, VGM and VGZ files.

## 0.2.0

- Added ymfm YM2612 synthesis, SN76489 tone/noise, SF2 import and five playback modes.
- Added VGM/VGZ analysis, FM patch extraction and conversion of supported chip notes into hit-driven tracks.
- Added a four-operator instrument editor, audition controls and import/export of local FM banks.
- Preserved MIDI bank/program selection, RPN pitch range, pitch bends and modulation-wheel data within the bounded note model.
- Version 2 sessions store instrument choices and FM banks and retain support for version 1 sessions.

## 0.1.0

- Added an offline performance interface with eight virtual pads, keyboard and MIDI learn, device selection and local sessions.
- Added Standard MIDI File import, timed preview, track/channel assignment and independent or synchronised hit-driven sequencing.
- Added five retro-inspired subtractive and FM voices, three percussion layers and two original demos.
- Added cross-platform CMake builds, CTest and tagged release automation.
