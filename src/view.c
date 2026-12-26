/* The galactic map. The game shows it at the Super Destroyer's war table and flies the camera there, wherever the table has been moved
 * to. So while it is open, this ship's rooms come down around that table, the old bridge goes out of sight, and the camera's way down
 * is left out: from the player's place on this ship it glides to the map as if both had been there all along. What stops the player
 * stays where it is, and so does the player.
 *
 * A ship's own war table may be larger than the game's. The map cannot be made larger, as the game counts with its size, so the rooms
 * come down that much smaller instead, and the camera with them: what is seen is the large table with a map that fits it. While the map
 * is closed, the planet's hologram over the old table is shown over the ship's own, as much larger. */
#include "yard.h"
#include "oldship.h"

#define UNIT_NAMES ((int)(sizeof kOldShip / sizeof kOldShip[0]))
#define RENDER_STEP 0x689BC0u /* helldivers2.exe: the engine's EngineRenderStep, which renders with the pose the camera's unit has then */
#define RENDER_STEP_CODE "48 83 EC 58 33 C0 4C 8D 05 EB 71 00 01 48 89 44 24 30 48 8D 54 24 40 89 44 24 38 48 81 C1 90 01 00 00"
#define WORLD_UNITS 0x2305B8u /* a world: how many units, and 8 further their list */
#define WORLD_SEEN 0x230920u  /* the pose it was last rendered with, a 4x4 */
#define MAP 15                /* the galactic map's presenter */
#define SUNK 1200.0f          /* metres the old ship goes down */
#define NEAR_M 0.3f           /* the game's camera is still where the player looks from */
#define BACK_M 3.0f           /* it is there again: not to the inch, as the player may have been turned to the table */
#define GLIDE 0.5f            /* seconds */
#define CLOSED 0.6f           /* seconds the map must be closed before the ship goes back up */
#define CLOSED_MOST 6.0f
#define BESIDE_X 45.0f        /* what else stands on the old ship: within this of its middle, */
#define BESIDE_Y 95.0f
#define BESIDE_LOW 8.0f       /* over this, and not on its war table */
#define TABLE_WIDE 2.6f
#define TABLE_LOW 0.4f        /* under the table's top: what is higher there is the map's */
#define HOLOGRAM_HIGH 3.0f
#define MOST_ALIKE 40         /* the map's own planets, sectors and stars wait at the table by the hundred: those are left alone */
#define A_FRAME 100           /* units looked at in a frame for the hologram's parts */
#define POSE 16               /* a unit's local pose: right, forward, up, position, scale */

typedef uint64_t (*StepFn)(void* app);
typedef enum Where { AT_PLAYER, ON_THE_WAY, AT_MAP } Where;
typedef struct Sunk { uint32_t unit; float at[3], down; } Sunk;
typedef struct Part { uint32_t unit; float at[3], wide[3], put_at[3], put_wide[3]; int put; } Part; /* where and how large the game has it, and where it was put */

static HfMod* g_mod;
static StepFn g_step;
static int g_hooked; /* 1: in, -1: not to be had */
static struct
{
    int active, known, gone;   /* known: the camera's unit is; gone: the game's camera has left the player */
    uint32_t camera;
    int look_again;
    float left[3];             /* where the camera's unit was left last frame */
    float game[POSE];          /* where the game wants the camera */
    float aboard[POSE];        /* where it last was before the map opened */
    int has_aboard;
    Way way;                   /* the ship's way down */
    float start[3];            /* where the game's camera was when the map opened */
    float since, left_at, there_at; /* seconds since it opened, and when the game's camera left the player and came to the map */
    int told;
    float map_z;               /* under it, the game's camera has come to the map */
    int open;                  /* the map is */
    float rest[3];             /* where the game's camera last was while it was open */
    float hold[POSE], from[POSE], shown[POSE], glide, closed;
    Where where;
} V;
static Sunk g_sunk[4000];
static int g_sunk_n;

/* The hologram over the table: its parts, on the thread that renders. */
static struct
{
    int want;                  /* set on the game thread: it is to be over the ship's own table */
    Way up;
    Part parts[64];
    int parts_n;
    uint32_t next;             /* the unit to look at next */
    struct { uint64_t name; uint32_t unit; int n; } found[256];
    int found_n, changed;
} H;

