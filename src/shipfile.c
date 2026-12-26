/* Reads a ship.txt: one thing on each line, a word and its values, # for a comment. Nothing is guessed: a line that is not
 * understood or a number that cannot be right refuses the ship and says which line it was. */
#include <stdlib.h>
#include "yard.h"

#define REACH 1800.0f /* metres from the world's middle; the game takes away a Helldiver somewhat past that */

typedef struct Line { char* at; int bad; } Line;

static char* Word(Line* l)
{
    while (*l->at == ' ' || *l->at == '\t') l->at++;
    if (*l->at == 0) return NULL;
    char* w = l->at;
    while (*l->at != 0 && *l->at != ' ' && *l->at != '\t') l->at++;
    if (*l->at != 0) *l->at++ = 0;
    return w;
}

static float Number(Line* l, float least, float most)
{
    char* w = Word(l), * end = NULL;
    float v = w != NULL ? strtof(w, &end) : 0.0f;
    if (w == NULL || end == w || *end != 0 || !(v >= least && v <= most)) { l->bad = 1; return 0.0f; }
    return v;
}
static int Whole(Line* l, int least, int most)
{
    float v = Number(l, (float)least, (float)most);
    if (v != floorf(v)) l->bad = 1;
    return (int)v;
}
static int More(Line* l) { while (*l->at == ' ' || *l->at == '\t') l->at++; return *l->at != 0; }
static void Place(Line* l, float at[3]) { for (int k = 0; k < 3; k++) at[k] = Number(l, -REACH, REACH); }

static void Copy(Line* l, char* out, size_t size, const char* from)
{
    if (from == NULL || from[0] == 0 || strlen(from) >= size) { l->bad = 1; return; }
    memcpy(out, from, strlen(from) + 1);
}
static void Name(Line* l, char* out, size_t size) { Copy(l, out, size, Word(l)); }
static void Rest(Line* l, char* out, size_t size) { More(l); Copy(l, out, size, l->at); l->at += strlen(l->at); }

static const char* const kStations[ST_COUNT] = {"war_table", "armory", "ship_management", "control_center", "arcade", "deck_officer", "service_tech", "helm_1", "helm_2", "loadout"};

static int Same(const char* a, const char* b) { return strcmp(a, b) == 0; }
#define ROOM_FOR(count, most) ((count) < (most) ? 1 : (l.bad = 1, 0))

