#include "install/view.h"

#include <stdio.h>
#include <stdlib.h>

enum : uint32_t {
    PANE = 0xF8FAFC,
    LINE = 0xE2E8F0,
    EDGE = 0xCBD5E1,
    INK = 0x0F172A,
    BODY = 0x334155,
    MUTED = 0x64748B,
    WHITE = 0xFFFFFF,
    ACCENT = 0x2563EB,
    ACCENT_DARK = 0x1D4ED8,
    ACCENT_SOFT = 0xEFF6FF,
    OFF = 0xE2E8F0,
    OFF_INK = 0x94A3B8,
    HOVER = 0xF1F5F9,
    SIDE = 0x141821,
    SIDE_ROW = 0x1F2636,
    SIDE_DOT = 0x262E40,
    SIDE_INK = 0x94A3B8,
    GOOD = 0x16A34A,
    GOOD_BACK = 0xE7F7EE,
    GOOD_EDGE = 0x86EFAC,
    GOOD_INK = 0x14532D,
    WARN = 0xD97706,
    WARN_BACK = 0xFEF3C7,
    WARN_EDGE = 0xFCD34D,
    WARN_INK = 0x78350F,
    BAD = 0xDC2626,
    BAD_BACK = 0xFEF2F2,
    BAD_EDGE = 0xFCA5A5,
    BAD_INK = 0x991B1B,
};

/* The places of the pane. A list runs from LIST_TOP or lower down to LIST_END, under the head and the foot that are drawn over it. */
enum {
    SIDE_WIDTH = 250,
    LEFT = 282,
    RIGHT = 828,
    WIDE = RIGHT - LEFT,
    HEAD_LINE = 70,
    ROW_TOP = 86,
    LIST_TOP = 136,
    LIST_END = 484,
    FOOT_LINE = 492,
    BUTTON_TOP = 509,
    BUTTON_HIGH = 34,
    LETTERS = 14,
    SMALL = 13,
    GAP = 10,
    PAD = 14,
    CHIP_HIGH = 24,
    CHIP_STEP = 30,
    ENTRY_HIGH = 30,
};

/* The colours of a card. */
typedef struct {
    uint32_t back, edge, dot, ink;
} Tone;
static const Tone PLAIN = {WHITE, EDGE, OFF_INK, BODY}, GREEN = {GOOD_BACK, GOOD_EDGE, GOOD, GOOD_INK},
                  AMBER = {WARN_BACK, WARN_EDGE, WARN, WARN_INK}, RED = {BAD_BACK, BAD_EDGE, BAD, BAD_INK},
                  BLUE = {ACCENT_SOFT, ACCENT, ACCENT, INK};

/* Room for one more item. A window that has no memory for its picture cannot go on. */
static void *grown(void *items, size_t count, size_t *room, size_t size)
{
    if (count < *room) {
        return items;
    }
    *room = *room ? 2 * *room : 128;
    void *out = realloc(items, *room * size);
    if (!out) {
        (void)fputs("modinstaller: there is no memory for the window\n", stderr);
        abort();
    }
    return out;
}

static Shape *add_shape(View *view, ShapeKind kind, Area area, int size, uint32_t colour)
{
    view->shapes = grown(view->shapes, view->shape_count, &view->shape_room, sizeof *view->shapes);
    Shape *out = &view->shapes[view->shape_count++];
    *out = (Shape){.kind = kind, .area = area, .size = size, .colour = colour};
    return out;
}

static void box(View *view, Area area, uint32_t colour) { (void)add_shape(view, SHAPE_BOX, area, 0, colour); }

static void round_box(View *view, Area area, int radius, uint32_t colour) { (void)add_shape(view, SHAPE_ROUND, area, radius, colour); }

static void framed(View *view, Area area, int radius, uint32_t edge, uint32_t back)
{
    round_box(view, area, radius, edge);
    round_box(view, (Area){area.x + 1, area.y + 1, area.w - 2, area.h - 2}, radius - 1, back);
}

static void dot(View *view, int x, int y, int size, uint32_t colour) { round_box(view, (Area){x, y, size, size}, size / 2, colour); }

static int width_of(const View *view, int size, const char *text) { return view->measure.width(view->measure.context, size, text); }

static bool inside_letter(char byte) { return ((unsigned char)byte & 0xC0) == 0x80; }