static float Far(const float a[3], const float b[3]) { return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])); }

/* ---- the camera, on the thread that renders ------------------------------------------------------------------ */

static void Cross(const float a[3], const float b[3], float out[3])
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}
static int Unit1(float v[3])
{
    float n = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (!(n > 1e-4f)) return 0;
    for (int k = 0; k < 3; k++) v[k] /= n;
    return 1;
}

/* The pose t of the way from a to b. */
static void Between(const float a[POSE], const float b[POSE], float t, float out[POSE])
{
    float right[3], ahead[3], up[3];
    float p[POSE];
    memcpy(p, b, sizeof p);
    for (int k = 0; k < 3; k++)
    {
        ahead[k] = a[3 + k] + (b[3 + k] - a[3 + k]) * t;
        up[k] = a[6 + k] + (b[6 + k] - a[6 + k]) * t;
        p[9 + k] = a[9 + k] + (b[9 + k] - a[9 + k]) * t;
    }
    if (Unit1(ahead)) /* else they look opposite ways: b's turn as it is */
    {
        Cross(ahead, up, right);
        if (Unit1(right))
        {
            Cross(right, ahead, up);
            memcpy(p, right, sizeof right);
            memcpy(p + 3, ahead, sizeof ahead);
            memcpy(p + 6, up, sizeof up);
        }
    }
    memcpy(out, p, sizeof p);
}

/* The unit with a camera that the world was last rendered from. The game has several cameras and may change between them. */
static uint32_t FindCamera(uintptr_t world, const float seen[3])
{
    const HfApi* hf = HF_API(g_mod);
    HfFn_UnitNumCameras cameras = hf_fn_UnitNumCameras(g_mod);
    HfFn_UnitLocalPose pose = hf_fn_UnitLocalPose(g_mod);
    uint32_t count = 0, best = 0;
    uintptr_t units = 0;
    float most = 1.0f;
    if (cameras == NULL || pose == NULL || hf->read(world + WORLD_UNITS, &count, sizeof count) != 0 || hf->read(world + WORLD_UNITS + 8, &units, sizeof units) != 0 || count > 100000) return 0;
    for (uint32_t i = 0; i < count; i++)
    {
        uintptr_t unit = 0;
        uint32_t handle = 0;
        if (hf->read(units + i * 8u, &unit, 8) != 0 || unit == 0 || hf->read(unit + 8, &handle, 4) != 0 || handle == 0 || cameras(handle) == 0) continue;
        float p[POSE];
        if (!HasPlace(g_mod, handle) || !Floats(g_mod, pose(handle, 0), p, POSE) || !(Far(p + 9, seen) < most)) continue;
        most = Far(p + 9, seen);
        best = handle;
    }
    return best;
}

/* Where the camera is to be, from where the game has it. */
static void Lead(const float game[POSE], float out[POSE])
{
    float to[POSE];
    /* once at the map it stays there while the map is open, however far that is zoomed out, and leaves at once when it closes */
    int at_map = V.where == AT_MAP ? (V.open ? game[11] < V.map_z + 200.0f : Far(game + 9, V.rest) < NEAR_M) : V.open && game[11] < V.map_z;
    if (V.open) memcpy(V.rest, game + 9, sizeof V.rest);
    Where now = at_map ? AT_MAP : Far(game + 9, V.start) < (V.gone ? BACK_M : NEAR_M) ? AT_PLAYER : ON_THE_WAY;
    if (now != AT_PLAYER) V.gone = 1;
    if (now != V.where) { V.where = now; V.glide = 0.0f; memcpy(V.from, V.shown, sizeof V.from); }
    memcpy(to, game, sizeof to);
    if (now != AT_PLAYER && V.left_at == 0.0f) V.left_at = V.since;
    if (now == AT_MAP && V.there_at == 0.0f) V.there_at = V.since;
    if (now == AT_PLAYER) { Along(&V.way, game + 9, to + 9); memcpy(V.hold, to, sizeof to); }
    if (now == ON_THE_WAY) memcpy(to, V.hold, sizeof to);
    float t = fminf(V.glide / GLIDE, 1.0f);
    if (t < 1.0f) Between(V.from, to, t * t * (3.0f - 2.0f * t), out);
    else memcpy(out, to, sizeof to);
    memcpy(V.shown, out, sizeof V.shown);
}

