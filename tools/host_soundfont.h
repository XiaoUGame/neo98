// SPDX-License-Identifier: GPL-2.0-or-later
// The instruments of a SoundFont for the MIDI synthesizer (src/sound_synth.h):
// the music of Windows programs, MIDI files and MS-DOS games.
#pragma once
#include <string>
namespace HostSoundFont
{
// Plays all MIDI with the instruments of the SoundFont 2 file at `path` from
// now on, also in programs that are running; an empty path goes back to the
// tones of the synthesizer. False, with a sentence for the person in `error`
// and nothing changed, when the file cannot be used.
bool Choose(const std::string &path, std::string &error);
// The same for an extra SoundFont on top of that one, the User Bank 1 of an
// AWE32: its bank 0 answers as bank 1, its bank 1 as bank 2 and so on. It
// sounds while a SoundFont of Choose does; the built-in tones have no banks.
bool ChooseExtra(const std::string &path, std::string &error);
} // namespace HostSoundFont