/* Writes a text that is cut to a width with an ellipsis, at its end or, for a path, at its start. */
static int write_cut(View *view, int x, int y, int size, uint32_t colour, const char *text, int width, bool is_path)
{
    static const char DOTS[] = "\u2026";
    char line[sizeof((Shape *)nullptr)->text];
    bool whole = line_put(line, sizeof line, "%s", text) && width_of(view, size, line) <= width;
    size_t length = strlen(text), kept = length < sizeof line - sizeof DOTS ? length : sizeof line - sizeof DOTS;
    while (!whole && kept) {
        kept--;
        size_t start = is_path ? length - kept : 0;
        if (inside_letter(is_path ? text[start] : text[kept])) {
            continue;
        }
        (void)line_put(line, sizeof line, "%s%.*s%s", is_path ? DOTS : "", (int)kept, text + start, is_path ? "" : DOTS);
        whole = width_of(view, size, line) <= width;
    }
    Shape *shape = add_shape(view, SHAPE_TEXT, (Area){.x = x, .y = y}, size, colour);
    memcpy(shape->text, line, sizeof line);
    return width_of(view, size, line);
}

static int say(View *view, int x, int y, int size, uint32_t colour, const char *text)
{
    return write_cut(view, x, y, size, colour, text, VIEW_WIDTH, false);
}

static void write_right(View *view, int right, int y, int size, uint32_t colour, const char *text)
{
    (void)say(view, right - width_of(view, size, text), y, size, colour, text);
}

/* Writes a text over as many lines as it needs and answers their height. Without draws it only measures. */
static int write_wrapped(View *view, int x, int y, int width, uint32_t colour, const char *text, bool draws)
{
    int high = 0;
    while (*text) {
        char line[sizeof((Shape *)nullptr)->text] = {0};
        size_t kept = 0;
        for (size_t end = 0; text[end] && end + 1 < sizeof line;) {
            end += strcspn(text + end + 1, " ") + 1;
            char tried[sizeof line];
            bool fits = line_put(tried, sizeof tried, "%.*s", (int)end, text) && width_of(view, SMALL, tried) <= width;
            if (!fits && kept) {
                break;
            }
            memcpy(line, tried, sizeof line);
            kept = end;
            if (!fits) {
                break; /* one long word, such as a path, is cut */
            }
        }
        if (draws) {
            (void)write_cut(view, x, y + high, SMALL, colour, line, width, false);
        }
        high += SMALL + 5;
        text += kept;
        text += strspn(text, " ");
    }
    return high;
}

static Area shared(Area a, Area b)
{
    int x = a.x > b.x ? a.x : b.x, y = a.y > b.y ? a.y : b.y;
    int right = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w, end = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;
    return (Area){x, y, right > x ? right - x : 0, end > y ? end - y : 0};
}

/* Takes clicks in the part of an area that shows. */
static void target(View *view, Act act, size_t index, Area area, bool enabled, Area seen)
{
    Area hit = shared(area, seen);
    if (hit.w && hit.h) {
        view->targets = grown(view->targets, view->target_count, &view->target_room, sizeof *view->targets);
        view->targets[view->target_count++] = (Target){act, index, hit, enabled};
    }
}

static const Area WHOLE = {0, 0, VIEW_WIDTH, VIEW_HEIGHT};

static bool hovers(const Wizard *wizard, Act act, size_t index) { return wizard->hovered == act && wizard->hovered_index == index; }

/* A button that ends at a place. Answers where it starts. */
static int button(View *view, const Wizard *wizard, int right, int y, const char *label, Act act, bool enabled, bool main)
{
    int text = width_of(view, LETTERS, label), wide = text + 36 < 96 ? 96 : text + 36;
    Area area = {right - wide, y, wide, BUTTON_HIGH};
    bool hovered = enabled && hovers(wizard, act, 0);
    if (!enabled) {
        round_box(view, area, 6, OFF);
    } else if (main) {
        round_box(view, area, 6, hovered ? ACCENT_DARK : ACCENT);
    } else {
        framed(view, area, 6, EDGE, hovered ? HOVER : WHITE);
    }
    (void)say(view, area.x + (wide - text) / 2, y + 9, LETTERS, !enabled ? OFF_INK : main ? WHITE : BODY, label);
    target(view, act, 0, area, enabled, WHOLE);
    return area.x;
}

