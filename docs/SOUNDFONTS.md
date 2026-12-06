# SoundFonts

1. Open **Instruments → Load SoundFont**, or drop a local .sf2 onto DrumDrive.
2. Import MIDI and choose **Custom SoundFont** or **Hybrid**. In Hybrid, select **SoundFont** as the pad's engine.
3. Edit a pad and choose its **SF2 instrument**. Select **Follow MIDI bank/program** to use the note's original MIDI selection. Different track assignments can use different presets.
4. Save a session to retain the SF2 file reference and preset choices. Keep that file at its saved path.

**Standard MIDI** follows bank/program changes automatically if an SF2 is open. MIDI channel 10 requests bank 128 for percussion. If a preset is missing, DrumDrive tries the program in bank 0, then the first preset. Without an SF2, Standard MIDI uses internal voices and synthesized drums.

DrumDrive uses TinySoundFont (MIT) for uncompressed SF2 files up to 128 MiB. It opens one bank at a time and combines its voices with chip voices. SF3, .dls, and the full set of SF2 modulators and effects are outside the supported subset. MIDI pitch bend, note velocity, note length and modulation-wheel vibrato affect the playback. SF2 retains its own instrument envelope. No third-party sample bank is included in the app.


SF2 panning is preserved in the stereo mixer. Enable **Mono output** to fold it to the centre.
