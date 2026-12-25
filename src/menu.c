/* The ship menu, laid out and coloured like the game's own Ship Management. In Ship Management a SHIPS tab beside the game's three opens
 * it; the settings' key does so anywhere on the ship. Both are screens of HellForge's overlay, whose draw calls come on the render
 * thread: they see only a copy of what is so (g_view) and leave what was clicked in a queue. Everything else is done on the game
 * thread, in MenuTick. */
#include <ctype.h>
#include <stdlib.h>
#include "yard.h"

#define SHIP_MANAGEMENT 8u /* the game's menu presenter */
#define ROWS 9             /* on the page at once */
#define HOLD 0.8f          /* seconds the mouse is held to buy, as in the game's shops */
#define STRIKES 4          /* shown */
#define YELLOW HF_RGBA(255, 233, 0, 255)
#define WHITE HF_RGBA(255, 255, 255, 255)
#define BRIGHT HF_RGBA(225, 225, 225, 255)
#define GREY HF_RGBA(150, 150, 150, 255)
#define LINE HF_RGBA(120, 120, 120, 200)
#define DARK HF_RGBA(16, 16, 16, 255)
#define GREEN HF_RGBA(58, 170, 92, 255)
#define RED HF_RGBA(150, 44, 44, 255)
#define PALE_RED HF_RGBA(255, 110, 100, 255)
#define NONE HF_RGBA(0, 0, 0, 0)

typedef struct Cost { int currency, amount; } Cost; /* amount 0: paid */
typedef struct Row
{
    char name[64], about[256], facts[3][40], strikes[STRIKES][64];
    Owned own;
    int price_n, strikes_n;
    Cost price[MAX_PRICES];
} Row;
typedef struct View
{
    Row rows[MAX_SHIPS + 1]; /* the Super Destroyer first */
    int rows_n, active, chosen, joined, below, buying, stations, hellpods, lamps;
    int held[CURRENCIES]; /* -1: not known */
    char note[200];
} View;
typedef enum Action { ACT_NONE, ACT_OPEN, ACT_CLOSE, ACT_FLY, ACT_BUY, ACT_STATIONS, ACT_HELLPODS, ACT_LAMPS, ACT_UP, ACT_SAVE } Action;

static char g_lock;
static View g_view;                     /* under the lock, as the queue */
static struct { Action what; int row; } g_queue[16];
static int g_queued;
static int g_button, g_picker, g_terminal; /* the screens, and whether the button's is shown */
static int g_can_open, g_picker_open;      /* atomic */
static HfImage* g_pictures[MAX_SHIPS + 1]; /* the render thread's */
static Picture g_own;                      /* the Super Destroyer's */

static void Lock(void) { while (__atomic_test_and_set(&g_lock, __ATOMIC_ACQUIRE)) { } }
static void Unlock(void) { __atomic_clear(&g_lock, __ATOMIC_RELEASE); }
static void Ask(Action what, int row)
{
    Lock();
    if (g_queued < 16) { g_queue[g_queued].what = what; g_queue[g_queued++].row = row; }
    Unlock();
}
static void Look_(View* out) { Lock(); *out = g_view; Unlock(); }

/* ---- drawing, in the game's own 1920 x 1080 layout: centred on wider screens, made smaller on narrower ones */
static struct { const HfDraw* d; HfInput in; float scale, x, y; } g_pen; /* the render thread's */
#define PX(v) (g_pen.x + (v) * g_pen.scale)
#define PY(v) (g_pen.y + (v) * g_pen.scale)

static void Pen(const HfDraw* d, const HfInput* in)
{
    g_pen.d = d;
    g_pen.scale = fminf(1.0f, d->width / 1920.0f);
    g_pen.x = (d->width - 1920.0f * g_pen.scale) / 2.0f;
    g_pen.y = (1080.0f - 1080.0f * g_pen.scale) / 2.0f;
    g_pen.in = *in;
    g_pen.in.x = (in->x - g_pen.x) / g_pen.scale;
    g_pen.in.y = (in->y - g_pen.y) / g_pen.scale;
}
static void Box(float x0, float y0, float x1, float y1, HfColour fill, HfColour outline, float thick) { g_pen.d->rect(PX(x0), PY(y0), PX(x1), PY(y1), fill, outline, thick); }
static void Fill4(float x0, float y0, float x1, float y1, HfColour fill) { Box(x0, y0, x1, y1, fill, NONE, 0.0f); }
static void Path(const float (*at)[2], int n, HfColour colour, float thick) /* thick 0: a filled shape */
{
    HfPoint p[12];
    for (int i = 0; i < n && i < 12; i++) { p[i].x = PX(at[i][0]); p[i].y = PY(at[i][1]); }
    if (thick > 0.0f) g_pen.d->lines(p, (uint32_t)n, colour, thick, 0);
    else g_pen.d->polygon(p, (uint32_t)n, colour);
}
#define SHAPE(colour, thick, ...) do { const float at_[][2] = {__VA_ARGS__}; Path(at_, (int)(sizeof at_ / sizeof at_[0]), colour, thick); } while (0)
static float Say(float x, float y, const char* text, float size, uint32_t face, uint32_t align, HfColour colour) { return g_pen.d->text(PX(x), PY(y), text, size * g_pen.scale, face, align, colour) / g_pen.scale; }
static float Wide(const char* text, float size, uint32_t face) { return g_pen.d->text_width(text, size * g_pen.scale, face) / g_pen.scale; }
static int Over(float x0, float y0, float x1, float y1) { return g_pen.in.x >= x0 && g_pen.in.x < x1 && g_pen.in.y >= y0 && g_pen.in.y < y1; }
static int Clicked(void) { return (g_pen.in.pressed & HF_MOUSE_LEFT) != 0; }

