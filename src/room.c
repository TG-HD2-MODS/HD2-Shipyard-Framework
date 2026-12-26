/* The ship's inside, high above the Super Destroyer, which stays as it is. Its rooms are bare units; what stops the player is a
 * tiny unit whose collision is stretched to each solid box. That collider, its shape's size and the way it is stretched come from
 * the Developer Section by Riggs and the Deck Crew Modding Team, modified (see NOTICE). */
#include "yard.h"

#define UNIT_TYPE 0xE0A48D0BE9A7453Full
#define PARTS "tg/shipyard/parts"
#define COLLIDER "tg/shipyard/collider"
#define LAMP "content/env_ship/shiplight"
/* The collision shape at scale 1: half its length, width and height, and the rounding of its edges. */
#define SHAPE_L 9.963f
#define SHAPE_W 7.97f
#define SHAPE_H 1.0f
#define SHAPE_R 0.015f
#define LOAD_SECONDS 40.0f
#define UNIT_LIGHT 0x590u      /* the engine's Unit table: a unit's light, by number */
#define LIGHT_INTENSITY 0x2C
#define LIGHT_END 0x34
#define A_TICK 12 /* units spawned in one update, so that boarding does not freeze the game */

enum { PROP_WAITS, PROP_THERE, PROP_AWAY };
static uint64_t asked[MAX_PROPS]; /* the game's packages asked for, for the whole session */
static int asked_n;

enum { MAX_UNITS = MAX_LOOKS + MAX_GLOWS + MAX_SOLIDS + MAX_LAMPS + MAX_PROPS };
static struct
{
    RoomState state;
    const Ship* ship;
    void* world;
    float clock, prop_clock;
    int next, units_n, lamps, glows, prop_done[MAX_PROPS];
    uint32_t units[MAX_UNITS];
    float shifted, at[MAX_UNITS][3], wide[MAX_UNITS][3], lit[MAX_UNITS][2]; /* how it was before it was put around the galactic map; shifted: 0 while it is in its place */
    uint8_t kept[MAX_UNITS];
} R;

typedef struct Engine { void* world; HfFn_CanGetResource can; HfFn_WorldSpawnUnit spawn; HfFn_UnitFromHandle unit; HfFn_WorldQueueUnitsDestroy destroy; HfFn_UnitNodeWorldPosition where; } Engine;
static int Calls(HfMod* mod, Engine* e)
{
    HfFn_MainWorld world = hf_fn_MainWorld(mod);
    e->world = world != NULL ? world() : NULL;
    e->can = hf_fn_CanGetResource(mod);
    e->spawn = hf_fn_WorldSpawnUnit(mod);
    e->unit = hf_fn_UnitFromHandle(mod);
    e->destroy = hf_fn_WorldQueueUnitsDestroy(mod);
    e->where = hf_fn_UnitNodeWorldPosition(mod);
    return e->world != NULL && e->can != NULL && e->spawn != NULL && e->unit != NULL && e->destroy != NULL && e->where != NULL;
}

/* A name's hash, or the hash itself when it is written as 0x... */
static uint64_t Resource(HfMod* mod, const char* name)
{
    unsigned long long v = 0;
    if (!strncmp(name, "0x", 2)) return sscanf(name + 2, "%16llx", &v) == 1 ? v : 0;
    return HF_API(mod)->resource_hash(name);
}

/* Spawns a unit and sees that it is where it should be. 0: it is not there. */
static int Spawn(HfMod* mod, const Engine* e, const char* name, const float pose[16])
{
    const uint64_t resource = Resource(mod, name), none = 0;
    if (R.units_n == MAX_UNITS || !(e->can(UNIT_TYPE, resource) & 0xFF)) return 0;
    const uint8_t* unit = e->spawn(e->world, &resource, &none, pose, 0, 0, 1, 0);
    uint32_t handle = unit != NULL ? *(const uint32_t*)(unit + 8) : 0;
    if (handle == 0 || e->unit(handle) == NULL) return 0;
    R.units[R.units_n++] = handle;
    float at[3];
    if (!HasPlace(mod, handle) || !Floats(mod, e->where(handle, 0), at, 3)) return 0;
    for (int k = 0; k < 3; k++) if (!(fabsf(at[k] - pose[12 + k]) < 0.05f)) return 0;
    return 1;
}

