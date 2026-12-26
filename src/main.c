/* The start: finding the ships among the session's mods. Then, on the ship, bringing the player aboard the one that is wanted and
 * back down again. */
#include <stdlib.h>
#include "yard.h"

#define SETTLE 3.0f      /* seconds on the ship before anything is done */
#define CHECK 1.5f       /* seconds until a teleport must have worked */
#define TRIES 5          /* at a time */
#define ROUNDS 3         /* of that many, WAIT seconds apart, before a ship is given up */
#define WAIT 2.0f
#define SHUT 0.5f        /* seconds a menu must be closed before the player is moved: the game does not do it before */
#define LEVEL 5.0f       /* metres up or down: that is on the ship's floor, wherever the player has walked to by now */
#define FALLEN 60.0f     /* metres under the ship's lowest solid */
#define LOGIN_MOST 20.0f /* seconds to wait for what the player owns */
#define SHARE_SHIP 1u

Ship* g_ships[MAX_SHIPS];
int g_ship_count, g_want = -1;

typedef enum Phase { BELOW, BUILDING, GOING_UP, ABOARD, GOING_DOWN, STUCK } Phase; /* STUCK: this visit it did not work */
static Phase g_phase;
static int g_flown = -1; /* the ship that is up */
static int g_tries, g_round, g_shared, g_visit_pods;
static float g_clock, g_on_ship, g_home[3], g_low;
static int g_has_home;
static uint32_t g_boarded; /* the body that was brought aboard */
static int g_told;
static char g_state[160] = "You are on the Super Destroyer.";

int IsJoiner(HfMod* mod)
{
    HfSession s = {sizeof s};
    HF_API(mod)->session(mod, &s);
    return s.role == HF_SESSION_JOINER;
}

const char* ShipState(void) { return g_state; }
static void Say(HfMod* mod, const char* text, const char* name)
{
    snprintf(g_state, sizeof g_state, text, name);
    HF_API(mod)->log(mod, "%s", g_state);
    HF_API(mod)->set_status(mod, g_state);
}

void ShipChoose(HfMod* mod, int index)
{
    g_want = index;
    snprintf(g_settings.ship, sizeof g_settings.ship, "%s", index >= 0 ? g_ships[index]->mod : "");
    if (!SettingsSave()) HF_API(mod)->log(mod, "settings: not saved");
    if (g_phase == STUCK) g_phase = BELOW;
    g_on_ship = SETTLE;
}

/* The ship that is up or on its way, -1 for the Super Destroyer: not the chosen one when that could not be flown. */
int ShipFlying(void) { return g_phase == BELOW || g_phase == STUCK || g_phase == GOING_DOWN ? -1 : g_flown; }

/* From the hellpods below back up to the ship. */
int ShipBelow(void) { return g_phase == ABOARD && g_visit_pods; }
void ShipBackUp(void)
{
    if (!ShipBelow()) return;
    g_visit_pods = 0;
    g_phase = GOING_UP;
    g_clock = 0.0f;
    g_tries = g_round = 0;
}

/* The ship this machine is to show: the player's own choice, or the host's. -1: none. */
static int Wanted(HfMod* mod)
{
    static uint32_t version, told;
    static int unknown;
    const HfApi* hf = HF_API(mod);
    HfSession s = {sizeof s};
    hf->session(mod, &s);
    if (s.version != version) { version = s.version; g_shared = 0; }
    if (s.role == HF_SESSION_JOINER)
    {
        uint32_t id = 0;
        if (hf->share_get(mod, SHARE_SHIP, &id, sizeof id) != sizeof id || id == 0) return -1;
        for (int i = 0; i < g_ship_count; i++) if (ShipHash(g_ships[i]->mod) == id) return i;
        if (told != id) { told = id; hf->log(mod, "the host flies a ship that is not installed here"); }
        return -1;
    }
    int want = g_want;
    if (want >= 0)
    {
        Owned own = ShipOwned(mod, g_ships[want]);
        if (own == OWNED_UNKNOWN && g_on_ship < LOGIN_MOST) return g_flown;
        if (own != OWNED_YES)
        {
            if (unknown != want + 1) { unknown = want + 1; hf->log(mod, "%s: %s", g_ships[want]->name, own == OWNED_NO ? "not bought" : "what the player owns is not known"); }
            want = -1;
        }
    }
    if (s.role == HF_SESSION_HOST)
    {
        uint32_t id = want >= 0 ? ShipHash(g_ships[want]->mod) : 0;
        static uint32_t last;
        if (!g_shared || last != id) { g_shared = 1; last = id; if (hf->share_set(mod, SHARE_SHIP, &id, sizeof id) != 0) hf->log(mod, "the ship was not shared: %s", hf->last_log(mod)); }
    }
    return want;
}

