/* The Super Destroyer's own stations. A second one of most cannot exist in the world, so they are moved into the ship and put back
 * later. Where one was not moved, standing on its place opens its menu instead. Which entities they are, the moving and the
 * standing come from the Developer Section by Riggs and the Deck Crew Modding Team, modified (see NOTICE). */
#include "yard.h"

#define SHIP_FLOOR 20.24f  /* the height of the bridge's floor */
#define TABLE_FLOOR 19.6f  /* and of the lower one around the war table */
#define TABLE_Z 20.84f     /* the war table's top, where the hologram's own unit is */
#define BIG 1e9f
#define TABLE_REACH 1.5f /* metres the prompt goes out from the middle of a large war table: it and the game's table around it stay inside */
#define TABLE_NEAR 7.0f   /* the player is at that table */

typedef struct Part { uint64_t resource; int which; Station station; float x, y; const char* name; } Part; /* x, y: the middle of its group on the bridge, BIG: itself */
static const Part kParts[] = {
    {0x47A282584F49B90Bull, 0, ST_WAR_TABLE, 0.0f, 15.5f, "war table"},
    {0x2ACB27102212AE91ull, 0, ST_WAR_TABLE, 0.0f, 15.5f, "war table's prompt"},
    {0x1EAD9F7191BFC50Aull, 0, ST_WAR_TABLE, 0.0f, 15.5f, "Democracy Officer"},
    {0x5B390845A8E3FC29ull, 0, ST_ARMORY, -3.2f, -1.28f, "armory mannequin"},
    {0x5A6672168EAF4994ull, 0, ST_ARMORY, -3.2f, -1.28f, "armory 1"},
    {0x5A6672168EAF4994ull, 1, ST_ARMORY, -3.2f, -1.28f, "armory 2"},
    {0x5A6672168EAF4994ull, 2, ST_ARMORY, -3.2f, -1.28f, "armory 3"},
    {0x5A6672168EAF4994ull, 3, ST_ARMORY, -3.2f, -1.28f, "armory 4"},
    {0x3251906A5F85C2FDull, 0, ST_MANAGEMENT, BIG, BIG, "ship management"},
    {0xD5740BAB784168E4ull, 0, ST_CONTROL, BIG, BIG, "control center"},
    {0x927F0EB8D641607Dull, 0, ST_ARCADE, BIG, BIG, "arcade"},
    {0x694C059E2BAB805Eull, 0, ST_DECK_OFFICER, BIG, BIG, "deck officer"},
    {0x4E69B56270226250ull, 0, ST_TECH, BIG, BIG, "service technician"},
    {0xDB6676E595797E8Aull, 0, ST_HELM_1, BIG, BIG, "helm officer 1"},
    {0xDB6676E595797E8Aull, 1, ST_HELM_2, BIG, BIG, "helm officer 2"},
};
#define PARTS_N ((int)(sizeof kParts / sizeof kParts[0]))
/* The hellpods: the launcher with the first pod, then the others. A mod that adds pods adds them as more of the same kind. */
#define LAUNCHER 0x6D5E37A8AD1FAC2Bull
#define POD 0x4821CF7AAFEA1419ull

typedef struct Seen { uint64_t resource; uint32_t entity; } Seen;
static Seen g_seen[64];
static int g_seen_n;
typedef struct Moved { uint32_t entity; uint64_t resource; float from[3], to[3]; } Moved;
enum { TABLE_MAP, TABLE_BODY, TABLE_OFFICER }; /* the war table's parts in kParts: the hologram on it, the table with its prompt, who stands at it */
static Moved g_moved[PARTS_N + MAX_PODS];
static int g_large; /* the war table is the ship's own large one */
static int g_moved_n, g_pods_moved, g_station_moved[ST_COUNT];

void StationsForget(void) { g_large = g_seen_n = g_moved_n = g_pods_moved = 0; memset(g_station_moved, 0, sizeof g_station_moved); }

