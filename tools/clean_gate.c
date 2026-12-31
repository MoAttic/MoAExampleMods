#include "clean_gate.h"

#include "core/schema.h"

enum { LARGEST = 1 << 20, LONGEST_LINE = 2000, VOLUME_AT = 0x8001 };
static const char NAV_MARK[] = "MTNV"; /* the header of a navmesh, the one binary file allowed */
static const char NAV_PATH[] = "overlays/[a-z0-9_-]+/nav/[a-z0-9][a-z0-9_-]{0,63}/navmesh\\.bin";
static const char BANNER_PATH[] = "docs/assets/motech-example-mods-banner.png";
/* the achievement badges of the sample mod, drawn for this repository */
static const char BADGE_PATH[] = "examples/mods/Arcade/textures/arcade/(first_win|hundred_kills)\\.png";
static const char PNG_MARK[] = "\x89PNG\r\n\x1a\n"; /* the header of the banner and the badges, the pictures allowed */

static const struct {
    const char *mark;
    size_t size;
    const char *what;
} MARKS[] = {
    {"\x89PNG", 4, "a PNG image"},
    {"\xff\xd8\xff", 3, "a JPEG image"},
    {"GIF8", 4, "a GIF image"},
    {"DDS ", 4, "a DDS texture"},
    {"\xabKTX", 4, "a KTX texture"},
    {"RIFF", 4, "a WAV or AVI file"},
    {"OggS", 4, "an Ogg file"},
    {"fLaC", 4, "a FLAC file"},
    {"ID3", 3, "an MP3 file"},
    {"MThd", 4, "a MIDI file"},
    {"VAGp", 4, "a VAG sound"},
    {"glTF", 4, "a glTF model"},
    {"\x80\x37\x12\x40", 4, "a cartridge image"},
    {"\x37\x80\x40\x12", 4, "a cartridge image"},
    {"\x40\x12\x37\x80", 4, "a cartridge image"},
    {"RNC\x01", 4, "a packed cartridge block"},
    {"RNC\x02", 4, "a packed cartridge block"},
    {"MComprHD", 8, "a CHD disc"},
    {"PK\x03\x04", 4, "an archive"},
    {"\x1f\x8b", 2, "an archive"},
    {"7z\xbc\xaf", 4, "an archive"},
    {"\x7f"
     "ELF",
     4, "a program"},
};

/* The bytes of the UTF-8 letter at a place, or 0 when it is none. */
static size_t letter_size(Bytes data, size_t at)
{
    uint8_t first = data.data[at];
    size_t size = first < 0x80 ? 1 : first >= 0xC2 && first < 0xE0 ? 2 : (first & 0xF0) == 0xE0 ? 3 : first >= 0xF0 && first < 0xF5 ? 4 : 0;
    for (size_t i = 1; i < size; i++) {
        if (at + i >= data.size || (data.data[at + i] & 0xC0) != 0x80) {
            return 0;
        }
    }
    return first ? size : 0;
}

const char *gate_judge(const char *path, Bytes data)
{
    if (!strcmp(path, BANNER_PATH) || pattern_fits(BADGE_PATH, path)) {
        if (data.size > LARGEST) {
            return "a file over 1 MiB";
        }
        return data.size >= 8 && !memcmp(data.data, PNG_MARK, 8) ? nullptr : "a picture without its PNG header";
    }
    for (size_t i = 0; i < COUNT(MARKS); i++) {
        if (data.size >= MARKS[i].size && !memcmp(data.data, MARKS[i].mark, MARKS[i].size)) {
            return MARKS[i].what;
        }
    }
    if (data.size >= VOLUME_AT + 5 && !memcmp(data.data + VOLUME_AT, "CD001", 5)) {
        return "a disc image";
    }
    if (data.size > LARGEST) {
        return "a file over 1 MiB";
    }
    if (pattern_fits(NAV_PATH, path)) {
        return data.size >= 4 && !memcmp(data.data, NAV_MARK, 4) ? nullptr : "a navmesh without its header";
    }
    size_t line = 0;
    for (size_t at = 0; at < data.size;) {
        size_t size = letter_size(data, at);
        if (!size) {
            return "binary content";
        }
        line = data.data[at] == '\n' ? 0 : line + 1;
        if (line > LONGEST_LINE) {
            return "a line over 2000 characters, which can hide content";
        }
        at += size;
    }
    return nullptr;
}
