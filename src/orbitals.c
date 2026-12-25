/* The ships' own orbital strikes. Each is a stratagem with a shell, a blast and damage of its own, copied from the game's for their
 * looks. The thrower's machine tells the host where it was thrown, and the host fires. */
#include "yard.h"

#define HEIGHT 260.0f  /* metres above the ground a shell starts at */
#define SPEED 260.0f   /* metres a second */
#define LEAN 0.18f     /* how far off straight down the shells come, from behind the thrower */
#define WAIT_MOST 15.0f

typedef struct Call { uint32_t magic, which, seed; float at[3], hx, hy; } Call; /* h: the way it was thrown */
#define MAGIC 0x4F524231u
typedef struct Strike { int on, next; float clock, waited; Call call; } Strike;
static Strike g_strikes[8];

static Orbital* Of(uint32_t which)
{
    for (int i = 0; i < g_ship_count; which -= (uint32_t)g_ships[i]->orbitals_n, i++) if (which < (uint32_t)g_ships[i]->orbitals_n) return &g_ships[i]->orbitals[which];
    return NULL;
}

void OrbitalsAdd(const HfApi* hf, HfMod* mod)
{
    static const uint64_t quiet[1] = {0x09F0FA5A99510465ull}; /* the base's payload, without what it would drop */
    for (int i = 0; i < g_ship_count; i++)
    {
        Ship* s = g_ships[i];
        char heading[NAME_SIZE], name[4][NAME_SIZE * 2];
        if (s->orbitals_n == 0) continue;
        snprintf(heading, sizeof heading, "ship_%u", ShipHash(s->mod));
        HfStratagemCategory c = {sizeof c, .name = heading, .title = s->name, .sort_order = 20};
        uint32_t under = hf->add_stratagem_category(mod, &c);
        for (int k = 0; k < s->orbitals_n; k++)
        {
            Orbital* o = &s->orbitals[k];
            static const char* const kinds[4] = {"", "/damage", "/blast", "/shell"};
            for (int n = 0; n < 4; n++) snprintf(name[n], sizeof name[n], "%s/%s%s", s->mod, o->key, kinds[n]);
            HfDamage d = {sizeof d, .base = o->damage, .name = name[1], .scale = o->damage_scale};
            o->hurt = hf->add_damage(mod, &d);
            HfExplosion e = {sizeof e, .base = o->blast, .name = name[2], .damage = o->hurt, .inner_radius = o->radius[0], .outer_radius = o->radius[1], .shockwave_radius = o->radius[2]};
            if (o->hurt != 0) o->burst = hf->add_explosion(mod, &e);
            HfProjectile p = {sizeof p, .base = o->shell, .name = name[3], .damage = o->hurt, .impact_explosion = o->burst, .expiry_explosion = o->burst, .title = o->title};
            if (o->burst != 0) o->round = hf->add_projectile(mod, &p);
            HfStratagem g = {sizeof g, .base = HF_STRATAGEM_ORBITAL_SMOKE_STRIKE, .name = name[0], .title = o->title, .description = o->about, .code = o->code, .cooldown = o->cooldown, .uses = o->uses,
                             .payload = quiet, .payload_count = 1, .category = HF_CATEGORY_OFFENSIVE, .beam = HF_BEAM_RED, .flags = HF_TRAIT_ORBITAL | HF_TRAIT_EXPLOSIVE | HF_TRAIT_ANTI_TANK,
                             .selection_category = under, .selection_order = k};
            if (o->round != 0) o->type = hf->add_stratagem(mod, &g);
            hf->log(mod, "%s: %s", o->title, o->type != 0 ? "added" : hf->last_log(mod));
        }
    }
}

/* The shells fly as fast as this file reckons with, whichever of the game's they are copied from. */
void OrbitalsRows(HfMod* mod)
{
    const HfApi* hf = HF_API(mod);
    const Orbital* o;
    for (uint32_t i = 0; (o = Of(i)) != NULL; i++)
    {
        HfProjectileSettings* p = o->round != 0 ? (HfProjectileSettings*)hf->projectile_row(o->round) : NULL;
        const HfDamageInfo* d = o->hurt != 0 ? (const HfDamageInfo*)hf->damage_row(o->hurt) : NULL;
        if (p == NULL || d == NULL) { hf->log(mod, "%s: NO rows", o->title); continue; }
        hf->log(mod, "%s: damage %d/%d, shell copied at %.0f m/s, gravity %.2f, drag %.2f, lives %.1f s", o->title, d->standard_damage, d->durable_damage, (double)p->velocity, (double)p->gravity, (double)p->drag, (double)p->lifetime);
        p->pellet_count = 1;
        p->velocity = SPEED;
        p->gravity = p->drag = p->arming_distance = 0.0f;
        p->lifetime = 4.0f;
        p->lifetime_variance = 0.0f;
        p->ricochets = 0;
    }
}

static float Chance(uint32_t seed, uint32_t n) /* -1 to 1, the same for the same call */
{
    uint32_t x = seed ^ n * 0x9E3779B9u;
    x = (x ^ x >> 16) * 0x45D9F3Bu;
    x = (x ^ x >> 16) * 0x45D9F3Bu;
    return (float)((x ^ x >> 16) & 0xFFFF) / 32767.5f - 1.0f;
}