void StationsSpawned(const HfSpawnEvent* e)
{
    int known = e->resource == LAUNCHER || e->resource == POD;
    for (int i = 0; i < PARTS_N; i++) known |= e->resource == kParts[i].resource;
    for (int i = 0; i < g_seen_n; i++) if (g_seen[i].entity == e->entity) known = 0;
    if (known && g_seen_n < (int)(sizeof g_seen / sizeof g_seen[0])) g_seen[g_seen_n++] = (Seen){e->resource, e->entity};
}

static uint32_t Find(uint64_t resource, int which)
{
    for (int i = 0; i < g_seen_n; i++) if (g_seen[i].resource == resource && which-- == 0) return g_seen[i].entity;
    return 0;
}

/* The unit of an entity that is still what it was, or 0. */
static uint32_t UnitOf(HfMod* mod, uint32_t entity, uint64_t resource)
{
    HfFn_EntityDescriptor descriptor = hf_fn_EntityDescriptor(mod);
    const uint8_t* d = descriptor != NULL && entity != 0 ? descriptor(entity) : NULL;
    uint64_t now = 0;
    uint32_t unit = 0;
    if (d == NULL || HF_API(mod)->read((uintptr_t)d, &now, 8) != 0 || now != resource || HF_API(mod)->read((uintptr_t)d + 0xC, &unit, 4) != 0) return 0;
    return unit;
}

static int Where(HfMod* mod, uint32_t entity, uint32_t unit, float at[3])
{
    HfFn_UnitFromHandle object = hf_fn_UnitFromHandle(mod);
    HfFn_UnitNodeWorldPosition where = hf_fn_UnitNodeWorldPosition(mod);
    if (EntityAt(mod, entity, at)) return 1;
    return object != NULL && where != NULL && object(unit) != NULL && HasPlace(mod, unit) && Floats(mod, where(unit, 0), at, 3);
}

/* What moves by itself goes by the game's teleport, and only on the machine it belongs to; the rest is a unit to be put elsewhere. */
static int Put(HfMod* mod, uint32_t entity, uint32_t unit, const float to[3])
{
    float at[3];
    HfFn_UnitSetLocalPosition set = hf_fn_UnitSetLocalPosition(mod);
    if (EntityAt(mod, entity, at)) return HF_API(mod)->is_authority(mod, entity) == 1 && Teleport(mod, entity, to);
    if (set == NULL || !HasPlace(mod, unit)) return 0;
    set(unit, 0, to);
    return 1;
}

/* Moves one, `x` and `y` being the point of the bridge that comes to `spot`. */
static int Move(HfMod* mod, const Ship* s, uint64_t resource, int which, const float spot[3], float x, float y, const char* name)
{
    int table = resource == kParts[TABLE_MAP].resource || resource == kParts[TABLE_BODY].resource || resource == kParts[TABLE_OFFICER].resource;
    float wide = table && s->table_scale > 0.0f ? s->table_scale : 1.0f;
    const HfApi* hf = HF_API(mod);
    uint32_t entity = Find(resource, which), unit = UnitOf(mod, entity, resource);
    float from[3];
    if (unit == 0 || !Where(mod, entity, unit, from)) { hf->log(mod, "station: the %s was not found", name); return 0; }
    float to[3] = {s->origin[0] + spot[0] + (x == BIG ? 0.0f : (from[0] - x) * wide), s->origin[1] + spot[1] + (y == BIG ? 0.0f : (from[1] - y) * wide), s->origin[2] + spot[2] + from[2] - (table ? TABLE_FLOOR : SHIP_FLOOR)};
    if (resource == kParts[TABLE_MAP].resource && s->table_scale > 0.0f) to[2] = s->origin[2] + spot[2] + s->table_top;
    if (!Put(mod, entity, unit, to)) { hf->log(mod, "station: the %s stayed where it was", name); return 0; }
    Moved* m = &g_moved[g_moved_n++];
    *m = (Moved){entity, resource, {from[0], from[1], from[2]}, {to[0], to[1], to[2]}};
    hf->log(mod, "station: the %s went from %.1f %.1f %.1f to %.1f %.1f %.1f", name, (double)from[0], (double)from[1], (double)from[2], (double)to[0], (double)to[1], (double)to[2]);
    return 1;
}