/* The game's diagonal stripes; lean -1 leans them the other way. */
static void Hatch(float x0, float y0, float x1, float y1, float step, float thick, float lean, HfColour colour)
{
    float high = y1 - y0;
    g_pen.d->clip_push(PX(x0), PY(y0), PX(x1), PY(y1));
    for (float x = x0 - high; x < x1; x += step) SHAPE(colour, thick, {x, lean > 0 ? y1 : y0}, {x + high, lean > 0 ? y0 : y1});
    g_pen.d->clip_pop();
}

/* A box's outline, open in the middle of its two sides as the game's are. */
static void Frame(float x0, float y0, float x1, float y1, HfColour colour, float thick)
{
    float third = (y1 - y0) * 0.36f;
    SHAPE(colour, thick, {x0, y0 + third}, {x0, y0}, {x1, y0}, {x1, y0 + third});
    SHAPE(colour, thick, {x0, y1 - third}, {x0, y1}, {x1, y1}, {x1, y1 - third});
}

/* A keyboard key, from x on. Returns its end. */
static float KeyCap(float x, float y, const char* key)
{
    float wide = fmaxf(24.0f, Wide(key, 19.0f, HF_FACE_TITLE) + 12.0f);
    Fill4(x, y - 14.0f, x + wide, y + 11.0f, HF_RGBA(232, 232, 232, 255));
    Fill4(x + 1.0f, y + 13.0f, x + wide - 1.0f, y + 16.0f, HF_RGBA(200, 200, 200, 255));
    Say(x + wide / 2.0f, y - 1.0f, key, 19.0f, HF_FACE_TITLE, HF_ALIGN_CENTRE, DARK);
    return x + wide;
}

/* One tab of a menu's bar. 1: clicked. */
static int Tab(float x, float y, const char* name, const char* number, int active)
{
    float x1 = x + 190.0f, y1 = y + (active ? 62.0f : 49.0f), gap = x1 - 48.0f;
    int over = Over(x, y - 4.0f, x1, y1);
    HfColour line = active || over ? WHITE : LINE;
    if (over && !active) Fill4(x, y, x1, y1, HF_RGBA(255, 255, 255, 18));
    SHAPE(line, 2.0f, {x, y}, {x, y1}, {active ? gap + 24.0f - 42.0f : gap, y1});
    SHAPE(line, 2.0f, {x1 - 30.0f + (active ? 0.0f : 10.0f), y1}, {x1, y1}, {x1, y});
    if (active) { Hatch(x + 10.0f, y1 - 26.0f, x1 - 52.0f, y1 - 8.0f, 12.0f, 3.0f, 1.0f, GREY); Hatch(x1 - 28.0f, y1 - 26.0f, x1 - 10.0f, y1 - 8.0f, 12.0f, 3.0f, 1.0f, GREY); }
    Say(x + 20.0f, y + 15.0f, name, 22.0f, HF_FACE_TITLE, HF_ALIGN_LEFT, active || over ? WHITE : BRIGHT);
    Say(x1 - 40.0f, active ? y1 - 17.0f : y1 - 1.0f, number, 20.0f, HF_FACE_BODY, HF_ALIGN_CENTRE, active ? WHITE : GREY);
    return over && Clicked();
}

/* The currencies' signs, drawn like the game's. */
static void Sign(int currency, float x, float y)
{
    switch (currency)
    {
    case 0: /* medals */
        g_pen.d->circle(PX(x), PY(y), 7.5f * g_pen.scale, NONE, HF_RGBA(233, 208, 90, 255), 2.5f);
        SHAPE(HF_RGBA(233, 208, 90, 255), 0.0f, {x, y - 4.0f}, {x + 4.0f, y}, {x, y + 4.0f}, {x - 4.0f, y});
        Fill4(x - 5.0f, y - 12.0f, x + 5.0f, y - 9.5f, HF_RGBA(233, 208, 90, 255));
        Fill4(x - 5.0f, y + 9.5f, x + 5.0f, y + 12.0f, HF_RGBA(233, 208, 90, 255));
        break;
    case 1: /* requisition slips */
        Fill4(x - 11.0f, y - 11.0f, x + 11.0f, y + 11.0f, HF_RGBA(236, 224, 74, 255));
        Say(x, y, "R", 19.0f, HF_FACE_TITLE, HF_ALIGN_CENTRE, DARK);
        break;
    case 2: /* common samples */
        SHAPE(HF_RGBA(64, 220, 120, 255), 0.0f, {x - 1.5f, y - 10.0f}, {x - 1.5f, y + 10.0f}, {x - 7.0f, y + 7.0f}, {x - 10.0f, y}, {x - 7.0f, y - 7.0f});
        SHAPE(HF_RGBA(64, 220, 120, 255), 0.0f, {x + 1.5f, y - 10.0f}, {x + 7.0f, y - 7.0f}, {x + 10.0f, y}, {x + 7.0f, y + 7.0f}, {x + 1.5f, y + 10.0f});
        break;
    case 3: /* rare samples */
        Fill4(x - 9.5f, y - 9.5f, x + 9.5f, y - 1.0f, HF_RGBA(255, 138, 48, 255));
        Fill4(x + 1.0f, y - 1.0f, x + 9.5f, y + 9.5f, HF_RGBA(255, 138, 48, 255));
        Fill4(x - 9.5f, y + 1.5f, x - 1.5f, y + 9.5f, HF_RGBA(255, 138, 48, 255));
        break;
    case 4: /* super samples */
        for (int i = 0; i < 4; i++) { float a = x + (i & 1 ? 1.5f : -9.5f), b = y + (i & 2 ? 1.5f : -9.5f); Fill4(a, b, a + 8.0f, b + 8.0f, HF_RGBA(236, 96, 214, 255)); }
        break;
    default: /* Forge Credits, where the game has its Super Credits */
        Fill4(x - 11.0f, y - 11.0f, x + 11.0f, y + 11.0f, HF_RGBA(86, 206, 226, 255));
        Say(x, y, "F", 19.0f, HF_FACE_TITLE, HF_ALIGN_CENTRE, DARK);
    }
}

