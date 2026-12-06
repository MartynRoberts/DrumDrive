# FM synthesis

Original VGM replays both YM2612 register ports into one persistent ymfm OPN2 chip with the clock in the log. Register writes preserve individual operator gates, hardware envelopes, total levels, pitch registers, LFO, SSG-EG, channel-three special mode and stereo routing. DAC shares channel six as it does on the hardware.

Mega Drive hardware mode uses original editable FM presets with up to sixteen independent YM2612 voices. Its instrument editor adjusts algorithms, feedback, detune, rate scaling and operator envelopes. Playing MIDI imposes note gates and optional software envelopes. VGM Authentic Performance instead captures original per-note register state, then uses the hardware envelope and saved register timeline.

DrumDrive's built-in PSG supports VGM divider and attenuation writes, periodic or white noise and tone-dependent noise rates. The application uses a stereo mix and supports mono fold-down. See [native playback](VGM_PLAYBACK_ENGINE.md) and [audio validation](AUDIO_VALIDATION.md) for comparison results. [ymfm source and BSD-3-Clause licence](https://github.com/aaronsgiles/ymfm/tree/81aec25ccbb98f4873a255f7551ac4dadac59b4a)

The original Circuit brass, Low orbit bass and Glass keys presets are MIT licensed. The earlier [Spin on the Bridge MIDI comparison](https://github.com/MartynRoberts/DrumDrive/blob/v0.2.1/docs/FM_SYNTHESIS.md#reference-evaluation) used the creative MIDI path.