static int Take(Ship* s, const char* what, Line* given, Orbital** last)
{
    Line l = *given;
    Orbital* o = *last;
    if (Same(what, "name")) Rest(&l, s->name, sizeof s->name);
    else if (Same(what, "about")) Rest(&l, o != NULL ? o->about : s->about, sizeof s->about);
    else if (Same(what, "package")) Name(&l, s->package, sizeof s->package);
    else if (Same(what, "outside")) Name(&l, s->outside, sizeof s->outside);
    else if (Same(what, "origin")) Place(&l, s->origin);
    else if (Same(what, "spawn")) Place(&l, s->spawn);
    else if (Same(what, "look") || Same(what, "glow"))
    {
        int glow = Same(what, "glow");
        if (glow ? ROOM_FOR(s->glows_n, MAX_GLOWS) : ROOM_FOR(s->looks_n, MAX_LOOKS))
        {
            Look* k = glow ? &s->glows[s->glows_n++] : &s->looks[s->looks_n++];
            Name(&l, k->unit, sizeof k->unit);
            if (More(&l)) Place(&l, k->at);
            if (More(&l)) k->yaw = Number(&l, -360.0f, 360.0f);
        }
    }
    else if (Same(what, "solid"))
    {
        if (ROOM_FOR(s->solids_n, MAX_SOLIDS))
        {
            Solid* b = &s->solids[s->solids_n++];
            Place(&l, b->at);
            for (int k = 0; k < 3; k++) b->half[k] = Number(&l, 0.05f, 400.0f);
            if (More(&l)) b->yaw = Number(&l, -360.0f, 360.0f);
            if (More(&l)) b->pitch = Number(&l, -89.0f, 89.0f);
        }
    }
    else if (Same(what, "lamp")) { if (ROOM_FOR(s->lamps_n, MAX_LAMPS)) Place(&l, s->lamps[s->lamps_n++]); }
    else if (Same(what, "table")) { s->table_scale = Number(&l, 1.0f, 6.0f); s->table_top = Number(&l, 0.3f, 3.0f); }
    else if (Same(what, "hellpod")) { if (ROOM_FOR(s->pods_n, MAX_PODS)) Place(&l, s->pods[s->pods_n++]); }
    else if (Same(what, "station"))
    {
        char* which = Word(&l);
        int k = 0;
        while (which != NULL && k < ST_COUNT && !Same(which, kStations[k])) k++;
        if (which == NULL || k == ST_COUNT) l.bad = 1;
        else if (ROOM_FOR(s->spots_n, MAX_SPOTS)) { s->spots[s->spots_n].station = (Station)k; Place(&l, s->spots[s->spots_n++].at); }
    }
    else if (Same(what, "prop")) /* prop <unit> <package> <mod or -> x y z yaw scale */
    {
        if (ROOM_FOR(s->props_n, MAX_PROPS))
        {
            Prop* p = &s->props[s->props_n++];
            Name(&l, p->unit, sizeof p->unit);
            Name(&l, p->package, sizeof p->package);
            Name(&l, p->mod, sizeof p->mod);
            Place(&l, p->at);
            p->yaw = Number(&l, -360.0f, 360.0f);
            p->scale = Number(&l, 0.05f, 20.0f);
        }
    }
    else if (Same(what, "price") || Same(what, "sell")) /* price|sell <currency> <amount> [<orbital>]; what is only sold is ship.py's business */
    {
        Price p = {0};
        char* which = Word(&l);
        while (which != NULL && p.currency < CURRENCIES && !Same(which, kCurrencies[p.currency].name)) p.currency++;
        if (which == NULL || p.currency == CURRENCIES) l.bad = 1;
        else p.amount = Whole(&l, 1, kCurrencies[p.currency].most);
        if (More(&l)) Word(&l);
        if (what[0] == 'p' && !l.bad)
        {
            for (int k = 0; k < s->prices_n; k++) if (s->prices[k].currency == p.currency) l.bad = 1;
            if (!l.bad) s->prices[s->prices_n++] = p; /* one for each currency at most, so they fit */
        }
    }
    else if (Same(what, "orbital"))
    {
        if (ROOM_FOR(s->orbitals_n, MAX_ORBITALS))
        {
            o = *last = &s->orbitals[s->orbitals_n++];
            *o = (Orbital){.shell = 100, .damage_scale = 1.0f, .salvos = 1, .shots = 1, .every = 0.5f, .pause = 2.0f, .cooldown = 180.0f, .uses = -1};
            Name(&l, o->key, sizeof o->key);
        }
    }
    else if (o != NULL && Same(what, "title")) Rest(&l, o->title, sizeof o->title);
    else if (o != NULL && Same(what, "code"))
    {
        Name(&l, o->code, sizeof o->code);
        size_t n = strlen(o->code);
        if (n < 3 || n > 9 || strspn(o->code, "UDLR") != n) l.bad = 1;
    }
    else if (o != NULL && Same(what, "blast")) /* explosion, damage, damage x, full radius, outer, shockwave */
    {
        o->blast = (uint32_t)Whole(&l, 1, 422);
        o->damage = (uint32_t)Whole(&l, 1, 649);
        o->damage_scale = Number(&l, 0.1f, 20.0f);
        for (int k = 0; k < 3; k++) o->radius[k] = Number(&l, 0.0f, 100.0f);
        if (o->radius[0] > o->radius[1]) l.bad = 1;
    }
    else if (o != NULL && Same(what, "shell")) o->shell = (uint32_t)Whole(&l, 1, 350);
    else if (o != NULL && Same(what, "barrage")) /* salvos, shells in each, seconds between shells, between salvos */
    {
        o->salvos = Whole(&l, 1, 20);
        o->shots = Whole(&l, 1, 40);
        o->every = Number(&l, 0.05f, 10.0f);
        o->pause = Number(&l, 0.0f, 30.0f);
        if (o->salvos * o->shots > 120) l.bad = 1;
    }
    else if (o != NULL && Same(what, "area")) { o->length = Number(&l, 0.0f, 300.0f); o->width = Number(&l, 0.0f, 300.0f); }
    else if (o != NULL && Same(what, "cooldown")) o->cooldown = Number(&l, 1.0f, 3600.0f);
    else if (o != NULL && Same(what, "uses")) { o->uses = Whole(&l, -1, 99); if (o->uses == 0) l.bad = 1; }
    else return 0;
    if (More(&l)) l.bad = 1; /* something is left over */
    given->bad = l.bad;
    return 1;
}