static const char* Number(char out[16], int n) { if (n < 0) return "-"; snprintf(out, 16, "%d", n); return out; }

static void Balances(const View* v)
{
    static const struct { int currency; float x; } kBelow[4] = {{0, 1586}, {2, 1672}, {3, 1726}, {4, 1780}};
    char n[16];
    Say(1488.0f, 70.0f, Number(n, v->held[1]), 22.0f, HF_FACE_TITLE, HF_ALIGN_RIGHT, WHITE); Sign(1, 1509.0f, 70.0f);
    Say(1488.0f, 99.0f, Number(n, v->held[5]), 22.0f, HF_FACE_TITLE, HF_ALIGN_RIGHT, WHITE); Sign(5, 1509.0f, 99.0f);
    Hatch(1545.0f, 56.0f, 1554.0f, 113.0f, 7.0f, 2.0f, 1.0f, LINE);
    Hatch(1625.0f, 56.0f, 1634.0f, 113.0f, 7.0f, 2.0f, 1.0f, LINE);
    Hatch(1846.0f, 42.0f, 1856.0f, 124.0f, 13.0f, 3.0f, -1.0f, GREY);
    SHAPE(GREY, 2.0f, {1846, 40}, {1861, 40}, {1861, 126}, {1846, 126});
    for (int i = 0; i < 4; i++)
    {
        int held = v->held[kBelow[i].currency];
        Sign(kBelow[i].currency, kBelow[i].x, 70.0f);
        Say(kBelow[i].x, 100.0f, Number(n, held), 22.0f, HF_FACE_TITLE, HF_ALIGN_CENTRE, held > 0 ? WHITE : GREY);
    }
}

/* Text broken at its spaces to a width. */
static void Paragraph(float x, float y, float width, const char* text, float size, HfColour colour)
{
    char line[256] = "";
    while (*text)
    {
        char longer[600];
        int word = (int)strcspn(text, " ");
        snprintf(longer, sizeof longer, "%s%s%.*s", line, line[0] ? " " : "", word, text);
        if (line[0] && Wide(longer, size, HF_FACE_BODY) > width)
        {
            Say(x, y, line, size, HF_FACE_BODY, HF_ALIGN_LEFT, colour);
            y += size * 1.35f;
            snprintf(line, sizeof line, "%.*s", word, text);
        }
        else memcpy(line, longer, sizeof line);
        text += word;
        while (*text == ' ') text++;
    }
    if (line[0]) Say(x, y, line, size, HF_FACE_BODY, HF_ALIGN_LEFT, colour);
}

static HfImage* PictureOf(int row, const Picture** p)
{
    *p = row == 0 ? &g_own : &g_ships[row - 1]->picture;
    if ((*p)->rgba == NULL) return NULL;
    if (g_pictures[row] == NULL) g_pictures[row] = g_pen.d->image_create((*p)->width, (*p)->height, (*p)->rgba);
    return g_pictures[row];
}

typedef enum Corner { CORNER_NONE, CORNER_OWNED, CORNER_LOCKED, CORNER_OPEN } Corner; /* open: there is enough to buy it */
#define LIST_X0 214.0f
#define LIST_X1 799.0f

