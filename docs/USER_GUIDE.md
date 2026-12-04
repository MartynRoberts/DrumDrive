# User guide

## Perform

Start with Night Circuit. Clicking a pad or pressing its assigned key plays the next note or chord and the configured percussion layer. MIDI input uses the same pad actions. A pad lights on each direct hit. **Edit** selects its settings and **Mute** silences it. Change **Pads per row** to suit your screen.

## Arrange

Choose **Import song** or drop a .mid, .midi, .vgm or .vgz into the window. Pick the track/channel, first step and last step under the selected pad. Use **Preview this track** to hear one group or **Preview arrangement** for the imported timing with internal presets. **Synchronise pads** advances one shared step across assigned tracks on every hit. **Reset** rewinds and **Panic** clears active voices and preview.

## Mix and save

Each pad has gain, transposition, note-length scaling and an ADSR envelope. Choose an audio device in **Audio output** and adjust **Master gain**. **Save session** stores pad and mapping settings with a local reference to the MIDI file. Keep that file at its saved path. The Controls window saves reusable mappings separately. All files are stored where you choose.


## Playback modes

- **Standard MIDI** follows original bank and program data with a loaded SF2, or uses the internal software voices.
- **Custom SoundFont** lets you override the preset per assigned track.
- **Mega Drive hardware** uses YM2612 FM or SN76489 PSG. The FM instrument's automatic option selects an original patch family from the MIDI program.
- **VGM-derived** uses YM2612 patches and follows imported PSG channels automatically.
- **Hybrid** mixes the engine chosen on each pad.

See the [instrument editor](INSTRUMENT_EDITOR.md) to audition or edit patches.
