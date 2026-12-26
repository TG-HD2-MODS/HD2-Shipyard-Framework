/* Runs the whole mod against a stand-in for HellForge and the game: boards a ship, uses its places, fires its orbitals, leaves,
 * and does the same as a friend who joined. It shows the mod's own logic is right, not that the game does what the stand-in does. */
#include <stdarg.h>
#include <stdlib.h>
#include "yard.h"

int hellforge_mod_init(const HfApi* hf, HfMod* mod);
static HfApi api;
static struct { const HfApi* hf; } mod_object;
#define MOD ((HfMod*)&mod_object)
static int bad, quiet = 1;
#define CHECK(x) do { if (!(x)) { bad++; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

static HfListener listeners[32];
static HfTickCallback tick;
static HfEventCallback rows;
static uint32_t state = HF_STATE_TITLE, role;
static char last[400];
static void Log(HfMod* m, const char* f, ...) { va_list a; va_start(a, f); vsnprintf(last, sizeof last, f, a); va_end(a); if (!quiet) puts(last); }
static const char* LastLog(HfMod* m) { return "(why)"; }
static int On(HfMod* m, HfEvent e, HfEventCallback c, void* u) { if (e == HF_EVENT_PROJECTILES_READY) rows = c; return 0; }
static int Subscribe(HfMod* m, uint32_t k, HfListener l, void* u, int32_t p) { listeners[k] = l; return 1; }
static int OnThread(HfMod* m, HfTickCallback c, void* u) { tick = c; return 1; }
static uint32_t GameState(HfMod* m) { return state; }
static uint32_t version;
static void Session(HfMod* m, HfSession* s) { s->role = role; s->version = version; }
static void Status(HfMod* m, const char* t) {}
static uint64_t Hash(const char* n) { uint64_t h = 1469598103934665603ull; while (*n) h = (h ^ (uint8_t)*n++) * 1099511628211ull; return h; }

static HfModInfo mods[6];
static uint32_t mods_n;
static int Mods(HfMod* m, uint32_t i, HfModInfo* o) { CHECK(o->size == sizeof *o); if (i >= mods_n) return 0; *o = mods[i]; o->size = sizeof *o; return 1; }

static HfDamageInfo damage[64]; static HfProjectileSettings shot[64];
static uint32_t n_damage, n_blast, n_shot, n_strat;
static char strat_name[64][100];
static uint32_t AddDamage(HfMod* m, const HfDamage* d) { return 700 + n_damage++; }
static uint32_t AddBlast(HfMod* m, const HfExplosion* e) { CHECK(e->damage >= 700); return 500 + n_blast++; }
static uint32_t AddShot(HfMod* m, const HfProjectile* p) { CHECK(p->impact_explosion >= 500); return 400 + n_shot++; }
static uint32_t AddStrat(HfMod* m, const HfStratagem* s) { snprintf(strat_name[n_strat], 100, "%s", s->name); CHECK(s->code[0] && s->title[0]); return 150 + n_strat++; }
static uint32_t AddCategory(HfMod* m, const HfStratagemCategory* c) { return 1; }
static uintptr_t DamageRow(uint32_t i) { return (uintptr_t)&damage[i - 700]; }
static uintptr_t ShotRow(uint32_t i) { return (uintptr_t)&shot[i - 400]; }

static uint8_t* game;
static uintptr_t Base(const char* m, size_t* n) { return (uintptr_t)game; }
static int Matches(uintptr_t a, const char* p) { CHECK(a == (uintptr_t)game + 0x5A2BB0 || a == (uintptr_t)game + 0x689BC0); return 1; }
/* a unit without a scene graph, as the game has some: the engine gives an address near zero for its place */
static uint32_t placeless;
static int Read(uintptr_t a, void* b, size_t n) { if (a < 0x10000) return 1; memcpy(b, (void*)a, n); return 0; }
static int package_state = HF_PACKAGE_RESIDENT, loads;
#define PELICANS 0x131FE264B7380717ull /* the game's, not in HellForge's catalogue */
static int Load(HfMod* m, uint64_t p) { loads++; return p == PELICANS ? 0 : package_state; }
static uint64_t package_map[32]; static HfPackageSystem package_system = {package_map, 16}; static int game_loads;
static void AskPackage(void* s, const uint64_t* p, uint32_t n) { CHECK(s == &package_system && n == 1 && *p == PELICANS); game_loads++; }

/* ---- the world */
typedef struct Object { uint32_t head[4]; uint64_t resource; int alive; float pose[16]; float wide[3]; int hidden, linked; uint8_t light[0x70]; } Object;
static Object objects[8000];
static uint32_t n_objects;
static uint8_t worlds[2][0x231000];
static int world_now, alive, refuse_after = -1;

