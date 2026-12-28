/* The digests of an overlay.json after a change of the ground, on a list and a pack made in code. */
#include "core/json.h"
#include "core/relist.h"
#include "core/sha256.h"
#include "test.h"

static const char OLD_FILE[] = "1111111111111111111111111111111111111111111111111111111111111111";
static const char OLD_BASE[] = "2222222222222222222222222222222222222222222222222222222222222222";
static const char OLD_CUE[] = "3333333333333333333333333333333333333333333333333333333333333333";

static Bytes overlay_bytes(const char *list, const char *file)
{
    CHECK(!strcmp(list, "made/overlay.json") && strcmp(file, "cue.json"));
    return bytes_text(file);
}

static const char *made_list(const char *second_base)
{
    return text("{\"files\": [\n"
                " {\"file\": \"nav.bin\", \"sha256\": \"%s\", \"base\": {\"path\": \"levels/a/collision.bin\", \"sha256\": \"%s\"}},\n"
                " {\"base\": {\"sha256\": \"%s\", \"path\": \"%s\"}, \"file\": \"cue.json\", \"sha256\": \"%s\"}\n]}\n",
                OLD_FILE, OLD_BASE, OLD_CUE, second_base, OLD_CUE);
}

static ZipFiles made_pack(void)
{
    ZipFiles out = {0};
    PUSH(&out, (ZipFile){"levels/a/collision.bin", bytes_text("new ground")});
    return out;
}

static void only_the_digests_of_levels_change(void)
{
    ZipFiles pack = made_pack();
    const char *before = made_list("source");
    Bytes after = relist(bytes_text(before), &pack, "made/overlay.json", overlay_bytes);
    CHECK(after.size == strlen(before));
    const Json *files = json_get(json_read(after, "made"), "files");
    CHECK(!strcmp(json_get_text(files->items[0], "sha256"), sha256_text(bytes_text("nav.bin"))));
    CHECK(!strcmp(json_get_text(json_get(files->items[0], "base"), "sha256"), sha256_text(bytes_text("new ground"))));
    CHECK(!strcmp(json_get_text(files->items[1], "sha256"), OLD_CUE));
    CHECK(!strcmp(json_get_text(json_get(files->items[1], "base"), "sha256"), OLD_CUE));
    size_t other = 0;
    for (size_t i = 0; i < after.size; i++) {
        other += after.data[i] != (uint8_t)before[i];
    }
    CHECK(other > 0 && other <= 128);
}

static void a_level_that_the_pack_lacks_is_refused(void)
{
    ZipFiles pack = {0};
    REFUSED("the pack holds no levels/a/collision.bin", (void)relist(bytes_text(made_list("source")), &pack, "made/overlay.json", overlay_bytes));
}

TestList relist_tests(void)
{
    static const Test tests[] = {
        {"only_the_digests_of_levels_change", only_the_digests_of_levels_change},
        {"a_level_that_the_pack_lacks_is_refused", a_level_that_the_pack_lacks_is_refused},
    };
    return (TestList){tests, COUNT(tests)};
}