static void Turned(const Ship* s, const float at[3], float yaw, float scale, float pose[16])
{
    float a = yaw * 0.017453293f, c = cosf(a) * scale, n = sinf(a) * scale;
    const float p[16] = {c, n, 0, 0, -n, c, 0, 0, 0, 0, scale, 0, s->origin[0] + at[0], s->origin[1] + at[1], s->origin[2] + at[2], 1};
    memcpy(pose, p, sizeof p);
}

static void Stretched(const Ship* s, const Solid* b, float pose[16])
{
    float yaw = b->yaw * 0.017453293f, pitch = b->pitch * 0.017453293f;
    float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
    float l = b->half[0] / SHAPE_L, w = b->half[1] / (SHAPE_W + SHAPE_R), h = b->half[2] / (SHAPE_H + SHAPE_R);
    const float p[16] = {cy * cp * l, sy * cp * l, sp * l, 0, -sy * w, cy * w, 0, 0, -cy * sp * h, -sy * sp * h, cp * h, 0,
                         s->origin[0] + b->at[0], s->origin[1] + b->at[1], s->origin[2] + b->at[2], 1};
    memcpy(pose, p, sizeof p);
}

void RoomForget(void) { memset(&R, 0, sizeof R); }

void RoomRemove(HfMod* mod)
{
    Engine e;
    int n = 0;
    if (R.units_n > 0 && Calls(mod, &e) && e.world == R.world)
    {
        for (int i = 0; i < R.units_n; i++) if (e.unit(R.units[i]) != NULL) R.units[n++] = R.units[i];
        if (n > 0) e.destroy(e.world, R.units, (uint32_t)n);
        HF_API(mod)->log(mod, "room: %d units taken away", n);
    }
    RoomForget();
}

void Along(const Way* w, const float at[3], float out[3]) { for (int k = 0; k < 3; k++) out[k] = w->to[k] + (at[k] - w->from[k]) * w->by; }

/* A unit's first light, or NULL. The engine's Unit table has the call that gives it, which the kit has no name for. */
static uint8_t* Light(HfMod* mod, uint32_t unit)
{
    const HfEngineApi* api = hf_global_EngineApi(mod);
    HfFn_UnitNumLights count = hf_fn_UnitNumLights(mod);
    uintptr_t light = 0;
    if (api == NULL || api->unit == NULL || count == NULL || count(unit) == 0 || HF_API(mod)->read((uintptr_t)api->unit + UNIT_LIGHT, &light, sizeof light) != 0 || light == 0) return NULL;
    return ((uint8_t* (*)(uint32_t, uint32_t))light)(unit, 0);
}

/* A light in a room made smaller has less far to go: how strong it is and where it ends go with the room. */
static void Lit(HfMod* mod, int i, float by)
{
    HfFn_LightSync sync = hf_fn_LightSync(mod);
    uint8_t* light = sync != NULL ? Light(mod, R.units[i]) : NULL;
    float now[2];
    if (light == NULL || !Floats(mod, (const float*)(light + LIGHT_INTENSITY), &now[0], 1) || !Floats(mod, (const float*)(light + LIGHT_END), &now[1], 1)) return;
    if (by > 0.0f) { memcpy(R.lit[i], now, sizeof now); now[0] *= by * by; now[1] *= by; }
    else memcpy(now, R.lit[i], sizeof now);
    if (!(now[1] > 0.0f)) return;
    memcpy(light + LIGHT_INTENSITY, &now[0], sizeof now[0]);
    memcpy(light + LIGHT_END, &now[1], sizeof now[1]);
    sync(light);
}

