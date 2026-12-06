# Synthesis

Drive FM uses two oscillators with decaying modulation. The 8-bit square and triangle are inspired by NES waveforms. The 64 pulse and saw are inspired by SID-style sound design. The presets are original approximations of these sound palettes.

The kick uses a falling sine pitch. Snare and hat use noise with different decay rates. Synthesis runs at 48 kHz with up to 64 voices, then SDL converts the stereo mix to the selected output format. A soft limiter protects the mix. Adjust attack, decay, sustain, release, duration, transpose and gain on each pad.


For hardware playback and register-level editing, see [FM synthesis](FM_SYNTHESIS.md) and the [instrument editor](INSTRUMENT_EDITOR.md). A user-supplied [SoundFont](SOUNDFONTS.md) can play alongside the chips in Hybrid mode.
