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
#define A_TICK 12 /* units spawned in one update, so that boarding does not freeze the game */

enum { MAX_UNITS = MAX_LOOKS + MAX_SOLIDS + MAX_LAMPS + MAX_PROPS };
static struct
{
    RoomState state;
    const Ship* ship;
    void* world;
    float clock, prop_clock;
    int next, units_n, lamps, prop_done[MAX_PROPS];
    uint32_t units[MAX_UNITS];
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
    const float* at = e->where(handle, 0);
    for (int k = 0; k < 3; k++) if (at == NULL || !(fabsf(at[k] - pose[12 + k]) < 0.05f)) return 0;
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
        if (R.prop_done[i]) continue;
        if (!Installed(mod, p->mod)) { R.prop_done[i] = 1; hf->log(mod, "prop: %s stays away, the mod %s is not installed", p->unit, p->mod); continue; }
        int got = hf->load_package(mod, Resource(mod, p->package));
        if (got == HF_PACKAGE_LOADING && R.clock < LOAD_SECONDS) continue;
        R.prop_done[i] = 1;
        if (got != HF_PACKAGE_RESIDENT) { hf->log(mod, "prop: %s stays away, its package did not load", p->unit); continue; }
        Turned(R.ship, p->at, p->yaw, p->scale, pose);
        hf->log(mod, "prop: %s %s", p->unit, Spawn(mod, e, p->unit, pose) ? "is there" : "is NOT there");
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
            if (i < s->lamps_n && g_settings.lamps)
            {
                Turned(s, s->lamps[i], 0.0f, 1.0f, pose);
                if (Spawn(mod, &e, LAMP, pose)) R.lamps++;
                continue;
            }
            R.state = ROOM_UP;
            R.clock = 0.0f;
            hf->log(mod, "%s: %d rooms, %d solid boxes and %d of %d lamps are up", s->name, s->looks_n, s->solids_n, R.lamps, s->lamps_n);
        }
        return R.state;
    }
    Props(mod, &e, dt);
    return R.state;
}