/* The names of the characters, each in a small box. Answers their height. */
static int chips(View *view, const Rom *rom, int x, int y, int right, const Tone *tone, bool draws)
{
    int at = x, high = CHIP_STEP;
    for (size_t i = 0; i < rom->character_count; i++) {
        int text = width_of(view, SMALL, rom->characters[i]), wide = text + 18;
        if (at > x && at + wide > right) {
            at = x;
            high += CHIP_STEP;
        }
        if (draws) {
            int top = y + high - CHIP_STEP;
            framed(view, (Area){at, top, wide, CHIP_HIGH}, CHIP_HIGH / 2, tone->edge, WHITE);
            (void)say(view, at + 9, top + 5, SMALL, tone->ink, rom->characters[i]);
        }
        at += wide + 6;
    }
    return high;
}

typedef struct {
    const Tone *tone;
    const char *title, *state;
} Look;

static Look look_of(const Wizard *wizard, const RomEntry *entry)
{
    if (!entry->rom.converter) {
        bool read = entry->state >= ENTRY_READ;
        return read ? (Look){&AMBER, "Not recognized", ""} : (Look){&PLAIN, "Reading the file\u2026", ""};
    }
    const char *title = entry->rom.converter->title;
    switch (entry->state) {
    case ENTRY_INSTALLING:
        return (Look){&BLUE, title, "Installing\u2026"};
    case ENTRY_INSTALLED:
        return (Look){&GREEN, title, "Installed"};
    case ENTRY_FAILED:
        return (Look){&RED, title, "Not installed"};
    default:
        return wizard->phase == PHASE_RUNNING ? (Look){&PLAIN, title, "Waiting"} : (Look){&GREEN, title, "Recognized"};
    }
}

/* One file with its game and its characters. Answers its height. */
static int rom_card(View *view, const Wizard *wizard, size_t index, int y, Area seen)
{
    const RomEntry *entry = &wizard->roms[index];
    const Look look = look_of(wizard, entry);
    const Tone *tone = look.tone;
    const int x = LEFT + PAD + 22, right = RIGHT - PAD;
    const char *reason = entry->state == ENTRY_FAILED ? entry->message : entry->state >= ENTRY_READ ? entry->rom.reason : "";
    bool named = entry->rom.converter, removable = wizard->step == STEP_ROMS;
    int high = 56;
    high += named ? 6 + chips(view, &entry->rom, x, 0, right, tone, false) : 0;
    high += *reason ? 4 + write_wrapped(view, x, 0, right - x, tone->ink, reason, false) : 0;

    framed(view, (Area){LEFT, y, WIDE, high}, 8, tone->edge, tone->back);
    dot(view, LEFT + PAD, y + 14, 12, tone->dot);
    int end = removable ? right - 24 : right;
    (void)write_cut(view, x, y + 11, 16, tone->ink, look.title, 260, false);
    char state[96];
    (void)line_put(state, sizeof state, "%s%s%zu characters", look.state, *look.state ? "  \u00B7  " : "", entry->rom.character_count);
    if (named) {
        write_right(view, end, y + 12, SMALL, tone->dot, state);
    }
    if (removable) {
        Area cross = {right - 14, y + 6, 24, 24};
        bool enabled = !wizard->busy;
        if (enabled && hovers(wizard, ACT_REMOVE_ROM, index)) {
            round_box(view, cross, 6, tone->edge);
        }
        (void)say(view, cross.x + 7, cross.y + 3, 16, enabled ? tone->ink : OFF_INK, "\u00D7");
        target(view, ACT_REMOVE_ROM, index, cross, enabled, seen);
    }
    (void)write_cut(view, x, y + 33, SMALL, named ? tone->ink : BODY, path_name(entry->rom.path), right - x, false);
    int at = y + 56;
    if (named) {
        at += chips(view, &entry->rom, x, at, right, tone, true) + 6;
    }
    if (*reason) {
        (void)write_wrapped(view, x, at, right - x, tone->ink, reason, true);
    }
    return high;
}

/* A list that scrolls. The caller draws its rows from start on, then calls list_end with where they stop. */
typedef struct {
    Area seen;
    int start;
} List;

static List list_begin(const Wizard *wizard, int top) { return (List){{LEFT, top, WIDE, LIST_END - top}, top - wizard->scroll}; }

/* Answers whether the rows have to be drawn again, since the list became shorter than its scroll. */
static bool list_end(View *view, Wizard *wizard, const List *list, int end)
{
    int high = end - list->start, most = high > list->seen.h ? high - list->seen.h : 0;
    int held = wizard->scroll < 0 ? 0 : wizard->scroll > most ? most : wizard->scroll;
    bool again = held != wizard->scroll;
    wizard->scroll = held;
    box(view, (Area){SIDE_WIDTH, 0, VIEW_WIDTH - SIDE_WIDTH, list->seen.y}, PANE);
    box(view, (Area){SIDE_WIDTH, LIST_END, VIEW_WIDTH - SIDE_WIDTH, VIEW_HEIGHT - LIST_END}, PANE);
    if (most) {
        int size = list->seen.h * list->seen.h / high;
        round_box(view, (Area){RIGHT + 8, list->seen.y + (list->seen.h - size) * held / most, 6, size}, 3, EDGE);
    }
    return again;
}