static void Camera(void)
{
    const HfApi* hf = HF_API(g_mod);
    HfFn_MainWorld main_world = hf_fn_MainWorld(g_mod);
    HfFn_UnitFromHandle object = hf_fn_UnitFromHandle(g_mod);
    HfFn_UnitLocalPose pose = hf_fn_UnitLocalPose(g_mod);
    HfFn_UnitSetLocalPose set = hf_fn_UnitSetLocalPose(g_mod);
    HfFn_UpdateUnit update = hf_fn_UpdateUnit(g_mod);
    void* world = main_world != NULL ? main_world() : NULL;
    float seen[16], out[POSE];
    if (world == NULL || object == NULL || pose == NULL || set == NULL || update == NULL || hf->read((uintptr_t)world + WORLD_SEEN, seen, sizeof seen) != 0) { V.known = 0; return; }
    if (V.camera == 0 || object(V.camera) == NULL || Far(V.left, seen + 12) > 1.0f)
    {
        V.known = 0;
        if (V.look_again > 0) { V.look_again--; return; }
        V.camera = FindCamera((uintptr_t)world, seen + 12);
        if (V.camera == 0) { V.look_again = V.active ? 0 : 20; return; }
    }
    void* unit = object(V.camera);
    if (unit == NULL || !HasPlace(g_mod, V.camera) || !Floats(g_mod, pose(V.camera, 0), V.game, POSE)) { V.camera = 0; V.known = 0; return; }
    memcpy(V.left, V.game + 9, sizeof V.left);
    V.known = 1;
    if (!V.active) return;
    Lead(V.game, out);
    set(V.camera, 0, out);
    update(world, unit);
    memcpy(V.left, out + 9, sizeof V.left);
}

static int Listed(uint64_t name);

/* A unit of the game's hologram: over the war table, standing for itself, and not one of the hundreds the map keeps there. */
static void Search(uint32_t unit)
{
    HfFn_UnitNodeWorldPosition where = hf_fn_UnitNodeWorldPosition(g_mod);
    HfFn_UnitLocalPosition local = hf_fn_UnitLocalPosition(g_mod);
    HfFn_UnitResourceName name_of = hf_fn_UnitResourceName(g_mod);
    HfFn_UnitNumMeshes meshes = hf_fn_UnitNumMeshes(g_mod);
    float at[3], own[3];
    if (where == NULL || local == NULL || name_of == NULL || meshes == NULL || !HasPlace(g_mod, unit) || !Floats(g_mod, where(unit, 0), at, 3)) return;
    if (hypotf(at[0] - H.up.from[0], at[1] - H.up.from[1]) > TABLE_WIDE || at[2] < H.up.from[2] - TABLE_LOW || at[2] > H.up.from[2] + HOLOGRAM_HIGH) return;
    if (!Floats(g_mod, local(unit, 0), own, 3) || Far(own, at) > 0.01f || meshes(unit) == 0) return; /* what hangs on another goes with it */
    uint64_t name = name_of(unit);
    if (Listed(name)) return;
    int n = 0;
    for (int i = 0; i < H.found_n; i++) if (H.found[i].name == name) n = ++H.found[i].n;
    if (H.found_n == (int)(sizeof H.found / sizeof H.found[0]) || n > MOST_ALIKE) return;
    H.found[H.found_n].name = name;
    H.found[H.found_n].unit = unit;
    H.found[H.found_n++].n = n > 0 ? n : 1;
}

static int Same3(const float a[3], const float b[3]) { return Far(a, b) < 1e-3f; }

/* Puts the hologram over the ship's own table, and follows what the game does with it. Where the game has it is kept, and it goes back
 * there before the map opens or the ship is left. */