/* One line of the list on the left. Returns whether the mouse is on it. */
static int ListRow(float y0, const char* name, const char* value, Corner corner, int chosen, int lit)
{
    float y1 = y0 + 56.0f, y = y0 + 28.0f;
    int over = Over(LIST_X0, y0, LIST_X1, y1), hot = chosen || over;
    if (chosen)
    {
        for (int i = 1; i <= 4; i++) Box(LIST_X0 - 2.0f * (float)i, y0 - 2.0f * (float)i, LIST_X1 + 2.0f * (float)i, y1 + 2.0f * (float)i, NONE, HF_RGBA(255, 233, 0, 60 / i), 2.0f);
        Box(LIST_X0, y0, LIST_X1, y1, HF_RGBA(96, 88, 10, 150), YELLOW, 3.0f);
        Box(LIST_X0 + 6.0f, y0 + 6.0f, LIST_X1 - 6.0f, y1 - 6.0f, HF_RGBA(10, 10, 6, 110), NONE, 0.0f);
    }
    else
    {
        Fill4(LIST_X0 + 5.0f, y0 + 5.0f, LIST_X1 - 5.0f, y1 - 5.0f, over ? HF_RGBA(255, 255, 255, 34) : HF_RGBA(255, 255, 255, 14));
        Frame(LIST_X0, y0, LIST_X1, y1, over ? BRIGHT : HF_RGBA(120, 120, 120, 110), 2.0f);
    }
    if (corner != CORNER_NONE)
    {
        float x = LIST_X1 - 18.0f, t = y0 + 18.0f;
        HfColour ink = corner == CORNER_OPEN ? DARK : HF_RGBA(235, 225, 225, 255);
        SHAPE(corner == CORNER_OWNED ? GREEN : corner == CORNER_OPEN ? YELLOW : RED, 0.0f, {LIST_X1 - 51.0f, y0 + 5.0f}, {LIST_X1 - 5.0f, y0 + 5.0f}, {LIST_X1 - 5.0f, y0 + 51.0f});
        if (corner == CORNER_OWNED) SHAPE(ink, 3.0f, {x - 6.0f, t - 1.0f}, {x - 1.0f, t + 4.0f}, {x + 7.0f, t - 6.0f});
        else
        {
            Fill4(x - 6.0f, t - 1.0f, x + 6.0f, t + 8.0f, ink);
            SHAPE(ink, 2.0f, {x - 4.0f, t}, {x - 4.0f, t - 5.0f}, {x - 2.0f, t - 7.0f}, {x + 2.0f, t - 7.0f}, {x + 4.0f, t - 5.0f}, {x + 4.0f, corner == CORNER_LOCKED ? t : t - 4.0f});
        }
    }
    Say(LIST_X0 + 20.0f, y, name, 23.0f, HF_FACE_TITLE, HF_ALIGN_LEFT, hot ? WHITE : lit ? BRIGHT : GREY);
    if (value[0]) Say(LIST_X1 - (corner != CORNER_NONE ? 62.0f : 20.0f), y, value, 20.0f, HF_FACE_TITLE, HF_ALIGN_RIGHT, YELLOW);
    return over;
}

static void ListHead(const char* title, const char* section, const char* count)
{
    Say((LIST_X0 + LIST_X1) / 2.0f, 208.0f, title, 23.0f, HF_FACE_TITLE, HF_ALIGN_CENTRE, WHITE);
    Fill4(LIST_X0, 235.0f, LIST_X1, 237.0f, GREY);
    Say(LIST_X0, 262.0f, section, 22.0f, HF_FACE_TITLE, HF_ALIGN_LEFT, WHITE);
    Say(LIST_X1, 262.0f, count, 22.0f, HF_FACE_TITLE, HF_ALIGN_RIGHT, WHITE);
}

/* The yellow bar with a kind, a name and a text. */
static void Describe(float y, const char* kind, const char* name, const char* about)
{
    Fill4(866.0f, y, 871.0f, y + 117.0f, YELLOW);
    Say(892.0f, y + 14.0f, kind, 21.0f, HF_FACE_BODY, HF_ALIGN_LEFT, HF_RGBA(190, 190, 190, 255));
    Say(892.0f, y + 45.0f, name, 29.0f, HF_FACE_TITLE, HF_ALIGN_LEFT, WHITE);
    Paragraph(892.0f, y + 82.0f, 965.0f, about, 19.0f, HF_RGBA(205, 205, 205, 255));
}

/* A box whose name stands in its top line. */
static void Group(float x0, float y0, float x1, float y1, const char* name)
{
    float after = x0 + 18.0f + Wide(name, 21.0f, HF_FACE_TITLE) + 12.0f;
    Fill4(x0, y0, x1, y1, HF_RGBA(0, 0, 0, 70));
    SHAPE(LINE, 2.0f, {x0 + 9.0f, y0}, {x0, y0}, {x0, y1}, {x1, y1}, {x1, y0}, {after, y0});
    Say(x0 + 18.0f, y0, name, 21.0f, HF_FACE_TITLE, HF_ALIGN_LEFT, BRIGHT);
}

/* The big button at the bottom right; done: how much of it is filled while the mouse is held. Returns whether the mouse is on it. */
static int Act(const char* text, HfColour line, HfColour stripe, HfColour ink, int on, float done)
{
    const float x0 = 1538.0f, y0 = 912.0f, x1 = 1867.0f, y1 = 972.0f;
    int over = on && Over(x0, y0, x1, y1);
    Fill4(x0, y0, x1, y1, HF_RGBA(0, 0, 0, 120));
    Hatch(x0 + 4.0f, y0 + 4.0f, x1 - 4.0f, y1 - 4.0f, 9.0f, 3.0f, -1.0f, stripe);
    if (over) Fill4(x0, y0, x1, y1, (line & HF_RGBA(255, 255, 255, 0)) | HF_RGBA(0, 0, 0, 60));
    if (done > 0.0f) Fill4(x0, y0, x0 + (x1 - x0) * fminf(done, 1.0f), y1, (line & HF_RGBA(255, 255, 255, 0)) | HF_RGBA(0, 0, 0, 120));
    Box(x0, y0, x1, y1, NONE, line, over ? 4.0f : 3.0f);
    Say((x0 + x1) / 2.0f, (y0 + y1) / 2.0f, text, 26.0f, HF_FACE_TITLE, HF_ALIGN_CENTRE, ink);
    return over;
}

static int CanPay(const View* v, const Row* r)
{
    for (int i = 0; i < r->price_n; i++) if (v->held[r->price[i].currency] >= 0 && v->held[r->price[i].currency] < r->price[i].amount) return 0;
    return 1;
}

