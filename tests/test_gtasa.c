/* The vehicle that a fighter leaves character select on, from a made up one in the form of the console. */
#include <math.h>
#include <stdlib.h>
#include <unistd.h>

#include "core/skin.h"
#include "core/store.h"
#include "core/system.h"
#include "disc/disc.h"
#include "games/games.h"
#include "games/gtasa/gtasa.h"
#include "made_disc.h"
#include "moa_example_mods.h"
#include "test.h"

/* The parts of the made vehicle. A wheel reaches a quarter of a metre from its axle. */
static const struct {
    const char *name;
    int parent;
    double at[3];
    bool shown;
} PARTS[] = {{"frame", -1, {0, 0, 0.1}, true},          {"ped_frontseat", 0, {0, -0.3, 0.4}, false}, {"wheel_front", 0, {0, 0.5, -0.2}, true},
             {"wheel_rear", 0, {0, -0.5, -0.2}, true}, {"chainset", 0, {0, 0, 0}, true},            {"frame_vlo", 0, {0, 0, 0}, true}};

/* A chunk of a kind around the bytes of a buffer. */
static void put_chunk(Buffer *out, uint32_t kind, const Buffer *body)
{
    put_le32(out, kind);
    put_le32(out, (uint32_t)body->size);
    put_le32(out, 0);
    put_bytes(out, bytes_of(body));
}

static void put_words(Buffer *out, uint32_t kind, const uint32_t *words, size_t count)
{
    Buffer body = {0};
    for (size_t i = 0; i < count; i++) {
        put_le32(&body, words[i]);
    }
    put_chunk(out, kind, &body);
}

/* A strip of five corners in two batches: places, texture places and normals, each sent to its own address. The second batch has the last
 * two corners of the first one again, then the fifth corner, and then a row of left over bytes. */
static Buffer made_chain(unsigned normals)
{
    static const int places[8][4] = {{0, -256, 0, -32768}, {0, 0, 256, -32768}, {0, 0, -256, 0}, {0, 256, 0, 0},
                                     {0, 0, -256, -32768}, {0, 256, 0, -32768}, {64, 0, 256, 0}, {9999, 9999, 9999, 0}};
    Buffer stream = {0}, out = {0};
    for (size_t batch = 0; batch < 2; batch++) {
        put_le32(&stream, 0x6D040000); /* four rows of four 16 bit numbers to address 0 */
        for (size_t i = 0; i < 16; i++) {
            put_le16(&stream, (uint16_t)places[4 * batch + i / 4][i % 4]);
        }
        put_le32(&stream, 0x65040001); /* four of two */
        for (unsigned i = 0; i < 4; i++) {
            put_le16(&stream, 4096 * (i & 1));
            put_le16(&stream, 4096 * (i >> 1));
        }
        put_le32(&stream, 0x6E040000 | normals); /* four of four 8 bit ones */
        for (unsigned i = 0; i < 4; i++) {
            put_le32(&stream, 127);
        }
    }
    put_zeros(&stream, -stream.size % 16);
    put_le32(&out, (uint32_t)(stream.size / 16) | 6U << 28U); /* the last tag of a chain */
    put_zeros(&out, 12);
    put_bytes(&out, bytes_of(&stream));
    return out;
}

static Buffer made_geometry(uint32_t flags, unsigned normals, uint32_t corners)
{
    Buffer out = {0}, material = {0}, materials = {0}, extension = {0}, native = {0};
    Buffer chain = made_chain(normals);
    put_words(&out, 0x01, (const uint32_t[]){flags, 2, 4, 1}, 4);
    put_words(&material, 0x01, (const uint32_t[]){0, 0xFF00FF3C, 0, 0}, 4);
    put_words(&materials, 0x01, (const uint32_t[]){1, UINT32_MAX}, 2);
    put_chunk(&materials, 0x07, &material);
    put_chunk(&out, 0x08, &materials);
    put_words(&extension, 0x50E, (const uint32_t[]){1, 1, corners, corners, 0}, 5);
    put_words(&native, 0x01, nullptr, 0);
    put_le32(&native, 4);
    put_le32(&native, (uint32_t)chain.size);
    put_le32(&native, 0);
    put_bytes(&native, bytes_of(&chain));
    put_chunk(&extension, 0x510, &native);
    put_chunk(&out, 0x03, &extension);
    return out;
}