static void SpawnPoint(const Ship* s, float to[3]) { for (int k = 0; k < 3; k++) to[k] = s->origin[k] + s->spawn[k] + (k == 2 ? 0.3f : 0.0f); }
static float Apart(const float a[3], const float b[3]) { return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])); }

static float g_left[3]; /* where the player was before the first try */

/* One teleport and its checks. 1: there, 0: not yet, -1: given up. */
static int Go(HfMod* mod, const float to[3], const float at[3])
{
    if (g_clock < CHECK && g_tries > 0) return 0;
    if (g_tries > 0 && (Apart(at, to) < 3.0f || (Apart(at, g_left) > 30.0f && fabsf(at[2] - to[2]) < LEVEL && Apart(at, to) < 60.0f))) return 1;
    if (g_tries == 0) memcpy(g_left, at, sizeof g_left);
    if (g_tries > 0) HF_API(mod)->log(mod, "move %d of %d did not work: the Helldiver is at %.1f %.1f %.1f, not at %.1f %.1f %.1f", g_tries, TRIES, (double)at[0], (double)at[1], (double)at[2], (double)to[0], (double)to[1], (double)to[2]);
    if (g_tries++ >= TRIES) return -1;
    g_clock = 0.0f;
    return Teleport(mod, g_body, to) ? 0 : -1;
}
static int Busy(HfMod* mod) { return MenuOpen(mod) || PickerOpen(); } /* the player is at a menu: not moved now */
static void Next(Phase p) { g_phase = p; g_clock = SHUT; g_tries = 0; g_round = 0; }

static void Drop(void) /* the ship's world went, with all that was put in it */
{
    RoomForget();
    StationsForget();
    ViewForget();
    PadsReset();
    g_flown = -1;
    g_has_home = 0;
    g_visit_pods = 0;
    Next(BELOW);
}

/* How the frame rate is aboard and where, for the log: from the updates, of which there is one a frame. */
static void FrameRate(HfMod* mod, const Ship* s, const float at[3], float dt)
{
    static float time, longest;
    static int frames;
    if (dt > 1.0f) return; /* not a frame: the game was held up */
    time += dt;
    frames++;
    longest = fmaxf(longest, dt);
    if (time < 15.0f) return;
    HF_API(mod)->log(mod, "frame rate: %.0f a second, the longest frame %.0f ms; now at %.0f %.0f %.0f on the ship", (double)((float)frames / time), (double)(longest * 1000.0f), (double)(at[0] - s->origin[0]), (double)(at[1] - s->origin[1]), (double)(at[2] - s->origin[2]));
    time = longest = 0.0f;
    frames = 0;
}

