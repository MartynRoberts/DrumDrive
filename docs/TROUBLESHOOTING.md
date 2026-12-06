# Troubleshooting

- **Silence**. Select an available audio device and raise master and pad gain. Enable a drum layer or assign a track. Check whether the pad is muted.
- **Missing MIDI port**. Confirm your OS lists the MIDI interface, close competing MIDI applications if needed, and reconnect. Use MIDI Learn to verify the real channel and note.
- **Audio delay**. Try wired audio and a native device output. Bluetooth can add perceptible latency. Shorten the attack envelope for more immediate transients.
- **Unrecognised file**. Use a type 0 or 1 MIDI export with PPQN timing. Audio recordings and SMPTE MIDI files require conversion.
- **Stuck playback**. Use Panic. If an output disconnects, reselect an available device.


- **VGM percussion sounds different**. Use **Original VGM**, open **Channels** and check replayed, dropped and disabled DAC writes. The converted preview approximates musical notes and does not reproduce the complete original soundtrack.
- **Output clips**. Reduce master gain or the loudest chip bus. The clip count measures stereo frames that exceeded full scale before the output clamp.
- **Some VGM channels are missing**. Check the unsupported opcode list and header compatibility in **Channels**.