static int rom_list(View *view, const Wizard *wizard, const List *list)
{
    int y = list->start;
    for (size_t i = 0; i < wizard->rom_count; i++) {
        if (wizard->step == STEP_ROMS || wizard->roms[i].rom.converter) {
            y += rom_card(view, wizard, i, y, list->seen) + GAP;
        }
    }
    return wizard->rom_count ? y - GAP : y;
}

static void head(View *view, const char *title)
{
    (void)say(view, LEFT, 30, 22, INK, title);
    box(view, (Area){LEFT, HEAD_LINE, WIDE, 1}, LINE);
}

static void hint(View *view, int y, const Tone *tone, const char *text)
{
    int high = write_wrapped(view, 0, 0, WIDE - 2 * PAD, tone->ink, text, false);
    framed(view, (Area){LEFT, y, WIDE, high + 24}, 8, tone->edge, tone->back);
    (void)write_wrapped(view, LEFT + PAD, y + 13, WIDE - 2 * PAD, tone->ink, text, true);
}

static bool roms_step(View *view, Wizard *wizard)
{
    const List list = list_begin(wizard, LIST_TOP);
    if (!wizard->rom_count) {
        hint(view, LIST_TOP, &PLAIN, "No file yet. Add your own cartridge images (z64, n64, v64 or zip) or your disc image (chd).");
    }
    bool again = list_end(view, wizard, &list, rom_list(view, wizard, &list));
    head(view, "Choose ROMs");
    (void)write_cut(view, LEFT, ROW_TOP + 9, LETTERS, wizard->notice[0] ? WARN : BODY,
                    wizard->notice[0] ? wizard->notice : "Each recognized ROM shows the characters it brings.", 400, false);
    (void)button(view, wizard, RIGHT, ROW_TOP, "Add ROMs\u2026", ACT_ADD_ROMS, true, !wizard->rom_count);
    return again;
}

static int place_card(View *view, const Wizard *wizard, size_t index, int y, Area seen)
{
    static const char *const names[] = {[PLACE_INSTALLED] = "MonkeyWars, installed", [PLACE_PORTABLE] = "MonkeyWars, portable",
                                        [PLACE_CHOSEN] = "Chosen user folder"};
    const Destination *place = &wizard->places[index];
    bool taken = wizard->place == (int)index;
    const Tone *tone = !place->ready ? &AMBER : taken ? &BLUE : &PLAIN;
    const int high = place->ready ? 62 : 82, x = LEFT + PAD + 28;
    const Area area = {LEFT, y, WIDE, high};
    framed(view, area, 8, tone->edge, !taken && place->ready && hovers(wizard, ACT_PICK_PLACE, index) ? HOVER : tone->back);
    dot(view, LEFT + PAD, y + 13, 16, tone->dot);
    dot(view, LEFT + PAD + 2, y + 15, 12, WHITE);
    if (taken) {
        dot(view, LEFT + PAD + 4, y + 17, 8, ACCENT);
    }
    (void)say(view, x, y + 11, 16, INK, names[place->mode]);
    (void)write_cut(view, x, y + 36, SMALL, BODY, place->folder, RIGHT - PAD - x, true);
    if (!place->ready) {
        (void)say(view, x, y + 56, SMALL, WARN_INK, "Start this MonkeyWars once, so that it makes the folder.");
    }
    target(view, ACT_PICK_PLACE, index, area, place->ready, seen);
    return high;
}

static bool place_step(View *view, Wizard *wizard)
{
    const List list = list_begin(wizard, LIST_TOP);
    int y = list.start;
    for (size_t i = 0; i < wizard->place_count; i++) {
        y += place_card(view, wizard, i, y, list.seen) + GAP;
    }
    if (!wizard->place_count) {
        hint(view, LIST_TOP, &AMBER, "No MonkeyWars was found on this machine. Browse for the folder of the game.");
    }
    bool again = list_end(view, wizard, &list, y);
    head(view, "Choose Destination");
    (void)say(view, LEFT, ROW_TOP + 9, LETTERS, BODY, "Choose the MonkeyWars that gets the characters.");
    (void)button(view, wizard, RIGHT, ROW_TOP, "Browse\u2026", ACT_BROWSE_PLACE, true, wizard->place == NO_PLACE);
    return again;
}

