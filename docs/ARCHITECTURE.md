# Architecture

DrumDrive uses C++20, CMake, SDL3, Dear ImGui and RtMidi. SDL3 supplies window events, file dialogs, rendering and audio device streams. Using its existing audio backend avoids a second platform audio layer in miniaudio. ImGui provides a compact desktop mixing interface. RtMidi uses the operating system MIDI service. The synthesis and Standard MIDI File reader are project code.

Keyboard, mouse and MIDI map to the same pad actions. MIDI callbacks queue input for the interface thread. The audio callback renders voices independently. Song parsing, configuration and sequencing run outside the callback.

The standard library core builds independently of audio devices for automated tests. See DEPENDENCIES.md for the pinned libraries and licences.


The chip renderer uses a preallocated set of ymfm YM2612 instances and a project SN76489 oscillator/noise implementation. TinySoundFont data, channels and voice capacity are allocated off the audio thread. SDL synchronises bank replacement with rendering. The audio renderer consumes per-note expression, engine and register values from the existing bounded request queue. VGM and VGZ analysis and patch deduplication run on the interface thread.


The VGM decoder ingests a bounded local register tape and immutable PCM banks. A persistent native renderer clocks the FM and PSG chips at the VGM timeline, schedules DAC streams and exposes stereo stems after chip state has advanced. The pad queue triggers register snapshots and PCM candidates in preallocated voices. The stereo device callback mixes those voices with the existing MIDI and SF2 synth. Tape replacement, transport and inspector control use SDL stream synchronization on the control thread. The callback never takes a project lock or reads the UI.
