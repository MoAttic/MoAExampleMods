/* The pack of the third source: the player character and Big Smoke. */
#include "games/gtasa/gtasa.h"

#include "core/audit.h"
#include "core/clip_patch.h"
#include "games/games.h"

static const char PLAYER[] = "MODELS/PLAYER.IMG", MODELS[] = "MODELS/GTA3.IMG", MOTIONS[] = "ANIM/PED.IFP";
static const char *const PACKAGES[] = {"swim.ifp", "baseball.ifp", "knife.ifp", "grenade.ifp"}; /* the entries of MODELS with more clips */
static const char BIKE[] = "bmx", PEDAL[] = "BMX_pedal"; /* what the player leaves character select on */
static const char PAINTS[] = "DATA/CARCOLS.DAT", VEHICLES[] = "MODELS/GENERIC/VEHICLE.TXD";

/* Clip of the pack to the animation of the game, the armed one where the game has it. The bay of character select shows how each fighter
 * stands at ease instead, which his look names. The overlay makes climb and shoot. The disc has no ladder, and no jump: its glide pose tears
 * a mesh that binds each vertex to one joint. He swings a bat as he does on the walk, a clip of the upper body alone, stabs with the thrust of
 * the knife and throws as he throws a grenade. */
static const struct {
    const char *clip, *animation;
} CLIPS[] = {
    {"portrait", nullptr},        {"idle_breath", "IDLE_armed"}, {"run", "run_armed"},        {"run_back", "GunMove_BWD"},
    {"strafe_left", "GunMove_L"}, {"strafe_right", "GunMove_R"}, {"swim_idle", "Swim_Tread"}, {"swim_forward", "Swim_Breast"},
    {"swing", "BAT_PART"},        {"stab", "knife_3"},           {"throw", "WEAPON_throw"},   {"pain", "HIT_walk"},
    {"death", "KO_shot_front"},
};

/* The body parts of the player as the story starts: mesh, then the textures that lie on each other, skin first. */
static const struct {
    const char *part, *skin, *cloth;
} OUTFIT[] = {{"head", "player_face", nullptr},
              {"vest", "player_torso", "vest"},
              {"jeans", "jeansdenim", nullptr},
              {"sneaker", "sneakerbincblk", nullptr},
              {"hands", "hands", nullptr}};

const char *const GTASA_FIGHTER_IDS[GTASA_FIGHTERS] = {"cj", "big_smoke"};
static const char *const NAMES[GTASA_FIGHTERS] = {"Carl Johnson", "Big Smoke"};

static const char *character(size_t index) { return index < GTASA_FIGHTERS ? NAMES[index] : nullptr; }

/* How character select shows a fighter. The bay is read on the portrait clip that the clip overlay makes. The jaw has a joint of its own,
 * which hangs under the frame of the head. */
typedef struct {
    const char *ease;  /* the animation of the bay */
    const char *still; /* the animation that the portrait takes a frame of */
    Preview bay;
    Framing face;
} Look;
static const Look PLAYER_LOOK = {"IDLE_stance", "IDLE_chat", {.yaw = 12, .zoom = 1.12, .right = 0.04, .up = -0.044},
                                 {.zoom = 0.98, .up = -0.06, .yaw = 30, .frame = 39}};
static const Look SMOKE_LOOK = {"Idlestance_fat", "IDLE_chat", {.yaw = -18, .zoom = 0.96, .right = -0.025, .up = -0.044},
                                {.zoom = 0.84, .up = -0.02, .yaw = -28, .pitch = -4, .frame = 108}};

/* The bike of the player and the clip of riding it. */
static Ride read_ride(DiscReader *reader)
{
    PropParts *parts = mem(1, sizeof *parts);
    Animations moves = {0};
    *parts = prop_read(reader_entry(reader, MODELS, text("%s.dff", BIKE)));
    vehicle_paint(parts, reader_file(reader, PAINTS), BIKE);
    animations_add(&moves, reader_entry(reader, MODELS, text("%s.ifp", BIKE)));
    for (size_t i = 0; i < moves.count; i++) {
        if (!strcmp(moves.items[i].name, PEDAL)) {
            return (Ride){.name = BIKE, .clip = text("move-%04d", moves.items[i].number), .animation = &moves.items[i], .vehicle = parts,
                          .dictionaries = {reader_entry(reader, MODELS, text("%s.txd", BIKE)), reader_file(reader, VEHICLES)}};
        }
    }
    fail("the clips of the bike do not hold %s", PEDAL);
}