static bool install_step(View *view, Wizard *wizard)
{
    enum { TOP = LIST_TOP + 14, BAR = 6 };
    const Tally all = wizard_tally(wizard, false), done = wizard_tally(wizard, true);
    const List list = list_begin(wizard, TOP);
    bool again = list_end(view, wizard, &list, rom_list(view, wizard, &list)), good = done.roms == all.roms;
    head(view, wizard->phase == PHASE_DONE ? (good ? "Installed" : "Not Everything Was Installed") : "Install");
    char line[128];
    if (wizard->phase == PHASE_DONE) {
        (void)line_put(line, sizeof line, "%zu of %zu characters are in MonkeyWars now.", done.characters, all.characters);
    } else {
        (void)line_put(line, sizeof line, "%zu characters from %zu %s go to", all.characters, all.roms, all.roms == 1 ? "ROM" : "ROMs");
    }
    (void)say(view, LEFT, ROW_TOP, LETTERS, wizard->phase != PHASE_DONE ? BODY : good ? GOOD : BAD, line);
    (void)write_cut(view, LEFT, ROW_TOP + 21, SMALL, MUTED, wizard->places[wizard->place].folder, WIDE, true);
    if (wizard->phase != PHASE_READY) {
        size_t ended = 0;
        for (size_t i = 0; i < wizard->rom_count; i++) {
            ended += wizard->roms[i].state > ENTRY_INSTALLING;
        }
        round_box(view, (Area){LEFT, ROW_TOP + 44, WIDE, BAR}, 3, LINE);
        if (ended) {
            round_box(view, (Area){LEFT, ROW_TOP + 44, (int)((size_t)WIDE * ended / all.roms), BAR}, 3, good || wizard->phase == PHASE_RUNNING ? GOOD : BAD);
        }
    }
    return again;
}

static bool browser_page(View *view, Wizard *wizard)
{
    const Browser *browser = &wizard->browser;
    const bool roms = browser->kind == BROWSE_ROMS;
    const List list = list_begin(wizard, LIST_TOP);
    int y = list.start;
    for (size_t i = 0; i < browser->count; i++, y += ENTRY_HIGH) {
        const Entry *entry = &browser->items[i];
        if (y + ENTRY_HIGH < LIST_TOP || y > LIST_END) {
            continue; /* a folder may hold thousands */
        }
        const Area area = {LEFT, y, WIDE, ENTRY_HIGH};
        if (entry->marked || hovers(wizard, ACT_PICK_ENTRY, i)) {
            round_box(view, area, 5, entry->marked ? GOOD_BACK : HOVER);
        }
        if (entry->folder) {
            round_box(view, (Area){LEFT + 10, y + 8, 8, 4}, 1, WARN);
            round_box(view, (Area){LEFT + 10, y + 10, 16, 11}, 2, WARN_EDGE);
        } else {
            framed(view, (Area){LEFT + 11, y + 8, 14, 14}, 3, entry->marked ? GOOD : EDGE, entry->marked ? GOOD : WHITE);
        }
        (void)write_cut(view, LEFT + 36, y + 7, LETTERS, entry->marked ? GOOD_INK : INK, entry->name, WIDE - 46, false);
        target(view, ACT_PICK_ENTRY, i, area, true, list.seen);
    }
    if (!browser->count && !browser->problem[0]) {
        (void)say(view, LEFT + 10, LIST_TOP + 8, LETTERS, MUTED, roms ? "No ROM and no folder is in here." : "No folder is in here.");
    }
    bool again = list_end(view, wizard, &list, y);
    head(view, roms ? "Add ROMs" : "Browse for MonkeyWars");
    int up = button(view, wizard, RIGHT, ROW_TOP, "Up", ACT_UP, browser->folder[0], false);
    if (browser->problem[0]) {
        (void)write_wrapped(view, LEFT, ROW_TOP + 2, up - LEFT - GAP, BAD_INK, browser->problem, true);
    } else {
        (void)write_cut(view, LEFT, ROW_TOP + 9, LETTERS, BODY, browser->folder[0] ? browser->folder : "This computer", up - LEFT - GAP, true);
    }
    return again;
}