static void Begin(HfMod* mod, const Call* call)
{
    for (size_t i = 0; i < sizeof g_strikes / sizeof g_strikes[0]; i++)
        if (!g_strikes[i].on) { g_strikes[i] = (Strike){.on = 1, .call = *call}; return; }
    HF_API(mod)->log(mod, "orbital: too many at once, this one is dropped");
}

/* 1 when the stratagem was one of the ships'. */
int OrbitalsUsed(HfMod* mod, const HfStratagemEvent* e)
{
    const HfApi* hf = HF_API(mod);
    const Orbital* o;
    uint32_t which = 0;
    while ((o = Of(which)) != NULL && (o->type == 0 || o->type != e->type)) which++;
    if (o == NULL) return 0;
    Call call = {.magic = MAGIC, .which = which, .at = {e->position[0], e->position[1], e->position[2]}, .hy = 1.0f};
    if (call.at[2] > 400.0f) call.at[2] -= 800.0f; /* some deliveries give the height with 800 m added */
    call.seed = (uint32_t)(int32_t)(call.at[0] * 31.0f) ^ (uint32_t)(int32_t)(call.at[1] * 17.0f) << 7;
    float self[3];
    if (EntityAt(mod, g_body, self))
    {
        float x = call.at[0] - self[0], y = call.at[1] - self[1], far = hypotf(x, y);
        if (far > 0.5f) { call.hx = x / far; call.hy = y / far; }
    }
    hf->log(mod, "%s: at %.1f %.1f %.1f, heading %.2f %.2f", o->title, (double)call.at[0], (double)call.at[1], (double)call.at[2], (double)call.hx, (double)call.hy);
    if (!IsJoiner(mod)) Begin(mod, &call);
    else if (hf->send(mod, HF_TO_HOST, &call, sizeof call) != 0) hf->log(mod, "%s: the host was not told: %s", o->title, hf->last_log(mod));
    return 1;
}

void OrbitalsMessage(HfMod* mod, const HfMessageEvent* e)
{
    Call c;
    if (e->bytes != sizeof c || IsJoiner(mod)) return;
    memcpy(&c, e->data, sizeof c);
    float h = c.hx * c.hx + c.hy * c.hy;
    int good = c.magic == MAGIC && h > 0.98f && h < 1.02f && Of(c.which) != NULL && Of(c.which)->type != 0;
    for (int k = 0; k < 3; k++) good = good && fabsf(c.at[k]) < 100000.0f;
    if (good) Begin(mod, &c);
    else HF_API(mod)->log(mod, "orbital: a call that makes no sense is ignored");
}

void OrbitalsClear(void) { memset(g_strikes, 0, sizeof g_strikes); }

void OrbitalsTick(HfMod* mod, float dt)
{
    const HfApi* hf = HF_API(mod);
    for (size_t i = 0; i < sizeof g_strikes / sizeof g_strikes[0]; i++)
    {
        Strike* s = &g_strikes[i];
        if (!s->on) continue;
        const Orbital* o = Of(s->call.which);
        s->clock += dt;
        while (s->on)
        {
            int salvo = s->next / o->shots, shot = s->next % o->shots;
            if (s->next >= o->salvos * o->shots) { s->on = 0; break; }
            if (s->clock < (float)salvo * ((float)(o->shots - 1) * o->every + o->pause) + (float)shot * o->every) break;
            /* A salvo rakes the area from side to side; the next one lies further from the thrower. */
            float side = o->shots > 1 ? (float)shot / (float)(o->shots - 1) - 0.5f : 0.0f, deep = o->salvos > 1 ? (float)salvo / (float)(o->salvos - 1) - 0.5f : 0.0f;
            if (salvo & 1) side = -side;
            float a = side * o->length + (o->shots > 1 ? 0.4f * o->length / (float)o->shots * Chance(s->call.seed, (uint32_t)s->next * 2u) : 0.0f);
            float d = deep * o->width + (o->salvos > 1 ? 0.3f * o->width / (float)o->salvos * Chance(s->call.seed, (uint32_t)s->next * 2u + 1u) : 0.0f);
            const float hx = s->call.hx, hy = s->call.hy, down = sqrtf(1.0f - LEAN * LEAN);
            const float to[3] = {s->call.at[0] + hy * a + hx * d, s->call.at[1] - hx * a + hy * d, s->call.at[2]};
            const float dir[3] = {hx * LEAN, hy * LEAN, -down}, back = HEIGHT / down;
            const float from[3] = {to[0] - dir[0] * back, to[1] - dir[1] * back, to[2] + HEIGHT};
            int r = hf->spawn_projectile(mod, o->round, from, dir);
            if (r == HF_ACT_WAITING)
            {
                s->clock -= dt; /* its package loads: the whole strike waits */
                if ((s->waited += dt) > WAIT_MOST) { hf->log(mod, "%s: its shells did not load", o->title); s->on = 0; }
                break;
            }
            if (r == 0) hf->log(mod, "%s: shell %d refused: %s", o->title, s->next, hf->last_log(mod));
            s->next++;
        }
    }
}