static int Far(const Ship* s, const float at[3])
{
    float d = 0.0f;
    for (int k = 0; k < 3; k++) d += (s->origin[k] + at[k]) * (s->origin[k] + at[k]);
    return !(sqrtf(d) < REACH);
}

/* Whether a level solid lies under a place, its top at most `below` metres down and not over it. */
static int StoodOn(const Ship* s, const float at[3], float below)
{
    for (int i = 0; i < s->solids_n; i++)
    {
        const Solid* b = &s->solids[i];
        float yaw = b->yaw * 0.017453293f, x = at[0] - b->at[0], y = at[1] - b->at[1], top = b->at[2] + b->half[2];
        float along = x * cosf(yaw) + y * sinf(yaw), across = -x * sinf(yaw) + y * cosf(yaw);
        if (b->pitch == 0.0f && fabsf(along) <= b->half[0] && fabsf(across) <= b->half[1] && top <= at[2] + 0.05f && top >= at[2] - below) return 1;
    }
    return 0;
}

int ShipParse(Ship* s, const char* text, char* why, size_t why_size)
{
    size_t size = strlen(text) + 1;
    char* copy = malloc(size), * next = copy;
    Orbital* last = NULL;
    int line = 0, first = 1, ok = 1;
    if (copy == NULL) { snprintf(why, why_size, "no memory"); return 0; }
    memcpy(copy, text, size);
    s->origin[2] = 500.0f;
    while (ok && next != NULL)
    {
        Line l = {next, 0};
        char* end = strchr(next, '\n');
        line++;
        next = end != NULL ? end + 1 : NULL;
        if (end != NULL) *end = 0;
        l.at[strcspn(l.at, "#\r")] = 0;
        for (size_t n = strlen(l.at); n > 0 && (l.at[n - 1] == ' ' || l.at[n - 1] == '\t'); n--) l.at[n - 1] = 0;
        char* what = Word(&l);
        if (what == NULL) continue;
        if (first)
        {
            first = 0;
            if (!Same(what, "ship") || Whole(&l, 1, 1) != 1 || l.bad) { ok = 0; snprintf(why, why_size, "line %d: a ship file starts with \"ship 1\"", line); }
            continue;
        }
        if (!Take(s, what, &l, &last)) { ok = 0; snprintf(why, why_size, "line %d: \"%.40s\" is not known here", line, what); }
        else if (l.bad) { ok = 0; snprintf(why, why_size, "line %d: a value of \"%.40s\" is missing, too much or out of range", line, what); }
    }
    free(copy);
    if (!ok) return 0;
#define NEED(x, text) if (!(x)) { snprintf(why, why_size, "%s", text); return 0; }
    NEED(!first, "the file is empty")
    NEED(s->name[0] && s->package[0], "it needs a name and a package")
    NEED(s->looks_n > 0 && s->solids_n > 0, "it needs at least one look and one solid")
    NEED(StoodOn(s, s->spawn, 0.6f), "there is no solid floor under the spawn")
    NEED(!Far(s, s->spawn), "the spawn is too far from the world's middle")
    for (int i = 0; i < s->solids_n; i++) NEED(!Far(s, s->solids[i].at), "a solid is too far from the world's middle")
    for (int i = 0; i < s->spots_n; i++) NEED(StoodOn(s, s->spots[i].at, 0.6f), "there is no solid floor under a station")
    for (int i = 0; i < s->pods_n; i++) NEED(StoodOn(s, s->pods[i], 0.6f), "there is no solid floor under a hellpod")
    for (int i = 0; i < s->orbitals_n; i++)
    {
        NEED(s->orbitals[i].title[0] && s->orbitals[i].code[0] && s->orbitals[i].blast, "an orbital needs a title, a code and a blast")
        for (int k = 0; k < i; k++) NEED(strcmp(s->orbitals[i].key, s->orbitals[k].key) && strcmp(s->orbitals[i].code, s->orbitals[k].code), "two orbitals have the same key or code")
    }
    return 1;
}
