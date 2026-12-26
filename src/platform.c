/* Files. The player's choice is kept outside the mod's folder: a file in there would count as a different mod
 * in co-op. */
#include <stdlib.h>
#include "yard.h"
#ifdef _WIN32
#include <windows.h>
#endif

#define KEY_F4 0x73
Settings g_settings = {.stations = 1, .hellpods = 0, .lamps = 1, .key = KEY_F4, .tab = {888, 106}};

#ifdef _WIN32
#define PATH_SIZE 1200
static FILE* OpenIn(const char* folder, const char* file)
{
    wchar_t path[PATH_SIZE];
    char joined[PATH_SIZE];
    if (snprintf(joined, sizeof joined, "%s\\%s", folder, file) >= (int)sizeof joined) return NULL;
    return MultiByteToWideChar(CP_UTF8, 0, joined, -1, path, PATH_SIZE) > 0 ? _wfopen(path, L"rb") : NULL;
}
static int SavePath(wchar_t* out, const wchar_t* file) /* never logged: it holds the player's Windows name */
{
    wchar_t base[PATH_SIZE - 64];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, PATH_SIZE - 64);
    if (n == 0 || n >= PATH_SIZE - 64) return 0;
    _snwprintf(out, PATH_SIZE, L"%ls\\HellForgeShipyard", base);
    CreateDirectoryW(out, NULL);
    _snwprintf(out, PATH_SIZE, L"%ls\\HellForgeShipyard\\%ls", base, file);
    return 1;
}
typedef wchar_t PathChar;
#define FILE_NAME L"settings.txt"
#define FILE_NEW L"settings.new"
#define Open(path, how) _wfopen(path, L##how)
#define Replace(from, to) (MoveFileExW(from, to, MOVEFILE_REPLACE_EXISTING) != 0)
#else /* the tests */
#define PATH_SIZE 1200
static FILE* OpenIn(const char* folder, const char* file)
{
    char joined[PATH_SIZE];
    return snprintf(joined, sizeof joined, "%s/%s", folder, file) < (int)sizeof joined ? fopen(joined, "rb") : NULL;
}
static int SavePath(char* out, const char* file)
{
    const char* base = getenv("LOCALAPPDATA");
    return base != NULL && snprintf(out, PATH_SIZE, "%s/%s", base, file) < PATH_SIZE;
}
typedef char PathChar;
#define FILE_NAME "settings.txt"
#define FILE_NEW "settings.new"
#define Open(path, how) fopen(path, how)
#define Replace(from, to) (rename(from, to) == 0)
#endif

char* ReadText(const char* folder, const char* file, size_t most)
{
    FILE* f = OpenIn(folder, file);
    char* text = f != NULL ? malloc(most + 1) : NULL;
    size_t n = text != NULL ? fread(text, 1, most + 1, f) : 0;
    if (f != NULL) fclose(f);
    if (text == NULL) return NULL;
    if (n > most || memchr(text, 0, n) != NULL) { free(text); return NULL; }
    text[n] = 0;
    if (n >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0) memmove(text, text + 3, n - 2);
    return text;
}

/* preview.img, as ship.py writes it: "YIMG", width, height, then the pixels in RGBA. */
void PictureRead(const char* folder, Picture* out)
{
    uint32_t head[3];
    FILE* f = OpenIn(folder, "preview.img");
    memset(out, 0, sizeof *out);
    if (f == NULL) return;
    if (fread(head, 4, 3, f) == 3 && !memcmp(head, "YIMG", 4) && head[1] > 0 && head[1] <= 2048 && head[2] > 0 && head[2] <= 2048)
    {
        size_t n = (size_t)head[1] * head[2] * 4;
        uint8_t* rgba = malloc(n);
        if (rgba != NULL && fread(rgba, 1, n, f) == n) *out = (Picture){head[1], head[2], rgba};
        else free(rgba);
    }
    fclose(f);
}

void SettingsLoad(HfMod* mod)
{
    PathChar path[PATH_SIZE];
    char line[200];
    FILE* f = SavePath(path, FILE_NAME) ? Open(path, "r") : NULL;
    if (f == NULL) return;
    while (fgets(line, sizeof line, f) != NULL)
    {
        line[strcspn(line, "\r\n")] = 0;
        char* is = strchr(line, '=');
        if (is == NULL) continue;
        *is++ = 0;
        int v = atoi(is);
        if (!strcmp(line, "ship")) snprintf(g_settings.ship, sizeof g_settings.ship, "%.*s", NAME_SIZE - 1, is);
        if (!strcmp(line, "stations")) g_settings.stations = v != 0;
        if (!strcmp(line, "hellpods")) g_settings.hellpods = v != 0;
        if (!strcmp(line, "trying")) g_settings.trying = v != 0;
        if (!strcmp(line, "lamps")) g_settings.lamps = v != 0;
        if (!strcmp(line, "key") && v > 0 && v < 256) g_settings.key = v;
        if (!strcmp(line, "tab_x") && v > 0 && v < 10000) g_settings.tab[0] = v;
        if (!strcmp(line, "tab_y") && v > 0 && v < 1080) g_settings.tab[1] = v;
    }
    fclose(f);
    HF_API(mod)->log(mod, "settings: ship \"%s\", stations %d, hellpods %d, lamps %d, key %d", g_settings.ship, g_settings.stations, g_settings.hellpods, g_settings.lamps, g_settings.key);
}

int SettingsSave(void)
{
    PathChar path[PATH_SIZE], fresh[PATH_SIZE];
    FILE* f = SavePath(path, FILE_NAME) && SavePath(fresh, FILE_NEW) ? Open(fresh, "w") : NULL;
    if (f == NULL) return 0;
    int ok = fprintf(f, "ship=%s\nstations=%d\nhellpods=%d\nlamps=%d\nkey=%d\ntab_x=%d\ntab_y=%d\ntrying=%d\n", g_settings.ship, g_settings.stations, g_settings.hellpods, g_settings.lamps, g_settings.key, g_settings.tab[0], g_settings.tab[1], g_settings.trying) > 0;
    return fclose(f) == 0 && ok && Replace(fresh, path);
}
