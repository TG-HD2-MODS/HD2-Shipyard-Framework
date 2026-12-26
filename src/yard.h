/* Shipyard: swaps the Super Destroyer's inside for a ship from another mod's folder. Each ship is a mod of its own with a
 * ship.txt and a data package, and needs no code. */
#ifndef YARD_H
#define YARD_H
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "hellforge_mod.h"

#define YARD_BUILD 8
#define YARD_ID "tg.shipyard"
#define MAX_SHIPS 32
#define MAX_LOOKS 96
#define MAX_GLOWS 96
#define MAX_SOLIDS 1024
#define MAX_LAMPS 256
#define MAX_PODS 8
#define MAX_PROPS 32
#define MAX_SPOTS 24
#define MAX_PRICES 6
#define MAX_ORBITALS 8 /* a ship */
#define NAME_SIZE 96

typedef struct Look { char unit[NAME_SIZE]; float at[3], yaw; } Look;
typedef struct Solid { float at[3], half[3], yaw, pitch; } Solid; /* degrees */
typedef struct Prop { char unit[NAME_SIZE], package[NAME_SIZE], mod[NAME_SIZE]; float at[3], yaw, scale; } Prop; /* mod "-": the game's own */
typedef struct Currency { const char* name; const char* shown; uint32_t id; int most; } Currency; /* most: what a player can hold */
#define CURRENCIES 6
extern const Currency kCurrencies[CURRENCIES]; /* buy.c */
typedef struct Price { int currency, amount; uint32_t id; } Price; /* id: the warbond item that is this part of the price */
typedef struct Picture { uint32_t width, height; uint8_t* rgba; } Picture;

/* A place in the ship for one of the Super Destroyer's own stations. */
typedef enum Station { ST_WAR_TABLE, ST_ARMORY, ST_MANAGEMENT, ST_CONTROL, ST_ARCADE, ST_DECK_OFFICER, ST_TECH, ST_HELM_1, ST_HELM_2, ST_LOADOUT, ST_COUNT } Station;
typedef struct Spot { Station station; float at[3]; } Spot;

typedef struct Orbital
{
    char key[33], title[64], about[256], code[12];
    uint32_t blast, damage, shell;  /* the game's rows it copies */
    float damage_scale, radius[3];  /* full damage, outer, shockwave */
    int salvos, shots;
    float every, pause;             /* seconds between two shells of a salvo, and between two salvos */
    float length, width;            /* metres: the area, long side across the throw */
    float cooldown;
    int uses;
    uint32_t type, round, burst, hurt; /* what HellForge gave: stratagem, projectile, explosion, damage. 0: none */
} Orbital;

typedef struct Ship
{
    char mod[NAME_SIZE], folder[1024];
    char name[64], about[256], package[NAME_SIZE], outside[NAME_SIZE];
    float origin[3], spawn[3];
    float table_scale, table_top; /* how much larger than the game's the ship's own war table is, 0: it has none and the game's is used; its top over the floor */
    Look looks[MAX_LOOKS], glows[MAX_GLOWS]; /* a glow may fail to come up, a look may not */
    Solid solids[MAX_SOLIDS];
    float lamps[MAX_LAMPS][3], pods[MAX_PODS][3];
    Prop props[MAX_PROPS];
    Spot spots[MAX_SPOTS];
    Price prices[MAX_PRICES];
    Picture picture;
    Orbital orbitals[MAX_ORBITALS];
    int looks_n, glows_n, solids_n, lamps_n, pods_n, props_n, spots_n, prices_n, orbitals_n;
} Ship;

extern Ship* g_ships[MAX_SHIPS];
extern int g_ship_count;

/* shipfile.c: 0 and a reason when the text is no good */
int ShipParse(Ship* ship, const char* text, char* why, size_t why_size);

/* ids.c */
uint32_t ShipHash(const char* text);
uint32_t WarbondItemId(const char* mod, const char* warbond, const char* item);

/* buy.c */
typedef enum Owned { OWNED_NO, OWNED_YES, OWNED_UNKNOWN } Owned;
Owned Bought(HfMod* mod, uint32_t item);
Owned ShipOwned(HfMod* mod, const Ship* ship);
int Held(HfMod* mod, uint32_t item);
void BuyShip(HfMod* mod, const Ship* ship);
void BuyTick(HfMod* mod, float dt);
int BuyWaiting(void);
const char* BuyNote(void);   /* how the last purchase went, "" */
void BuyForget(void);        /* that note is old */