static void Hologram(void)
{
    const HfApi* hf = HF_API(g_mod);
    HfFn_MainWorld main_world = hf_fn_MainWorld(g_mod);
    HfFn_UnitFromHandle object = hf_fn_UnitFromHandle(g_mod);
    HfFn_UnitLocalPosition local = hf_fn_UnitLocalPosition(g_mod);
    HfFn_UnitLocalScale size = hf_fn_UnitLocalScale(g_mod);
    HfFn_UnitSetLocalPosition set = hf_fn_UnitSetLocalPosition(g_mod);
    HfFn_UnitSetLocalScale resize = hf_fn_UnitSetLocalScale(g_mod);
    HfFn_UpdateUnit update = hf_fn_UpdateUnit(g_mod);
    if (!H.want && H.parts_n == 0) return;
    void* world = main_world != NULL ? main_world() : NULL;
    if (world == NULL || object == NULL || local == NULL || size == NULL || set == NULL || resize == NULL || update == NULL) return;
    int kept = 0;
    for (int i = 0; i < H.parts_n; i++)
    {
        Part* p = &H.parts[i];
        void* unit = object(p->unit);
        float at[3], wide[3];
        if (unit == NULL || !HasPlace(g_mod, p->unit) || !Floats(g_mod, local(p->unit, 0), at, 3) || !Floats(g_mod, size(p->unit, 0), wide, 3)) continue;
        int moved = !p->put || !Same3(at, p->put_at), resized = !p->put || !Same3(wide, p->put_wide);
        if (moved) memcpy(p->at, at, sizeof at);
        if (resized) memcpy(p->wide, wide, sizeof wide);
        if (!H.want)
        {
            if (!moved) set(p->unit, 0, p->at);
            if (!resized) resize(p->unit, 0, p->wide);
            if (!moved || !resized) update(world, unit);
            continue;
        }
        if (moved || resized)
        {
            Along(&H.up, p->at, p->put_at);
            for (int k = 0; k < 3; k++) p->put_wide[k] = p->wide[k] * H.up.by;
            set(p->unit, 0, p->put_at);
            resize(p->unit, 0, p->put_wide);
            update(world, unit);
            p->put = 1;
        }
        H.parts[kept++] = *p;
    }
    H.parts_n = kept;
    if (!H.want) { H.next = 0; H.found_n = 0; return; }
    /* parts come and go with the planet, so the world is looked through again and again, a little in every frame */
    uint32_t count = 0;
    uintptr_t units = 0;
    if (hf->read((uintptr_t)world + WORLD_UNITS, &count, sizeof count) != 0 || hf->read((uintptr_t)world + WORLD_UNITS + 8, &units, sizeof units) != 0 || count > 100000) return;
    for (int n = 0; n < A_FRAME && H.next < count; n++)
    {
        uintptr_t unit = 0;
        uint32_t handle = 0;
        if (hf->read(units + H.next++ * 8u, &unit, 8) == 0 && unit != 0 && hf->read(unit + 8, &handle, 4) == 0 && handle != 0) Search(handle);
    }
    if (H.next < count) return;
    int before = H.parts_n;
    for (int i = 0; i < H.found_n; i++)
    {
        int most = 0, have = object(H.found[i].unit) == NULL;
        for (int k = 0; k < H.found_n; k++) if (H.found[k].name == H.found[i].name && H.found[k].n > most) most = H.found[k].n;
        for (int k = 0; k < H.parts_n; k++) have |= H.parts[k].unit == H.found[i].unit;
        if (have || most > MOST_ALIKE || H.parts_n == (int)(sizeof H.parts / sizeof H.parts[0])) continue;
        H.parts[H.parts_n++] = (Part){.unit = H.found[i].unit};
    }
    if (H.parts_n != before) H.changed = 1;
    H.next = 0;
    H.found_n = 0;
}

static int g_watch; /* aboard: the camera is looked after */
static uint64_t Step(void* app)
{
    Hologram();
    if (g_watch) Camera();
    return g_step(app);
}

/* ---- the ships, on the game thread --------------------------------------------------------------------------- */

static int Listed(uint64_t name)
{
    for (int i = 0; i < UNIT_NAMES; i++) if (kOldShip[i] == name) return 1;
    return 0;
}

/* What is of the old ship: the units known by name, and all else with a mesh that stands in it, such as crew, weapons and vehicles. Not the
 * map over its table, not what hangs on something else, which goes with that, and not a player. */