static Bytes made_vehicle(uint32_t flags, unsigned normals, uint32_t corners)
{
    Buffer out = {0}, clump = {0}, frames = {0}, rows = {0}, names = {0}, shapes = {0}, atomics = {0};
    const Buffer shape = made_geometry(flags, normals, corners);
    put_le32(&rows, COUNT(PARTS));
    for (size_t i = 0; i < COUNT(PARTS); i++) {
        Buffer name = {0}, plugin = {0};
        for (size_t k = 0; k < 9; k++) {
            put_f32(&rows, k % 4 == 0);
        }
        for (size_t k = 0; k < 3; k++) {
            put_f32(&rows, PARTS[i].at[k]);
        }
        put_le32(&rows, (uint32_t)PARTS[i].parent);
        put_le32(&rows, 0);
        put_text(&name, PARTS[i].name);
        put_chunk(&plugin, 0x0253F2FE, &name);
        put_chunk(&names, 0x03, &plugin);
        if (PARTS[i].shown) {
            Buffer atomic = {0};
            put_words(&atomic, 0x01, (const uint32_t[]){(uint32_t)i, 0, 5, 0}, 4);
            put_chunk(&atomics, 0x14, &atomic);
        }
    }
    put_chunk(&frames, 0x01, &rows);
    put_bytes(&frames, bytes_of(&names));
    put_chunk(&clump, 0x0E, &frames);
    put_words(&shapes, 0x01, (const uint32_t[]){1}, 1);
    put_chunk(&shapes, 0x0F, &shape);
    put_chunk(&clump, 0x1A, &shapes);
    put_bytes(&clump, bytes_of(&atomics));
    put_chunk(&out, 0x10, &clump);
    return bytes_of(&out);
}

enum { RIGID = 0x01010077 };

static bool near(double a, double b) { return fabs(a - b) < 1e-5; }

static void a_vehicle_gives_its_parts(void)
{
    PropParts parts = prop_read(made_vehicle(RIGID, 3, 5));
    CHECK(parts.count == COUNT(PARTS));
    const PropPart *wheel = &parts.items[2];
    CHECK(!strcmp(wheel->name, "wheel_front") && wheel->parent == 0 && near(wheel->at.v[1], 0.5) && near(wheel->at.v[2], -0.1));
    CHECK(wheel->surfaces.count == 1 && parts.items[1].surfaces.count == 0);
    CHECK(parts.items[5].surfaces.count == 0); /* the mesh for afar */
    const PropSurface *surface = &wheel->surfaces.items[0];
    CHECK(!surface->texture && surface->colour[0] == 60 && surface->colour[1] == 255);
    /* Four corners, then two again and the fifth. The left over row is no corner. */
    CHECK(surface->mesh.count == 7 && surface->mesh.faces.count == 3);
    CHECK(near(surface->mesh.items[6].position.v[0], 0.0625));
    vehicle_paint(&parts, bytes_text("# paints\ncol\n1,2,3\t# 0 dark\n40.50,60 # 1 blue\nend\ncar\nbikes, 0,0\nbike, 1,0, 0,0\nend\n"), "bike");
    CHECK(surface->colour[0] == 40 && surface->colour[2] == 60);
    REFUSED("has no vehicle", vehicle_paint(&parts, bytes_text("col\n1,2,3\nend\ncar\nend\n"), "bike"));
    REFUSED("are not in the list", vehicle_paint(&parts, bytes_text("col\n1,2,3\nend\ncar\nbike, 0,7\nend\n"), "bike"));
    CHECK(near(surface->mesh.items[1].position.v[2], 0.25) && near(surface->mesh.items[3].uv[1], 1));
    CHECK(near(ride_seat(&parts), 0.85));
}