/* platform.c */
char* ReadText(const char* folder, const char* file, size_t most); /* to free(); NULL: not there or too big */
void PictureRead(const char* folder, Picture* out); /* the folder's preview.img */
typedef struct Settings { char ship[NAME_SIZE]; int stations, hellpods, lamps, key, tab[2]; } Settings; /* tab: the middle of the SHIPS tab in Ship Management, in 1920 x 1080 */
extern Settings g_settings;
void SettingsLoad(HfMod* mod);
int SettingsSave(void);

/* body.c: this player's Helldiver */
#define HELLDIVER 0x4D1C334D294DFA97ull
extern uint32_t g_body;
int EntityAt(HfMod* mod, uint32_t entity, float out[3]);
int Teleport(HfMod* mod, uint32_t entity, const float to[3]);
int OpenMenu(HfMod* mod, int32_t presenter); /* 1: asked for */
int MenuOpen(HfMod* mod);

/* room.c */
typedef enum RoomState { ROOM_NONE, ROOM_LOADING, ROOM_BUILDING, ROOM_UP, ROOM_FAILED } RoomState;
void RoomBegin(HfMod* mod, const Ship* ship);
RoomState RoomTick(HfMod* mod, float dt);
void RoomRemove(HfMod* mod);   /* takes the units away */
void RoomForget(void);         /* the ship's world is gone, and the units with it */
/* A way for places: `from` comes to `to`, and all around it `by` times as large. */
typedef struct Way { float from[3], to[3], by; } Way;
void Along(const Way* way, const float at[3], float out[3]);
void RoomShift(HfMod* mod, const Way* way); /* all that is seen of it, not what stops the player; NULL: back where it was */
void RoomSurvey(HfMod* mod, const char* tag, const float middle[3], float reach); /* what stands there, for the log */
int RoomGone(HfMod* mod);      /* the world was changed under it */

/* stations.c */
void StationsForget(void);
void StationsSpawned(const HfSpawnEvent* e);
void StationsMove(HfMod* mod, const Ship* ship);
void StationsBack(HfMod* mod);
int StationsTableWay(const Ship* ship, Way* way); /* from the war table on the ship to the game's own; 0: it has none */
void StationsTable(HfMod* mod, const Ship* ship, int home); /* the war table that was moved, to its first place or back to the ship */
void StationsReach(HfMod* mod, const Ship* ship, const float at[3]); /* the prompt of a large war table comes to the side the player is on */
int StationMoved(Station s);
int HellpodsMoved(void);
void PadsReset(void);
typedef enum PadHit { PAD_NONE, PAD_HELLPOD } PadHit;
PadHit PadsTick(HfMod* mod, const Ship* ship, const float at[3], float dt);

/* room.c: copies n floats of a unit's place. 0: it has none. Some of the game's units have no scene graph, and for those the engine's
 * own calls give an address near zero, not zero: only a unit with nodes may be asked, and what it gives is read with care. */
int HasPlace(HfMod* mod, uint32_t unit);
int Floats(HfMod* mod, const float* from, float* to, int n);

/* view.c: the galactic map */
void ViewTick(HfMod* mod, const Ship* ship, float dt);
void ViewEnd(HfMod* mod);
int ViewActive(void);
void ViewForget(void);       /* the world is gone */

/* orbitals.c */
void OrbitalsAdd(const HfApi* hf, HfMod* mod);
void OrbitalsRows(HfMod* mod);
int OrbitalsUsed(HfMod* mod, const HfStratagemEvent* e);
void OrbitalsMessage(HfMod* mod, const HfMessageEvent* e);
void OrbitalsTick(HfMod* mod, float dt);
void OrbitalsClear(void);

/* main.c */
extern int g_want;            /* the ship this player wants, -1: the Super Destroyer */
int IsJoiner(HfMod* mod);
const char* ShipState(void);  /* for the menu */
void ShipChoose(HfMod* mod, int index);
int ShipFlying(void);
int ShipBelow(void);          /* 1: the ship is up and the player went down to the hellpods */
void ShipBackUp(void);

/* menu.c */
void MenuAdd(const HfApi* hf, HfMod* mod);
void MenuTick(HfMod* mod, float dt, int aboard);
int PickerOpen(void);
#endif