static void ShipDetails(const View* v, const Row* r, int row)
{
    const Picture* p;
    HfImage* image = PictureOf(row, &p);
    const float x0 = 866.0f, y0 = 178.0f, x1 = 1867.0f, y1 = 536.0f;
    Fill4(x0, y0, x1, y1, HF_RGBA(0, 0, 0, 150));
    if (image != NULL)
    {
        float scale = fminf((x1 - x0) / (float)p->width, (y1 - y0) / (float)p->height), w = (float)p->width * scale / 2.0f, h = (float)p->height * scale / 2.0f;
        HfRect box = {PX((x0 + x1) / 2.0f - w), PY((y0 + y1) / 2.0f - h), PX((x0 + x1) / 2.0f + w), PY((y0 + y1) / 2.0f + h)};
        g_pen.d->image(image, &box, NULL, WHITE);
    }
    else Say((x0 + x1) / 2.0f, (y0 + y1) / 2.0f, "NO PICTURE", 26.0f, HF_FACE_TITLE, HF_ALIGN_CENTRE, GREY);
    Box(x0, y0, x1, y1, NONE, LINE, 2.0f);
    Describe(553.0f, "SHIP", r->name, r->about);

    Group(866.0f, 723.0f, 1355.0f, 897.0f, "ABOARD");
    for (int i = 0, line = 0; i < 3; i++) if (r->facts[i][0]) Say(886.0f, 757.0f + 32.0f * (float)line++, r->facts[i], 21.0f, HF_FACE_BODY, HF_ALIGN_LEFT, BRIGHT);
    Group(1379.0f, 723.0f, 1867.0f, 897.0f, "ORBITAL STRIKES");
    if (r->strikes_n == 0) Say(1399.0f, 757.0f, "None of its own", 21.0f, HF_FACE_BODY, HF_ALIGN_LEFT, GREY);
    for (int i = 0; i < r->strikes_n && i < STRIKES; i++)
    {
        float y = 757.0f + 37.0f * (float)i;
        for (int k = -1; k <= 1; k++) SHAPE(HF_RGBA(222, 92, 78, 255), 0.0f, {1413.0f + 9.0f * (float)k - 3.5f, y - 11.0f}, {1413.0f + 9.0f * (float)k + 3.5f, y - 11.0f}, {1413.0f + 9.0f * (float)k + 3.5f, y + 2.0f}, {1413.0f + 9.0f * (float)k, y + 8.0f}, {1413.0f + 9.0f * (float)k - 3.5f, y + 2.0f});
        Fill4(1400.0f, y + 10.0f, 1426.0f, y + 12.5f, BRIGHT);
        Say(1443.0f, y, r->strikes[i], 22.0f, HF_FACE_TITLE, HF_ALIGN_LEFT, BRIGHT);
    }

    Fill4(870.0f, 916.0f, 1517.0f, 968.0f, HF_RGBA(255, 255, 255, 12));
    Frame(866.0f, 912.0f, 1521.0f, 972.0f, LINE, 2.0f);
    Say(892.0f, 942.0f, "PRICE:", 23.0f, HF_FACE_TITLE, HF_ALIGN_LEFT, WHITE);
    float x = 1497.0f;
    if (r->own == OWNED_YES) Say(x, 942.0f, r->price_n > 0 ? "OWNED" : "FREE", 23.0f, HF_FACE_TITLE, HF_ALIGN_RIGHT, BRIGHT);
    else for (int i = r->price_n - 1; i >= 0; i--)
    {
        char n[16];
        const Cost* c = &r->price[i];
        const char* text = c->amount == 0 ? "PAID" : Number(n, c->amount);
        int held = v->held[c->currency];
        Say(x, 942.0f, text, 24.0f, HF_FACE_TITLE, HF_ALIGN_RIGHT, c->amount == 0 ? HF_RGBA(110, 210, 140, 255) : held >= 0 && held < c->amount ? PALE_RED : WHITE);
        x -= Wide(text, 24.0f, HF_FACE_TITLE) + 21.0f;
        Sign(c->currency, x, 942.0f);
        x -= 38.0f;
    }
}

typedef struct Picker { int up, tab, active, chosen, first; float held; } Picker; /* active: the ship flown when chosen was last set by itself; held: how long the mouse is down on PURCHASE */