static const Animation *animation_find(const Animations *all, const char *name)
{
    for (size_t i = 0; i < all->count; i++) {
        if (!strcmp(all->items[i].name, name)) {
            return &all->items[i];
        }
    }
    fail("the animation packages do not hold %s", name);
}

static const Animations *read_animations(DiscReader *reader)
{
    Animations *out = mem(1, sizeof *out);
    animations_add(out, reader_file(reader, MOTIONS));
    for (size_t i = 0; i < COUNT(PACKAGES); i++) {
        animations_add(out, reader_entry(reader, MODELS, PACKAGES[i]));
    }
    return out;
}

/* The clips of a fighter, and at the end the one of its ride if it has one. */
static ClipSource *clips_of(const Animations *all, const Look *look, const Ride *ride)
{
    ClipSource *out = mem(COUNT(CLIPS) + 1, sizeof *out);
    for (size_t i = 0; i < COUNT(CLIPS); i++) {
        out[i].name = CLIPS[i].clip;
        out[i].animation = animation_find(all, CLIPS[i].animation ? CLIPS[i].animation : look->ease);
    }
    if (ride) {
        out[COUNT(CLIPS)] = (ClipSource){ride->clip, ride->animation, ride_seat(ride->vehicle)};
    }
    return out;
}

static Picture read_texture(DiscReader *reader, const char *path, const char *stem)
{
    return texture_read(reader_entry(reader, path, text("%s.txd", stem)), stem);
}

/* Lays clothing on skin by the alpha of the clothing. The result is opaque. */
static Picture covered(Picture skin, Picture cloth)
{
    NEED(skin.width == cloth.width && skin.height == cloth.height, "a piece of %zu by %zu does not fit a skin of %zu by %zu",
         cloth.width, cloth.height, skin.width, skin.height);
    uint8_t *out = mem(skin.width * skin.height, 4);
    for (size_t i = 0; i < 4 * skin.width * skin.height; i++) {
        unsigned share = cloth.rgba[i / 4 * 4 + 3];
        out[i] = i % 4 == 3 ? 255 : (uint8_t)((cloth.rgba[i] * share + skin.rgba[i] * (255 - share) + 127) / 255);
    }
    return (Picture){skin.width, skin.height, out};
}

static FigureTexture figure_texture(int number, Picture picture)
{
    uint8_t **frames = (uint8_t **)mem(1, sizeof *frames), *pixels = mem(picture.width * picture.height, 4);
    memcpy(pixels, picture.rgba, 4 * picture.width * picture.height);
    frames[0] = pixels;
    return (FigureTexture){number, {picture.width, picture.height, frames, 1, 1}};
}

static Fighter add_player(Pack *pack)
{
    DiscReader reader = {pack->source->disc, json_list()};
    DiscReader bike = {pack->source->disc, json_list()};
    const Ride ride = read_ride(&bike);
    const Animations *all = read_animations(&reader);
    const ClipSource *clips = clips_of(all, &PLAYER_LOOK, &ride);
    SkinnedMesh parts[COUNT(OUTFIT)];
    FigureTexture textures[COUNT(OUTFIT)];
    int numbers[COUNT(OUTFIT)];
    for (size_t i = 0; i < COUNT(OUTFIT); i++) {
        numbers[i] = (int)i;
        parts[i] = mesh_read(reader_entry(&reader, PLAYER, text("%s.dff", OUTFIT[i].part)), "Normal");
        Picture picture = read_texture(&reader, PLAYER, OUTFIT[i].skin);
        if (OUTFIT[i].cloth) {
            picture = covered(picture, read_texture(&reader, PLAYER, OUTFIT[i].cloth));
        }
        textures[i] = figure_texture((int)i, picture);
    }
    Figure figure = gtasa_figure(GTASA_FIGHTER_IDS[0], NAMES[0], parts, numbers, COUNT(OUTFIT), textures, clips, COUNT(CLIPS) + 1,
                                 &PLAYER_LOOK.face, animation_find(all, PLAYER_LOOK.still));
    Fighter out = figure_write(pack, &figure, reader.rows);
    out.preview = &PLAYER_LOOK.bay;
    ride_write(pack, &ride, GTASA_FIGHTER_IDS[0], bike.rows);
    return out;
}