void RoomShift(HfMod* mod, const Way* way)
{
    HfFn_UnitFromHandle object = hf_fn_UnitFromHandle(mod);
    HfFn_UnitLocalPosition local = hf_fn_UnitLocalPosition(mod);
    HfFn_UnitLocalScale size = hf_fn_UnitLocalScale(mod);
    HfFn_UnitSetLocalPosition set = hf_fn_UnitSetLocalPosition(mod);
    HfFn_UnitSetLocalScale resize = hf_fn_UnitSetLocalScale(mod);
    if (R.state != ROOM_UP || object == NULL || local == NULL || size == NULL || set == NULL || resize == NULL) return;
    if (way == NULL && R.shifted == 0.0f) return;
    float by = way != NULL ? way->by : R.shifted;
    for (int i = 0; i < R.units_n; i++) /* the rooms, then the solid boxes, then the rest */
    {
        float to[3], wide[3];
        if (i >= R.ship->looks_n && i < R.ship->looks_n + R.ship->solids_n) continue;
        if (object(R.units[i]) == NULL || !HasPlace(mod, R.units[i])) continue;
        if (way != NULL)
        {
            R.kept[i] = 0;
            if (!Floats(mod, local(R.units[i], 0), R.at[i], 3) || !Floats(mod, size(R.units[i], 0), R.wide[i], 3)) continue;
            R.kept[i] = 1;
            Along(way, R.at[i], to);
            for (int k = 0; k < 3; k++) wide[k] = R.wide[i][k] * by;
        }
        else if (!R.kept[i]) continue;
        else { memcpy(to, R.at[i], sizeof to); memcpy(wide, R.wide[i], sizeof wide); }
        set(R.units[i], 0, to);
        if (by == 1.0f) continue;
        resize(R.units[i], 0, wide);
        Lit(mod, i, way != NULL ? by : 0.0f);
    }
    R.shifted = way != NULL ? by : 0.0f;
}

int RoomGone(HfMod* mod)
{
    Engine e;
    return R.units_n > 0 && (!Calls(mod, &e) || e.world != R.world || e.unit(R.units[0]) == NULL);
}

void RoomBegin(HfMod* mod, const Ship* ship)
{
    RoomForget();
    R.ship = ship;
    R.state = ROOM_LOADING;
    HF_API(mod)->log(mod, "%s: loading %s", ship->name, ship->package);
}

static void Fail(HfMod* mod, const char* why, const char* what)
{
    HF_API(mod)->log(mod, "%s: NOT BOARDED, %s %s", R.ship->name, why, what);
    RoomRemove(mod);
    R.state = ROOM_FAILED;
}

/* Whether a mod is in this session; "-" is the game itself. */
static int Installed(HfMod* mod, const char* id)
{
    const HfApi* hf = HF_API(mod);
    HfModInfo info = {.size = sizeof info};
    if (!strcmp(id, "-")) return 1;
    for (uint32_t i = 0; hf->mods(mod, i, &info); i++) if (info.id != NULL && !strcmp(info.id, id)) return 1;
    return 0;
}

/* load_package takes only the packages HellForge's catalogue names and the mods' own. Any other package of the game's, such as the
 * one the Pelican's model is in, is asked for here with the call load_package itself uses. That call has no room to spare when the
 * map it writes to is full, so it is left alone well before. Asked for once, the package stays for the session. */
static int AskGame(HfMod* mod, uint64_t id)
{
    HfFn_RequestPackages request = hf_fn_RequestPackages(mod);
    HfPackageSystem* system = hf_global_PackageSystem(mod);
    HfPackageSystem now;
    uint32_t used = 0;
    if (id == 0 || asked_n == MAX_PROPS || request == NULL || system == NULL || HF_API(mod)->read((uintptr_t)system, &now, sizeof now) != 0) return 0;
    if (now.map == NULL || now.capacity < 16 || now.capacity > 65536) return 0;
    for (uint32_t i = 0; i < now.capacity; i++)
    {
        uint64_t key;
        if (HF_API(mod)->read((uintptr_t)now.map + i * 16u, &key, sizeof key) != 0) return 0;
        used += key != 0;
    }
    if (used * 4 >= now.capacity * 3) return 0;
    request(system, &id, 1);
    asked[asked_n++] = id;
    return 1;
}

/* Whether a prop's unit can be had: HF_PACKAGE_LOADING, HF_PACKAGE_RESIDENT, or 0 for never. The package "-" is for units the game
 * has loaded on its own ship anyway. */
static int PropState(HfMod* mod, const Engine* e, const Prop* p)
{
    int there = e->can(UNIT_TYPE, Resource(mod, p->unit)) & 0xFF;
    if (!strcmp(p->package, "-")) return there ? HF_PACKAGE_RESIDENT : 0;
    uint64_t id = Resource(mod, p->package);
    for (int i = 0; i < asked_n; i++) if (asked[i] == id) return there ? HF_PACKAGE_RESIDENT : HF_PACKAGE_LOADING;
    int got = HF_API(mod)->load_package(mod, id);
    return got != 0 ? got : AskGame(mod, id) ? HF_PACKAGE_LOADING : 0;
}