static void a_vehicle_of_another_form_is_refused(void)
{
    REFUSED("a batch does not hold", (void)prop_read(made_vehicle(RIGID, 2, 5)));
    REFUSED("lack 1 corners", (void)prop_read(made_vehicle(RIGID, 3, 7)));
    REFUSED("do not give a rigid mesh", (void)prop_read(made_vehicle(RIGID | 0x08, 3, 5)));
    REFUSED("do not give a rigid mesh", (void)prop_read(made_vehicle(0x77, 3, 5)));
}

static void a_ride_leaves_on_its_wheels(void)
{
    const Source source = {.sha256 = "0"};
    Pack pack = pack_new("made", &source, "made", "1");
    PropParts parts = prop_read(made_vehicle(RIGID, 3, 5));
    TrackKey keys[] = {{.time = 0, .place = {.turn = {{0, 0, 0, 1}}}}, {.time = 60, .place = {.turn = {{0, 0, 0, 1}}}}};
    BoneTrack track = {.keys = keys, .count = 2};
    const Animation pedal = {.name = "pedal", .number = 12, .tracks = &track, .count = 1};
    const Ride ride = {.name = "bike", .clip = "move-0012", .animation = &pedal, .vehicle = &parts};
    Json *sources = json_list();
    json_push(sources, disc_row("MADE.IMG", "bike.dff", 0, bytes_text("bike")));
    ride_write(&pack, &ride, "rider", sources);
    const Json *leave = pack_json(&pack, "data/made/rider/select_exit.json"), *prop = json_get(leave, "prop");
    CHECK(!strcmp(json_get_text(leave, "move"), "move-0012") && !strcmp(json_get_text(prop, "model"), "models/made/bike.glb"));
    /* The wheels stand on the ground, and the seat over the place of the rider. */
    const Json *at = json_get(prop, "position"), *rolling = json_get(prop, "rolling"), *path = json_get(leave, "path");
    CHECK(near(json_number(at->items[1]), 0.35) && near(json_number(at->items[2]), 0.3));
    CHECK(rolling->count == 3 && near(json_number(json_get(rolling->items[0], "radius")), 0.25));
    /* The crank turns once in the second that the clip takes. */
    const Json *last = path->items[path->count - 1];
    double speed = json_number(json_get(last, "position")->items[0]) / json_number(json_get(last, "time"));
    CHECK(fabs(json_number(json_get(rolling->items[2], "radius")) * 2 * M_PI - speed) < 1e-3);
    Bytes blob;
    const Json *model = glb_parts(pack_bytes(&pack, "models/made/bike.glb"), &blob), *nodes = json_get(model, "nodes");
    CHECK(nodes->count == COUNT(PARTS) && json_get(nodes->items[0], "children")->count == 5);
    CHECK(json_get(model, "meshes")->count == 4 && !json_find(model, "images"));
    const Json *way = json_get(nodes->items[2], "translation");
    CHECK(near(json_number(way->items[1]), -0.2) && near(json_number(way->items[2]), 0.5)); /* y is up and the front is +z */
}

/* ---- the releases of the disc ---- */

static void write_image(const char *path, Bytes data)
{
    FILE *file = file_open(path, FILE_TO_WRITE);
    bool whole = fwrite(data.data, 1, data.size, file) == data.size;
    NEED(!fclose(file) && whole, "a file of the test cannot be written");
}

/* Every file that the converter reads, and before them the boot program. */
static const char *const DISC_FILES[] = {nullptr,
                                         "MODELS/PLAYER.IMG",
                                         "MODELS/GTA3.IMG",
                                         "MODELS/GENERIC/VEHICLE.TXD",
                                         "ANIM/PED.IFP",
                                         "DATA/CARCOLS.DAT",
                                         "AUDIO/CONFIG/PAKFILES.DAT",
                                         "AUDIO/CONFIG/BANKLKUP.DAT"};

