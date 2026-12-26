/* The galactic map. The game shows it at the Super Destroyer's war table and flies the camera there, wherever the table has been moved
 * to. So while it is open, this ship's rooms come down around that table, the old bridge goes out of sight, and the camera's way down
 * is left out: from the player's place on this ship it glides to the map as if both had been there all along. What stops the player
 * stays where it is, and so does the player. */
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
#define POSE 16               /* a unit's local pose: right, forward, up, position, scale */

typedef uint64_t (*StepFn)(void* app);
typedef enum Where { AT_PLAYER, ON_THE_WAY, AT_MAP } Where;
typedef struct Sunk { uint32_t unit; float at[3]; } Sunk;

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
    float down[3], start[3];   /* the ship's way down; where the game's camera was when the map opened */
    float map_z;               /* under it, the game's camera has come to the map */
    int open;                  /* the map is */
    float rest[3];             /* where the game's camera last was while it was open */
    float hold[POSE], from[POSE], shown[POSE], glide, closed;
    Where where;
} V;
static Sunk g_sunk[4000];
static int g_sunk_n;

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
    if (now == AT_PLAYER) { for (int k = 0; k < 3; k++) to[9 + k] += V.down[k]; memcpy(V.hold, to, sizeof to); }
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

static int g_watch; /* aboard: the camera is looked after */
static uint64_t Step(void* app)
{
    if (g_watch) Camera();
    return g_step(app);
}

/* ---- the ships, on the game thread --------------------------------------------------------------------------- */

static int IsOldShip(uint64_t name)
{
    for (int i = 0; i < UNIT_NAMES; i++) if (kOldShip[i] == name) return 1;
    return 0;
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
        if (hf->read(units + i * 8u, &unit, 8) != 0 || unit == 0 || hf->read(unit + 8, &handle, 4) != 0 || handle == 0 || !IsOldShip(name(handle))) continue;
        float at[3], own[3];
        if (!HasPlace(mod, handle) || !Floats(mod, where(handle, 0), at, 3) || !Floats(mod, local(handle, 0), own, 3) || at[2] > highest) continue;
        g_sunk[g_sunk_n].unit = handle;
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
    if (object != NULL && set != NULL) for (int i = 0; i < g_sunk_n; i++) if (object(g_sunk[i].unit) != NULL) set(g_sunk[i].unit, 0, g_sunk[i].at);
    g_sunk_n = 0;
}

void ViewForget(void) { memset(&V, 0, sizeof V); g_sunk_n = 0; g_watch = 0; }
int ViewActive(void) { return V.active; }

/* Everything back where it belongs. */
void ViewEnd(HfMod* mod)
{
    if (!V.active) return;
    const float up[3] = {-V.down[0], -V.down[1], -V.down[2]};
    int n = g_sunk_n;
    V.active = 0;
    Raise(mod);
    RoomShift(mod, up);
    StationsTable(mod, 0);
    HF_API(mod)->log(mod, "map: closed, %d units of the old ship back", n);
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
    float down[3];
    if (g_hooked == 0) Hook(mod);
    if (g_hooked < 0 || !StationsTableWay(s, down)) return;
    g_watch = 1;
    if (!V.active)
    {
        if (!open)
        {
            V.has_aboard = V.known && V.game[11] > s->origin[2] + down[2] / 2.0f;
            if (V.has_aboard) memcpy(V.aboard, V.game, sizeof V.aboard);
            return;
        }
        if (!V.has_aboard) return;
        V.has_aboard = 0;
        memcpy(V.down, down, sizeof down);
        memcpy(V.start, V.aboard + 9, sizeof V.start);
        memcpy(V.shown, V.aboard, sizeof V.shown); /* the game may already have the camera at the map */
        for (int k = 0; k < 3; k++) V.shown[9 + k] += down[k];
        memcpy(V.hold, V.shown, sizeof V.hold);
        V.map_z = s->origin[2] + down[2] + 15.0f;
        V.where = AT_PLAYER;
        V.gone = 0;
        V.open = 1;
        V.glide = GLIDE;
        V.closed = 0.0f;
        Sink(mod, s->origin[2] + down[2] / 2.0f);
        RoomShift(mod, down);
        StationsTable(mod, 1);
        V.active = 1;
        HF_API(mod)->log(mod, "map: open, the ship is around it, %d units of the old ship are out of sight", g_sunk_n);
        return;
    }
    V.glide += dt;
    V.open = open;
    V.closed = open ? 0.0f : V.closed + dt;
    if (V.closed > CLOSED && V.where != AT_MAP && ((V.where == AT_PLAYER && V.glide >= GLIDE) || V.closed > CLOSED_MOST)) ViewEnd(mod);
}