/* Several props for the same place are tried in their order, until one is there. PLACE_FREE: this one's turn. */
enum { PLACE_FREE, PLACE_WAIT, PLACE_TAKEN };
static int Place(int i)
{
    const Prop* all = R.ship->props;
    for (int k = 0; k < i; k++)
    {
        if (memcmp(all[k].at, all[i].at, sizeof all[k].at) != 0) continue;
        if (R.prop_done[k] == PROP_THERE) return PLACE_TAKEN;
        if (R.prop_done[k] == PROP_WAITS) return PLACE_WAIT;
    }
    return PLACE_FREE;
}

/* Aircraft and other extras come when their packages have loaded. The ship does without the ones that do not. */
static void Props(HfMod* mod, const Engine* e, float dt)
{
    const HfApi* hf = HF_API(mod);
    if ((R.prop_clock += dt) < 0.25f) return;
    R.prop_clock = 0.0f;
    for (int i = 0; i < R.ship->props_n; i++)
    {
        const Prop* p = &R.ship->props[i];
        float pose[16];
        if (R.prop_done[i] != PROP_WAITS) continue;
        int place = Place(i);
        if (place == PLACE_WAIT) continue;
        if (place == PLACE_TAKEN) { R.prop_done[i] = PROP_AWAY; continue; }
        if (!Installed(mod, p->mod)) { R.prop_done[i] = PROP_AWAY; hf->log(mod, "prop: %s stays away, the mod %s is not installed", p->unit, p->mod); continue; }
        int got = PropState(mod, e, p);
        if (got == HF_PACKAGE_LOADING && R.clock < LOAD_SECONDS) continue;
        R.prop_done[i] = PROP_AWAY;
        if (got != HF_PACKAGE_RESIDENT) { hf->log(mod, "prop: %s stays away, its package %s", p->unit, got == 0 ? "cannot be had" : "did not load in time"); continue; }
        Turned(R.ship, p->at, p->yaw, p->scale, pose);
        if (Spawn(mod, e, p->unit, pose)) R.prop_done[i] = PROP_THERE;
        hf->log(mod, "prop: %s %s", p->unit, R.prop_done[i] == PROP_THERE ? "is there" : "is NOT there");
    }
}

int HasPlace(HfMod* mod, uint32_t unit)
{
    HfFn_UnitNumSceneGraphItems nodes = hf_fn_UnitNumSceneGraphItems(mod);
    return nodes != NULL && nodes(unit) > 0;
}
int Floats(HfMod* mod, const float* from, float* to, int n)
{
    return from != NULL && HF_API(mod)->read((uintptr_t)from, to, (size_t)n * sizeof *to) == 0;
}

/* Once a session, aboard: which units the world has, into the log, with how many of each and where the first is. The game's own ship
 * is among them, which is how its hull is found. */
void RoomSurvey(HfMod* mod, const char* tag, const float middle[3], float reach)
{
    enum { KINDS = 1500, A_LINE = 4 };
    static struct { uint64_t name; int n; float at[3]; } kinds[KINDS];
    const HfApi* hf = HF_API(mod);
    HfFn_UnitAlive lives = hf_fn_UnitAlive(mod);
    HfFn_UnitResourceName name_of = hf_fn_UnitResourceName(mod);
    HfFn_UnitNodeWorldPosition where = hf_fn_UnitNodeWorldPosition(mod);
    HfUnitRegistry* registry = hf_global_UnitRegistry(mod);
    HfUnitRegistry all;
    int kinds_n = 0, units = 0;
    memset(kinds, 0, sizeof kinds);
    if (lives == NULL || name_of == NULL || where == NULL || registry == NULL || hf->read((uintptr_t)registry, &all, sizeof all) != 0) return;
    for (uint32_t i = 0; i < all.count && i < 1u << 22; i++)
    {
        uintptr_t unit = 0;
        uint8_t generation = 0;
        if (hf->read((uintptr_t)all.objects + i * 8u, &unit, 8) != 0 || unit == 0 || hf->read((uintptr_t)all.generations + i, &generation, 1) != 0) continue;
        uint32_t handle = (uint32_t)generation << 22 | i;
        if (handle == 0 || !(lives(handle) & 0xFF)) continue;
        uint64_t name = name_of(handle);
        float at[3];
        int k = 0;
        if (!HasPlace(mod, handle) || !Floats(mod, where(handle, 0), at, 3)) continue;
        if (reach > 0.0f && !(fabsf(at[0] - middle[0]) < reach && fabsf(at[1] - middle[1]) < reach && fabsf(at[2] - middle[2]) < reach)) continue;
        units++;
        while (k < kinds_n && kinds[k].name != name) k++;
        if (k == KINDS) continue;
        if (k == kinds_n) { kinds[k].name = name; kinds[k].n = 0; memcpy(kinds[k].at, at, sizeof kinds[k].at); kinds_n++; }
        kinds[k].n++;
    }
    hf->log(mod, "%s: %d units of %d kinds", tag, units, kinds_n);
    for (int k = 0; k < kinds_n; k += A_LINE)
    {
        char line[400];
        int n = 0;
        for (int j = k; j < k + A_LINE && j < kinds_n; j++)
            n += snprintf(line + n, sizeof line - (size_t)n, " %016llx*%d@%.1f,%.1f,%.1f", (unsigned long long)kinds[j].name, kinds[j].n, kinds[j].at[0], kinds[j].at[1], kinds[j].at[2]);
        hf->log(mod, "%s:%s", tag, line);
    }
}

