/* What the player owns, holds and buys. A ship's price is one item of its own mod's warbond for each currency (ship.py writes that
 * file), because HellForge charges and saves only what a warbond sells. The picker buys them with the request the Acquisition Center
 * makes, so HellForge checks the price and the balance and keeps the purchase in the player's profile. */
#include "yard.h"

const Currency kCurrencies[CURRENCIES] = {
    {"medals", "MEDALS", 0x4C19589Fu, 250},
    {"requisition", "REQUISITION SLIPS", 0xD7150EECu, 50000},
    {"common-samples", "COMMON SAMPLES", 0xEDF6EAF5u, 500},
    {"rare-samples", "RARE SAMPLES", 0xB1ED1C41u, 250},
    {"super-samples", "SUPER SAMPLES", 0xDAC0E9DBu, 100},
    {"forge-credits", "FORGE CREDITS", 0x6C3C83C1u, 1000000},
};

/* game.dll, build 25480438 */
#define REQUEST 0x13714F0u     /* builds the buy request (unused, item, cost, currency); HellForge's own jump may stand at its first 5 bytes */
#define REMOVE_AMOUNT 0x136F5E0u /* reads the catalogue's three places, which HellForge moves: they are read out of its code */
#define GIVE_UP 15.0f

static const Ship* g_ship; /* being bought */
static uint32_t g_item;
static float g_wait;
static char g_note[160];

int BuyWaiting(void) { return g_ship != NULL; }
const char* BuyNote(void) { return g_note; }
void BuyForget(void) { if (g_ship == NULL) g_note[0] = 0; }

static const HfProgression* Account(HfMod* mod) /* NULL until the player is logged in */
{
    const HfProgression* p = hf_global_Progression(mod);
    return p != NULL && p->login == 12 && p->bought_count <= 5280 ? p : NULL;
}

Owned Bought(HfMod* mod, uint32_t item)
{
    const HfProgression* p = Account(mod);
    if (p == NULL) return OWNED_UNKNOWN;
    const uint32_t* bought = (const uint32_t*)((const uint8_t*)p + 0xD8A5C);
    for (uint32_t n = 0; n < p->bought_count; n++) if (bought[n] == item) return OWNED_YES;
    return OWNED_NO;
}

Owned ShipOwned(HfMod* mod, const Ship* ship)
{
    for (int i = 0; i < ship->prices_n; i++)
    {
        Owned own = Bought(mod, ship->prices[i].id);
        if (own != OWNED_YES) return own;
    }
    return OWNED_YES;
}

/* How much of an item the player has, -1 when it can't be told. */
int Held(HfMod* mod, uint32_t item)
{
    static const struct { uint8_t at, n, code[3]; } kReads[3] = {{0x0D, 3, {0x44, 0x8B, 0x91}}, {0x22, 3, {0x48, 0x8D, 0x81}}, {0x57, 2, {0x48, 0x05}}}; /* count, index, records */
    const HfApi* hf = HF_API(mod);
    const uint8_t* p = (const uint8_t*)Account(mod);
    uintptr_t game = hf->module_base("game.dll", NULL);
    uint32_t place[3], count;
    if (p == NULL || game == 0) return -1;
    for (int i = 0; i < 3; i++)
    {
        uint8_t code[7];
        if (hf->read(game + REMOVE_AMOUNT + kReads[i].at, code, sizeof code) || memcmp(code, kReads[i].code, kReads[i].n)) return -1;
        memcpy(&place[i], code + kReads[i].n, 4);
    }
    if (hf->read((uintptr_t)p + place[0], &count, 4) || count == 0 || count > 40960) return -1;
    for (uint32_t first = 0; first < count; first += 128)
    {
        uint32_t entries[128][6], n = count - first < 128 ? count - first : 128; /* the record's number, the item, 4 more */
        int32_t amount;
        if (hf->read((uintptr_t)p + place[1] + (size_t)first * 0x18, entries, (size_t)n * 0x18)) return -1;
        for (uint32_t i = 0; i < n; i++)
            if (entries[i][1] == item)
                return entries[i][0] < 40960 && !hf->read((uintptr_t)p + place[2] + (size_t)entries[i][0] * 0xB8 + 0xB0, &amount, 4) && amount >= 0 ? amount : -1;
    }
    return 0;
}

static void Stop(HfMod* mod, const char* text, const char* name)
{
    snprintf(g_note, sizeof g_note, text, name);
    HF_API(mod)->log(mod, "%s", g_note);
    g_ship = NULL;
}

/* Asks for the next part of the price that isn't paid. */
static void Next(HfMod* mod)
{
    static const uint8_t rest[7] = {0x48, 0x81, 0xEC, 0x90, 0x0C, 0x00, 0x00}, start[5] = {0x4C, 0x8B, 0xDC, 0x41, 0x56};
    const HfApi* hf = HF_API(mod);
    HfProgression* p = hf_global_Progression(mod);
    uintptr_t game = hf->module_base("game.dll", NULL);
    uint8_t code[12];
    const Price* price = NULL;
    for (int i = 0; i < g_ship->prices_n && price == NULL; i++) if (Bought(mod, g_ship->prices[i].id) != OWNED_YES) price = &g_ship->prices[i];
    if (price == NULL) { Stop(mod, "%s is yours.", g_ship->name); return; }
    if (Account(mod) == NULL || p->pending_buy) { Stop(mod, "Another purchase is under way. Try %s again.", g_ship->name); return; }
    if (game == 0 || hf->read(game + REQUEST, code, sizeof code) || (code[0] != 0xE9 && memcmp(code, start, sizeof start)) || memcmp(code + 5, rest, sizeof rest))
    {
        Stop(mod, "%s can't be bought here. Buy it on its page in the Acquisition Center.", g_ship->name);
        return;
    }
    g_item = price->id;
    g_wait = 0.0f;
    hf->log(mod, "buying %s: item %u for %d %s", g_ship->name, price->id, price->amount, kCurrencies[price->currency].name);
    ((HfFn_RequestWarbondPurchase)(game + REQUEST))((uint64_t)(uintptr_t)p, price->id, price->amount, kCurrencies[price->currency].id);
}

void BuyShip(HfMod* mod, const Ship* ship)
{
    if (g_ship != NULL || ShipOwned(mod, ship) != OWNED_NO) return;
    /* all of it must be affordable before any of it is paid */
    for (int i = 0; i < ship->prices_n; i++)
    {
        int held = Held(mod, kCurrencies[ship->prices[i].currency].id);
        if (Bought(mod, ship->prices[i].id) == OWNED_NO && held >= 0 && held < ship->prices[i].amount) { Stop(mod, "You can't afford %s yet.", ship->name); return; }
    }
    g_ship = ship;
    g_note[0] = 0;
    Next(mod);
}

void BuyTick(HfMod* mod, float dt)
{
    if (g_ship == NULL) return;
    g_wait += dt;
    if (Bought(mod, g_item) == OWNED_YES && !hf_global_Progression(mod)->pending_buy) Next(mod);
    else if (g_wait > GIVE_UP) Stop(mod, "%s was not bought. The price shows what is left to pay.", g_ship->name);
}
