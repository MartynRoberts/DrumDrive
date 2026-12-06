# DAC percussion

In Original VGM, YM2612 data register 0x2A and enable register 0x2B are replayed on the same chip as channel six. The chip switches between FM and DAC according to the original writes. DAC output follows the channel-six stereo register.

The player supports raw PCM banks via 0x67, common 8-bit bit-packed and delta-PCM banks, 0xE0 cursor seeks, 0x80–0x8F cursor writes with waits and 0x90–0x95 stream control for the primary YM2612 DAC. Stream spacing, stride, base, direction, block boundaries and explicit stops are respected. The inspector distinguishes writes applied while enabled, writes applied while disabled, unavailable bytes and unsupported commands. Other bank widths and external chip targets are reported as unsupported.

## Reusing percussion

After importing a VGM, choose **Edit** on a pad and select a **DAC percussion** sample. Use **Audition DAC sample** to hear it. The same pad assignment responds to mouse, touch, keyboard and learned MIDI inputs.

Candidates come from runs of direct or cursor-driven DAC writes and explicit PCM stream starts. The extractor splits runs on seeks, DAC enable changes, pan changes or gaps of over 200 VGM ticks. Variable-rate runs use their average write rate. Stream candidates use the declared rate and byte order, bounded by the selected block or bank. Extracted samples may contain speech, overlapping percussion or multiple hits, and a candidate may extend past an early runtime stop. They are independent clips played through the pad mixer with captured pan. Original VGM uses the complete stream and chip state.

Candidate extraction runs locally. Saved sessions reference the source VGM and save candidate indices. Only generated fixtures are tracked in source. Game samples are excluded from release archives.
