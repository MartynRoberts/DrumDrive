# User guide

## Perform

**Play Together** is the default. Press any assigned pad key, strike a mapped MIDI pad, or click **Play next beat**. Every hit advances one shared beat and plays every part that has sound in that beat. DrumDrive waits at the next boundary, and can buffer one early hit. **Reset** returns to the beginning. **Preview arrangement** plays continuously.

MIDI uses the file's tempo map, including tempo changes. VGM uses a 120 BPM grid from the start of the file. Adjust **Beat tempo**, or click **Tap tempo** twice at the intended beat interval. This sets the beat length while the music plays at its recorded speed. VGM **Channels** can mute or solo parts. When **Loop original markers** is enabled, the original loop stays active.

### Individual pads

Choose **Standard MIDI** or **VGM Authentic Performance** from **Playback mode** to use individual pad assignments. Start with Night Circuit. Clicking a pad or pressing its assigned key plays the next note or chord and the configured percussion layer. MIDI input uses the same pad actions. A pad lights on each direct hit. **Edit** selects its settings and **Mute** silences it. Change **Pads per row** to suit your screen.

## Arrange

Choose **Import song** or drop a .mid, .midi, .vgm or .vgz into the window. Pick the track/channel, first step and last step under the selected pad. Use **Preview this track** to hear one group or **Preview arrangement** for the imported timing with internal presets. **Synchronise pads** advances one shared step across assigned tracks on every hit. **Reset** rewinds and **Panic** clears active voices and preview.

## Mix and save

Each pad has gain, transposition, note-length scaling and an ADSR envelope. Choose an audio device in **Audio output** and adjust **Master gain**. **Save session** stores pad and mapping settings with a local reference to the MIDI file. Keep that file at its saved path. The Controls window saves reusable mappings separately. All files are stored where you choose.


## Playback modes

- **Play Together** advances a single beat across all parts on any pad hit.
- **Original VGM** replays the imported register stream. **Channels** offers mute, solo, bus gain and loop markers.
- **VGM Channel Solo** auditions one original chip channel. Choose a channel using **Play** in the inspector.
- **VGM Authentic Performance** uses chip-register events and hardware envelopes on your pads.
- **VGM Creative Performance** uses converted notes with editable instruments and software envelopes.
- **Standard MIDI** follows MIDI bank/program information with an SF2 and uses the original internal voices otherwise.
- **Custom SoundFont** sets a bank preset per assigned track.
- **Mega Drive hardware** plays MIDI through YM2612 FM or SN76489 PSG.
- **Hybrid** selects the sound engine independently on each pad.

Compare **Original VGM** and **Converted preview** after importing. Select **Mono output** to fold the stereo mix to both speakers. The peak and clip meters reflect the master mix. See [VGM import](VGM_IMPORT.md) and [DAC percussion](DAC_PERCUSSION.md).