/* With a large war table on the ship: the game's hologram is as large as that, and the game's own table, which is inside it, is not seen. */
static void Fit(HfMod* mod, float scale, int body_seen)
{
    HfFn_UnitSetLocalScale size = hf_fn_UnitSetLocalScale(mod);
    HfFn_UnitSetUnitVisibility show = hf_fn_UnitSetUnitVisibility(mod);
    const float to[3] = {scale, scale, scale};
    for (int i = 0; i < g_moved_n; i++)
    {
        uint32_t unit = UnitOf(mod, g_moved[i].entity, g_moved[i].resource);
        if (unit == 0 || !HasPlace(mod, unit)) continue;
        if (g_moved[i].resource == kParts[TABLE_MAP].resource && size != NULL) size(unit, 0, to);
        if (g_moved[i].resource == kParts[TABLE_BODY].resource && show != NULL && body_seen >= 0) show(unit, (uint8_t)body_seen, 1);
    }
}

void StationsMove(HfMod* mod, const Ship* s)
{
    if (g_moved_n > 0) return;
    if (g_settings.stations)
        for (int i = 0; i < PARTS_N; i++)
            for (int k = 0; k < s->spots_n; k++)
            {
                if (s->spots[k].station != kParts[i].station) continue;
                int ok = Move(mod, s, kParts[i].resource, kParts[i].which, s->spots[k].at, kParts[i].x, kParts[i].y, kParts[i].name);
                /* a group's first part is the one that is used; without it the place opens the menu */
                if (i == 0 || kParts[i - 1].station != kParts[i].station) g_station_moved[kParts[i].station] = ok;
                else g_station_moved[kParts[i].station] &= ok;
                break;
            }
    g_large = s->table_scale > 0.0f && g_station_moved[ST_WAR_TABLE];
    if (g_large) Fit(mod, s->table_scale, 0);
    if (!g_settings.hellpods || s->pods_n < 4) return;
    int n = Move(mod, s, LAUNCHER, 0, s->pods[0], BIG, BIG, "hellpod launcher");
    for (int i = 1; i < s->pods_n; i++) if (Find(POD, i - 1) != 0) n += Move(mod, s, POD, i - 1, s->pods[i], BIG, BIG, "hellpod");
    g_pods_moved = n;
    HF_API(mod)->log(mod, "hellpods: %d moved, for %d places", n, s->pods_n);
}

void StationsBack(HfMod* mod)
{
    int n = 0;
    if (g_large) Fit(mod, 1.0f, 1);
    g_large = 0;
    for (int i = 0; i < g_moved_n; i++)
    {
        uint32_t unit = UnitOf(mod, g_moved[i].entity, g_moved[i].resource);
        n += unit != 0 && Put(mod, g_moved[i].entity, unit, g_moved[i].from);
    }
    if (g_moved_n > 0) HF_API(mod)->log(mod, "stations: %d of %d put back", n, g_moved_n);
    g_moved_n = g_pods_moved = 0;
    memset(g_station_moved, 0, sizeof g_station_moved);
}

int StationsTableWay(const Ship* s, Way* way)
{
    for (int i = 0; i < s->spots_n; i++)
    {
        const float* at = s->spots[i].at;
        if (s->spots[i].station != ST_WAR_TABLE) continue;
        *way = (Way){{s->origin[0] + at[0], s->origin[1] + at[1], s->origin[2] + at[2] + (s->table_scale > 0.0f ? s->table_top : TABLE_Z - TABLE_FLOOR)},
                     {kParts[0].x, kParts[0].y, TABLE_Z}, s->table_scale > 0.0f ? 1.0f / s->table_scale : 1.0f};
        return 1;
    }
    return 0;
}

void StationsTable(HfMod* mod, const Ship* s, int home)
{
    for (int i = 0; i < g_moved_n; i++)
    {
        const Moved* m = &g_moved[i];
        int comes = m->resource == kParts[TABLE_MAP].resource || (!g_large && m->resource == kParts[TABLE_BODY].resource); /* a large table is the ship's own, and comes with the rooms */
        uint32_t unit = comes ? UnitOf(mod, m->entity, m->resource) : 0;
        if (unit != 0) Put(mod, m->entity, unit, home ? m->from : m->to);
    }
    if (g_large) Fit(mod, home ? 1.0f : s->table_scale, -1);
}

