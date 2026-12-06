# Third-party notices

Binary archives include the upstream SDL, Dear ImGui and RtMidi licence texts in the licences directory. SDL uses the zlib licence, Dear ImGui uses MIT and RtMidi uses its permissive MIT-style licence. SDL and Dear ImGui also contain code and assets with embedded notices. The build includes the applicable upstream notice and source-header inventory.

The original Night Circuit and Blue Shift Standard MIDI Files and synthesized presets are part of DrumDrive and covered by the project MIT licence. The MIDI generator is in tools/generate-demos.cjs. No audio samples or external artwork are bundled. The UI uses ProggyClean, copyright 2004–2005 Tristan Grimmer, distributed under MIT. Its licence, SDL's yuv2rgb notice and ImGui's bundled stb notices are included with the application.


The retro engine uses ymfm by Aaron Giles under BSD-3-Clause, TinySoundFont by Bernhard Schelling based on Steve Folta's SFZero under MIT, and miniz by Rich Geldreich, Tenacious Software, RAD Game Tools and Valve under MIT. Their licence texts are included in release archives. Generated SF2, MIDI and VGM/VGZ test data are original and covered by the project MIT licence.


Original VGM diagnostic fixtures come from tools/generate-native-vgm-fixture.cjs and are covered by DrumDrive's MIT licence. The native FM is implemented with the existing BSD-3-Clause ymfm core and its protected per-channel output interface. The independently built libvgm comparison executable and reference media are excluded from distributed builds.