RoomState RoomTick(HfMod* mod, float dt)
{
    const HfApi* hf = HF_API(mod);
    const Ship* s = R.ship;
    Engine e;
    float pose[16];
    if (R.state == ROOM_NONE || R.state == ROOM_FAILED) return R.state;
    R.clock += dt;
    if (!Calls(mod, &e)) { Fail(mod, "the engine's calls are not known", ""); return R.state; }
    if (R.state == ROOM_LOADING)
    {
        int parts = hf->load_package(mod, hf->resource_hash(PARTS)), own = hf->load_package(mod, hf->resource_hash(s->package));
        if (parts == HF_PACKAGE_RESIDENT && own == HF_PACKAGE_RESIDENT) { R.state = ROOM_BUILDING; R.world = e.world; R.next = 0; }
        else if (parts == 0 || own == 0) Fail(mod, "a package was refused:", hf->last_log(mod));
        else if (R.clock > LOAD_SECONDS) Fail(mod, "its package took too long:", s->package);
        return R.state;
    }
    if (R.state == ROOM_BUILDING)
    {
        /* what is seen first, then what stops the player: never a wall that is not seen */
        for (int n = 0; n < A_TICK && R.state == ROOM_BUILDING; n++)
        {
            int i = R.next++;
            if (i < s->looks_n)
            {
                Turned(s, s->looks[i].at, s->looks[i].yaw, 1.0f, pose);
                if (!Spawn(mod, &e, s->looks[i].unit, pose)) Fail(mod, "a room is not there:", s->looks[i].unit);
                continue;
            }
            i -= s->looks_n;
            if (i < s->solids_n)
            {
                Stretched(s, &s->solids[i], pose);
                if (!Spawn(mod, &e, COLLIDER, pose)) Fail(mod, "a solid box is not there", "");
                continue;
            }
            i -= s->solids_n;
            if (i < s->glows_n) /* without one the room is only darker */
            {
                Turned(s, s->glows[i].at, s->glows[i].yaw, 1.0f, pose);
                if (Spawn(mod, &e, s->glows[i].unit, pose)) R.glows++;
                else hf->log(mod, "%s: a glow is not there: %s", s->name, s->glows[i].unit);
                continue;
            }
            i -= s->glows_n;
            if (i < s->lamps_n && g_settings.lamps)
            {
                Turned(s, s->lamps[i], 0.0f, 1.0f, pose);
                if (Spawn(mod, &e, LAMP, pose)) R.lamps++;
                continue;
            }
            R.state = ROOM_UP;
            R.clock = 0.0f;
            hf->log(mod, "%s: %d rooms, %d solid boxes, %d of %d glows and %d of %d lamps are up", s->name, s->looks_n, s->solids_n, R.glows, s->glows_n, R.lamps, s->lamps_n);
        }
        return R.state;
    }
    if (ViewActive()) return R.state; /* nothing is added while the ship is not in its place */
    Props(mod, &e, dt);
    static int surveyed;
    if (R.clock > 5.0f && !surveyed) { surveyed = 1; RoomSurvey(mod, "survey", s->origin, 0.0f); }
    return R.state;
}