void StationsReach(HfMod* mod, const Ship* s, const float at[3])
{
    Way way;
    if (!g_large || !StationsTableWay(s, &way)) return;
    float x = at[0] - way.from[0], y = at[1] - way.from[1], far = hypotf(x, y), out = fminf(far - 2.0f, TABLE_REACH);
    if (far > TABLE_NEAR || out <= 0.0f || fabsf(at[2] - way.from[2]) > 3.0f) return;
    for (int i = 0; i < g_moved_n; i++)
    {
        const Moved* m = &g_moved[i];
        uint32_t unit = m->resource == kParts[TABLE_BODY].resource ? UnitOf(mod, m->entity, m->resource) : 0;
        float is[3];
        const float to[3] = {way.from[0] + x / far * out, way.from[1] + y / far * out, m->to[2]};
        if (unit != 0 && Where(mod, m->entity, unit, is) && hypotf(is[0] - to[0], is[1] - to[1]) > 0.1f) Put(mod, m->entity, unit, to);
    }
}

int StationMoved(Station s) { return g_station_moved[s]; }
int HellpodsMoved(void) { return g_pods_moved > 0; }

/* ---- standing on a place ------------------------------------------------------------------------------------- */
#define PAD_RADIUS 1.6f
#define PAD_DWELL 0.6f
#define PAD_STILL 0.15f /* metres: more than that in an update or two is walking */
static struct { float anchor[3], still, away; int armed; } P;

void PadsReset(void) { memset(&P, 0, sizeof P); }

static int Near(const Ship* s, const float spot[3], const float at[3])
{
    return hypotf(at[0] - s->origin[0] - spot[0], at[1] - s->origin[1] - spot[1]) < PAD_RADIUS && fabsf(at[2] - s->origin[2] - spot[2]) < 1.5f;
}

/* The middle of a large war table cannot be stood on: its rim will do. */
static int AtTable(const Ship* s, const float spot[3], const float at[3])
{
    return s->table_scale > 0.0f && hypotf(at[0] - s->origin[0] - spot[0], at[1] - s->origin[1] - spot[1]) < 1.9f * s->table_scale && fabsf(at[2] - s->origin[2] - spot[2]) < 1.5f;
}

PadHit PadsTick(HfMod* mod, const Ship* s, const float at[3], float dt)
{
    static const int32_t menus[ST_COUNT] = {[ST_WAR_TABLE] = 15, [ST_ARMORY] = 5, [ST_MANAGEMENT] = 8, [ST_CONTROL] = 6, [ST_LOADOUT] = 14};
    int station = -1, pod = -1;
    for (int i = 0; i < s->spots_n; i++)
        if (menus[s->spots[i].station] != 0 && !g_station_moved[s->spots[i].station] && (Near(s, s->spots[i].at, at) || (s->spots[i].station == ST_WAR_TABLE && AtTable(s, s->spots[i].at, at)))) station = (int)s->spots[i].station;
    if (!HellpodsMoved()) for (int i = 0; i < s->pods_n; i++) if (Near(s, s->pods[i], at)) pod = i;
    if (station < 0 && pod < 0) { P.still = 0.0f; if ((P.away += dt) > 0.5f) P.armed = 1; return PAD_NONE; }
    P.away = 0.0f;
    if (hypotf(at[0] - P.anchor[0], at[1] - P.anchor[1]) > PAD_STILL) { memcpy(P.anchor, at, sizeof P.anchor); P.still = 0.0f; }
    else P.still += dt;
    if (!P.armed || P.still < PAD_DWELL || MenuOpen(mod)) return PAD_NONE;
    P.armed = 0;
    if (station < 0) return PAD_HELLPOD;
    HF_API(mod)->log(mod, "place: menu %d %s", menus[station], OpenMenu(mod, menus[station]) ? "asked for" : "NOT opened");
    return PAD_NONE;
}