static uint64_t no_glow;
static uint8_t Can(uint64_t t, uint64_t n) { return n != Hash("tg/none/none") && (no_glow == 0 || n != no_glow) && (n != 0xEF3A4136B21592CBull || game_loads > 0) && n != 0xDEC89A1588C9D726ull; }
static Object* Of(uint32_t h) { return h >= 1 && h <= n_objects && objects[h - 1].alive ? &objects[h - 1] : NULL; }
static uint32_t Make(uint64_t r, const float* p) { Object* o = &objects[n_objects++]; o->head[2] = n_objects; o->resource = r; o->alive = 1; memcpy(o->pose, p, 64); o->wide[0] = o->wide[1] = o->wide[2] = 1; o->hidden = 0; { float l[3] = {80, 0, 12}; memcpy(o->light + 0x2C, l, 12); } alive++; return n_objects; }
static int seen_solid, look_after_solid;
static void* SpawnUnit(void* w, const uint64_t* r, const uint64_t* n, const float* p, uint32_t a, uint64_t b, uint8_t c, uint64_t d)
{
    CHECK(w == worlds[world_now] && p[15] == 1.0f);
    if (refuse_after == 0) return NULL;
    if (refuse_after > 0) refuse_after--;
    if (*r == Hash("tg/shipyard/collider")) seen_solid = 1;
    else if (seen_solid && *r == Hash("tg/flagship/bridge")) look_after_solid = 1;
    return &objects[Make(*r, p) - 1];
}
static void* Unit(uint32_t h) { return Of(h); }
static void* world_units[8000];
static void* World(void)
{
    uint8_t* w = worlds[world_now]; void* list = world_units;
    for (uint32_t i = 0; i < n_objects; i++) world_units[i] = objects[i].alive ? &objects[i] : NULL;
    memcpy(w + 0x2305B8, &n_objects, 4); memcpy(w + 0x2305C0, &list, 8);
    return w;
}
/* the camera: its unit's local pose, and the frame that is rendered with it */
static uint32_t camera; static float camera_pose[16];
static uint32_t Cameras(uint32_t h) { return h == camera || h == placeless; }
static uint32_t Nodes(uint32_t h) { return h == placeless ? 0 : 1; }
static const float* LocalAt(uint32_t h, int32_t n) { return h == placeless ? (const float*)0x24 : Of(h) ? Of(h)->pose + 12 : NULL; }
static const float* LocalPose(uint32_t h, int32_t n) { static float none[16]; if (h == placeless) return (const float*)(uintptr_t)8; return h == camera ? camera_pose : none; }
static void SetLocalPose(uint32_t h, int32_t n, const float* p) { CHECK(h == camera); memcpy(camera_pose, p, 64); }
static int updated; static void Update(void* w, void* u) { if (u == Of(camera)) updated++; else CHECK(u != NULL); }
static uint64_t (*step)(void*); static uint64_t EngineStep(void* app) { return 77; }
static int HookAt(HfMod* m, uintptr_t t, void* d, void** o) { step = (uint64_t (*)(void*))d; *o = (void*)EngineStep; return 0; }
static void Render(float x, float y, float z, int looks_up)
{
    static const float ahead[16] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1, 0}, down[16] = {1, 0, 0, 0, 0, -1, 0, 1, 0, 0, 0, 0, 1, 1, 1, 0};
    memcpy(camera_pose, looks_up ? ahead : down, 64); camera_pose[9] = x; camera_pose[10] = y; camera_pose[11] = z;
    if (step) CHECK(step(NULL) == 77);
    float seen[16] = {0}; memcpy(seen + 12, camera_pose + 9, 12); memcpy(worlds[world_now] + 0x230920, seen, 64);
}
static uint8_t Alive(uint32_t h) { return Of(h) != NULL; }
static uint64_t NameOf(uint32_t h) { return Of(h)->resource; }
static void* unit_list[8001]; static uint8_t unit_ages[8001]; static HfUnitRegistry registry = {.objects = unit_list, .count = 8001, .generations = unit_ages};
static int Standing(uint64_t r) { int n = 0; for (uint32_t i = 0; i < n_objects; i++) n += objects[i].alive && objects[i].resource == r; return n; }
static const float* NodeAt(uint32_t h, int32_t n) { if (h == placeless) return (const float*)0x30; return Of(h) ? Of(h)->pose + 12 : NULL; }
static void SetAt(uint32_t h, int32_t n, const float* p) { CHECK(h != placeless); CHECK(Of(h) != NULL); if (Of(h)) memcpy(Of(h)->pose + 12, p, 12); }
static const float* WideOf(uint32_t h, int32_t n) { return h == placeless ? (const float*)0x30 : Of(h) ? Of(h)->wide : NULL; }
static void SetWide(uint32_t h, int32_t n, const float* p) { CHECK(h != placeless && Of(h) != NULL); if (Of(h)) memcpy(Of(h)->wide, p, 12); }
static void Show(uint32_t h, uint8_t on, uint8_t x) { CHECK(Of(h) != NULL && x == 1); if (Of(h)) Of(h)->hidden = !on; }
#define LAMP 0x51A3ull
static uint32_t Meshes(uint32_t h) { CHECK(h != placeless); return Of(h) && Of(h)->resource != LAMP; }
static uint32_t Lights(uint32_t h) { return Of(h) && Of(h)->resource == Hash("content/env_ship/shiplight"); }
static void* LightOf(uint32_t h, uint32_t i) { return Of(h)->light; }
static int synced; static void Sync(void* l) { synced++; }
static uint64_t unit_table[0x100]; static HfEngineApi engine_api;
static float LampOf(int i, int at) { for (uint32_t k = 0; k < n_objects; k++) if (objects[k].alive && Lights(k + 1) && i-- == 0) { float v; memcpy(&v, objects[k].light + at, 4); return v; } return -1; }
static void Destroy(void* w, const uint32_t* u, uint32_t n) { for (uint32_t i = 0; i < n; i++) { CHECK(Of(u[i]) != NULL); if (Of(u[i])) { Of(u[i])->alive = 0; alive--; } } }

/* ---- entities: those with a motion record, and stations that are only units */
#define ENTITIES 40
static uint8_t descriptor[ENTITIES][0x20];
static void* descriptors[ENTITIES];
static uint8_t position[ENTITIES * 0xA4];
static HfMotionManager motion;
static uint8_t ent_desc[200][0x20];
static uint8_t* EntDesc(uint32_t e) { return e < 200 && *(uint32_t*)(ent_desc[e] + 8) == e && e ? ent_desc[e] : NULL; }
static float* PosOf(uint32_t e) { for (uint32_t i = 0; i < motion.count; i++) if (*(uint32_t*)(descriptor[i] + 8) == e) return (float*)(position + i * 0xA4); return NULL; }
static int Authority(HfMod* m, uint32_t e) { return role != HF_SESSION_JOINER || e == 10; }
static int teleports, teleport_fails;
static void Teleported(void* n, uint32_t e, const float p[3]) { teleports++; if (e == 10 && teleport_fails > 0) { teleport_fails--; return; } if (PosOf(e)) memcpy(PosOf(e), p, 12); }
static HfMenuStates menu; static int opened;
static uint64_t OpenPresenter(void* m, int32_t p, void* a) { CHECK(m == (uint8_t*)&menu + 0x4288); opened = p; return 1; }
static HfProgression* progress;

static uintptr_t Function(HfMod* m, const char* n)
{
    static const struct { const char* name; void* fn; } all[] = {{"MainWorld", (void*)World}, {"CanGetResource", (void*)Can}, {"WorldSpawnUnit", (void*)SpawnUnit}, {"UnitFromHandle", (void*)Unit},
        {"UnitNodeWorldPosition", (void*)NodeAt}, {"WorldQueueUnitsDestroy", (void*)Destroy}, {"UnitSetLocalPosition", (void*)SetAt}, {"EntityDescriptor", (void*)EntDesc}, {"OpenMenuPresenter", (void*)OpenPresenter}, {"UnitLocalPosition", (void*)LocalAt}, {"UnitLocalPose", (void*)LocalPose}, {"UnitSetLocalPose", (void*)SetLocalPose}, {"UpdateUnit", (void*)Update}, {"UnitNumCameras", (void*)Cameras}, {"UnitNumSceneGraphItems", (void*)Nodes}, {"RequestPackages", (void*)AskPackage}, {"UnitAlive", (void*)Alive}, {"UnitResourceName", (void*)NameOf}, {"UnitLocalScale", (void*)WideOf}, {"UnitSetLocalScale", (void*)SetWide}, {"UnitSetUnitVisibility", (void*)Show}, {"UnitNumMeshes", (void*)Meshes}, {"UnitNumLights", (void*)Lights}, {"LightSync", (void*)Sync}};
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) if (!strcmp(all[i].name, n)) return (uintptr_t)all[i].fn;
    CHECK(!"a known function"); return 0;
}
static uintptr_t Global(HfMod* m, const char* n)
{
    static void* cell[6];
    cell[0] = &motion; cell[1] = &menu; cell[2] = progress; cell[3] = &package_system; cell[4] = &registry; cell[5] = &engine_api; engine_api.unit = unit_table; unit_table[0x590 / 8] = (uint64_t)(uintptr_t)LightOf;
    for (uint32_t i = 0; i < n_objects; i++) unit_list[i + 1] = &objects[i];
    return !strcmp(n, "MotionManager") ? (uintptr_t)&cell[0] : !strcmp(n, "MenuStates") ? (uintptr_t)&cell[1] : !strcmp(n, "Progression") ? (uintptr_t)&cell[2] : !strcmp(n, "PackageSystem") ? (uintptr_t)&cell[3] : !strcmp(n, "UnitRegistry") ? (uintptr_t)&cell[4] : !strcmp(n, "EngineApi") ? (uintptr_t)&cell[5] : 0;
}

