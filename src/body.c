/* This player's Helldiver: where it stands, putting it elsewhere, and the game's menus. The teleport and the way menus are opened
 * by standing on a spot come from the Developer Section by Riggs and the Deck Crew Modding Team, modified (see NOTICE). */
#include "yard.h"

#define TELEPORT 0x5A2BB0u
#define TELEPORT_CODE "48 89 5C 24 08 48 89 6C 24 10 56 57 41 54 41 56 41 57 48 83 EC 40"

uint32_t g_body;

int EntityAt(HfMod* mod, uint32_t entity, float out[3])
{
    const HfMotionManager* m = hf_global_MotionManager(mod);
    if (entity == 0 || m == NULL || m->descriptors == NULL || m->positions == NULL || m->count > 200000) return 0;
    for (uint32_t i = 0; i < m->count; i++)
    {
        const uint8_t* d = ((uint8_t* const*)m->descriptors)[i];
        if (d == NULL || !(d[0x14] & 1) || *(const uint32_t*)(d + 8) != entity) continue;
        memcpy(out, (const uint8_t*)m->positions + (size_t)i * 0xA4u, 3 * sizeof(float));
        return 1;
    }
    return 0;
}

/* The game's own teleport, for anything that moves. 0: not done. */
int Teleport(HfMod* mod, uint32_t entity, const float to[3])
{
    static int known; /* 1: its code is the reviewed one, -1: not */
    const HfApi* hf = HF_API(mod);
    uintptr_t game = hf->module_base("game.dll", NULL);
    float at[3] = {to[0], to[1], to[2]};
    if (known == 0)
    {
        known = game != 0 && hf->code_matches(game + TELEPORT, TELEPORT_CODE) ? 1 : -1;
        if (known < 0) hf->log(mod, "teleport: the game's code is not the known one, so no ship can be boarded");
    }
    if (known < 0 || entity == 0 || !(at[0] * at[0] + at[1] * at[1] + at[2] * at[2] < 1800.0f * 1800.0f)) return 0;
    ((void (*)(void*, uint32_t, const float*))(game + TELEPORT))(NULL, entity, at);
    return 1;
}

int MenuOpen(HfMod* mod)
{
    const HfMenuStates* m = hf_global_MenuStates(mod);
    return m == NULL || m->presenter != 0 || m->depth != 0;
}

int OpenMenu(HfMod* mod, int32_t presenter)
{
    HfMenuStates* m = hf_global_MenuStates(mod);
    HfFn_OpenMenuPresenter open = hf_fn_OpenMenuPresenter(mod);
    if (open == NULL || MenuOpen(mod)) return 0;
    open((uint8_t*)m + 0x4288, presenter, NULL);
    return 1;
}
