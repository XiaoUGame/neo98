// SPDX-License-Identifier: GPL-2.0-or-later
// SoundFont 2 files for the MIDI synthesizer, played by TinySoundFont (MIT),
// which the pinned tree of DOSBox Pure carries.
//
// One file is loaded for the whole process. Every synthesizer gets a player of
// its own on it, and the samples stay in memory until the last player of an
// old file is gone. TinySoundFont believes the tables of a file; Check reads
// them first, so a damaged file is refused instead of read out of bounds.
#include "host_soundfont.h"
#include "../src/sound.h"
#include "../src/sound_synth.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>
#define TSF_IMPLEMENTATION
#define TSF_STATIC
#define TSF_NO_STDIO
// A sample that ends with the last one of the file is blended with the one
// behind it: the memory goes on a little, with silence.
#define TSF_MALLOC(bytes) calloc(1, size_t(bytes) + 16)
#define TSF_REALLOC realloc
#define TSF_FREE free
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#endif
#include "../third_party/dosbox-pure/src/gui/tsf.h"
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace HostSoundFont
{
namespace
{
using U = unsigned;
// Enough for a dense piece on instruments of several layers. The voices are
// made when the player is, so no note allocates memory.
constexpr int Voices = 160;
constexpr long Largest = 1024L * 1024 * 1024;

std::mutex font_lock; // the font and the count of its players
tsf *font = nullptr;

struct Player final : Sound::Instruments
{
    tsf *sound;
    explicit Player(tsf *of) : sound(of) {}
    ~Player() override
    {
        std::lock_guard<std::mutex> hold(font_lock);
        tsf_close(sound);
    }
    void Message(U status, U data1, U data2) override
    {
        const int channel = int(status & 0xf);
        switch (status & 0xf0)
        {
        case 0x80: tsf_channel_note_off(sound, channel, int(data1)); break;
        case 0x90: tsf_channel_note_on(sound, channel, int(data1), float(data2) / 127.0f); break;
        case 0xb0: tsf_channel_midi_control(sound, channel, int(data1), int(data2)); break;
        case 0xc0: tsf_channel_set_presetnumber(sound, channel, int(data1), channel == 9); break;
        case 0xe0: tsf_channel_set_pitchwheel(sound, channel, int(data2 << 7 | data1)); break;
        default: break;
        }
    }
    void AllNotesOff() override { tsf_note_off_all(sound); }
    void Render(short *out, U frames) override { tsf_render_short(sound, out, int(frames), 0); }
    bool Sounding() const override { return tsf_active_voice_count(sound) != 0; }
};
Sound::Instruments *Create()
{
    std::lock_guard<std::mutex> hold(font_lock);
    tsf *copy = font ? tsf_copy(font) : nullptr;
    if (!copy) return nullptr;
    if (!tsf_set_max_voices(copy, Voices)) { tsf_close(copy); return nullptr; }
    return new Player(copy);
}

U Word(const unsigned char *at) { return U(at[0]) | U(at[1]) << 8; }
U Long(const unsigned char *at) { return Word(at) | Word(at + 2) << 16; }
struct Table { const unsigned char *data = nullptr; U count = 0; };

// The structure of the file: the chunks lie inside each other, every index
// points into the table it is for, and the samples into the sample data.
bool Check(const std::vector<unsigned char> &file, std::string &error)
{
    const size_t size = file.size();
    const unsigned char *bytes = file.data();
    if (size < 12 || memcmp(bytes, "RIFF", 4) || memcmp(bytes + 8, "sfbk", 4))
    { error = "This is not a SoundFont file."; return false; }
    static const struct { const char *name; U bytes; } kinds[] = {{"phdr", 38}, {"pbag", 4}, {"pmod", 10}, {"pgen", 4}, {"inst", 22},
                                                                  {"ibag", 4}, {"imod", 10}, {"igen", 4}, {"shdr", 46}};
    Table tables[9];
    enum { Phdr, Pbag, Pmod, Pgen, Inst, Ibag, Imod, Igen, Shdr };
    U version = 0, samples = 0;
    error = "The SoundFont file is damaged or incomplete.";
    if (Long(bytes + 4) > size - 8) return false;
    const size_t riff = 8 + size_t(Long(bytes + 4));
    for (size_t at = 12; at + 8 <= riff;)
    {
        const size_t length = Long(bytes + at + 4), body = at + 8;
        if (length > riff - body) return false;
        if (memcmp(bytes + at, "LIST", 4) || length < 4) return false;
        for (size_t in = body + 4; in + 8 <= body + length;)
        {
            const size_t part = Long(bytes + in + 4), data = in + 8;
            if (part > body + length - data) return false;
            if (!memcmp(bytes + in, "ifil", 4) && part >= 4) version = Word(bytes + data);
            else if (!memcmp(bytes + in, "smpl", 4)) samples = U(part / 2);
            for (U kind = 0; kind < 9; ++kind)
                if (!memcmp(bytes + in, kinds[kind].name, 4))
                {
                    if (part % kinds[kind].bytes || tables[kind].data) return false;
                    tables[kind] = {bytes + data, U(part / kinds[kind].bytes)};
                }
            in = data + part;
        }
        at = body + length;
    }
    if (version == 1) { error = "This is a SoundFont 1 file (SBK). Only SoundFont 2 files (SF2) can be played."; return false; }
    if (version > 2) { error = "This SoundFont has compressed samples (SF3). Only SoundFont 2 files (SF2) can be played."; return false; }
    if (version != 2 || !samples) return false;
    // The last entry of every table only marks its end.
    for (const auto &table : tables)
        if (!table.data || !table.count) return false;
    if (tables[Phdr].count < 2 || tables[Inst].count < 2 || tables[Shdr].count < 2) return false;
    // The start of each entry in the next table, in order and inside it.
    const auto ordered = [&](const Table &from, U entry, U offset, const Table &to) {
        U before = 0;
        for (U i = 0; i < from.count; ++i)
        {
            const U index = Word(from.data + size_t(i) * entry + offset);
            if (index < before || index >= to.count) return false;
            before = index;
        }
        return true;
    };
    if (!ordered(tables[Phdr], 38, 24, tables[Pbag]) || !ordered(tables[Pbag], 4, 0, tables[Pgen]) ||
        !ordered(tables[Pbag], 4, 2, tables[Pmod]) || !ordered(tables[Inst], 22, 20, tables[Ibag]) ||
        !ordered(tables[Ibag], 4, 0, tables[Igen]) || !ordered(tables[Ibag], 4, 2, tables[Imod]))
        return false;
    const auto refers = [](const Table &generators, U kind, const Table &to) {
        for (U i = 0; i + 1 < generators.count; ++i)
            if (Word(generators.data + size_t(i) * 4) == kind && Word(generators.data + size_t(i) * 4 + 2) + 1 >= to.count) return false;
        return true;
    };
    if (!refers(tables[Pgen], 41, tables[Inst]) || !refers(tables[Igen], 53, tables[Shdr])) return false;
    for (U i = 0; i + 1 < tables[Shdr].count; ++i)
    {
        const unsigned char *sample = tables[Shdr].data + size_t(i) * 46;
        if (Word(sample + 44) & 0x8000) continue; // in the ROM of a sound card
        const U start = Long(sample + 20), end = Long(sample + 24), loop = Long(sample + 28), loop_end = Long(sample + 32);
        if (start > end || end > samples || loop > samples || loop_end > samples) return false;
    }
    error.clear();
    return true;
}
} // namespace

bool Choose(const std::string &path, std::string &error)
{
    error.clear();
    tsf *next = nullptr;
    if (!path.empty())
    {
        std::vector<unsigned char> file;
        {
            const std::unique_ptr<FILE, int (*)(FILE *)> in(fopen(path.c_str(), "rb"), fclose);
            long size = -1;
            if (in && !fseek(in.get(), 0, SEEK_END)) size = ftell(in.get());
            if (size < 0 || fseek(in.get(), 0, SEEK_SET)) { error = "The SoundFont file could not be read."; return false; }
            if (size > Largest) { error = "The SoundFont file is larger than 1 GB."; return false; }
            file.resize(size_t(size));
            if (size && fread(file.data(), 1, file.size(), in.get()) != file.size()) { error = "The SoundFont file could not be read."; return false; }
        }
        if (!Check(file, error)) return false;
        next = tsf_load_memory(file.data(), int(file.size()));
        if (!next || !tsf_get_presetcount(next))
        {
            tsf_close(next);
            error = "The SoundFont file is damaged or incomplete.";
            return false;
        }
        tsf_set_output(next, TSF_STEREO_INTERLEAVED, int(Sound::OutputRate), 0.0f);
    }
    {
        std::lock_guard<std::mutex> hold(font_lock);
        std::swap(font, next);
        tsf_close(next);
    }
    Sound::SetInstruments(path.empty() ? nullptr : Create);
    return true;
}
} // namespace HostSoundFont
