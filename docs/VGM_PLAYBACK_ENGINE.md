# VGM playback engine

Original VGM uses a timestamped register tape decoded from the local VGM or VGZ. The parser accumulates waits on the 44,100 Hz timeline and preserves file order for commands with the same timestamp. The native player keeps one persistent ymfm YM2612 and one SN76489-compatible PSG. It drives both FM ports from the original bytes, uses header clocks, and carries chip, PCM cursor and stream state across valid loop markers. SDL linearly resamples the stereo mix from the VGM timebase to the 48 kHz application output. At the chip-to-VGM boundary, FM uses the latest generated chip sample and PSG averages chip ticks.

The FM taps use ymfm's per-channel output including its YM2612 DAC discontinuity and remove the idle DC offset. The PSG uses tone counters, Sega-style zero-divider handling by default, 2 dB attenuation steps, a configurable noise shift register, and Game Gear stereo mask writes. The output mixer keeps FM, PSG and DAC buses separate and applies mute, solo and gain after chip clocking. Stereo WAV export uses this native path.

The implementation targets one YM2612 and one SN76489. The inspector reports skipped command opcodes and additional-chip or variant declarations. YM3438-specific analogue characteristics, secondary chips, external PCM chips, ROM and RAM uploads and non-YM2612 DAC targets are outside the current renderer. Valid waits are honoured even if a chip write is skipped. DAC stream rates above 192 kHz are bounded and stream writes are scheduled at the VGM sample boundary. Exact sub-sample timing and analogue console output are outside this model.

## Hit-driven playback

Authentic Performance captures a register snapshot at each extracted note start and replays the original chip instructions within that note. This retains F-numbers and block, operator masks, register modulation, panning, gain changes and note length without a generic ADSR. Pad gain still applies. Hit velocity and duration overrides are optional. An FM hit sends key-off and renders up to 200 ms of the chip's own release.

Out-of-order hits use independent chip instances. Snapshot replay restarts oscillator, noise and LFO phase, and cannot restore the continuously evolving state of an uninterrupted shared chip. Continuous PSG is segmented by attenuation and noise-register transitions. Long or unusually structured gestures may span one pad step. Creative Performance exposes the editable, converted notes and additional drum layers. Use Original VGM to judge fidelity of the continuous soundtrack.
