/* Which game a file holds, and the characters that the wizard lists for it. */
#include <stdlib.h>
#include <unistd.h>

#include "core/sha256.h"
#include "core/zip.h"
#include "games/games.h"
#include "install/install.h"
#include "install/roms.h"
#include "test.h"

static const char *made_character(size_t index)
{
    static const char *const names[] = {"Ada", "Bo"};
    return index < COUNT(names) ? names[index] : nullptr;
}

/* Reads bytes as a file for one made game, whose source has a digest. */
static Rom read_as_file(Bytes data, const char *sha256)
{
    char path[] = "/tmp/modinstaller-rom-XXXXXX";
    int file = mkstemp(path);
    NEED(file >= 0 && write(file, data.data, data.size) == (ssize_t)data.size && !close(file), "the test file cannot be written");
    const char *const sources[] = {sha256};
    const Converter game = {.id = "made", .title = "Made", .sources = sources, .source_count = 1, .character = made_character};
    Rom out;
    rom_read_for((const Converter *const[]){&game}, 1, path, &out);
    CHECK(!strcmp(out.path, path));
    out.converter = out.converter == &game ? &turok1_converter : nullptr; /* the made game ends here */
    (void)unlink(path);
    return out;
}

static bool is_recognized(const Rom *rom)
{
    return rom->converter && rom->character_count == 2 && !strcmp(rom->characters[0], "Ada") && !strcmp(rom->characters[1], "Bo") &&
           !rom->reason[0];
}

static bool is_refused(const Rom *rom, const char *reason)
{
    if (!strstr(rom->reason, reason)) {
        printf("the reason is: %s\n", rom->reason);
        return false;
    }
    return !rom->converter && !rom->character_count;
}

/* The bytes of a cartridge as another dumper stores them. */
static Bytes in_order(Bytes image, const size_t order[static 4])
{
    uint8_t *out = mem(image.size, 1);
    for (size_t i = 0; i < image.size; i++) {
        out[i] = image.data[i / 4 * 4 + order[i % 4]];
    }
    return (Bytes){out, image.size};
}

static void a_cartridge_is_recognized_in_every_form_of_its_file(void)
{
    Bytes image = made_cartridge(0x1000);
    const char *sha256 = sha256_text(image);
    Rom plain = read_as_file(image, sha256), swapped = read_as_file(in_order(image, (size_t[]){1, 0, 3, 2}), sha256);
    Rom little = read_as_file(in_order(image, (size_t[]){3, 2, 1, 0}), sha256);
    ZipFiles files = {0};
    PUSH(&files, (ZipFile){"game.z64", image});
    Rom zipped = read_as_file(zip_write(&files), sha256);
    CHECK(is_recognized(&plain) && is_recognized(&swapped) && is_recognized(&little) && is_recognized(&zipped));
}

static void a_disc_is_recognized_by_its_file(void)
{
    Bytes disc = bytes_text("MComprHD and the rest of a disc");
    Rom good = read_as_file(disc, sha256_text(disc)), other = read_as_file(disc, sha256_text(bytes_text("other")));
    CHECK(is_recognized(&good));
    CHECK(is_refused(&other, "This disc is no release"));
}

static void a_file_that_no_game_takes_has_a_reason(void)
{
    const char *sha256 = sha256_text(bytes_text("other"));
    Rom other = read_as_file(made_cartridge(0x1000), sha256), words = read_as_file(bytes_text("no game"), sha256);
    CHECK(is_refused(&other, "The cartridge NTST, revision"));
    CHECK(is_refused(&words, "no Nintendo 64 image"));
    Rom missing;
    rom_read("/tmp/modinstaller-no-such-file.z64", &missing);
    CHECK(is_refused(&missing, "cannot be opened"));
}

static bool lists(const Converter *game, const char *names)
{
    const char *joined = "";
    for (size_t i = 0; game->character(i); i++) {
        joined = text("%s%s%s", joined, i ? ", " : "", game->character(i));
        NEED(strlen(game->character(i)) < ROM_NAME && i < ROM_CHARACTERS, "a name does not fit the list");
    }
    if (strcmp(joined, names) != 0) {
        printf("%s lists: %s\n", game->id, joined);
        return false;
    }
    return true;
}

static void each_game_lists_the_characters_of_its_pack(void)
{
    CHECK(lists(&turok1_converter, "Turok, Campaigner, Longhunter, Soldier"));
    CHECK(lists(&turok2_converter, "Turok, Adon, Gant, Flesh Eater, Purr Lin, End Trail, Fireborn, Iggy, Campaigner, Telset"));
    CHECK(lists(&turok3_converter, "Danielle, Joseph, Joshua, Adon, Spawn, Spawn Grunt, Guard, Warrior, Ancient, Scientist, Legionnaire, Magmite, "
                                   "Lost One, Infestoid, Slave, SWAT, Raptor"));
    CHECK(lists(&gtasa_converter, "Carl Johnson, Big Smoke"));
    size_t count;
    const Converter *const *games = converters(&count);
    CHECK(count == 4 && games[0] == &turok1_converter && games[3] == &gtasa_converter);
}

#define TEST(name) {#name, name}
TestList roms_tests(void)
{
    static const Test tests[] = {TEST(a_cartridge_is_recognized_in_every_form_of_its_file), TEST(a_disc_is_recognized_by_its_file),
                                 TEST(a_file_that_no_game_takes_has_a_reason), TEST(each_game_lists_the_characters_of_its_pack)};
    return (TestList){tests, COUNT(tests)};
}