static Fighter add_smoke(Pack *pack)
{
    DiscReader reader = {pack->source->disc, json_list()};
    const Animations *all = read_animations(&reader);
    const ClipSource *clips = clips_of(all, &SMOKE_LOOK, nullptr);
    const int number = COUNT(OUTFIT);
    SkinnedMesh mesh = mesh_read(reader_entry(&reader, MODELS, "smoke.dff"), nullptr);
    FigureTexture texture = figure_texture(number, read_texture(&reader, MODELS, "smoke"));
    const FigureTexture vest = figure_texture(number + 1, read_texture(&reader, MODELS, "smokev"));
    const SkinnedMesh armoured = mesh_read(reader_entry(&reader, MODELS, "smokev.dff"), nullptr);
    Figure figure = gtasa_figure(GTASA_FIGHTER_IDS[1], NAMES[1], &mesh, &number, 1, &texture, clips, COUNT(CLIPS), &SMOKE_LOOK.face,
                                 animation_find(all, SMOKE_LOOK.still));
    Costume costume = {.id = "vest", .title = "Vest", .batches = gtasa_body(&figure, &armoured, vest.number), .textures = &vest,
                       .texture_count = 1};
    figure.costumes = &costume;
    figure.costume_count = 1;
    Fighter out = figure_write(pack, &figure, reader.rows);
    out.preview = &SMOKE_LOOK.bay;
    return out;
}

static void convert(Pack *pack)
{
    const Fighter fighters[] = {add_player(pack), add_smoke(pack)};
    catalog_add(pack, "rompack", gtasa_converter.title, fighters, COUNT(fighters), &(Arenas){0});
}

/* Hashes the sectors of the volume, which are the same in every form of the image, and checks what that form holds to prove itself. */
static Source read_source(const char *path)
{
    Disc *disc = disc_open(path);
    const char *boot = disc_boot(disc);
    NEED(release_booted(&gtasa_converter, boot), "the disc is no retail release of %s", gtasa_converter.title);
    Source out = {.sha256 = disc_prove(disc), .disc = disc};
    out.identity = JSON_NEW({"kind", json_text("ps2-disc")}, {"serial", json_text(boot)}, {"size", json_int((int64_t)disc->sectors * DISC_SECTOR)},
                            {"sha256", json_text(out.sha256)});
    return out;
}

static void apply_cues(Pack *pack, const Overlay *overlay) { cues_apply(pack, overlay, gtasa_cue); }

static const Handler HANDLERS[] = {{"cues", nullptr, apply_cues}, {"clip-patch", nullptr, clip_patch_apply}};

static const Edition EDITIONS[] = {
    {.sha256 = "0d6ed8e0a4ca46ba3f241a09045253bb676d96edaeec19ea5e68493c7d476a71", .mark = "68c3bede5d6efb8301aa86e92451bf1813d2565675b5646b6b61a1c564539365",
     .serial = "SLUS-20946", .name = "USA v1.03"},
    {.sha256 = "c94e9b16ffab9ab04dbf15109e8716a2bf0a853a246bd3d2641bf354a5068e6d", .mark = "73d26cd19e0440b33008e77cc1933cc173d06c9bc983ad2cf9479afeb38ce97e",
     .serial = "SLUS-20946", .name = "USA v3.00"},
};

/* Every retail release for the console, in any of its revisions. A demo boots a program of another name. */
static const Edition RELEASES[] = {
    {.serial = "SLUS-20946", .name = "USA"},           {.serial = "SLES-52541", .name = "Europe"},
    {.serial = "SLES-52927", .name = "Europe, later"}, {.serial = "SLPM-65984", .name = "Japan"},
    {.serial = "SLPM-66788", .name = "Japan, later"},  {.serial = "SLPM-55292", .name = "Japan, latest"},
};

/* What the converter reads of every release. The first of the two lists of sound names the sound paks. */
static const char *const NEEDS[] = {PLAYER, MODELS, MOTIONS, PAINTS, VEHICLES, "AUDIO/CONFIG/PAKFILES.DAT", "AUDIO/CONFIG/BANKLKUP.DAT"};

/* Its fighters idle armed, with the weapon across the body in both hands. The pack has no pickup. */
static const AuditRules AUDIT = {.reach = 0.8, .elbow = 45};

const Converter gtasa_converter = {.id = "gtasa", .version = "1", .title = "San Andreas", .ending = "rompack", .editions = EDITIONS,
                                   .edition_count = COUNT(EDITIONS), .volume = "SAN_ANDREAS",
                                   .releases = RELEASES, .release_count = COUNT(RELEASES), .needs = NEEDS, .need_count = COUNT(NEEDS), .read = read_source, .convert = convert, .character = character, .handlers = HANDLERS,
                                   .handler_count = COUNT(HANDLERS), .audit = &AUDIT};
