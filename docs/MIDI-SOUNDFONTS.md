# SoundFonts for MIDI music

Windows 98 programs hand MIDI music to the sound card as notes, and the card
supplies the instruments. Neo98 has no samples of its own: `src/sound_synth.cpp`
plays square, triangle and noise tones. With a SoundFont 2 file (`.sf2`) the
same notes sound with the instruments of that file.

- **Choose one:** Machine > MIDI instruments > Choose SoundFont…; Built-in tones
  goes back. The change also applies to music that is playing.
- **Setting:** `audio.soundfont = /path/to/file.sf2` in `settings.ini`, or
  `--soundfont FILE.SF2` on the command line. A game machine takes the choice
  of the machine it is made from. If the file is missing at the start, the
  built-in tones play and the setting stays.
- **What uses it:** `midiOut` and `midiStream`, MIDI files through MCI (Media
  Player), and the MIDI port of MS-DOS programs, unless the settings of such a
  program name instruments of their own.

Neo98 comes without a SoundFont. Only SoundFont 2 is supported: the older `.sbk` (SoundFont 1)
and the compressed `.sf3` are refused with a message, and so is a damaged file.
The samples are held in memory as 32-bit numbers, twice the size of the file;
the limit is 1 GB. Instruments that point to the ROM of an AWE32 are silent or
wrong, because that ROM is not in the file. Reverb and chorus are not played.

## How it works

`Sound::Synth` keeps the state of its 16 channels and passes notes on to a
`Sound::Instruments`, if the host has installed one with `SetInstruments`. When
the choice changes, each synthesizer takes the new player with its next MIDI
message and tells it the state of every channel; notes that sound at that
moment end. The player is `tools/host_soundfont.cpp`, on TinySoundFont (MIT),
which is part of the DOSBox Pure source. TinySoundFont trusts the tables of a
file, so `Check` tests them first.

Tests: `tools/test_soundfont.py` (the player, damaged files, two threads),
`tools/test_soundfont_host.py` (menu, settings and sound of the Mac app). Both
use the small generated file of `tools/soundfont_fixture.py`.