static void ShipTick(HfMod* mod, float dt)
{
    const HfApi* hf = HF_API(mod);
    float at[3], to[3];
    g_on_ship += dt;
    g_clock += dt;
    if (!EntityAt(mod, g_body, at) || g_on_ship < SETTLE) return;
    if (!g_has_home) { g_has_home = 1; memcpy(g_home, at, sizeof g_home); }
    if (g_phase != BELOW && g_phase != STUCK && RoomGone(mod)) { hf->log(mod, "the ship is gone from the world"); Drop(); return; }
    int want = Wanted(mod);
    if (g_phase != ABOARD) ViewEnd(mod);
    switch (g_phase)
    {
    case STUCK:
        break;
    case BELOW:
        if (want < 0) break;
        g_flown = want;
        g_low = 1e9f;
        for (int i = 0; i < g_ships[want]->solids_n; i++) g_low = fminf(g_low, g_ships[want]->origin[2] + g_ships[want]->solids[i].at[2]);
        RoomBegin(mod, g_ships[want]);
        Say(mod, "%s is being brought alongside.", g_ships[want]->name);
        Next(BUILDING);
        break;
    case BUILDING:
    {
        RoomState r = want == g_flown ? RoomTick(mod, dt) : ROOM_NONE;
        if (r == ROOM_UP) { StationsMove(mod, g_ships[g_flown]); Next(GOING_UP); }
        else if (r == ROOM_FAILED) { Say(mod, "%s could not be built. The log says why.", g_ships[g_flown]->name); RoomForget(); g_flown = -1; Next(STUCK); }
        else if (r == ROOM_NONE) { RoomRemove(mod); g_flown = -1; Next(BELOW); }
        break;
    }
    case GOING_UP:
    {
        SpawnPoint(g_ships[g_flown], to);
        if (g_tries == 0 && Busy(mod)) { g_clock = 0.0f; if (!g_told) { g_told = 1; Say(mod, "%s is ready. Close this terminal to go aboard.", g_ships[g_flown]->name); } break; }
        g_told = 0;
        if (Busy(mod)) { g_clock = 0.0f; break; }
        if (g_tries == 0 && g_clock < SHUT) break;
        int r = Go(mod, to, at);
        if (r < 0 && ++g_round < ROUNDS) { g_tries = 0; g_clock = SHUT - WAIT; break; }
        if (r > 0) { Say(mod, "You are aboard %s.", g_ships[g_flown]->name); PadsReset(); g_boarded = g_body; Next(ABOARD); }
        else if (r < 0)
        {
            Say(mod, "%s could not be boarded. The log says why.", g_ships[g_flown]->name);
            StationsBack(mod);
            RoomRemove(mod);
            g_flown = -1;
            Next(STUCK);
        }
        break;
    }
    case ABOARD:
        RoomTick(mod, dt);
        if (!g_visit_pods) ViewTick(mod, g_ships[g_flown], dt);
        if (!g_visit_pods && !ViewActive() && !MenuOpen(mod)) StationsReach(mod, g_ships[g_flown], at);
        FrameRate(mod, g_ships[g_flown], at, dt);
        if (want != g_flown) { Next(GOING_DOWN); break; }
        if (g_boarded != g_body) /* the game gave the player a new body, down on its own bridge */
        {
            g_boarded = g_body;
            if (!g_visit_pods && at[2] < g_home[2] + 30.0f) { Next(GOING_UP); break; }
        }
        if (at[2] < g_low - FALLEN && !g_visit_pods && at[2] > g_home[2] + 30.0f) { hf->log(mod, "the Helldiver fell off at %.0f %.0f %.0f", (double)at[0], (double)at[1], (double)at[2]); Next(GOING_UP); break; }
        if (!g_visit_pods && PadsTick(mod, g_ships[g_flown], at, dt) == PAD_HELLPOD)
        {
            /* the hellpods are below: the player goes down to them, and the menu has the way back up */
            ViewEnd(mod);
            g_visit_pods = 1;
            Say(mod, "You are below, at the hellpods. %s is above you.", g_ships[g_flown]->name);
            Teleport(mod, g_body, g_home);
        }
        break;
    case GOING_DOWN:
    {
        if (!g_visit_pods && Busy(mod)) { g_clock = 0.0f; break; }
        if (!g_visit_pods && g_tries == 0 && g_clock < SHUT) break;
        int r = g_visit_pods ? 1 : Go(mod, g_home, at);
        if (r > 0)
        {
            StationsBack(mod);
            RoomRemove(mod);
            g_flown = -1;
            g_visit_pods = 0;
            Say(mod, "You are on the Super Destroyer.%s", "");
            Next(BELOW);
        }
        else if (r < 0) { Say(mod, "The way down did not work, so %s stays.", g_ships[g_flown]->name); g_want = g_flown; Next(ABOARD); }
        break;
    }
    }
}

static void Tick(HfMod* mod, float dt, void* user)
{
    (void)user;
    uint32_t state = HF_API(mod)->game_state(mod);
    OrbitalsTick(mod, dt);
    MenuTick(mod, dt, state == HF_STATE_SHIP && g_body != 0);
    if (state != HF_STATE_SHIP) return;
    BuyTick(mod, dt);
    ShipTick(mod, dt);
}