static void ShipsPage(const View* v, Picker* p)
{
    char count[24];
    int owned = 0, shown = -1;
    for (int i = 0; i < v->rows_n; i++) owned += v->rows[i].own == OWNED_YES;
    snprintf(count, sizeof count, "%d/%d", owned, v->rows_n);
    ListHead("SHIPYARD", "SHIPS", count);

    p->first -= (int)g_pen.in.wheel;
    for (uint32_t i = 0; i < g_pen.in.key_count && i < 16; i++)
    {
        if (g_pen.in.keys[i] == 0x28 && p->chosen + 1 < v->rows_n) p->chosen++; /* down */
        else if (g_pen.in.keys[i] == 0x26 && p->chosen > 0) p->chosen--;        /* up */
        else continue;
        if (p->chosen < p->first) p->first = p->chosen;
        if (p->chosen >= p->first + ROWS) p->first = p->chosen - ROWS + 1;
    }
    if (p->first > v->rows_n - ROWS) p->first = v->rows_n - ROWS;
    if (p->first < 0) p->first = 0;
    if (p->chosen >= v->rows_n) p->chosen = 0;
    int was = p->chosen;
    for (int i = p->first; i < v->rows_n && i < p->first + ROWS; i++)
    {
        const Row* r = &v->rows[i];
        Corner corner = r->own == OWNED_YES ? CORNER_OWNED : r->own == OWNED_UNKNOWN ? CORNER_NONE : CanPay(v, r) ? CORNER_OPEN : CORNER_LOCKED;
        if (!ListRow(288.0f + 68.0f * (float)(i - p->first), r->name, i == v->active ? "FLYING" : "", corner, i == was, r->own == OWNED_YES)) continue;
        shown = i;
        if (Clicked()) p->chosen = i;
    }
    if (v->rows_n > ROWS)
    {
        float high = 668.0f * (float)ROWS / (float)v->rows_n, y = 288.0f + 668.0f * (float)p->first / (float)v->rows_n;
        Fill4(819.0f, y, 823.0f, y + high, GREY);
    }
    if (shown < 0) shown = p->chosen;

    /* the one thing to do with the ship that is shown */
    const Row* r = &v->rows[shown];
    ShipDetails(v, r, shown);
    const HfColour olive = HF_RGBA(120, 110, 0, 130), ash = HF_RGBA(120, 120, 120, 60);
    if (!(g_pen.in.down & HF_MOUSE_LEFT) || v->buying) p->held = 0.0f;
    if (v->buying) Act("PURCHASING...", LINE, ash, GREY, 0, 0.0f);
    else if (r->own == OWNED_NO && !CanPay(v, r)) Act("LOW FUNDS", HF_RGBA(190, 60, 60, 255), HF_RGBA(150, 40, 40, 130), PALE_RED, 0, 0.0f);
    else if (r->own == OWNED_NO)
    {
        if (Act("PURCHASE", YELLOW, olive, YELLOW, 1, p->held / HOLD))
        {
            if (Clicked()) p->held = 0.001f;
            if (p->held >= HOLD) { p->held = 0.0f; Ask(ACT_BUY, shown); }
        }
        else p->held = 0.0f;
        Say(1867.0f, 1046.0f, "HOLD TO PURCHASE", 22.0f, HF_FACE_TITLE, HF_ALIGN_RIGHT, WHITE);
        float x = 1867.0f - Wide("HOLD TO PURCHASE", 22.0f, HF_FACE_TITLE) - 26.0f; /* a mouse with its left button lit */
        Box(x - 9.0f, 1032.0f, x + 9.0f, 1060.0f, NONE, WHITE, 2.0f);
        Fill4(x - 6.0f, 1035.0f, x - 1.0f, 1044.0f, WHITE);
    }
    else if (shown == v->active && v->below) { if (Act("GO BACK UP", YELLOW, olive, YELLOW, 1, 0.0f) && Clicked()) Ask(ACT_UP, 0); }
    else if (v->joined) Act("THE HOST CHOOSES", LINE, ash, GREY, 0, 0.0f);
    else if (shown == v->active && shown == v->chosen) Act("ABOARD", LINE, ash, GREY, 0, 0.0f);
    else if (Act("FLY THIS SHIP", YELLOW, olive, YELLOW, r->own == OWNED_YES, 0.0f) && Clicked()) Ask(ACT_FLY, shown);
}

static void OptionsPage(const View* v)
{
    const struct { const char *name, *value, *about; Action what; } options[3] = {
        {"TERMINALS AND CREW", v->stations ? "ABOARD" : "LEFT BELOW", "Aboard, the war table, the armory and the officers come to the new ship. Left below, stand still on their marked places to open the same menus.", ACT_STATIONS},
        {"HELLPODS", v->hellpods ? "ABOARD" : "LEFT BELOW", "Aboard, the pods themselves stand in the new ship. Left below, stand on a hellpod's place to go down to the Super Destroyer and launch.", ACT_HELLPODS},
        {"LAMPS", v->lamps ? "ON" : "OFF", "The new ship's own lamps.", ACT_LAMPS}};
    static int shown;
    ListHead("OPTIONS", "WHAT COMES ALONG", "");
    for (int i = 0; i < 3; i++)
    {
        if (!ListRow(288.0f + 68.0f * (float)i, options[i].name, options[i].value, CORNER_NONE, i == shown, 1)) continue;
        shown = i;
        if (Clicked()) Ask(options[i].what, 0);
    }
    Describe(288.0f, "OPTION", options[shown].name, options[shown].about);
    Say(892.0f, 430.0f, "Click to change. It counts from the next time a ship comes alongside.", 19.0f, HF_FACE_BODY, HF_ALIGN_LEFT, GREY);
}

