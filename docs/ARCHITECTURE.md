# Architecture

DrumDrive uses C++20, CMake, SDL3, Dear ImGui and RtMidi. SDL3 supplies window events, file dialogs, rendering and audio device streams. Using its existing audio backend avoids a second platform audio layer in miniaudio. ImGui provides a compact desktop mixing interface. RtMidi uses the operating system MIDI service. The synthesis and Standard MIDI File reader are project code.

Keyboard, mouse and MIDI map to the same pad actions. MIDI callbacks queue input for the interface thread. The audio callback renders voices independently. Song parsing, configuration and sequencing run outside the callback.

The standard library core builds independently of audio devices for automated tests. See DEPENDENCIES.md for the pinned libraries and licences.