/* A made disc of the volume of the game that boots a program and holds the first of its files. */
static Bytes made_release(const char *boot, size_t files)
{
    const char *paths[COUNT(DISC_FILES)];
    memcpy(paths, DISC_FILES, sizeof paths);
    paths[0] = boot;
    return made_tree("SAN_ANDREAS", paths, files);
}

static const struct {
    const char *boot, *serial;
} RETAIL[] = {{"SLUS_209.46", "SLUS-20946"}, {"SLES_525.41", "SLES-52541"}, {"SLES_529.27", "SLES-52927"},
              {"SLPM_659.84", "SLPM-65984"}, {"SLPM_667.88", "SLPM-66788"}, {"SLPM_552.92", "SLPM-55292"}};

static char folder[32];
static const char *const IMAGES[] = {"disc.iso", "disc.bin", "disc.cue", "disc.chd", "disc.zip", "cache/moa_example_mods.seen"};

static const char *in_folder(const char *name) { return text("%s/%s", folder, name); }

static void open_folder(void)
{
    memcpy(folder, "/tmp/moa-mods-sa-XXXXXX", 24);
    NEED(mkdtemp(folder), "no folder for the test");
}

static void close_folder(void)
{
    for (size_t i = 0; i < COUNT(IMAGES); i++) {
        file_delete(in_folder(IMAGES[i]));
    }
    (void)rmdir(in_folder("cache"));
    CHECK(!rmdir(folder));
}

static bool identified(const char *name, MoaModsStatus status, const char *serial)
{
    static MoaModsRom rom;
    const MoaModsStatus answer = moa_mods_identify(in_folder(name), &rom);
    return answer == status && (serial ? !strcmp(rom.id, "gtasa") && !strcmp(rom.serial, serial) : !rom.id);
}

/* A revision that no edition lists, such as USA v1.00, is known by its boot program, in every form of its image. */
static void each_retail_release_is_known_in_every_form(void)
{
    open_folder();
    for (size_t i = 0; i < COUNT(RETAIL); i++) {
        const Bytes iso = made_release(RETAIL[i].boot, COUNT(DISC_FILES));
        write_image(in_folder("disc.iso"), iso);
        write_image(in_folder("disc.bin"), made_bin(iso, 24));
        write_image(in_folder("disc.cue"), bytes_text("FILE \"disc.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n"));
        write_image(in_folder("disc.chd"), made_chd(iso));
        const MadeFile zipped[] = {{"game.iso", iso}};
        write_image(in_folder("disc.zip"), made_zip(zipped, 1, false));
        for (size_t k = 0; k < 5; k++) {
            CHECK(identified(IMAGES[k], MOA_MODS_OK, RETAIL[i].serial));
        }
    }
    close_folder();
}

static void the_listed_editions_of_the_usa_stay_known(void)
{
    static const char *const names[] = {"USA v1.03", "USA v3.00"};
    CHECK(gtasa_converter.edition_count == COUNT(names));
    for (size_t i = 0; i < gtasa_converter.edition_count; i++) {
        const Edition *edition = edition_known(&gtasa_converter, gtasa_converter.editions[i].mark);
        CHECK(edition && !strcmp(edition->name, names[i]) && !strcmp(edition->serial, "SLUS-20946"));
    }
    CHECK(!release_booted(&gtasa_converter, nullptr) && !release_booted(&gtasa_converter, "SCUS_209.46"));
}

static void a_demo_or_a_disc_that_lacks_files_is_refused(void)
{
    open_folder();
    write_image(in_folder("disc.iso"), made_release("SLED_530.27", COUNT(DISC_FILES)));
    CHECK(identified("disc.iso", MOA_MODS_UNSUPPORTED, "SLUS-20946")); /* the row that a list shows for the game */
    for (size_t files = 1; files < COUNT(DISC_FILES); files++) {
        write_image(in_folder("disc.iso"), made_release("SLES_525.41", files));
        CHECK(identified("disc.iso", MOA_MODS_DAMAGED, "SLES-52541"));
    }
    const Bytes whole = made_release("SLUS_209.46", COUNT(DISC_FILES));
    write_image(in_folder("disc.iso"), cut(whole, 0, whole.size / 2));
    CHECK(identified("disc.iso", MOA_MODS_UNKNOWN, nullptr));
    close_folder();
}

