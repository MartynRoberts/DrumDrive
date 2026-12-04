# MIDI import

Use **Import song** or drag in a Standard MIDI File (.mid or .midi) of type 0 or 1 with PPQN timing. DrumDrive presents each populated track/channel as a separate group. Simultaneous note starts become chords for hit playback. Preview preserves tempo changes, note offsets and note durations using internal synthesis. MIDI program and bank changes are applied at note-on when following a SoundFont. DrumDrive stores up to sixteen pitch-bend or modulation points per note, preserving the initial points and latest change. Sustain pedal, channel pressure and SysEx playback are outside the current renderer.

For a chorus, assign its track and set **First step** and **Last step** on each pad. Step numbers are one-based and inclusive. Repeated hits loop the range if enabled. Synchronised mode advances each assigned group by the same step count, with each group's own range length.

Keep user-supplied arrangements local unless you have permission to distribute them.