static void foot(View *view, const Wizard *wizard)
{
    box(view, (Area){SIDE_WIDTH, FOOT_LINE, VIEW_WIDTH - SIDE_WIDTH, 1}, LINE);
    char label[48] = "Use This Folder";
    if (wizard->browsing) {
        size_t marked = browser_marked(&wizard->browser);
        if (wizard->browser.kind == BROWSE_ROMS) {
            (void)line_put(label, sizeof label, "Add %zu %s", marked, marked == 1 ? "ROM" : "ROMs");
        }
        int x = button(view, wizard, RIGHT, BUTTON_TOP, label, ACT_TAKE, wizard_can_take(wizard), true);
        (void)button(view, wizard, x - GAP, BUTTON_TOP, "Cancel", ACT_CLOSE_BROWSER, true, false);
        return;
    }
    const char *next = wizard->step != STEP_INSTALL ? "Next" : wizard->phase == PHASE_DONE ? "Finish" : "Install";
    int x = button(view, wizard, RIGHT, BUTTON_TOP, next, ACT_NEXT, wizard_can_go_next(wizard), true);
    if (wizard->phase == PHASE_DONE) {
        return;
    }
    x = button(view, wizard, x - GAP, BUTTON_TOP, "Back", ACT_BACK, wizard_can_go_back(wizard), false);
    (void)button(view, wizard, x - GAP, BUTTON_TOP, "Cancel", ACT_CANCEL, wizard->phase != PHASE_RUNNING, false);
    const Tally all = wizard_tally(wizard, false);
    if (all.characters && wizard->step != STEP_INSTALL) {
        char line[64];
        (void)line_put(line, sizeof line, "%zu characters", all.characters);
        (void)say(view, LEFT, BUTTON_TOP + 9, LETTERS, GOOD, line);
    }
}

static void side(View *view, const Wizard *wizard)
{
    static const char *const steps[STEPS] = {"Choose ROMs", "Choose Destination", "Install"};
    box(view, (Area){0, 0, SIDE_WIDTH, VIEW_HEIGHT}, SIDE);
    box(view, (Area){0, 0, SIDE_WIDTH, 6}, ACCENT);
    round_box(view, (Area){24, 28, 48, 48}, 10, ACCENT);
    (void)say(view, 24 + (48 - width_of(view, 26, "M")) / 2, 38, 26, WHITE, "M");
    (void)say(view, 24, 92, 20, WHITE, "MoAExampleMods");
    char line[96];
    (void)line_put(line, sizeof line, "Characters for MonkeyWars");
    (void)write_cut(view, 24, 120, SMALL, SIDE_INK, line, SIDE_WIDTH - 40, false);
    for (int i = 0; i < STEPS; i++) {
        int y = 176 + 46 * i;
        bool now = wizard->step == (Step)i, past = i < (int)wizard->step || wizard->phase == PHASE_DONE;
        if (now) {
            round_box(view, (Area){14, y - 6, SIDE_WIDTH - 28, 36}, 8, SIDE_ROW);
        }
        dot(view, 26, y, 24, past ? GOOD : now ? ACCENT : SIDE_DOT);
        char number[2] = {(char)('1' + i), 0};
        (void)say(view, 26 + (24 - width_of(view, SMALL, number)) / 2, y + 5, SMALL, WHITE, number);
        (void)say(view, 60, y + 5, LETTERS, now ? WHITE : SIDE_INK, steps[i]);
    }
    (void)line_put(line, sizeof line, "Version %s", wizard->version);
    (void)write_cut(view, 24, VIEW_HEIGHT - 36, SMALL, SIDE_INK, line, SIDE_WIDTH - 40, false);
}

static bool draw(View *view, Wizard *wizard)
{
    static bool (*const pages[STEPS])(View *, Wizard *) = {roms_step, place_step, install_step};
    view->shape_count = view->target_count = 0;
    box(view, WHOLE, PANE);
    bool again = wizard->browsing ? browser_page(view, wizard) : pages[wizard->step](view, wizard);
    foot(view, wizard);
    side(view, wizard);
    return again;
}

void view_build(View *view, Wizard *wizard)
{
    if (draw(view, wizard)) {
        (void)draw(view, wizard);
    }
}

const Target *view_target(const View *view, int x, int y)
{
    for (size_t i = view->target_count; i-- > 0;) {
        const Target *at = &view->targets[i];
        if (at->enabled && x >= at->area.x && y >= at->area.y && x < at->area.x + at->area.w && y < at->area.y + at->area.h) {
            return at;
        }
    }
    return nullptr;
}

void view_free(View *view)
{
    free(view->shapes);
    free(view->targets);
    *view = (View){.measure = view->measure};
}