static void a_scan_remembers_a_release_and_passes_a_damaged_one(void)
{
    static MoaModsScan scan;
    open_folder();
    const MoaModsFolders folders = {.roms = folder, .user = folder};
    write_image(in_folder("disc.iso"), made_release("SLES_525.41", COUNT(DISC_FILES) - 1));
    CHECK(moa_mods_scan(&folders, nullptr, nullptr, &scan) == MOA_MODS_OK && !scan.count);
    write_image(in_folder("disc.chd"), made_chd(made_release("SLPM_659.84", COUNT(DISC_FILES))));
    for (size_t run = 0; run < 2; run++) { /* the second scan reads the memory of the first */
        CHECK(moa_mods_scan(&folders, nullptr, nullptr, &scan) == MOA_MODS_OK && scan.count == 1 && !strcmp(scan.roms[0].serial, "SLPM-65984") &&
              !strcmp(scan.roms[0].path, in_folder("disc.chd")));
    }
    close_folder();
}

/* A made game with one listed disc, which reads a disc as San Andreas does and stops where the conversion would start. */
static Edition listed[] = {{.sha256 = "0", .serial = "SLUS-20946"}};
static const Edition releases[] = {{.serial = "SLUS-20946"}};

static Source read_made(const char *path)
{
    Disc *disc = disc_open(path);
    Source out = {.sha256 = disc_prove(disc), .disc = disc};
    out.identity = JSON_NEW({"sha256", json_text(out.sha256)});
    return out;
}

static void convert_nothing(Pack *pack) { fail("the conversion of %s starts", pack->id); }

static const Converter MADE = {.id = "made", .version = "1", .title = "Made", .editions = listed, .edition_count = COUNT(listed),
                               .releases = releases, .release_count = COUNT(releases), .read = read_made, .convert = convert_nothing};

static void a_build_takes_a_release_but_no_damaged_dump_of_a_listed_disc(void)
{
    open_folder();
    write_image(in_folder("disc.iso"), made_release("SLUS_209.46", COUNT(DISC_FILES)));
    listed[0].mark = "another disc";
    REFUSED("the conversion of made starts", (void)pack_build(&MADE, in_folder("disc.iso")));
    listed[0].mark = disc_mark(disc_open(in_folder("disc.iso")));
    REFUSED("no good dump", (void)pack_build(&MADE, in_folder("disc.iso")));
    write_image(in_folder("disc.iso"), made_release("SLED_530.27", COUNT(DISC_FILES)));
    REFUSED("no good dump", (void)pack_build(&MADE, in_folder("disc.iso")));
    store_close_all();
    close_folder();
}

TestList gtasa_tests(void)
{
    static const Test tests[] = {
        {"each_retail_release_is_known_in_every_form", each_retail_release_is_known_in_every_form},
        {"the_listed_editions_of_the_usa_stay_known", the_listed_editions_of_the_usa_stay_known},
        {"a_demo_or_a_disc_that_lacks_files_is_refused", a_demo_or_a_disc_that_lacks_files_is_refused},
        {"a_scan_remembers_a_release_and_passes_a_damaged_one", a_scan_remembers_a_release_and_passes_a_damaged_one},
        {"a_build_takes_a_release_but_no_damaged_dump_of_a_listed_disc", a_build_takes_a_release_but_no_damaged_dump_of_a_listed_disc},
        {"a_vehicle_gives_its_parts", a_vehicle_gives_its_parts},
        {"a_vehicle_of_another_form_is_refused", a_vehicle_of_another_form_is_refused},
        {"a_ride_leaves_on_its_wheels", a_ride_leaves_on_its_wheels},
    };
    return (TestList){tests, COUNT(tests)};
}
