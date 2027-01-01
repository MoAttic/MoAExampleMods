#include "core/later_pickup.h"

ItemFacts later_item(const Source *source, const ItemRules *rules, int number)
{
    for (size_t i = 0; i < rules->table_count; i++) {
        const ItemTable *table = &rules->tables[i];
        for (size_t k = 0; k < table->count; k++) {
            size_t at = source_place(source, table->at - rules->program) + k * table->stride;
            if (be16s(source->data, at + 4) == number) {
                return (ItemFacts){{at, at + table->stride}, be16s(source->data, at + 6)};
            }
        }
    }
    fail("no table lists the item %d", number);
}

static PickupLook read_look(LaterArsenal *arsenal, const ItemRules *rules, const PickupItem *item, int kind, Json *sources)
{
    const Source *source = arsenal->pack->source;
    size_t object = item->object ? (size_t)item->object : later_object(arsenal, item->number);
    NEED(later_number(arsenal, object) == item->number, "the object %zu has not the number %d", object, item->number);
    ItemFacts facts = later_item(source, rules, item->number);
    Json *own = json_list();
    WeaponMesh mesh = later_still(arsenal, text("pickup_%04zu", object), object, LATER_METRES * PICKUP_SCALE, own);
    PickupLook out = {.model = pickup_model(arsenal->pack, &arsenal->pictures, &mesh, object, own),
                      .spin = rules->turns(item->number, kind == PICKUP_MATCH) ? PICKUP_SPIN : 0,
                      .taken = facts.taken, .back = rules->back[kind]};
    if (item->icon) {
        out.icon = later_hud_path(arsenal, item->icon);
        NEED(out.icon, "no HUD picture has the number %d", item->icon);
    }
    json_push_once(sources, own->items[0]);
    json_push_once(sources, SOURCE_SPAN(source, facts.span.start, facts.span.end, {"index", item->number}));
    return out;
}

void later_pickups(LaterArsenal *arsenal, const ItemRules *rules, const PickupRow *rows, size_t count, CueFinder find)
{
    Pickups pickups = {0};
    Json *sources = json_list();
    for (size_t i = 0; i < count; i++) {
        Pickup pickup = {.id = rows[i].id, .role = rows[i].role};
        for (int kind = 0; kind < PICKUP_LOOKS; kind++) {
            if (rows[i].items[kind].number) {
                pickup.looks[kind] = read_look(arsenal, rules, &rows[i].items[kind], kind, sources);
            }
        }
        PUSH(&pickups, pickup);
    }
    pickups_write(arsenal->pack, &pickups, find, sources);
}