static int OfOldShip(HfMod* mod, uint32_t unit, const float at[3], const float own[3])
{
    static const uint64_t helldiver = 0x4D1C334D294DFA97ull, decal = 0x1B798F4F99A0B8C8ull;
    HfFn_UnitResourceName name_of = hf_fn_UnitResourceName(mod);
    HfFn_UnitNumMeshes meshes = hf_fn_UnitNumMeshes(mod);
    uint64_t name = name_of(unit);
    if (Listed(name)) return 1;
    if (name == helldiver || meshes == NULL || (name != decal && meshes(unit) == 0) || Far(at, own) > 0.01f) return 0;
    if (fabsf(at[0]) > BESIDE_X || fabsf(at[1]) > BESIDE_Y || at[2] < BESIDE_LOW) return 0;
    return hypotf(at[0] - V.way.to[0], at[1] - V.way.to[1]) > TABLE_WIDE || at[2] < V.way.to[2] - TABLE_LOW;
}

/* The game's own ship goes down out of sight. Each unit's place is kept, so that it comes back exactly. Nothing above is touched:
 * that is this ship and what was moved aboard. */
static void Sink(HfMod* mod, float highest)
{
    const HfApi* hf = HF_API(mod);
    HfFn_MainWorld main_world = hf_fn_MainWorld(mod);
    HfFn_UnitResourceName name = hf_fn_UnitResourceName(mod);
    HfFn_UnitLocalPosition local = hf_fn_UnitLocalPosition(mod);
    HfFn_UnitNodeWorldPosition where = hf_fn_UnitNodeWorldPosition(mod);
    HfFn_UnitSetLocalPosition set = hf_fn_UnitSetLocalPosition(mod);
    uintptr_t world = main_world != NULL ? (uintptr_t)main_world() : 0, units = 0;
    uint32_t count = 0;
    g_sunk_n = 0;
    if (world == 0 || name == NULL || local == NULL || where == NULL || set == NULL) return;
    if (hf->read(world + WORLD_UNITS, &count, sizeof count) != 0 || hf->read(world + WORLD_UNITS + 8, &units, sizeof units) != 0 || count > 100000) return;
    /* all are found before the first is moved, as one may hang on another */
    for (uint32_t i = 0; i < count && g_sunk_n < (int)(sizeof g_sunk / sizeof g_sunk[0]); i++)
    {
        uintptr_t unit = 0;
        uint32_t handle = 0;
        if (hf->read(units + i * 8u, &unit, 8) != 0 || unit == 0 || hf->read(unit + 8, &handle, 4) != 0 || handle == 0) continue;
        float at[3], own[3];
        if (!HasPlace(mod, handle) || !Floats(mod, where(handle, 0), at, 3) || !Floats(mod, local(handle, 0), own, 3) || at[2] > highest || !OfOldShip(mod, handle, at, own)) continue;
        g_sunk[g_sunk_n].unit = handle;
        g_sunk[g_sunk_n].down = own[2] - SUNK;
        memcpy(g_sunk[g_sunk_n++].at, own, sizeof g_sunk[0].at);
    }
    for (int i = 0; i < g_sunk_n; i++)
    {
        const float to[3] = {g_sunk[i].at[0], g_sunk[i].at[1], g_sunk[i].at[2] - SUNK};
        set(g_sunk[i].unit, 0, to);
    }
}

static void Raise(HfMod* mod)
{
    HfFn_UnitFromHandle object = hf_fn_UnitFromHandle(mod);
    HfFn_UnitSetLocalPosition set = hf_fn_UnitSetLocalPosition(mod);
    HfFn_UnitLocalPosition local = hf_fn_UnitLocalPosition(mod);
    int away = 0;
    float now[3];
    if (object != NULL && set != NULL && local != NULL)
        for (int i = 0; i < g_sunk_n; i++)
        {
            if (object(g_sunk[i].unit) == NULL || !HasPlace(mod, g_sunk[i].unit) || !Floats(mod, local(g_sunk[i].unit, 0), now, 3)) continue;
            if (fabsf(now[2] - g_sunk[i].down) < 1.0f) set(g_sunk[i].unit, 0, g_sunk[i].at);
            else away++; /* the game has put it somewhere since, as it does with who walks about: its word goes */
        }
    if (away > 0) HF_API(mod)->log(mod, "map: %d units of the old ship were moved by the game meanwhile, so they were in sight", away);
    g_sunk_n = 0;
}

void ViewForget(void) { memset(&V, 0, sizeof V); memset(&H, 0, sizeof H); g_sunk_n = 0; g_watch = 0; }
int ViewActive(void) { return V.active; }

