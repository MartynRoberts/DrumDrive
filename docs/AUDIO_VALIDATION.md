# Audio validation

Render a local reference file at its original 44.1 kHz timebase. The optional final arguments are extra loop passes and a solo channel number from 1 to 11.

```text
drumdrive-vgm-render "input.vgm" "drumdrive.wav"
drumdrive-vgm-render "input.vgm" "dac-only.wav" 0 11
vgm2wav --samplerate 44100 --loops 1 --fade 0 "input.vgm" "reference.wav"
```

## Fighting in the Street

Using the same local VGM, DrumDrive and libvgm vgm2wav emitted 6,297,229 stereo frames at 44.1 kHz for a single pass. DrumDrive replayed 1,846,291 DAC writes while enabled, dropped zero and reported zero clipped frames. The reference uses Genesis Plus GX for YM2612 and MAME for PSG. DrumDrive uses ymfm with a different chip resampler and mixer. Waveform correlation was about 0.91 in both channels with a one-frame alignment shift. Side-to-mid energy ratios were about −18 dB in both renders. DrumDrive's output level was lower and a coarse low-to-high band metric differed by about 4 dB.

The supplied MP3 is about 295 seconds, compared with about 143 seconds for one VGM pass. Over the overlapping first pass, waveform correlation was about 0.90 after a 14-frame offset search. MP3 encoding, track assembly and the mixer influence this comparison. It is secondary to the same-input VGM comparison. With one additional loop pass, both Fighting in the Street renders produced 12,553,548 frames, with correlation around 0.89. Player Select matched at 965,653 frames with correlation around 0.97 and zero dropped DAC writes. The available Spin on the Bridge file is MIDI, so its previous MIDI comparison is a separate test.

## Listening checklist

Level-match the local WAVs before A/B listening. Compare bass and lead pitch, envelope tails, PSG noise transients, left/right instrument placement, DAC kick/snare timing and balance, and the transition over the original loop point. Use channel solo to separate chip or mix differences. Human listening sign-off is pending. These measurements do not establish exact reproduction. The source media and diagnostic renders stay local.

The automated suite uses original generated VGM/VGZ and SF2 fixtures. It checks timing, WAV length, loop points, mid-note gain and frequency changes, partial key-on, stereo, sample streams and malformed input. [libvgm reference source](https://github.com/ValleyBell/libvgm/tree/b27cbcd54955513c4a4d88b5f5ebd9e853acca0d)