/* ---- the overlay: the screens, drawn into a list of commands that the clicks look their buttons up in. Written out as text when
 * a file is asked for, which tests/picture.py makes a picture of. */
static HfScreen screens[3]; static int is_open[3], shown_opened[3], n_screens; static uint32_t taken_key;
static int AddScreen(HfMod* m, const HfScreen* s) { CHECK(s->size == sizeof *s && s->draw != NULL); if (s->key != 0 && s->key == taken_key) return 0; screens[++n_screens] = *s; return n_screens; }
static void ScreenShow(HfMod* m, int id, int open) { CHECK(id >= 1 && id <= n_screens); is_open[id] = open; }
static struct Text { char text[200]; float x, y; HfColour colour; } texts[200]; static int n_texts;
static float clicks_box[4]; static int pictures; static const void* picture_drawn; static FILE* paper;
static float Wide(const char* t, float size, uint32_t face) { return (float)strlen(t) * size * 0.63f; }
static void Rect(float a, float b, float c, float d, HfColour f, HfColour o, float t) { if (paper) fprintf(paper, "rect %f %f %f %f %u %u %f\n", a, b, c, d, f, o, t); }
static float Text(float x, float y, const char* t, float size, uint32_t face, uint32_t align, HfColour c)
{
    CHECK(n_texts < 200); CHECK(strlen(t) < 200);
    snprintf(texts[n_texts].text, 200, "%s", t); texts[n_texts].x = x; texts[n_texts].y = y; texts[n_texts++].colour = c;
    if (paper) fprintf(paper, "text %f %f %f %u %u %u %s\n", x, y, size, face, align, c, t);
    return Wide(t, size, face);
}
static HfImage* ImageCreate(uint32_t w, uint32_t h, const void* p) { pictures++; CHECK(w <= 1400 && h <= 500); return (HfImage*)(uintptr_t)p; }
static void Image(HfImage* i, const HfRect* b, const HfRect* part, HfColour t) { picture_drawn = i; if (paper) { fprintf(paper, "image %f %f %f %f ", b->x0, b->y0, b->x1, b->y1); for (int k = 0; k < g_ship_count; k++) if (g_ships[k]->picture.rgba == (void*)i) fprintf(paper, "%s", g_ships[k]->folder); fputc('\n', paper); } }
static void Lines(const HfPoint* p, uint32_t n, HfColour c, float t, int closed) { CHECK(n >= 2 && !closed); if (paper) { fprintf(paper, "lines %u %f", c, t); for (uint32_t i = 0; i < n; i++) fprintf(paper, " %f %f", p[i].x, p[i].y); fputc('\n', paper); } }
static void Polygon(const HfPoint* p, uint32_t n, HfColour c) { CHECK(n >= 3); if (paper) { fprintf(paper, "polygon %u", c); for (uint32_t i = 0; i < n; i++) fprintf(paper, " %f %f", p[i].x, p[i].y); fputc('\n', paper); } }
static void Circle(float x, float y, float r, HfColour f, HfColour o, float t) { if (paper) fprintf(paper, "circle %f %f %f %u %u %f\n", x, y, r, f, o, t); }
static int clips;
static void ClipPush(float a, float b, float c, float d) { clips++; if (paper) fprintf(paper, "clip %f %f %f %f\n", a, b, c, d); }
static void ClipPop(void) { clips--; CHECK(clips >= 0); if (paper) fprintf(paper, "unclip\n"); }
static void Backdrop(float a, float b, float c) { if (paper) fprintf(paper, "backdrop %f\n", a); }
static void TakeClicks(float a, float b, float c, float d) { clicks_box[0] = a; clicks_box[1] = b; clicks_box[2] = c; clicks_box[3] = d; }
static HfDraw draw = {.size = sizeof draw, .width = 1920, .height = 1080, .pixels = 1, .rect = Rect, .lines = Lines, .polygon = Polygon, .circle = Circle, .clip_push = ClipPush, .clip_pop = ClipPop, .text = Text, .text_width = Wide, .image_create = ImageCreate, .image = Image, .backdrop = Backdrop, .take_clicks = TakeClicks};
/* the screens as they are now, into the file asked for */
static const char* paper_name; static void Watch(void);
static void Draws(const char* end) { char name[600]; if (paper_name == NULL) return; Watch(); snprintf(name, sizeof name, "%s%s", paper_name, end); paper = fopen(name, "w"); Watch(); fclose(paper); paper = NULL; }
/* one frame of every open screen, as the render thread draws them */
static void Frame(HfInput in)
{
    in.size = sizeof in;
    n_texts = 0; picture_drawn = NULL;
    for (int i = 1; i <= n_screens; i++)
    {
        if (is_open[i] && !shown_opened[i]) { shown_opened[i] = 1; if (screens[i].opened) screens[i].opened(NULL, 1); }
        if (!shown_opened[i]) continue;
        in.closing = !is_open[i];
        if (!screens[i].draw(NULL, &draw, &in, 0.016f)) { CHECK(in.closing); shown_opened[i] = 0; if (screens[i].opened) screens[i].opened(NULL, 0); }
        else CHECK(!in.closing);
    }
    CHECK(clips == 0);
}
static void Point(float x, float y) { Frame((HfInput){.x = x, .y = y}); }
static struct Text* See(const char* part) { for (int i = 0; i < n_texts; i++) if (strstr(texts[i].text, part)) return &texts[i]; return NULL; }
static int Sees(const char* part) { Point(5, 5); return See(part) != NULL; }
static void Watch(void); static void Run(float);
/* clicks on what says so; the game answers in the next ticks */
static void Click(const char* part)
{
    Watch();
    struct Text* t = See(part);
    if (t == NULL) { bad++; printf("FAILED: nothing says %s\n", part); return; }
    float x = t->x, y = t->y;
    Frame((HfInput){.x = x + (x < 200 ? 5 : 0), .y = y, .down = HF_MOUSE_LEFT, .pressed = HF_MOUSE_LEFT});
    Run(0.05f); Point(5, 5);
}
/* holds the mouse on what says so, as the shops want it */
static void Hold(const char* part, float seconds)
{
    Watch();
    struct Text* t = See(part);
    CHECK(t != NULL);
    if (t == NULL) return;
    HfInput in = {.x = t->x, .y = t->y, .down = HF_MOUSE_LEFT, .pressed = HF_MOUSE_LEFT};
    for (float at = 0; at < seconds; at += 0.016f) { Frame(in); in.pressed = 0; }
    Run(0.05f); Point(5, 5);
}
static void Watch(void) { Run(0.25f); Point(5, 5); }

