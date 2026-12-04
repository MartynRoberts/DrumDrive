# VGM and VGZ import

Open **Instruments → Extract VGM patches** to scan a local .vgm or .vgz and add its distinct YM2612 patches to the instrument bank. Audition a patch in the editor or select it on a pad playing an imported MIDI track. Use **Import song** on the main window to open MIDI, VGM or VGZ from the same picker. VGM and VGZ files open as hit-driven songs using the supported chip activity. You can also drop them onto the main window or choose **Open VGM as song** in Instruments.

The report counts activity on the six YM2612 FM channels and four SN76489 tone/noise channels. VGM waits use the log's 44.1 kHz timebase. YM2612 key writes delimit notes and capture the current operator registers, algorithm, feedback and LFO settings. YM2612 frequency writes within a note become pitch changes. PSG notes are inferred from attenuation and tone/noise latches, so a continuous tone can become one note with pitch changes. Register changes that do not map to notes or pitch are not replayed. **Follow VGM patches** uses the patch captured for each FM note. The resulting song uses the same preview, pad assignment and loop controls as MIDI.

The importer unpacks a single gzip member, validates its size and CRC, and limits compressed and uncompressed inputs to 64 MiB. It analyses the first YM2612 and PSG chip, ignores playback loops, and skips recognised commands for other chips. Some logs contain unsupported commands or no convertible notes.

## DAC percussion

The YM2612 core can render an enabled channel-six DAC and accepts direct 8-bit register writes. VGM logs can deliver bytes directly, through PCM data banks and cursor commands, or through timed stream opcodes. DrumDrive identifies DAC writes but does not reconstruct those sample streams or map them to pads. Use a user-supplied percussion SoundFont in Hybrid mode when you need sampled percussion. No extracted samples are bundled.

The conversion approximates musical events. Compare with a lawfully obtained reference for critical work. Only import and redistribute material you are permitted to use.
