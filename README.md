# DrumDrive

DrumDrive is an offline MIDI performance instrument. Advance a melody, bassline or chord sequence by striking a drum pad, pressing a keyboard key or clicking a virtual pad. Layer original synthesized percussion with YM2612 FM, SN76489 PSG, classic software voices and your own SF2 instruments. Play original YM2612, PSG and DAC instructions from local VGM/VGZ files in stereo. Isolate hardware channels, audition extracted PCM or play register-based hits on the pads.

![DrumDrive performance interface with the lead pad active](docs/performance.png)

[Download DrumDrive](https://github.com/MartynRoberts/DrumDrive/releases)

## Quick start

1. Extract the build for your operating system into a folder and keep its assets beside the executable. See [Build and installation](docs/BUILD_GUIDE.md) for platform details.
2. Open DrumDrive. The original Night Circuit demonstration loads at startup.
3. Press **A** (or any assigned pad key) to play the next beat of the whole song. Use **Preview arrangement** for continuous playback.
4. Choose **Import song** or drop a .mid, .midi, .vgm or .vgz onto the window. To assign tracks to individual pads, choose **Standard MIDI** for MIDI or **VGM Authentic Performance** for VGM, then use **Edit** beneath a pad.
5. Select **Controls** to learn keyboard and MIDI mappings. Use **Save session** to keep the song and pad configuration.

[User guide](docs/USER_GUIDE.md) · [Keyboard controls](docs/KEYBOARD_CONTROLS.md) · [MIDI setup](docs/MIDI_SETUP.md) · [Troubleshooting](docs/TROUBLESHOOTING.md)

See [FM synthesis](docs/FM_SYNTHESIS.md), [SoundFonts](docs/SOUNDFONTS.md), [VGM import](docs/VGM_IMPORT.md) the [instrument editor](docs/INSTRUMENT_EDITOR.md), and the [audio comparison results](docs/AUDIO_VALIDATION.md).

DrumDrive is free software licensed under MIT. It runs offline without accounts or telemetry.