/* ---- the shop */
static struct { uint32_t item, id, currency; int cost; } wanted; static int requests, shop_says_no;
static int32_t* Purse(uint32_t item);
static void Request(uint64_t p, uint32_t item, int32_t cost, uint32_t currency) { CHECK(p == (uint64_t)(uintptr_t)progress); requests++; wanted.item = item; wanted.cost = cost; wanted.currency = currency; progress->pending_buy = 1; }
#define COUNT 0x200000u /* where this stand-in keeps the catalogue: read out of the code, as in the game */
#define INDEX 0x200100u
#define RECORDS 0x210000u
static int32_t* Purse(uint32_t item)
{
    uint8_t* p = (uint8_t*)progress;
    for (uint32_t i = 0; i < 300; i++) if (*(uint32_t*)(p + INDEX + i * 0x18 + 4) == item) return (int32_t*)(p + RECORDS + *(uint32_t*)(p + INDEX + i * 0x18) * 0xB8 + 0xB0);
    CHECK(!"an item"); return NULL;
}
static void Serve(void)
{
    if (!progress->pending_buy) return;
    progress->pending_buy = 0;
    int32_t* purse = Purse(wanted.currency);
    if (shop_says_no || *purse < wanted.cost) return;
    *purse -= wanted.cost;
    ((uint32_t*)((uint8_t*)progress + 0xD8A5C))[progress->bought_count++] = wanted.item;
}

/* ---- co-op and shots */
static uint32_t shared; static int shares; static uint8_t sent[64]; static uint32_t sent_n; static uint64_t sent_to;
static int ShareSet(HfMod* m, uint64_t k, const void* v, uint32_t n) { CHECK(role == HF_SESSION_HOST && n == 4); memcpy(&shared, v, 4); shares++; return 0; }
static uint32_t ShareGet(HfMod* m, uint64_t k, void* v, uint32_t n) { memcpy(v, &shared, 4); return 4; }
static int Send(HfMod* m, uint64_t to, const void* d, uint32_t n) { memcpy(sent, d, n); sent_n = n; sent_to = to; return 0; }
static int shells, waits; static float shell_to[200][3]; static uint32_t shell_type;
static int Shoot(HfMod* m, uint32_t t, const float p[3], const float d[3])
{
    CHECK(role != HF_SESSION_JOINER);
    if (waits > 0) { waits--; return HF_ACT_WAITING; }
    CHECK(fabsf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2] - 1.0f) < 1e-3f && d[2] < -0.9f);
    float f = (p[2] - 10.0f) / -d[2];
    for (int k = 0; k < 3; k++) shell_to[shells][k] = p[k] + d[k] * f;
    shells++; shell_type = t;
    return HF_ACT_REQUESTED;
}