static int DrawPicker(void* user, const HfDraw* d, const HfInput* in, float dt)
{
    static View v;
    static Picker p;
    (void)user;
    if (in->closing) { p.up = 0; __atomic_store_n(&g_picker_open, 0, __ATOMIC_RELEASE); return 0; }
    Look_(&v);
    Pen(d, in);
    /* opened with its key, the first look at the ships may be from before the last flight: the ship flown is chosen again then */
    if (!p.up || p.active != v.active) p = (Picker){.up = 1, .tab = p.up ? p.tab : 0, .active = v.active, .chosen = v.active, .first = v.active >= ROWS ? v.active - ROWS + 1 : 0};
    if (p.held > 0.0f) p.held += dt;

    d->backdrop(0.80f, 1.0f, 22.0f);
    d->rect(0.0f, PY(1021.0f), d->width, 1080.0f, HF_RGBA(0, 0, 0, 110), NONE, 0.0f);
    Box(54.0f, 30.0f, 109.0f, 79.0f, HF_RGBA(0, 0, 0, 120), LINE, 2.0f); /* the sign beside the title: a ship from above */
    Hatch(58.0f, 34.0f, 105.0f, 75.0f, 9.0f, 3.0f, 1.0f, HF_RGBA(120, 120, 120, 90));
    SHAPE(WHITE, 0.0f, {81.5f, 36.0f}, {86.0f, 46.0f}, {86.0f, 68.0f}, {77.0f, 68.0f}, {77.0f, 46.0f});
    SHAPE(WHITE, 0.0f, {77.0f, 54.0f}, {77.0f, 66.0f}, {66.0f, 72.0f}, {66.0f, 64.0f});
    SHAPE(WHITE, 0.0f, {86.0f, 54.0f}, {97.0f, 64.0f}, {97.0f, 72.0f}, {86.0f, 66.0f});
    Say(125.0f, 55.0f, "SHIP SELECTION", 35.0f, HF_FACE_TITLE, HF_ALIGN_LEFT, WHITE);
    KeyCap(77.0f, 108.0f, "Q");
    if (Tab(125.0f, 81.0f, "SHIPS", "1", p.tab == 0)) p.tab = 0;
    if (Tab(326.0f, 81.0f, "OPTIONS", "2", p.tab == 1)) p.tab = 1;
    KeyCap(535.0f, 108.0f, "E");
    for (uint32_t i = 0; i < in->key_count && i < 16; i++) { if (in->keys[i] == 'Q') p.tab = 0; if (in->keys[i] == 'E') p.tab = 1; }
    Balances(&v);
    SHAPE(GREY, 2.0f, {76, 185}, {55, 185}, {55, 955}, {76, 955}); /* the striped edge */
    Hatch(60.0f, 188.0f, 74.0f, 952.0f, 13.0f, 3.5f, -1.0f, GREY);

    if (p.tab == 0) ShipsPage(&v, &p);
    else OptionsPage(&v);
    if (v.note[0]) Say(866.0f, 1046.0f, v.note, 20.0f, HF_FACE_BODY, HF_ALIGN_LEFT, BRIGHT);
    float x = KeyCap(58.0f, 1046.0f, "Esc");
    Say(x + 18.0f, 1046.0f, "CLOSE", 22.0f, HF_FACE_TITLE, HF_ALIGN_LEFT, WHITE);
    if (Clicked() && Over(54.0f, 1026.0f, 210.0f, 1066.0f)) Ask(ACT_CLOSE, 0);
    return 1;
}
static void PickerOpened(void* user, int open) { (void)user; __atomic_store_n(&g_picker_open, open, __ATOMIC_RELEASE); }
static int PickerCanOpen(void* user) { (void)user; return __atomic_load_n(&g_can_open, __ATOMIC_ACQUIRE); }

/* The tab over Ship Management, beside the game's own three. The right mouse button drags it, for screens where it covers something. */
static int DrawButton(void* user, const HfDraw* d, const HfInput* in, float dt)
{
    static int dragged;
    static View v;
    (void)user; (void)dt;
    if (in->closing || d->size < offsetof(HfDraw, take_clicks) + sizeof d->take_clicks) { dragged = 0; return 0; }
    if (__atomic_load_n(&g_picker_open, __ATOMIC_ACQUIRE)) return 1;
    Pen(d, in);
    if (dragged) { g_settings.tab[0] = (int)g_pen.in.x; g_settings.tab[1] = (int)g_pen.in.y; }
    float x0 = fminf(fmaxf((float)g_settings.tab[0], 95.0f), 1825.0f) - 95.0f, y0 = fminf(fmaxf((float)g_settings.tab[1], 28.0f), 1050.0f) - 25.0f;
    d->take_clicks(PX(x0), PY(y0 - 4.0f), PX(x0 + 190.0f), PY(y0 + 49.0f));
    if (Tab(x0, y0, "SHIPS", "4", 0)) Ask(ACT_OPEN, 0);
    if ((in->pressed & HF_MOUSE_RIGHT) && Over(x0, y0 - 4.0f, x0 + 190.0f, y0 + 49.0f)) dragged = 1;
    if (dragged && (in->released & HF_MOUSE_RIGHT)) { dragged = 0; Ask(ACT_SAVE, 0); }
    Look_(&v);
    if (v.note[0] && v.chosen != v.active) Say(x0, y0 + 68.0f, v.note, 18.0f, HF_FACE_BODY, HF_ALIGN_LEFT, WHITE);
    return 1;
}

/* ---- the game thread */
static void Caps(char out[64], const char* in)
{
    int n = 0;
    for (; in[n] && n < 63; n++) out[n] = (char)toupper((unsigned char)in[n]);
    out[n] = 0;
}

