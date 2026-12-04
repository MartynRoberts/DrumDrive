# Dependencies

| Component | Pin | Purpose | Licence |
| --- | --- | --- | --- |
| [SDL](https://github.com/libsdl-org/SDL/tree/release-3.2.28) | 3.2.28 | Window, rendering, file dialogs, audio and input | zlib, plus notices for bundled code |
| [Dear ImGui](https://github.com/ocornut/imgui/tree/v1.92.5) | 1.92.5 | Desktop UI and built-in fonts | MIT, plus embedded helper/font notices |
| [RtMidi](https://github.com/thestk/rtmidi/tree/6.0.0) | 6.0.0 | Native MIDI input | MIT-style |
| [CMake](https://cmake.org/licensing/) | 3.24 minimum, 4.1.2 used locally | Build/test/package tool | BSD-3-Clause |

SDL handles audio directly, covering the role considered for miniaudio. RtMidi uses WinMM on Windows, CoreMIDI on macOS and ALSA on Linux. ALSA client libraries and the platform display, sound and C runtime libraries are supplied by the OS. ImGui builds with its bundled stb headers. No FreeType or external font loader is linked. RtMidi JACK support is disabled.

The Windows reference toolchain is LLVM-MinGW 20251118 and Ninja 1.13.1. LLVM uses Apache-2.0 with LLVM exceptions and Ninja uses Apache-2.0. MinGW headers/runtime have their own notices. The MSVC, Apple and Linux platform toolchains can also be used with CMake. Node.js is optional and only regenerates the original MIDI fixtures.