static void Run(float seconds) { for (float t = 0; t < seconds; t += 1.0f / 60.0f) tick(MOD, 1.0f / 60.0f, NULL); for (int i = 1; i <= n_screens; i++) if (!is_open[i] && shown_opened[i]) Point(5, 5); }
static void State(uint32_t to) { HfStateEvent e = {{sizeof e, HF_ON_STATE}, state, to}; state = to; listeners[HF_ON_STATE](MOD, &e.info, NULL); }
static void SpawnEntity(uint32_t e, uint64_t r, float x, float y, float z, int moves)
{
    float pose[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1};
    *(uint64_t*)ent_desc[e] = r; *(uint32_t*)(ent_desc[e] + 8) = e; *(uint32_t*)(ent_desc[e] + 12) = Make(r, pose);
    if (moves) { uint32_t i = motion.count++; *(uint32_t*)(descriptor[i] + 8) = e; descriptor[i][0x14] = 1; memcpy(position + i * 0xA4, pose + 12, 12); }
    HfSpawnEvent s = {{sizeof s, HF_ON_SPAWN}, .entity = e, .resource = r, .authority = 1};
    listeners[HF_ON_SPAWN](MOD, &s.info, NULL);
}
static int ship_units;
static void Arrive(void)
{
    motion.count = 0; memset(ent_desc, 0, sizeof ent_desc); n_objects = 0; alive = 0; memset(objects, 0, sizeof objects);
    world_now ^= 1;
    State(HF_STATE_PREPARE_SHIP);
    SpawnEntity(20, 0x47A282584F49B90Bull, 0, 15.5f, 20.24f, 0); SpawnEntity(21, 0x2ACB27102212AE91ull, 0, 14, 21, 0); SpawnEntity(22, 0x1EAD9F7191BFC50Aull, 1, 18, 20.04f, 1);
    SpawnEntity(23, 0x5B390845A8E3FC29ull, -3, -1, 20.24f, 0);
    for (uint32_t i = 0; i < 4; i++) SpawnEntity(24 + i, 0x5A6672168EAF4994ull, -3, (float)i - 3, 20.24f, 0);
    SpawnEntity(30, 0x6D5E37A8AD1FAC2Bull, 0, 21.4f, 19, 0);
    for (uint32_t i = 0; i < 3; i++) SpawnEntity(31 + i, 0x4821CF7AAFEA1419ull, (float)i, 23, 19, 0);
    State(HF_STATE_SHIP);
    SpawnEntity(10, HELLDIVER, 1, 2, 20.24f, 1);
    { float none[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; placeless = Make(0xCE2566805C9E893Aull, none); }
    ship_units = alive;
}
static float* Me(void) { return PosOf(10); }
static int High(void) { return Me()[2] > 400.0f; }
static void Stand(float x, float y, float z) { Run(0.7f); Me()[0] = x; Me()[1] = y; Me()[2] = 500 + z; Run(1.0f); }
static void Key(void) { CHECK(screens[1].key == 0x73 && screens[1].can_open(NULL)); is_open[1] = 1; Watch(); }
static void Fly(const char* name) { Key(); Click(name); Click("FLY THIS SHIP"); CHECK(!is_open[1]); }

static void Refused(const char* text, const char* why_part)
{
    static Ship s; char why[200] = "";
    memset(&s, 0, sizeof s);
    int ok = ShipParse(&s, text, why, sizeof why);
    CHECK(!ok && strstr(why, why_part) != NULL);
    if (ok || !strstr(why, why_part)) printf("   got: %s\n", why);
}

int main(int argc, char** argv)
{
    if (getenv("VERBOSE")) quiet = 0;
    if (argc > 5) paper_name = argv[5];
    game = calloc(1, 64);
    /* a jump to the stand-in's teleport where the game has its own */
#include "jump.h"
    progress = calloc(1, 0x1900000);
    {
        static const uint32_t currency[6] = {0x4C19589F, 0xD7150EEC, 0xEDF6EAF5, 0xB1ED1C41, 0xDAC0E9DB, 0x6C3C83C1};
        uint8_t* code = game + 0x136F5E0; uint32_t at = COUNT;
        memcpy(code + 0x0D, "\x44\x8B\x91", 3); memcpy(code + 0x10, &at, 4); at = INDEX; memcpy(code + 0x22, "\x48\x8D\x81", 3); memcpy(code + 0x25, &at, 4); at = RECORDS; memcpy(code + 0x57, "\x48\x05", 2); memcpy(code + 0x59, &at, 4);
        *(uint32_t*)((uint8_t*)progress + COUNT) = 300;
        for (uint32_t i = 0; i < 300; i++) { uint32_t* e = (uint32_t*)((uint8_t*)progress + INDEX + i * 0x18); e[0] = 299 - i; e[1] = i % 50 == 7 ? currency[i / 50] : 1000 + i; }
        code = game + 0x13714F0; code[0] = 0xE9; at = 0x100; memcpy(code + 1, &at, 4); memcpy(code + 5, "\x48\x81\xEC\x90\x0C\x00\x00", 7); /* HellForge's jump over the first five bytes */
        void* to = (void*)Request; code += 5 + 0x100; code[0] = 0x48; code[1] = 0xB8; memcpy(code + 2, &to, 8); code[10] = 0xFF; code[11] = 0xE0;
    }
    for (int i = 0; i < ENTITIES; i++) descriptors[i] = descriptor[i];
    motion.descriptors = descriptors; motion.positions = position;
    mod_object.hf = &api;
    api = (HfApi){.version = 23, .size = sizeof api};
    api.log = Log; api.last_log = LastLog; api.on = On; api.subscribe = Subscribe; api.on_game_thread = OnThread; api.game_state = GameState; api.session = Session; api.set_status = Status;
    api.resource_hash = Hash; api.mods = Mods; api.add_damage = AddDamage; api.add_explosion = AddBlast; api.add_projectile = AddShot; api.add_stratagem = AddStrat; api.add_stratagem_category = AddCategory;
    api.damage_row = DamageRow; api.projectile_row = ShotRow; api.module_base = Base; api.code_matches = Matches; api.read = Read; api.load_package = Load; api.is_authority = Authority;
    api.function = Function; api.global = Global; api.hook = HookAt; api.add_screen = AddScreen; api.screen_show = ScreenShow; api.share_set = ShareSet; api.share_get = ShareGet; api.send = Send; api.spawn_projectile = Shoot;

    /* the ids are HellForge's own: these two come from its ModWarbonds.ItemId (tests/hellforge_check) */
    CHECK(WarbondItemId("tg.flagship", "ship", "price-medals") == (uint32_t)strtoul(argv[3], NULL, 10));
    CHECK(WarbondItemId("tg.flagship", "ship", "price-super-samples") == (uint32_t)strtoul(argv[4], NULL, 10));

#define GOOD "ship 1\nname A\npackage a/b/rooms\nlook a/b/hall\nsolid 0 0 -0.5 10 10 0.5\nspawn 0 0 0\n"
    Refused("", "empty"); Refused("ship 2\n", "ship 1"); Refused("name A\n", "ship 1"); Refused(GOOD "wall 1 2 3\n", "line 7"); Refused(GOOD "solid 1 2 3\n", "line 7");
    Refused(GOOD "lamp 1 2 nan\n", "line 7"); Refused(GOOD "glow\n", "line 7"); Refused(GOOD "lamp 1 2 3 4\n", "line 7"); Refused(GOOD "spawn 50 0 0\n", "under the spawn"); Refused(GOOD "station armory 30 0 0\n", "under a station");
    Refused(GOOD "station bar 0 0 0\n", "line 7"); Refused(GOOD "origin 0 0 1790\nlamp 0 0 0\nsolid 0 0 50 1 1 1\n", "too far"); Refused(GOOD "orbital x\n", "an orbital needs"); Refused(GOOD "orbital x\ncode ABC\n", "line 8");
    Refused(GOOD "title x\n", "line 7"); Refused(GOOD "price gold 5\n", "line 7"); Refused(GOOD "price medals 251\n", "line 7"); Refused(GOOD "price medals 5\nprice medals 6\n", "line 8"); Refused(GOOD "orbital x\nblast 94 444 1 9 5 5\n", "line 8"); Refused("ship 1\nname A\npackage p\nspawn 0 0 0\n", "one look");
    { static Ship s; char why[200]; CHECK(ShipParse(&s, GOOD, why, sizeof why) && s.origin[2] == 500.0f); }

    mods[0] = (HfModInfo){.id = "tg.shipyard", .folder = "."};
    mods[1] = (HfModInfo){.id = "tg.flagship", .folder = argv[1]};
    mods[2] = (HfModInfo){.id = "tg.drill-hall", .folder = argv[2]};
    mods[3] = (HfModInfo){.id = "tg.buzzard-port", .folder = "/nowhere"};
    mods_n = 4;
    CHECK(hellforge_mod_init(&api, MOD) == 0);
    CHECK(g_ship_count == 2 && !strcmp(g_ships[0]->mod, "tg.drill-hall") && g_ships[1]->pods_n == 8 && n_strat == 3 && !strcmp(strat_name[0], "tg.flagship/broadside"));
    rows(MOD, HF_EVENT_PROJECTILES_READY, NULL);
    CHECK(shot[0].velocity > 0);

    /* nothing chosen: nothing happens, and the locked ship cannot be chosen */
    progress->login = 12;
    Arrive(); Run(6);
    CHECK(!High() && alive == ship_units);

    /* the button: there in Ship Management only, and only it takes the clicks */
    CHECK(!is_open[2]); menu.presenter = 6; Run(1); CHECK(!is_open[2]); menu.presenter = 8; Run(0.1f); CHECK(is_open[2]);
    CHECK(Sees("SHIPS") && clicks_box[2] - clicks_box[0] == 190 && clicks_box[3] - clicks_box[1] == 53);
    Draws(".tab");
    /* dragged with the right button, and it stays there */
    Frame((HfInput){.x = 888, .y = 106, .pressed = HF_MOUSE_RIGHT, .down = HF_MOUSE_RIGHT}); Frame((HfInput){.x = 1500, .y = 700, .down = HF_MOUSE_RIGHT}); Frame((HfInput){.x = 1500, .y = 700, .released = HF_MOUSE_RIGHT}); Run(0.1f);
    CHECK(g_settings.tab[0] == 1500 && g_settings.tab[1] == 700); Point(100, 100); CHECK(clicks_box[0] == 1405 && clicks_box[1] == 671);
    Click("SHIPS"); CHECK(is_open[1] && Sees("SHIP SELECTION") && See("OPTIONS"));

    /* hovering shows each ship's own picture and price, without choosing it */
    Draws(".start"); const void* own = picture_drawn; CHECK(own != NULL);
    { struct Text* t = See("DRILL HALL"); Point(t->x + 5, t->y); CHECK(picture_drawn == g_ships[0]->picture.rgba && See("FREE") && See("None of its own")); }
    { struct Text* t = See("FLAGSHIP"); Point(t->x + 5, t->y); CHECK(picture_drawn == g_ships[1]->picture.rgba && See("200") && See("60") && See("LOW FUNDS") && See("8 hellpod places") && See("SIEGE SHELL")); }
    Point(5, 5); CHECK(picture_drawn == own && pictures == 3 && See("FLYING"));

    /* a narrower and a wider window: all of it is on the screen, and the mouse still finds the rows */
    for (int i = 0; i < 2; i++)
    {
        draw.width = i ? 2580 : 1440; Point(5, 5);
        for (int k = 0; k < n_texts; k++) CHECK(texts[k].x > 0 && texts[k].x < draw.width && texts[k].y > 0 && texts[k].y < 1080);
        struct Text* t = See("FLAGSHIP"); Point(t->x + 5, t->y); CHECK(picture_drawn == g_ships[1]->picture.rgba);
    }
    draw.width = 1920;

    /* not affordable: nothing is asked for. Affordable: the mouse held, both parts paid in turn. */
    Click("FLAGSHIP"); CHECK(Sees("LOW FUNDS")); Hold("LOW FUNDS", 2); CHECK(requests == 0);
    *Purse(0x4C19589F) = 250; Click("FLAGSHIP"); CHECK(Sees("LOW FUNDS")); *Purse(0xDAC0E9DB) = 75;
    Draws("");
    Click("PURCHASE"); Hold("PURCHASE", 0.6f); CHECK(requests == 0 && Sees("HOLD TO PURCHASE")); /* let go too early */
    Hold("PURCHASE", 3); CHECK(requests == 1 && wanted.cost == 200 && wanted.currency == 0x4C19589F && Sees("PURCHASING..."));
    Serve(); Run(0.1f); CHECK(requests == 2 && wanted.cost == 60 && wanted.currency == 0xDAC0E9DB);
    /* the second part is refused: what is paid stays paid, and only the rest is asked for again */
    shop_says_no = 1; Serve(); Run(16); Watch(); CHECK(See("was not bought") && See("PAID") && See("PURCHASE") && *Purse(0x4C19589F) == 50);
    shop_says_no = 0; Hold("PURCHASE", 1); CHECK(requests == 3 && wanted.cost == 60); Serve(); Watch(); CHECK(See("Flagship is yours.") && !See("PURCHASE") && *Purse(0xDAC0E9DB) == 15 && progress->bought_count == 2);

    /* chosen at the terminal: the ship waits until the player has left it */
    teleport_fails = 1; Click("FLY THIS SHIP"); CHECK(!is_open[1] && g_want == 1);
    Run(8); CHECK(!High() && strstr(ShipState(), "Close this terminal")); menu.presenter = 0; Run(0.1f); CHECK(!is_open[2]);

    /* the game's package map is as full as it may get: the Pelican is not asked for, and the ship does without it */
    for (int i = 0; i < 24; i += 2) package_map[i] = 7;
    Run(8); CHECK(High() && game_loads == 0 && !Standing(0xEF3A4136B21592CBull)); memset(package_map, 0, sizeof package_map);
    Fly("SUPER DESTROYER"); Run(4); CHECK(!High() && alive == ship_units); seen_solid = look_after_solid = 0; Fly("FLAGSHIP");

    /* aboard: seen before solid, the stations with it, the aircraft in the hangar */
    Run(8);
    CHECK(High() && fabsf(Me()[1] - 4) < 0.1f && !look_after_solid && !strcmp(ShipState(), "You are aboard Flagship."));
    CHECK(alive == ship_units + g_ships[1]->looks_n + g_ships[1]->solids_n + g_ships[1]->glows_n + g_ships[1]->lamps_n + 3);
    /* the Pelican's package is asked of the game, and Eagle One is the first of its three that can be had */
    CHECK(game_loads == 1 && Standing(0xEF3A4136B21592CBull) == 1 && Standing(Hash("tg/buzzard_port/bomber")) == 1);
    CHECK(!Standing(0xDEC89A1588C9D726ull) && Standing(0x4E401CC877093220ull) == 1 && !Standing(0x2EA01CB1676ACA29ull));
    CHECK(fabsf(Of(*(uint32_t*)(ent_desc[20] + 12))->pose[14] - 501.16f) < 0.01f && fabsf(PosOf(22)[1] - 21) < 0.01f && fabsf(PosOf(22)[2] - 500.44f) < 0.01f);
    CHECK(StationMoved(ST_WAR_TABLE) && StationMoved(ST_ARMORY) && !StationMoved(ST_MANAGEMENT) && !HellpodsMoved());

    /* the galactic map: the rooms come down around the game's own table and the old bridge goes, and the camera glides instead of
     * flying down through space. What stops the player stays. */
    {
        const float one[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        float shell[16], eye[16]; memcpy(shell, one, 64); shell[14] = 21; memcpy(eye, one, 64);
        const uint32_t body = *(uint32_t*)(ent_desc[21] + 12);
        CHECK(fabsf(Of(*(uint32_t*)(ent_desc[20] + 12))->wide[0] - 2.4f) < 1e-4f && Of(body)->hidden);
        /* the hologram over the old table: shown over the ship's, larger, and followed when the game moves it; the map's hundreds are not */
        float globe_at[16], crew_at[16]; memcpy(globe_at, one, 64); globe_at[12] = 0.5f; globe_at[13] = 15.5f; globe_at[14] = 21.84f; memcpy(crew_at, one, 64); crew_at[12] = 4; crew_at[13] = -20; crew_at[14] = 16.5f;
        uint32_t globe = Make(7, globe_at), first_star = 0, stars[60], crew = Make(8, crew_at), rover = Make(9, crew_at), mark = Make(LAMP, crew_at);
        for (int i = 0; i < 60; i++) { stars[i] = Make(11, globe_at); if (i == 0) first_star = stars[i]; }
        for (int i = 0; i < 60; i++) { Run(0.02f); Render(0, 8, 502, 1); }
        CHECK(fabsf(Of(globe)->pose[12] - 1.2f) < 0.01f && fabsf(Of(globe)->pose[13] - 15) < 0.01f && fabsf(Of(globe)->pose[14] - 503.56f) < 0.01f && fabsf(Of(globe)->wide[1] - 2.4f) < 1e-4f);
        CHECK(Of(first_star)->pose[14] == 21.84f && Of(first_star)->wide[0] == 1);
        Of(globe)->pose[12] = 0; Of(globe)->pose[13] = 15.5f; Of(globe)->pose[14] = 22.84f; Render(0, 8, 502, 1);
        CHECK(fabsf(Of(globe)->pose[14] - 505.96f) < 0.01f && fabsf(Of(globe)->wide[1] - 2.4f) < 1e-4f);
        /* the prompt comes to the player's side of the large table, and stays inside it */
        { float me[3]; memcpy(me, Me(), 12); Me()[0] = 3.7f; Me()[1] = 15; Run(0.05f); CHECK(fabsf(Of(body)->pose[12] - 1.5f) < 0.01f && fabsf(Of(body)->pose[13] - 15) < 0.01f); memcpy(Me(), me, 12); }
        float over[16]; memcpy(over, shell, 64); over[13] = 15.5f;
        uint32_t bridge = Make(0xCE2566805C9E893Aull, shell), planet = Make(5, over), table = *(uint32_t*)(ent_desc[20] + 12); camera = Make(6, eye);
        uint32_t room = 0, solid = 0;
        for (uint32_t i = 0; i < n_objects; i++) if (objects[i].alive) { if (objects[i].resource == Hash("tg/flagship/bridge")) room = i + 1; if (objects[i].resource == Hash("tg/shipyard/collider")) solid = i + 1; }
        float table_up = Of(table)->pose[14], solid_at = Of(solid)->pose[14], step_z = 0;
        for (int i = 0; i < 30; i++) { Render(0, 8, 502, 1); Run(0.02f); }
        CHECK(camera_pose[11] == 502 && updated == 0);
        menu.presenter = 15; Run(0.02f); Render(0, 8, 502, 1);
        CHECK(fabsf(Of(room)->pose[14] - 20.357f) < 0.01f && fabsf(Of(room)->pose[13] - 9.25f) < 0.01f && fabsf(Of(room)->wide[2] - 0.41667f) < 1e-3f && Of(solid)->wide[0] == 1 && Of(solid)->pose[14] == solid_at && Of(bridge)->pose[14] < -1000 && Of(planet)->pose[14] == 21);
        CHECK(fabsf(Of(table)->pose[14] - 20.24f) < 0.01f && Of(table)->wide[0] == 1 && Of(table)->pose[14] < table_up - 400 && fabsf(camera_pose[11] - 21.19f) < 0.01f && fabsf(camera_pose[10] - 12.583f) < 0.01f);
        CHECK(Of(crew)->pose[14] < -1000 && Of(mark)->pose[14] == 16.5f && Of(globe)->pose[14] == 22.84f && Of(globe)->wide[0] == 1 && Of(first_star)->pose[14] == 21.84f);
        CHECK(synced == 240 && fabsf(LampOf(100, 0x2C) - 80 / 5.76f) < 0.01f && fabsf(LampOf(100, 0x34) - 5) < 0.01f);
        Of(rover)->pose[14] = 17; /* walks about: the game puts it where it is */
        float last = camera_pose[11];
        for (int i = 0; i <= 60; i++) { float t = i / 60.0f; Run(0.02f); Render(0, 8 + 7 * t, 502 - 477 * t * t * (3 - 2 * t), t < 0.5f); step_z = fmaxf(step_z, fabsf(camera_pose[11] - last)); last = camera_pose[11]; }
        for (int i = 0; i < 40; i++) { Run(0.02f); Render(0, 15, 25, 0); step_z = fmaxf(step_z, fabsf(camera_pose[11] - last)); last = camera_pose[11]; }
        CHECK(camera_pose[11] == 25 && camera_pose[10] == 15 && camera_pose[5] == -1 && step_z < 1.0f);
        menu.presenter = 0;
        for (int i = 0; i <= 60; i++) { float t = 1 - i / 60.0f; Run(0.02f); Render(0, 9 + 6 * t, 502 - 477 * t * t * (3 - 2 * t), t < 0.5f); step_z = fmaxf(step_z, fabsf(camera_pose[11] - last)); last = camera_pose[11]; CHECK(Of(room)->pose[14] < 30); }
        CHECK(step_z < 1.0f && last < 30);
        for (int i = 0; i < 60; i++) { Run(0.02f); Render(0, 9, 502, 1); }
        CHECK(camera_pose[11] == 502 && camera_pose[10] == 9 && fabsf(Of(room)->pose[14] - 500) < 0.01f && fabsf(Of(room)->pose[13]) < 0.01f && Of(room)->wide[0] == 1 && LampOf(100, 0x2C) == 80 && LampOf(100, 0x34) == 12 && Of(crew)->pose[14] == 16.5f && Of(rover)->pose[14] == 17 && fabsf(Of(table)->wide[0] - 2.4f) < 1e-4f && fabsf(Of(globe)->pose[14] - 505.96f) < 0.01f && Of(bridge)->pose[14] == 21 && fabsf(Of(table)->pose[14] - table_up) < 0.01f);
        /* the game cuts straight to the map and back: still a glide from the player's place, and all of it back */
        menu.presenter = 15; Render(0, 15, 25, 0); Run(0.02f); last = 21.19f; step_z = 0;
        for (int i = 0; i < 40; i++) { Render(0, 15, 25, 0); step_z = fmaxf(step_z, fabsf(camera_pose[11] - last)); last = camera_pose[11]; Run(0.02f); }
        CHECK(step_z < 0.6f && last == 25 && Of(bridge)->pose[14] < -1000);
        menu.presenter = 0;
        for (int i = 0; i < 60; i++) { Run(0.02f); Render(0, 9, 502, 1); }
        CHECK(camera_pose[11] == 502 && fabsf(Of(room)->pose[14] - 500) < 0.01f && Of(bridge)->pose[14] == 21);
        uint32_t gone[] = {bridge, planet, camera, globe, crew, rover, mark}; Destroy(worlds[world_now], gone, 7); Destroy(worlds[world_now], stars, 60); camera = 0;
    }

    /* standing on places: a moved station's does nothing, one left below opens its menu, once for each visit */
    Stand(0, 11, 0); CHECK(opened == 0);
    Stand(30, -12.4f, 0.25f); CHECK(opened == 8);
    opened = 0; Run(3); CHECK(opened == 0);
    Stand(30, 0, 0); Stand(30, -12.4f, 0.25f); CHECK(opened == 8);
    /* a fall is caught */
    Me()[2] = 400; Run(2); CHECK(High() && fabsf(Me()[2] - 500.3f) < 0.1f);
    /* the hellpods are below; the menu has the way back */
    Stand(11, -110, -4); CHECK(!High() && ShipBelow()); Run(3); CHECK(!High());
    Key(); Click("GO BACK UP"); teleport_fails = 7; Key(); Run(6); CHECK(!High() && teleport_fails == 7); is_open[1] = 0; Watch(); Run(16); CHECK(High() && !ShipBelow()); /* not while a menu is open, and not given up at once */
    /* walked on at once: still aboard */
    Stand(11, -110, -4); Key(); Click("GO BACK UP"); for (int i = 0; i < 100 && !High(); i++) Run(0.05f); Me()[1] += 9; Run(2); CHECK(fabsf(Me()[1] - 13) < 0.01f && !strcmp(ShipState(), "You are aboard Flagship."));
    /* down again: everything is taken away and put back */
    Fly("SUPER DESTROYER"); Run(4);
    CHECK(!High() && alive == ship_units && fabsf(Me()[0] - 1) < 0.01f && fabsf(PosOf(22)[2] - 20.04f) < 0.01f && fabsf(Of(*(uint32_t*)(ent_desc[20] + 12))->pose[14] - 20.24f) < 0.01f);

    /* the other ship, straight from one to the next */
    Fly("FLAGSHIP"); Run(8); CHECK(High() && game_loads == 1 && Standing(0xEF3A4136B21592CBull) == 1);
    Fly("DRILL HALL"); Run(12);
    CHECK(High() && !strcmp(ShipState(), "You are aboard Drill Hall.") && alive == ship_units + g_ships[0]->looks_n + g_ships[0]->solids_n + g_ships[0]->lamps_n);
    /* a mission and back: the world went, so nothing is destroyed twice, and the ship is there again */
    State(HF_STATE_PREPARE_MISSION); State(HF_STATE_MISSION); Run(2); Arrive(); Run(8);
    CHECK(High() && !strcmp(ShipState(), "You are aboard Drill Hall."));
    /* hellpods moved aboard */
    Key(); Click("OPTIONS"); CHECK(!See("PRICE:")); Draws(".options"); Click("HELLPODS"); CHECK(g_settings.hellpods && Sees("ABOARD")); Click("SHIPS"); Click("FLAGSHIP"); Click("FLY THIS SHIP"); Run(12);
    CHECK(HellpodsMoved() && fabsf(Of(*(uint32_t*)(ent_desc[31] + 12))->pose[12] - 11) < 0.01f && fabsf(Of(*(uint32_t*)(ent_desc[31] + 12))->pose[13] + 110) < 0.01f);
    Stand(11, -119, -4); CHECK(High());

    /* a glow that is not there: the ship is boarded without it */
    CHECK(g_ships[1]->glows_n == 16 && Standing(Hash("tg/flagship/glow_bridge")) == 1);
    Fly("SUPER DESTROYER"); Run(4); no_glow = Hash("tg/flagship/glow_bridge"); Fly("FLAGSHIP"); Run(8); no_glow = 0;
    CHECK(High() && Standing(Hash("tg/flagship/glow_bridge")) == 0 && Standing(Hash("tg/flagship/glow_hangar")) == 1 && Standing(Hash("tg/flagship/bridge")) == 1);

    /* a room that is not there: the player stays below, and nothing is left behind */
    Fly("SUPER DESTROYER"); Run(4); CHECK(!High());
    refuse_after = 30; Fly("FLAGSHIP"); Run(6); refuse_after = -1;
    CHECK(!High() && alive == ship_units && strstr(ShipState(), "could not be built"));
    package_state = HF_PACKAGE_LOADING; Fly("FLAGSHIP"); Run(45); CHECK(!High() && alive == ship_units); package_state = HF_PACKAGE_RESIDENT;
    /* a teleport that never works: the same */
    teleport_fails = 1000; Fly("FLAGSHIP"); Run(40); CHECK(!High() && alive == ship_units && strstr(ShipState(), "could not be boarded")); teleport_fails = 0;

    /* the way down fails: the floor stays under the player */
    Fly("FLAGSHIP"); Run(8); CHECK(High());
    teleport_fails = 1000; Fly("SUPER DESTROYER"); Run(12); CHECK(High() && alive > ship_units); teleport_fails = 0;

    /* the choice was kept */
    { Settings was = g_settings; memset(&g_settings, 0, sizeof g_settings); SettingsLoad(MOD); CHECK(!strcmp(was.ship, g_settings.ship) && g_settings.hellpods == 1 && g_settings.key == 0x73); }

    /* orbitals: the broadside lies across the throw, and waits for its package */
    Arrive(); Run(8); CHECK(High());
    role = HF_SESSION_HOST; version = 1; Run(0.1f); CHECK(shares == 1 && shared == ShipHash("tg.flagship"));
    State(HF_STATE_PREPARE_MISSION); State(HF_STATE_MISSION); motion.count = 0; SpawnEntity(10, HELLDIVER, 100, 0, 10, 1);
    HfStratagemEvent e = {{sizeof e, HF_ON_STRATAGEM}, .type = 150, .position = {100, 50, 810}};
    waits = 40; listeners[HF_ON_STRATAGEM](MOD, &e.info, NULL); Run(15);
    CHECK(shells == 30 && shell_type == 400);
    { float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f; for (int i = 0; i < shells; i++) { x0 = fminf(x0, shell_to[i][0]); x1 = fmaxf(x1, shell_to[i][0]); y0 = fminf(y0, shell_to[i][1]); y1 = fmaxf(y1, shell_to[i][1]); }
      CHECK(x1 - x0 > 80 && x1 - x0 < 100 && y1 - y0 > 28 && y1 - y0 < 45 && fabsf((x0 + x1) / 2 - 100) < 6 && fabsf((y0 + y1) / 2 - 50) < 6); }
    shells = 0; e.type = 151; listeners[HF_ON_STRATAGEM](MOD, &e.info, NULL); Run(2); CHECK(shells == 1 && fabsf(shell_to[0][0] - 100) < 0.1f && fabsf(shell_to[0][1] - 50) < 0.1f);
    shells = 0; e.type = 99; listeners[HF_ON_STRATAGEM](MOD, &e.info, NULL); Run(2); CHECK(shells == 0);

    /* a friend who joined: tells the host, does not fire; the host fires what it is told, and nothing that makes no sense */
    role = HF_SESSION_JOINER; version = 2; e.type = 152; listeners[HF_ON_STRATAGEM](MOD, &e.info, NULL); Run(1);
    CHECK(sent_n > 0 && sent_to == HF_TO_HOST && shells == 0);
    role = HF_SESSION_HOST; version = 3;
    HfMessageEvent m = {.info = {sizeof m, HF_ON_MESSAGE}, .bytes = sent_n}; memcpy(m.data, sent, sent_n);
    listeners[HF_ON_MESSAGE](MOD, &m.info, NULL); Run(6); CHECK(shells == 18);
    shells = 0; m.data[4] = 77; listeners[HF_ON_MESSAGE](MOD, &m.info, NULL); Run(2); CHECK(shells == 0);
    /* the friend flies on the host's ship, bought or not, and only moves what is his to move */
    role = HF_SESSION_JOINER; version = 4; progress->bought_count = 0; shared = ShipHash("tg.flagship"); Arrive(); Run(8);
    CHECK(High() && fabsf(PosOf(22)[2] - 20.04f) < 0.01f);
    Key(); Click("SUPER DESTROYER"); CHECK(Sees("THE HOST CHOOSES")); Click("THE HOST CHOOSES"); CHECK(g_want == 1); Click("CLOSE"); CHECK(!is_open[1]);
    shared = 0; Run(4); CHECK(!High());
    shared = 12345; Run(4); CHECK(!High());
    /* alone again without the purchase: the saved ship is not flown */
    role = HF_SESSION_SOLO; version = 5; Arrive(); Run(30); CHECK(!High());
    printf(bad ? "%d checks FAILED\n" : "all checks passed\n", bad);
    return bad != 0;
}