static const Ship* g_ship; /* the one the map was opened on */

/* Everything back where it belongs. */
void ViewEnd(HfMod* mod)
{
    H.want = 0;
    if (!V.active) return;
    int n = g_sunk_n;
    V.active = 0;
    Raise(mod);
    RoomShift(mod, NULL);
    if (g_ship != NULL) StationsTable(mod, g_ship, 0);
    HF_API(mod)->log(mod, "map: closed, %d units of the old ship back; the game's camera left the player after %.2f s and was at the map after %.2f s", n, (double)V.left_at, (double)V.there_at);
}

static void Hook(HfMod* mod)
{
    const HfApi* hf = HF_API(mod);
    uintptr_t exe = hf->module_base("helldivers2.exe", NULL);
    g_mod = mod;
    g_hooked = exe != 0 && hf->code_matches(exe + RENDER_STEP, RENDER_STEP_CODE) && hf->hook(mod, exe + RENDER_STEP, (void*)Step, (void**)&g_step) == 0 ? 1 : -1;
    if (g_hooked < 0) hf->log(mod, "map: the camera cannot be led, so the galactic map shows the old bridge");
}

/* Aboard. The war table's place on the ship, `down` from there to the game's own table. */
void ViewTick(HfMod* mod, const Ship* s, float dt)
{
    const HfMenuStates* m = hf_global_MenuStates(mod);
    int open = m != NULL && m->presenter == MAP;
    Way way;
    if (g_hooked == 0) Hook(mod);
    if (g_hooked < 0 || !StationsTableWay(s, &way)) return;
    g_watch = 1;
    if (!V.active)
    {
        if (!open)
        {
            V.has_aboard = V.known && V.game[11] > (way.from[2] + way.to[2]) / 2.0f;
            if (V.has_aboard) memcpy(V.aboard, V.game, sizeof V.aboard);
            H.up = (Way){{way.to[0], way.to[1], way.to[2]}, {way.from[0], way.from[1], way.from[2]}, 1.0f / way.by};
            H.want = StationMoved(ST_WAR_TABLE);
            if (H.changed) { H.changed = 0; HF_API(mod)->log(mod, "table: %d parts of the hologram are over the ship's own table", H.parts_n); }
            return;
        }
        if (!V.has_aboard) return;
        V.has_aboard = 0;
        H.want = 0;
        g_ship = s;
        V.way = way;
        V.since = V.left_at = V.there_at = 0.0f;
        memcpy(V.start, V.aboard + 9, sizeof V.start);
        memcpy(V.shown, V.aboard, sizeof V.shown); /* the game may already have the camera at the map */
        Along(&way, V.aboard + 9, V.shown + 9);
        memcpy(V.hold, V.shown, sizeof V.hold);
        V.map_z = way.to[2] + 14.4f;
        V.where = AT_PLAYER;
        V.gone = 0;
        V.open = 1;
        V.glide = GLIDE;
        V.closed = 0.0f;
        Sink(mod, (way.from[2] + way.to[2]) / 2.0f);
        RoomShift(mod, &way);
        StationsTable(mod, s, 1);
        V.active = 1;
        HF_API(mod)->log(mod, "map: open, the ship is around it, %d units of the old ship are out of sight", g_sunk_n);
        return;
    }
    V.glide += dt;
    V.since += dt;
    static int surveyed; /* once a session: how the game's camera stands to the map, and what the map is made of */
    if (V.where == AT_MAP && !surveyed && V.since > V.there_at + 1.5f)
    {
        surveyed = 1;
        HF_API(mod)->log(mod, "map: the camera is at %.2f %.2f %.2f and looks along %.2f %.2f %.2f, over the table at %.2f %.2f %.2f", (double)V.game[9], (double)V.game[10], (double)V.game[11], (double)V.game[3], (double)V.game[4], (double)V.game[5], (double)way.to[0], (double)way.to[1], (double)way.to[2]);
        RoomSurvey(mod, "map survey", way.to, 5.0f);
    }
    V.open = open;
    V.closed = open ? 0.0f : V.closed + dt;
    if (V.closed > CLOSED && V.where != AT_MAP && ((V.where == AT_PLAYER && V.glide >= GLIDE) || V.closed > CLOSED_MOST)) ViewEnd(mod);
}
