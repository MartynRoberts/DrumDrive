# FM synthesis

**Mega Drive hardware** uses ymfm's YM2612 core, which models the four-operator OPN2 algorithms and hardware envelope, feedback and modulation registers. DrumDrive programs the chip at a nominal NTSC clock of 7.670454 MHz, then resamples its output into the 48 kHz mono mix. The renderer preallocates sixteen FM voices. Each has an independent chip instance and uses one FM channel to allow polyphonic chords with different patches.

The built-in SN76489 track engine models 10-bit tone dividers, square wave output and the Sega-style 16-bit shift-register noise modes at a nominal 3.579545 MHz clock. The app applies gain and envelopes around both chip engines. The common software mixer folds to mono and soft-limits the output. The original hardware's shared six-channel voice allocation, analog output chain and precise timing interactions are outside this model.

Use **VGM-derived** to play FM patches from your bank or follow imported VGM key-on patches. **Hybrid** allows an FM pad, PSG pad and SF2 pad to sound together. The original Circuit brass, Low orbit bass and Glass keys presets are MIT licensed. [ymfm source and BSD-3-Clause licence](https://github.com/aaronsgiles/ymfm/tree/81aec25ccbb98f4873a255f7551ac4dadac59b4a)

## Reference evaluation

The local Spin on the Bridge MIDI imported as 19 track/channel groups with 10,932 notes. Four groups used MIDI channel 10, with 2,746 percussion events. The latest note ended at 208.355 seconds. The parser retained bends on 1,065 notes, reaching about 13.33 semitones in the arrangement. The MIDI contains multiple program numbers, some within a single track. The original FM patches are independent of those GM program numbers, so Mega Drive mode maps them to the app's original patch families unless overridden.

A local render used the Mega Drive preview's original FM presets and PSG percussion fallback. A comparison with the rights-holder's approximately 30-second preview found weak onset agreement under constant-offset alignment (peak correlation about 0.06 within the first 90 seconds of the render). The preview also had about 2 dB more low-band energy relative to the high band at the best tested offset. These are rough measurements of different recordings and mixes. The test confirms import and rendering while leaving original instrument and DAC percussion matching open. [Official soundtrack preview](https://music.apple.com/us/song/1512610986)

The source MIDI, reference audio and local comparison render are excluded from the repository and release archives. Automated tests use generated originals.