static void Fill(HfMod* mod)
{
    static View v;
    memset(&v, 0, sizeof v);
    v.rows_n = g_ship_count + 1;
    v.active = ShipFlying() + 1;
    v.chosen = g_want + 1;
    v.joined = IsJoiner(mod);
    v.below = ShipBelow();
    v.buying = BuyWaiting();
    v.stations = g_settings.stations;
    v.hellpods = g_settings.hellpods;
    v.lamps = g_settings.lamps;
    snprintf(v.note, sizeof v.note, "%s", BuyNote()[0] ? BuyNote() : ShipState());
    for (int i = 0; i < CURRENCIES; i++) v.held[i] = Held(mod, kCurrencies[i].id);
    v.rows[0].own = OWNED_YES;
    snprintf(v.rows[0].name, sizeof v.rows[0].name, "SUPER DESTROYER");
    snprintf(v.rows[0].about, sizeof v.rows[0].about, "The ship every Helldiver starts with.");
    snprintf(v.rows[0].facts[0], sizeof v.rows[0].facts[0], "4 hellpod places");
    for (int i = 0; i < g_ship_count; i++)
    {
        const Ship* s = g_ships[i];
        Row* r = &v.rows[i + 1];
        r->own = ShipOwned(mod, s);
        Caps(r->name, s->name);
        snprintf(r->about, sizeof r->about, "%s", s->about);
        snprintf(r->facts[0], sizeof r->facts[0], "%d %s", s->looks_n, s->looks_n == 1 ? "room" : "rooms");
        snprintf(r->facts[1], sizeof r->facts[1], "%d hellpod %s", s->pods_n, s->pods_n == 1 ? "place" : "places");
        if (s->props_n > 0) snprintf(r->facts[2], sizeof r->facts[2], "Hangar");
        r->strikes_n = s->orbitals_n;
        for (int k = 0; k < s->orbitals_n && k < STRIKES; k++) Caps(r->strikes[k], s->orbitals[k].title);
        r->price_n = s->prices_n;
        for (int k = 0; k < s->prices_n; k++) r->price[k] = (Cost){s->prices[k].currency, Bought(mod, s->prices[k].id) == OWNED_YES ? 0 : s->prices[k].amount};
    }
    Lock();
    g_view = v;
    Unlock();
}

static void Saved(HfMod* mod) { if (!SettingsSave()) HF_API(mod)->log(mod, "settings: not saved"); }

static void Do(HfMod* mod, Action what, int row)
{
    const HfApi* hf = HF_API(mod);
    const Ship* s = row > 0 && row <= g_ship_count ? g_ships[row - 1] : NULL;
    switch (what)
    {
    case ACT_OPEN: BuyForget(); Fill(mod); hf->screen_show(mod, g_picker, 1); break;
    case ACT_CLOSE: hf->screen_show(mod, g_picker, 0); break;
    case ACT_FLY:
        if (IsJoiner(mod) || (s != NULL ? ShipOwned(mod, s) != OWNED_YES : row != 0)) break;
        BuyForget();
        ShipChoose(mod, row - 1);
        hf->screen_show(mod, g_picker, 0);
        break;
    case ACT_BUY: if (s != NULL) BuyShip(mod, s); break;
    case ACT_STATIONS: g_settings.stations = !g_settings.stations; Saved(mod); break;
    case ACT_HELLPODS: g_settings.hellpods = !g_settings.hellpods; Saved(mod); break;
    case ACT_LAMPS: g_settings.lamps = !g_settings.lamps; Saved(mod); break;
    case ACT_UP: ShipBackUp(); hf->screen_show(mod, g_picker, 0); break;
    case ACT_SAVE: Saved(mod); break;
    case ACT_NONE: break;
    }
}

int PickerOpen(void) { return __atomic_load_n(&g_picker_open, __ATOMIC_ACQUIRE); }

void MenuTick(HfMod* mod, float dt, int aboard)
{
    static float since;
    const HfApi* hf = HF_API(mod);
    const HfMenuStates* m = aboard ? hf_global_MenuStates(mod) : NULL;
    int terminal = m != NULL && m->presenter == SHIP_MANAGEMENT, open = PickerOpen();
    if (aboard && !__atomic_load_n(&g_can_open, __ATOMIC_ACQUIRE)) Fill(mod);
    __atomic_store_n(&g_can_open, aboard, __ATOMIC_RELEASE);
    if (g_picker == 0) return;
    if (terminal != g_terminal)
    {
        g_terminal = terminal;
        if (terminal) Fill(mod);
        hf->screen_show(mod, g_button, terminal);
    }
    if (!aboard && open) hf->screen_show(mod, g_picker, 0);
    for (;;)
    {
        Lock();
        int any = g_queued > 0, row = any ? g_queue[0].row : 0;
        Action what = any ? g_queue[0].what : ACT_NONE;
        if (any) memmove(g_queue, g_queue + 1, (size_t)--g_queued * sizeof g_queue[0]);
        Unlock();
        if (!any) break;
        if (aboard) Do(mod, what, row);
        since = 1.0f;
    }
    since += dt;
    if ((open || terminal) && since >= 0.2f) { since = 0.0f; Fill(mod); }
}

void MenuAdd(const HfApi* hf, HfMod* mod)
{
    HfScreen button = {.size = sizeof button, .name = "Ships button", .draw = DrawButton};
    HfScreen picker = {.size = sizeof picker, .name = "Shipyard", .key = (uint32_t)g_settings.key, .flags = HF_SCREEN_MODAL, .draw = DrawPicker, .opened = PickerOpened, .can_open = PickerCanOpen};
    HfModInfo own = {.size = sizeof own};
    for (uint32_t i = 0; hf->mods(mod, i, &own); i++) if (own.id != NULL && own.folder != NULL && !strcmp(own.id, YARD_ID)) PictureRead(own.folder, &g_own);
    g_picker = hf->add_screen(mod, &picker);
    if (g_picker == 0) { picker.key = 0; g_picker = hf->add_screen(mod, &picker); hf->log(mod, "the ship menu has no key: another mod has it"); } /* the button still opens it */
    g_button = g_picker != 0 ? hf->add_screen(mod, &button) : 0;
    if (g_button == 0) { hf->log(mod, "the ship menu could not be added"); g_picker = 0; }
}