static void OnState(HfMod* mod, const HfStateEvent* e, void* user)
{
    (void)mod; (void)user;
    if (e->to == HF_STATE_PREPARE_SHIP || e->from == HF_STATE_SHIP) { Drop(); g_on_ship = 0.0f; g_body = 0; }
    if (e->from == HF_STATE_MISSION) OrbitalsClear();
}
static void OnSpawn(HfMod* mod, const HfSpawnEvent* e, void* user)
{
    (void)user;
    if (e->resource == HELLDIVER && e->authority) g_body = e->entity;
    uint32_t state = HF_API(mod)->game_state(mod);
    if (state == HF_STATE_PREPARE_SHIP || state == HF_STATE_SHIP) StationsSpawned(e);
}
static void OnStratagem(HfMod* mod, const HfStratagemEvent* e, void* user) { (void)user; OrbitalsUsed(mod, e); }
static void OnMessage(HfMod* mod, const HfMessageEvent* e, void* user) { (void)user; OrbitalsMessage(mod, e); }
static void OnRows(HfMod* mod, HfEvent event, void* user) { (void)event; (void)user; OrbitalsRows(mod); }

static int ByMod(const void* a, const void* b) { return strcmp((*(Ship* const*)a)->mod, (*(Ship* const*)b)->mod); }

/* Every mod of the session with a ship.txt is a ship. In the order of their ids, so that every machine numbers their strikes alike. */
static void FindShips(const HfApi* hf, HfMod* mod)
{
    HfModInfo info = {.size = sizeof info};
    for (uint32_t i = 0; hf->mods(mod, i, &info); i++)
    {
        char why[200] = "";
        char* text = info.folder != NULL && info.folder[0] != 0 && info.id != NULL ? ReadText(info.folder, "ship.txt", 1u << 20) : NULL;
        if (text == NULL) continue;
        Ship* s = g_ship_count < MAX_SHIPS ? calloc(1, sizeof *s) : NULL;
        if (s == NULL) hf->log(mod, "%s: no room for another ship", info.id);
        else if (strlen(info.id) >= sizeof s->mod || strlen(info.folder) >= sizeof s->folder || !ShipParse(s, text, why, sizeof why))
        {
            hf->log(mod, "%s: its ship.txt is refused: %s", info.id, why);
            free(s);
        }
        else
        {
            strcpy(s->mod, info.id);
            strcpy(s->folder, info.folder);
            for (int k = 0; k < s->prices_n; k++)
            {
                char item[40];
                snprintf(item, sizeof item, "price-%s", kCurrencies[s->prices[k].currency].name);
                s->prices[k].id = WarbondItemId(s->mod, "ship", item);
            }
            PictureRead(s->folder, &s->picture);
            g_ships[g_ship_count++] = s;
        }
        free(text);
    }
    qsort(g_ships, (size_t)g_ship_count, sizeof g_ships[0], ByMod);
    for (int i = 0; i < g_ship_count; i++)
        hf->log(mod, "ship: %s (%s), %d rooms, %d solids, %d hellpods, %d props, %d orbitals, %s", g_ships[i]->name, g_ships[i]->mod, g_ships[i]->looks_n, g_ships[i]->solids_n, g_ships[i]->pods_n,
                g_ships[i]->props_n, g_ships[i]->orbitals_n, g_ships[i]->prices_n > 0 ? "to be bought" : "free");
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* hf, HfMod* mod)
{
    if (hf->version < 23 || hf->size < offsetof(HfApi, screen_show) + sizeof hf->screen_show) return 1;
    hf->log(mod, "Shipyard, Pre-Release Build %d", YARD_BUILD);
    SettingsLoad(mod);
    FindShips(hf, mod);
    for (int i = 0; i < g_ship_count; i++) if (!strcmp(g_ships[i]->mod, g_settings.ship)) g_want = i;
    OrbitalsAdd(hf, mod);
    MenuAdd(hf, mod);
    hf_on_projectiles_ready(mod, OnRows, NULL);
    hf_on_state(mod, OnState, NULL, 0);
    hf_on_spawn(mod, OnSpawn, NULL, 0);
    hf_on_stratagem(mod, OnStratagem, NULL, 0);
    hf_subscribe_(mod, HF_ON_MESSAGE, HF_LISTENER_(OnMessage), NULL, 0);
    hf_on_game_thread(mod, Tick, NULL);
    return 0;
}
