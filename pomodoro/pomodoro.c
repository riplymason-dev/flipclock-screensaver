/*
 * FlipPomodoro — помодоро-таймер в стиле перекидных часов FlipClock для Windows 10/11.
 * Разработчик: ARTEZ WEB Custom, © 2026.
 * Чистый Win32 API + GDI/GDI+, один файл, без интернета.
 *
 * Настройки: HKCU\Software\FlipClockPomodoro. При первом запуске вид (шрифт,
 * яркость) берётся из настроек заставки FlipClock, если она уже настроена.
 *
 * Скачанный файл при запуске предлагает поставить себя в папку пользователя
 * (%LOCALAPPDATA%\Programs\FlipPomodoro) и создаёт иконки; права администратора не нужны.
 *
 * Аргументы: /portable — не предлагать установку; /uninstall — удалить программу
 * (/quiet — без вопросов); /fast — для проверки: минуты этапов считаются как секунды.
 */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define _WIN32_WINNT 0x0A00
#define COBJMACROS
#define WINVER 0x0A00
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <mmsystem.h>
#include <gdiplus.h>
#include <initguid.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <math.h>
#include <stdio.h>
#include <wchar.h>
#include "resource.h"

#define REG_KEY       L"Software\\FlipClockPomodoro"
#define REG_KEY_SAVER L"Software\\FlipClockScreensaver"
#define WND_CLASS     L"FlipPomodoroWnd"
#define APP_NAME      L"FlipPomodoro"
#define ANIM_MS 450
#define ROUNDS 4           /* рабочих этапов до длинного перерыва */
#define SS 4               /* масштаб, в котором строятся контуры цифр */
#define WORK_COLOR 0x000000
#define REST_COLOR 0x256B4A
#define HIDE_UI_MS 3000    /* на весь экран: через сколько прятать кнопки */

#define FONT_HELVETICA 0
#define FONT_ROBOTO    1
static const wchar_t *FONT_NAMES[] = {
    L"Helvetica Neue LT Std 77 Bold Condensed", L"Roboto Condensed Bold",
    L"Barlow Condensed Bold", L"Segoe UI Bold", L"Arial Bold",
};
static const wchar_t *FONT_FACES[] = {
    NULL, L"FlipClock Roboto Condensed", L"FlipClock Barlow Condensed", L"Segoe UI", L"Arial",
};
static const wchar_t *HELV_CANDIDATES[] = {
    L"HelveticaNeueLT Std Cond", L"Helvetica Neue LT Std Cond",
    L"HelveticaNeueLT Std Bold Cond", L"Helvetica Neue LT Std 77 Bold Condensed",
    L"HelveticaNeue LT 77 BoldCn", L"Helvetica Neue Condensed Bold",
    L"Helvetica Neue Condensed", L"HelveticaNeue-CondensedBold",
};
#define FONT_COUNT ((DWORD)(sizeof(FONT_NAMES) / sizeof(FONT_NAMES[0])))
#define FONT_CUSTOM FONT_COUNT
static const wchar_t *g_helvFace;

enum { PH_WORK, PH_SHORT, PH_LONG };
static const wchar_t *PHASE_NAMES[] = { L"Работа", L"Перерыв", L"Длинный перерыв" };

typedef struct {
    DWORD minutes[3];   /* работа, перерыв, длинный перерыв */
    DWORD autoNext, volume;
    DWORD topmost, restTop, popup; /* поверх окон: всегда; во время отдыха; выйти вперёд при смене этапа */
    DWORD color[2];     /* фон окна 0xRRGGBB: работа, отдых */
    /* вид — те же названия и смысл, что у заставки */
    DWORD bgLevel, cardLevel, digitLevel, padPct, fontIdx;
    wchar_t customFace[LF_FACESIZE];
    DWORD customWeight, customItalic;
} Config;

typedef struct {
    wchar_t cur[4];
    ULONGLONG animStart;
    BOOL animating;
    int x, y;
    HDC dc[2]; HBITMAP bmp[2], obmp[2];
    int ci;             /* какая из двух картинок текущая */
} Card;

enum { BT_RESET, BT_START, BT_NEXT, BT_PIN, BT_FULL, BT_SETTINGS, BT_COUNT, BT_NONE = -1 };

static HINSTANCE g_inst;
static HWND g_wnd;
static Config g_cfg;
static BOOL g_fast;

/* таймер */
static int g_phase = PH_WORK, g_done;
static BOOL g_unpinned;         /* в этот перерыв окно открепили кнопкой */
static BOOL g_running;
static ULONGLONG g_deadline;    /* когда этап закончится (если идёт) */
static LONGLONG g_len, g_left;  /* длина этапа; остаток на паузе, мс */

/* раскладка и отрисовка */
static int g_cw, g_ch, g_tileW, g_tileH;
static float g_baseY;
static double g_ui;             /* масштаб подписей и кнопок */
static HDC g_back; static HBITMAP g_backBmp, g_backOld;
static HFONT g_fDigits, g_fText, g_fBold, g_fIcon;
static Card g_cards[2];
static RECT g_rcLabel, g_rcBar, g_btn[BT_COUNT];
static int g_dotsY;
static int g_hot = BT_NONE, g_down = BT_NONE;
static int g_barDrawn = -1;

/* весь экран */
static BOOL g_full, g_uiHidden, g_inDialog;
static WINDOWPLACEMENT g_place = { .length = sizeof(WINDOWPLACEMENT) };
static ULONGLONG g_lastMouse;
static POINT g_lastPt;

/* ---------------------------------------------------------------- config */

static DWORD Clamp(DWORD v, DWORD lo, DWORD hi) { return v < lo ? lo : v > hi ? hi : v; }

static void ReadDW(HKEY k, const wchar_t *name, DWORD *dst) {
    DWORD v, sz = sizeof(v);
    if (RegGetValueW(k, NULL, name, RRF_RT_REG_DWORD, NULL, &v, &sz) == ERROR_SUCCESS) *dst = v;
}

typedef struct { const wchar_t *name; DWORD *val; } Item;
#define LOOK_ITEMS(c) \
    { L"Background", &(c)->bgLevel }, { L"TileBrightness", &(c)->cardLevel }, \
    { L"DigitBrightness", &(c)->digitLevel }, { L"TilePadding", &(c)->padPct }, \
    { L"FontId", &(c)->fontIdx }, { L"CustomWeight", &(c)->customWeight }, \
    { L"CustomItalic", &(c)->customItalic }
#define TIMER_ITEMS(c) \
    { L"WorkMinutes", &(c)->minutes[PH_WORK] }, { L"BreakMinutes", &(c)->minutes[PH_SHORT] }, \
    { L"LongBreakMinutes", &(c)->minutes[PH_LONG] }, { L"AutoNext", &(c)->autoNext }, \
    { L"Volume", &(c)->volume }, { L"Topmost", &(c)->topmost }, \
    { L"TopmostOnBreak", &(c)->restTop }, { L"PopUp", &(c)->popup }, \
    { L"WorkColor", &(c)->color[0] }, { L"BreakColor", &(c)->color[1] }
#define COUNT(a) (int)(sizeof(a) / sizeof((a)[0]))

static void LoadConfig(Config *c) {
    *c = (Config){ .minutes = { 25, 5, 15 }, .autoNext = 1, .volume = 60, .topmost = 1,
                   .restTop = 1, .popup = 1, .color = { CLR_INVALID, REST_COLOR },
                   .bgLevel = 0, .cardLevel = 30, .digitLevel = 94, .padPct = 30,
                   .fontIdx = FONT_ROBOTO, .customWeight = FW_BOLD };
    Item look[] = { LOOK_ITEMS(c) }, timer[] = { TIMER_ITEMS(c) };
    const wchar_t *keys[] = { REG_KEY_SAVER, REG_KEY }; /* второй важнее */
    for (int n = 0; n < 2; n++) {
        HKEY k;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, keys[n], 0, KEY_READ, &k) != ERROR_SUCCESS) continue;
        for (int i = 0; i < COUNT(look); i++) ReadDW(k, look[i].name, look[i].val);
        if (n == 1) for (int i = 0; i < COUNT(timer); i++) ReadDW(k, timer[i].name, timer[i].val);
        wchar_t face[LF_FACESIZE];
        DWORD sz = sizeof(face);
        if (RegGetValueW(k, NULL, L"CustomFont", RRF_RT_REG_SZ, NULL, face, &sz) == ERROR_SUCCESS)
            wcscpy(c->customFace, face);
        RegCloseKey(k);
    }
    for (int i = 0; i < 3; i++) c->minutes[i] = Clamp(c->minutes[i], 1, 99);
    c->volume = Clamp(c->volume, 0, 100);
    c->autoNext = !!c->autoNext;
    c->topmost = !!c->topmost;
    c->restTop = !!c->restTop;
    c->popup = !!c->popup;
    c->bgLevel = Clamp(c->bgLevel, 0, 100);
    /* до версии 1.2 и в заставке фон задаётся яркостью серого */
    if (c->color[0] == CLR_INVALID) c->color[0] = c->bgLevel * 64 / 100 * 0x010101;
    for (int i = 0; i < 2; i++) c->color[i] &= 0xFFFFFF;
    c->cardLevel = Clamp(c->cardLevel, 0, 100);
    c->digitLevel = Clamp(c->digitLevel, 20, 100);
    c->padPct = Clamp(c->padPct, 0, 100);
    c->customWeight = Clamp(c->customWeight, 100, 900);
    c->customItalic = !!c->customItalic;
    if (c->fontIdx > FONT_CUSTOM || (c->fontIdx == FONT_CUSTOM && !c->customFace[0])) c->fontIdx = FONT_ROBOTO;
}

static void SaveConfig(Config *c) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL) != ERROR_SUCCESS) return;
    Item all[] = { LOOK_ITEMS(c), TIMER_ITEMS(c) };
    for (int i = 0; i < COUNT(all); i++)
        RegSetValueExW(k, all[i].name, 0, REG_DWORD, (const BYTE *)all[i].val, sizeof(DWORD));
    RegSetValueExW(k, L"CustomFont", 0, REG_SZ, (const BYTE *)c->customFace,
                   (DWORD)((wcslen(c->customFace) + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
}

static void SavePlacement(void) {
    WINDOWPLACEMENT p = { .length = sizeof(p) };
    if (g_full) p = g_place; else GetWindowPlacement(g_wnd, &p);
    RegSetKeyValueW(HKEY_CURRENT_USER, REG_KEY, L"Window", REG_BINARY, &p.rcNormalPosition, sizeof(RECT));
}

/* ---------------------------------------------------------------- fonts */

static int CALLBACK FontFound(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type, LPARAM lp) {
    (void)lf; (void)tm; (void)type;
    *(BOOL *)lp = TRUE;
    return 0;
}

static void LoadFonts(void) {
    static const int ids[] = { IDR_FONT_ROBOTO, IDR_FONT_BARLOW };
    for (int i = 0; i < 2; i++) {
        HRSRC r = FindResourceW(g_inst, MAKEINTRESOURCEW(ids[i]), MAKEINTRESOURCEW(10));
        HGLOBAL h = r ? LoadResource(g_inst, r) : NULL;
        DWORD n = 0;
        if (h) AddFontMemResourceEx(LockResource(h), SizeofResource(g_inst, r), NULL, &n);
    }
    HDC dc = GetDC(NULL);
    for (int i = 0; i < COUNT(HELV_CANDIDATES) && !g_helvFace; i++) {
        LOGFONTW lf = { .lfCharSet = DEFAULT_CHARSET };
        BOOL found = FALSE;
        wcsncpy(lf.lfFaceName, HELV_CANDIDATES[i], LF_FACESIZE - 1);
        EnumFontFamiliesExW(dc, &lf, FontFound, (LPARAM)&found, 0);
        if (found) g_helvFace = HELV_CANDIDATES[i];
    }
    ReleaseDC(NULL, dc);
}

static HFONT DigitFont(int em) {
    BOOL custom = g_cfg.fontIdx == FONT_CUSTOM;
    const wchar_t *face = custom ? g_cfg.customFace
        : g_cfg.fontIdx == FONT_HELVETICA ? (g_helvFace ? g_helvFace : FONT_FACES[FONT_ROBOTO])
        : FONT_FACES[g_cfg.fontIdx];
    return CreateFontW(-em, 0, 0, 0, custom ? (int)g_cfg.customWeight : FW_BOLD, custom ? g_cfg.customItalic : 0,
                       0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, face);
}

static HFONT UiFont(double px, int weight, const wchar_t *face) {
    return CreateFontW(-(int)(px + 0.5), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, face);
}

/* Верх и низ цифр относительно базовой линии и наибольшая ширина пары цифр по контуру. */
static void MeasureInk(HDC dc, int *top, int *bottom, int *width) {
    static const MAT2 id = { {0, 1}, {0, 0}, {0, 0}, {0, 1} };
    ABC abc[10];
    int t = -100000, b = 100000, w = 0;
    for (wchar_t c = L'0'; c <= L'9'; c++) {
        GLYPHMETRICS gm;
        if (GetGlyphOutlineW(dc, c, GGO_METRICS, &gm, 0, NULL, &id) == GDI_ERROR) continue;
        t = max(t, gm.gmptGlyphOrigin.y);
        b = min(b, gm.gmptGlyphOrigin.y - (int)gm.gmBlackBoxY);
    }
    if (GetCharABCWidthsW(dc, L'0', L'9', abc))
        for (int i = 0; i < 10; i++)
            for (int j = 0; j < 10; j++)
                w = max(w, (int)abc[i].abcB + abc[i].abcC + abc[j].abcA + (int)abc[j].abcB);
    if (t <= b) { t = 700; b = 0; }
    if (w < 50) w = 1000;
    *top = t; *bottom = b; *width = w;
}

/* ---------------------------------------------------------------- colors */

/* Все цвета — 0xRRGGBB. Фон выбирает пользователь, остальное подстраивается под него. */
static COLORREF Ref(DWORD c) { return RGB(c >> 16 & 255, c >> 8 & 255, c & 255); }
static DWORD Unref(COLORREF c) { return (DWORD)GetRValue(c) << 16 | GetGValue(c) << 8 | GetBValue(c); }
static ARGB Argb(DWORD c) { return 0xFF000000u | c; }
static DWORD Bg(void) { return g_cfg.color[g_phase != PH_WORK]; }

static BOOL IsLight(DWORD c) {
    double r = (c >> 16 & 255) / 255.0, g = (c >> 8 & 255) / 255.0, b = (c & 255) / 255.0;
    return 0.2126 * pow(r, 2.2) + 0.7152 * pow(g, 2.2) + 0.0722 * pow(b, 2.2) > 0.3;
}

/* Цвет поверх фона: a = 0 — сам фон, 255 — белый (на светлом фоне чёрный). */
static DWORD Ink(int a) {
    DWORD bg = Bg(), out = 0;
    int to = IsLight(bg) ? 0 : 255;
    for (int sh = 0; sh < 24; sh += 8) {
        int v = bg >> sh & 255;
        out |= (DWORD)(v + (to - v) * a / 255) << sh;
    }
    return out;
}

/* Плитка тёмная при любом фоне, чтобы цифры читались; от фона берёт только оттенок. */
static DWORD CardColor(DWORD bg) {
    int base = (int)g_cfg.cardLevel * 80 / 100;
    int lo = min(bg & 255, min(bg >> 8 & 255, bg >> 16 & 255));
    DWORD out = 0;
    for (int sh = 0; sh < 24; sh += 8) out |= (DWORD)min(255, base + ((int)(bg >> sh & 255) - lo) * 3 / 10) << sh;
    return out;
}

static DWORD DigitColor(void) { return g_cfg.digitLevel * 255 / 100 * 0x010101; }
static DWORD MarkColor(void) { return IsLight(Bg()) ? Ink(230) : DigitColor(); } /* полоса и точки */

/* ---------------------------------------------------------------- timer */

static LONGLONG Left(void) {
    if (!g_running) return g_left;
    ULONGLONG now = GetTickCount64();
    return now >= g_deadline ? 0 : (LONGLONG)(g_deadline - now);
}

static void KeepAwake(void) {
    /* пока идёт отсчёт, компьютер не засыпает; на весь экран не гаснет и экран */
    SetThreadExecutionState(ES_CONTINUOUS | (g_running ? ES_SYSTEM_REQUIRED | (g_full ? ES_DISPLAY_REQUIRED : 0) : 0));
}

static void SetPhase(int phase, BOOL run) {
    g_phase = phase;
    g_len = g_left = (LONGLONG)g_cfg.minutes[phase] * (g_fast ? 1000 : 60000);
    g_deadline = GetTickCount64() + g_len;
    g_running = run;
    KeepAwake();
}

static void ToggleRun(void) {
    if (g_running) { g_left = Left(); g_running = FALSE; }
    else { g_deadline = GetTickCount64() + g_left; g_running = TRUE; }
    KeepAwake();
}

static BOOL OnTop(void) {
    return g_cfg.topmost || (g_cfg.restTop && g_phase != PH_WORK && !g_unpinned);
}

/* completed — этап досчитан до конца, иначе пропущен кнопкой «Далее» */
static void NextPhase(BOOL completed) {
    BOOL run = completed ? g_cfg.autoNext != 0 : g_running;
    g_unpinned = FALSE;
    if (g_phase == PH_WORK) {
        if (completed) g_done++;
        SetPhase(g_done >= ROUNDS ? PH_LONG : PH_SHORT, run);
    } else {
        if (g_phase == PH_LONG) g_done = 0;
        SetPhase(PH_WORK, run);
    }
}

/* ---------------------------------------------------------------- sound */

/* Мягкий «колокольчик»: ноты вниз — пора отдыхать, вверх — пора работать. */
static void PlayChime(BOOL toBreak, DWORD volume) {
    enum { RATE = 44100, N = RATE * 5 / 2 };
#pragma pack(push, 1)
    static struct {
        char riff[4]; DWORD size; char wave[8]; DWORD fmtSize; WORD fmt, ch;
        DWORD rate, bps; WORD align, bits; char data[4]; DWORD dataSize; short pcm[N];
    } wav;
#pragma pack(pop)
    static const double DOWN[] = { 1046.5, 784.0, 659.3 }, UP[] = { 659.3, 784.0, 1046.5 };
    PlaySoundW(NULL, NULL, 0); /* буфер больше не должен звучать, прежде чем его менять */
    if (!volume) return;
    memcpy(wav.riff, "RIFF", 4); memcpy(wav.wave, "WAVEfmt ", 8); memcpy(wav.data, "data", 4);
    wav.size = sizeof(wav) - 8; wav.fmtSize = 16; wav.fmt = 1; wav.ch = 1;
    wav.rate = RATE; wav.bps = RATE * 2; wav.align = 2; wav.bits = 16; wav.dataSize = sizeof(wav.pcm);
    const double *f = toBreak ? DOWN : UP;
    double amp = 32767 * 0.45 * pow(volume / 100.0, 1.5);
    for (int i = 0; i < N; i++) {
        double v = 0;
        for (int n = 0; n < 3; n++) {
            double t = i / (double)RATE - n * 0.28;
            if (t < 0) continue;
            double env = min(t / 0.004, 1.0) * exp(-3.2 * t);
            v += env * (sin(2 * M_PI * f[n] * t) + 0.3 * exp(-4 * t) * sin(2 * M_PI * f[n] * 2.76 * t));
        }
        v *= min(1.0, (N - i) / (RATE * 0.1)); /* без щелчка в конце */
        v = v * amp;
        wav.pcm[i] = (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    PlaySoundW((LPCWSTR)&wav, NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

/* ---------------------------------------------------------------- layout */

static void FreeDC(HDC *dc, HBITMAP *bmp, HBITMAP *old) {
    if (*dc) { SelectObject(*dc, *old); DeleteObject(*bmp); DeleteDC(*dc); }
    *dc = NULL;
}

static void MakeDC(HDC ref, int w, int h, HDC *dc, HBITMAP *bmp, HBITMAP *old) {
    *dc = CreateCompatibleDC(ref);
    *bmp = CreateCompatibleBitmap(ref, max(w, 1), max(h, 1));
    *old = SelectObject(*dc, *bmp);
}

static void FreeLayout(void) {
    FreeDC(&g_back, &g_backBmp, &g_backOld);
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 2; j++) FreeDC(&g_cards[i].dc[j], &g_cards[i].bmp[j], &g_cards[i].obmp[j]);
    HFONT *f[] = { &g_fDigits, &g_fText, &g_fBold, &g_fIcon };
    for (int i = 0; i < 4; i++) { if (*f[i]) DeleteObject(*f[i]); *f[i] = NULL; }
}

static void DoLayout(void) {
    RECT rc;
    GetClientRect(g_wnd, &rc);
    if (rc.right < 1 || rc.bottom < 1) return;
    FreeLayout();
    g_cw = rc.right; g_ch = rc.bottom;

    /* подписи и кнопки растут вместе с окном, но не бесконечно */
    double dpi = GetDpiForWindow(g_wnd) / 96.0;
    double u = min(g_cw / 340.0, g_ch / 270.0);
    u = max(min(u, 1.7 * dpi), 0.6 * dpi);
    g_ui = u;
    double topH = 40 * u, botH = 88 * u, side = 18 * u;

    HDC wdc = GetDC(g_wnd), mdc = CreateCompatibleDC(wdc);
    int top, bottom, inkW;
    HFONT f = DigitFont(1000), o = SelectObject(mdc, f);
    MeasureInk(mdc, &top, &bottom, &inkW);
    SelectObject(mdc, o); DeleteObject(f);
    double dh = top - bottom, pad = dh * (0.06 + 0.54 * g_cfg.padPct / 100.0);
    double tW = inkW + 2 * pad, tH = dh + 2 * pad, gap = tW * 0.06;
    double k = min((g_cw - 2 * side) / (2 * tW + gap), (g_ch - topH - botH) / tH);
    if (g_full) k *= 0.86;
    k = max(k, 0.01);
    g_tileW = max((int)(tW * k), 4);
    g_tileH = max((int)(tH * k), 4);
    int gapPx = (int)(gap * k), totalW = 2 * g_tileW + gapPx;
    int x0 = (g_cw - totalW) / 2;
    int y0 = (int)(topH + (g_ch - topH - botH - g_tileH) / 2);

    int e = max((int)(1000 * k * SS + 0.5), 2 * SS);
    g_fDigits = DigitFont(e);
    g_baseY = g_tileH / 2.0f + (float)((top + bottom) * k / 2);

    MakeDC(wdc, g_cw, g_ch, &g_back, &g_backBmp, &g_backOld);
    for (int i = 0; i < 2; i++) {
        Card *c = &g_cards[i];
        c->x = x0 + i * (g_tileW + gapPx); c->y = y0;
        c->cur[0] = 0; c->animating = FALSE;
        for (int j = 0; j < 2; j++) MakeDC(wdc, g_tileW, g_tileH, &c->dc[j], &c->bmp[j], &c->obmp[j]);
    }
    DeleteDC(mdc);
    ReleaseDC(g_wnd, wdc);

    g_fText = UiFont(14 * u, FW_NORMAL, L"Segoe UI");
    g_fBold = UiFont(14 * u, FW_SEMIBOLD, L"Segoe UI");
    g_fIcon = UiFont(14 * u, FW_NORMAL, L"Segoe MDL2 Assets");

    int ic = (int)(28 * u), m = (int)(6 * u);
    for (int i = 0; i < 3; i++) {
        int x = g_cw - m - (3 - i) * ic;
        SetRect(&g_btn[BT_PIN + i], x, m, x + ic, m + ic);
    }
    SetRect(&g_rcLabel, 0, m, g_cw, m + ic);

    int by = y0 + g_tileH + (int)(12 * u), bh = max((int)(3 * u + 0.5), 2);
    SetRect(&g_rcBar, x0, by, x0 + totalW, by + bh);
    g_dotsY = by + bh + (int)(14 * u);

    int hBtn = (int)(32 * u), yB = g_ch - (int)(12 * u) - hBtn;
    int wS = (int)(112 * u), wI = (int)(40 * u), g = (int)(8 * u);
    int xb = (g_cw - wS - 2 * wI - 2 * g) / 2;
    SetRect(&g_btn[BT_RESET], xb, yB, xb + wI, yB + hBtn);
    SetRect(&g_btn[BT_START], xb + wI + g, yB, xb + wI + g + wS, yB + hBtn);
    SetRect(&g_btn[BT_NEXT], xb + wI + 2 * g + wS, yB, xb + 2 * wI + 2 * g + wS, yB + hBtn);
}

/* ---------------------------------------------------------------- drawing */

static GpGraphics *Gfx(HDC dc) {
    GpGraphics *g = NULL;
    if (GdipCreateFromHDC(dc, &g) != Ok) return NULL;
    if (GdipSetSmoothingMode(g, SmoothingModeAntiAlias8x8) != Ok) GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
    GdipSetPixelOffsetMode(g, PixelOffsetModeHalf);
    return g;
}

static void FillRound(GpGraphics *g, float x, float y, float w, float h, float r, DWORD color) {
    GpPath *p; GpSolidFill *b;
    float d = 2 * min(r, min(w, h) / 2);
    if (d <= 0) return;
    GdipCreatePath(FillModeAlternate, &p);
    GdipAddPathArc(p, x, y, d, d, 180, 90);
    GdipAddPathArc(p, x + w - d, y, d, d, 270, 90);
    GdipAddPathArc(p, x + w - d, y + h - d, d, d, 0, 90);
    GdipAddPathArc(p, x, y + h - d, d, d, 90, 90);
    GdipClosePathFigure(p);
    GdipCreateSolidFill(Argb(color), &b);
    GdipFillPath(g, (GpBrush *)b, p);
    GdipDeleteBrush((GpBrush *)b);
    GdipDeletePath(p);
}

/* Цифры — через контур в SS раз крупнее, затем сглаженная заливка GDI+;
   по горизонтали выравниваются по самому контуру. */
static void FillDigits(GpGraphics *g, HDC dc, const wchar_t *text) {
    HFONT of = SelectObject(dc, g_fDigits);
    SetBkMode(dc, TRANSPARENT);
    SetTextAlign(dc, TA_BASELINE | TA_LEFT);
    BeginPath(dc);
    TextOutW(dc, 0, (int)(g_baseY * SS), text, (int)wcslen(text));
    EndPath(dc);
    SelectObject(dc, of);
    int n = GetPath(dc, NULL, NULL, 0);
    if (n <= 0) { AbortPath(dc); return; }
    POINT *pt = malloc(n * sizeof(POINT));
    BYTE *ty = malloc(n);
    GpPointF *gp = malloc(n * sizeof(GpPointF));
    if (pt && ty && gp && (n = GetPath(dc, pt, ty, n)) > 0) {
        float mn = 1e9f, mx = -1e9f;
        for (int i = 0; i < n; i++) {
            gp[i].X = pt[i].x / (float)SS; gp[i].Y = pt[i].y / (float)SS;
            mn = min(mn, gp[i].X); mx = max(mx, gp[i].X);
            BYTE t = ty[i] & ~PT_CLOSEFIGURE;
            BYTE r = t == PT_MOVETO ? PathPointTypeStart : t == PT_BEZIERTO ? PathPointTypeBezier : PathPointTypeLine;
            ty[i] = r | (ty[i] & PT_CLOSEFIGURE ? PathPointTypeCloseSubpath : 0);
        }
        for (int i = 0; i < n; i++) gp[i].X += g_tileW / 2.0f - (mn + mx) / 2;
        GpPath *p = NULL; GpSolidFill *b = NULL;
        if (GdipCreatePath2(gp, ty, n, FillModeWinding, &p) == Ok) {
            GdipCreateSolidFill(Argb(DigitColor()), &b);
            GdipFillPath(g, (GpBrush *)b, p);
            GdipDeleteBrush((GpBrush *)b);
            GdipDeletePath(p);
        }
    }
    free(pt); free(ty); free(gp);
}

static void RenderCard(Card *c) {
    HDC dc = c->dc[c->ci];
    GpGraphics *g = Gfx(dc);
    if (!g) return;
    GdipGraphicsClear(g, Argb(Bg()));
    if (CardColor(Bg()) != Bg()) FillRound(g, 0, 0, (float)g_tileW, (float)g_tileH, g_tileW / 16.0f, CardColor(Bg()));
    FillDigits(g, dc, c->cur);
    GdipDeleteGraphics(g);
}

static void FillColor(HDC dc, const RECT *r, DWORD color) {
    SetDCBrushColor(dc, Ref(color));
    FillRect(dc, r, GetStockObject(DC_BRUSH));
}

static void DrawCard(HDC dc, Card *c) {
    int x = c->x, y = c->y, W = g_tileW, H = g_tileH, half = H / 2;
    HDC nw = c->dc[c->ci], od = c->dc[c->ci ^ 1];
    double t = c->animating ? (GetTickCount64() - c->animStart) / (double)ANIM_MS : 1;
    if (t >= 1) {
        c->animating = FALSE;
        BitBlt(dc, x, y, W, H, nw, 0, 0, SRCCOPY);
    } else {
        /* сверху уже новое число, снизу ещё старое, между ними падает пластинка */
        BitBlt(dc, x, y, W, half, nw, 0, 0, SRCCOPY);
        BitBlt(dc, x, y + half, W, H - half, od, 0, half, SRCCOPY);
        double a = cos(M_PI * t * t * (3 - 2 * t));
        int fh = (int)(half * fabs(a));
        if (fh > 0 && a > 0) StretchBlt(dc, x, y + half - fh, W, fh, od, 0, 0, W, half, SRCCOPY);
        else if (fh > 0) StretchBlt(dc, x, y + half, W, fh, nw, 0, half, W, H - half, SRCCOPY);
    }
    int th = max(H / 110, 1);
    RECT r = { x, y + half - th / 2, x + W, y + half - th / 2 + th };
    FillColor(dc, &r, Bg());
}

static int BarPx(void) {
    double f = g_len > 0 ? 1.0 - (double)Left() / g_len : 0;
    return (int)((g_rcBar.right - g_rcBar.left) * f * 4); /* в четвертях пикселя */
}

static void Text(HDC dc, HFONT f, const wchar_t *s, RECT r, DWORD color, UINT align) {
    HFONT o = SelectObject(dc, f);
    SetTextColor(dc, Ref(color));
    DrawTextW(dc, s, -1, &r, align | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, o);
}

static void DrawButtons(HDC dc, GpGraphics *g) {
    const wchar_t *icon[BT_COUNT] = { L"\xE72C", g_running ? L"\xE769" : L"\xE768", L"\xE893",
        OnTop() ? L"\xE77A" : L"\xE718", g_full ? L"\xE73F" : L"\xE740", L"\xE713" };
    for (int i = 0; i < BT_COUNT; i++) {
        RECT r = g_btn[i];
        BOOL hot = i == g_hot, down = hot && i == g_down;
        BOOL on = i == BT_PIN && OnTop();
        int back = i == BT_START ? (down ? 190 : hot ? 255 : 230)
                 : down ? 62 : hot ? 48 : i < BT_PIN ? 30 : on ? 34 : 0;
        if (back)
            FillRound(g, (float)r.left, (float)r.top, (float)(r.right - r.left), (float)(r.bottom - r.top),
                      (float)(6 * g_ui), Ink(back));
    }
    GdipFlush(g, FlushIntentionSync);
    SetTextAlign(dc, TA_LEFT);
    SetBkMode(dc, TRANSPARENT);
    for (int i = 0; i < BT_COUNT; i++)
        if (i != BT_START) Text(dc, g_fIcon, icon[i], g_btn[i], Ink(i == g_hot ? 255 : 200), DT_CENTER);

    const wchar_t *cap = g_running ? L"Пауза" : g_left < g_len ? L"Дальше" : L"Старт";
    SIZE sz;
    HFONT o = SelectObject(dc, g_fBold);
    GetTextExtentPoint32W(dc, cap, (int)wcslen(cap), &sz);
    SelectObject(dc, o);
    RECT r = g_btn[BT_START];
    DWORD capColor = IsLight(Bg()) ? 0xFFFFFF : 0;
    int ic = (int)(22 * g_ui);
    r.left += (r.right - r.left - ic - sz.cx) / 2;
    Text(dc, g_fIcon, icon[BT_START], r, capColor, DT_LEFT);
    r.left += ic;
    Text(dc, g_fBold, cap, r, capColor, DT_LEFT);
}

static void Paint(void) {
    PAINTSTRUCT ps;
    HDC wdc = BeginPaint(g_wnd, &ps), dc = g_back;
    if (!dc) { EndPaint(g_wnd, &ps); return; }
    RECT all = { 0, 0, g_cw, g_ch };
    FillColor(dc, &all, Bg());
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, NULL);
    for (int i = 0; i < 2; i++) DrawCard(dc, &g_cards[i]);

    GpGraphics *g = Gfx(dc);
    if (g) {
        float x = (float)g_rcBar.left, y = (float)g_rcBar.top;
        float w = (float)(g_rcBar.right - g_rcBar.left), h = (float)(g_rcBar.bottom - g_rcBar.top);
        g_barDrawn = BarPx();
        FillRound(g, x, y, w, h, h / 2, Ink(38));
        if (g_barDrawn / 4.0f >= h) FillRound(g, x, y, g_barDrawn / 4.0f, h, h / 2, MarkColor());
        float d = (float)(8 * g_ui), step = d * 2;
        float dx = g_cw / 2.0f - (step * (ROUNDS - 1) + d) / 2;
        for (int i = 0; i < ROUNDS; i++)
            FillRound(g, dx + i * step, g_dotsY - d / 2, d, d, d, i < g_done ? MarkColor() : Ink(50));
        if (!g_uiHidden) DrawButtons(dc, g);
        GdipDeleteGraphics(g);
    }
    SetTextAlign(dc, TA_LEFT);
    SetBkMode(dc, TRANSPARENT);
    Text(dc, g_fText, PHASE_NAMES[g_phase], g_rcLabel, Ink(205), DT_CENTER);
    BitBlt(wdc, 0, 0, g_cw, g_ch, dc, 0, 0, SRCCOPY);
    EndPaint(g_wnd, &ps);
}

/* Приводит плитки, заголовок и полосу к текущему времени. */
static void Refresh(BOOL force) {
    int sec = (int)((Left() + 999) / 1000);
    wchar_t txt[2][4], title[64], old[64];
    swprintf(txt[0], 4, L"%02d", min(sec / 60, 99));
    swprintf(txt[1], 4, L"%02d", sec % 60);
    swprintf(title, 64, L"%ls:%ls %ls%ls", txt[0], txt[1], PHASE_NAMES[g_phase],
             g_running ? L"" : g_left < g_len ? L" (пауза)" : L" (не начат)");
    GetWindowTextW(g_wnd, old, 64);
    if (wcscmp(old, title)) SetWindowTextW(g_wnd, title);
    if (!g_back || IsIconic(g_wnd)) return;

    BOOL dirty = force, anim = FALSE;
    for (int i = 0; i < 2; i++) {
        Card *c = &g_cards[i];
        if (wcscmp(c->cur, txt[i])) {
            if (c->cur[0]) { c->ci ^= 1; c->animStart = GetTickCount64(); c->animating = TRUE; }
            wcscpy(c->cur, txt[i]);
            RenderCard(c);
            dirty = TRUE;
        }
        anim |= c->animating;
    }
    if (dirty || anim || BarPx() != g_barDrawn) InvalidateRect(g_wnd, NULL, FALSE);
}

static void Relayout(void) { DoLayout(); Refresh(TRUE); }

/* ---------------------------------------------------------------- window look */

static void ApplyChrome(void) {
    BOOL dark = !IsLight(Bg());
    COLORREF bg = Ref(Bg()), text = Ref(Ink(200));
    DwmSetWindowAttribute(g_wnd, 20 /* тёмный заголовок */, &dark, sizeof(dark));
    DwmSetWindowAttribute(g_wnd, 35 /* цвет заголовка, Windows 11 */, &bg, sizeof(bg));
    DwmSetWindowAttribute(g_wnd, 36 /* цвет текста заголовка */, &text, sizeof(text));
}

static void SetZ(HWND after) {
    SetWindowPos(g_wnd, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

static void ApplyTopmost(void) { SetZ(OnTop() ? HWND_TOPMOST : HWND_NOTOPMOST); }

/* Выходит вперёд, но не забирает клавиатуру: человек может в этот момент печатать.
   Если окно не закреплено, его потом закроет любое другое, на которое щёлкнут. */
static void PopUp(void) {
    if (IsIconic(g_wnd)) ShowWindow(g_wnd, SW_SHOWNOACTIVATE);
    SetZ(HWND_TOPMOST);
    ApplyTopmost();
}

/* После смены этапа: новый цвет, закрепление, новое время. */
static void ShowPhase(void) {
    ApplyChrome();
    ApplyTopmost();
    for (int i = 0; i < 2 && g_back; i++) if (g_cards[i].cur[0]) RenderCard(&g_cards[i]);
    Refresh(TRUE);
}

static void OnTimer(void) {
    if (g_running && Left() == 0) {
        PlayChime(g_phase == PH_WORK, g_cfg.volume);
        NextPhase(TRUE);
        ShowPhase();
        if (g_cfg.popup) PopUp();
        if (GetForegroundWindow() != g_wnd) {
            FLASHWINFO f = { sizeof(f), g_wnd, FLASHW_ALL | FLASHW_TIMERNOFG, 0, 0 };
            FlashWindowEx(&f);
        }
    } else Refresh(FALSE);
    if (g_full && !g_uiHidden && !g_inDialog && GetTickCount64() - g_lastMouse > HIDE_UI_MS) {
        g_uiHidden = TRUE;
        g_hot = g_down = BT_NONE;
        SetCursor(NULL);
        InvalidateRect(g_wnd, NULL, FALSE);
    }
}

static void ToggleFull(void) {
    LONG_PTR st = GetWindowLongPtrW(g_wnd, GWL_STYLE);
    if (!g_full) {
        MONITORINFO mi = { .cbSize = sizeof(mi) };
        GetWindowPlacement(g_wnd, &g_place);
        GetMonitorInfoW(MonitorFromWindow(g_wnd, MONITOR_DEFAULTTONEAREST), &mi);
        g_full = TRUE;
        SetWindowLongPtrW(g_wnd, GWL_STYLE, st & ~WS_OVERLAPPEDWINDOW);
        SetWindowPos(g_wnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        g_full = FALSE;
        SetWindowLongPtrW(g_wnd, GWL_STYLE, st | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(g_wnd, &g_place);
        SetWindowPos(g_wnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
    g_uiHidden = FALSE;
    g_hot = g_down = BT_NONE;
    g_lastMouse = GetTickCount64();
    KeepAwake();
    Relayout();
}

/* ---------------------------------------------------------------- settings */

static const struct { int id, val; DWORD *cfg; int lo; } SLIDERS[] = {
    { IDC_VOLUME, IDC_VOLUMEVAL, &g_cfg.volume, 0 },
    { IDC_CARD, IDC_CARDVAL, &g_cfg.cardLevel, 0 }, { IDC_DIGIT, IDC_DIGITVAL, &g_cfg.digitLevel, 20 },
};
static const int MIN_EDITS[] = { IDC_WORK, IDC_SHORT, IDC_LONG };

static void SliderText(HWND d, int i) {
    wchar_t s[16];
    if (SLIDERS[i].id == IDC_VOLUME && !g_cfg.volume) wcscpy(s, L"нет");
    else swprintf(s, 16, L"%lu%%", *SLIDERS[i].cfg);
    SetDlgItemTextW(d, SLIDERS[i].val, s);
}

/* В списке шрифтов id хранится в данных пункта: Helvetica видна, только если установлена. */
static void FillFonts(HWND d) {
    HWND cb = GetDlgItem(d, IDC_FONT);
    SendMessageW(cb, CB_RESETCONTENT, 0, 0);
    for (DWORD i = 0; i <= FONT_CUSTOM; i++) {
        if (i == FONT_HELVETICA && !g_helvFace && g_cfg.fontIdx != i) continue;
        if (i == FONT_CUSTOM && !g_cfg.customFace[0]) continue;
        LRESULT n = SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)(i == FONT_CUSTOM ? g_cfg.customFace : FONT_NAMES[i]));
        SendMessageW(cb, CB_SETITEMDATA, n, i);
        if (i == g_cfg.fontIdx) SendMessageW(cb, CB_SETCURSEL, n, 0);
    }
}

static void PickFont(HWND d) {
    LOGFONTW lf = { .lfHeight = -32, .lfWeight = (LONG)g_cfg.customWeight, .lfItalic = (BYTE)g_cfg.customItalic,
                    .lfCharSet = DEFAULT_CHARSET };
    wcscpy(lf.lfFaceName, g_cfg.customFace[0] ? g_cfg.customFace : L"Segoe UI");
    CHOOSEFONTW cf = { .lStructSize = sizeof(cf), .hwndOwner = d, .lpLogFont = &lf,
        .Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_SCALABLEONLY | CF_NOVERTFONTS | CF_FORCEFONTEXIST | CF_NOSCRIPTSEL };
    if (!ChooseFontW(&cf) || !lf.lfFaceName[0]) return;
    wcscpy(g_cfg.customFace, lf.lfFaceName);
    g_cfg.customWeight = Clamp((DWORD)lf.lfWeight, 100, 900);
    g_cfg.customItalic = lf.lfItalic ? 1 : 0;
    g_cfg.fontIdx = FONT_CUSTOM;
    FillFonts(d);
    Relayout();
}

static const struct { int button, edit; DWORD def; } COLORS[] = {
    { IDC_WORKCOLOR, IDC_WORKHEX, WORK_COLOR }, { IDC_RESTCOLOR, IDC_RESTHEX, REST_COLOR },
};

/* Код цвета: «#256B4A», «256B4A» или короткий «#2A4». */
static BOOL ParseHex(const wchar_t *s, DWORD *out) {
    DWORD v = 0;
    int n = 0;
    while (*s == L' ') s++;
    if (*s == L'#') s++;
    for (; iswxdigit(*s); s++, n++) {
        if (n == 6) return FALSE;
        v = v << 4 | (DWORD)(*s <= L'9' ? *s - L'0' : (*s | 32) - L'a' + 10);
    }
    while (*s == L' ') s++;
    if (*s || (n != 3 && n != 6)) return FALSE;
    *out = n == 6 ? v : (v >> 8 & 15) * 0x110000 | (v >> 4 & 15) * 0x1100 | (v & 15) * 0x11;
    return TRUE;
}

static void ColorChanged(HWND d, int i) {
    InvalidateRect(GetDlgItem(d, COLORS[i].button), NULL, FALSE);
    ApplyChrome();
    Relayout();
}

static void ShowHex(HWND d, int i) {
    wchar_t s[16];
    swprintf(s, 16, L"#%06lX", g_cfg.color[i]);
    SetDlgItemTextW(d, COLORS[i].edit, s);
}

static void PickColor(HWND d, int i) {
    /* готовые спокойные цвета в ячейках окна выбора */
    static COLORREF own[16] = {
        RGB(0x25,0x6B,0x4A), RGB(0x3B,0x7A,0x57), RGB(0x4E,0x7A,0x3A), RGB(0x1F,0x6F,0x6B),
        RGB(0x24,0x5E,0x86), RGB(0x3D,0x4F,0x8A), RGB(0x5E,0x46,0x85), RGB(0x86,0x45,0x5E),
        RGB(0x14,0x33,0x26), RGB(0x10,0x2A,0x2C), RGB(0x14,0x24,0x38), RGB(0x24,0x1C,0x36),
        RGB(0x35,0x1A,0x1A), RGB(0x33,0x28,0x18), RGB(0x1E,0x1E,0x1E), RGB(0x00,0x00,0x00) };
    CHOOSECOLORW cc = { .lStructSize = sizeof(cc), .hwndOwner = d, .rgbResult = Ref(g_cfg.color[i]),
                        .lpCustColors = own, .Flags = CC_RGBINIT | CC_FULLOPEN };
    if (!ChooseColorW(&cc)) return;
    g_cfg.color[i] = Unref(cc.rgbResult);
    ShowHex(d, i);
    ColorChanged(d, i);
}

/* Кнопка-образец: фон этапа, на нём плитка с цифрами. */
static void DrawSwatch(const DRAWITEMSTRUCT *di, int i) {
    RECT r = di->rcItem, t;
    FrameRect(di->hDC, &r, GetSysColorBrush(COLOR_BTNSHADOW));
    InflateRect(&r, -1, -1);
    FillColor(di->hDC, &r, g_cfg.color[i]);
    int h = r.bottom - r.top, w = h * 3 / 2, m = max(h / 8, 1), x = (r.left + r.right - w) / 2;
    SetRect(&t, x, r.top + m, x + w, r.bottom - m);
    FillColor(di->hDC, &t, CardColor(g_cfg.color[i]));
    wchar_t s[16];
    swprintf(s, 16, L"%02lu", g_cfg.minutes[i ? PH_SHORT : PH_WORK]);
    SetBkMode(di->hDC, TRANSPARENT);
    Text(di->hDC, (HFONT)SendMessageW(di->hwndItem, WM_GETFONT, 0, 0), s, t, DigitColor(), DT_CENTER);
    if (di->itemState & ODS_FOCUS && !(di->itemState & ODS_NOFOCUSRECT)) DrawFocusRect(di->hDC, &r);
}

static INT_PTR CALLBACK SettingsProc(HWND d, UINT msg, WPARAM wp, LPARAM lp) {
    static Config before;
    switch (msg) {
    case WM_INITDIALOG:
        before = g_cfg;
        for (int i = 0; i < 3; i++) {
            SendDlgItemMessageW(d, MIN_EDITS[i] + 1, UDM_SETRANGE32, 1, 99);
            SendDlgItemMessageW(d, MIN_EDITS[i], EM_LIMITTEXT, 2, 0);
            SetDlgItemInt(d, MIN_EDITS[i], g_cfg.minutes[i], FALSE);
        }
        for (int i = 0; i < COUNT(SLIDERS); i++) {
            HWND t = GetDlgItem(d, SLIDERS[i].id);
            SendMessageW(t, TBM_SETRANGE, FALSE, MAKELPARAM(SLIDERS[i].lo, 100));
            SendMessageW(t, TBM_SETTICFREQ, 10, 0);
            SendMessageW(t, TBM_SETPOS, TRUE, *SLIDERS[i].cfg);
            SliderText(d, i);
        }
        CheckDlgButton(d, IDC_AUTONEXT, g_cfg.autoNext);
        CheckDlgButton(d, IDC_TOPMOST, g_cfg.topmost);
        CheckDlgButton(d, IDC_RESTTOP, g_cfg.restTop);
        CheckDlgButton(d, IDC_POPUP, g_cfg.popup);
        EnableWindow(GetDlgItem(d, IDC_RESTTOP), !g_cfg.topmost); /* «всегда» уже включает отдых */
        for (int i = 0; i < 2; i++) {
            SendDlgItemMessageW(d, COLORS[i].edit, EM_LIMITTEXT, 9, 0);
            ShowHex(d, i);
        }
        FillFonts(d);
        return TRUE;
    case WM_DRAWITEM:
        for (int i = 0; i < 2; i++) if ((int)wp == COLORS[i].button) DrawSwatch((const DRAWITEMSTRUCT *)lp, i);
        return TRUE;
    case WM_HSCROLL:
        for (int i = 0; i < COUNT(SLIDERS); i++) {
            if ((HWND)lp != GetDlgItem(d, SLIDERS[i].id)) continue;
            DWORD v = (DWORD)SendMessageW((HWND)lp, TBM_GETPOS, 0, 0);
            if (v == *SLIDERS[i].cfg) break;
            *SLIDERS[i].cfg = v;
            SliderText(d, i);
            if (SLIDERS[i].id == IDC_VOLUME) continue;
            for (int j = 0; j < 2; j++) InvalidateRect(GetDlgItem(d, COLORS[j].button), NULL, FALSE);
            Relayout(); /* сразу видно в окне таймера */
        }
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_SOUNDTEST: PlayChime(TRUE, g_cfg.volume); return TRUE;
        case IDC_FONTPICK: PickFont(d); return TRUE;
        case IDC_WORKCOLOR: PickColor(d, 0); return TRUE;
        case IDC_RESTCOLOR: PickColor(d, 1); return TRUE;
        case IDC_COLORRESET:
            for (int i = 0; i < 2; i++) { g_cfg.color[i] = COLORS[i].def; ShowHex(d, i); ColorChanged(d, i); }
            return TRUE;
        case IDC_WORKHEX: case IDC_RESTHEX: {
            int i = LOWORD(wp) == IDC_RESTHEX;
            wchar_t s[16];
            DWORD v;
            if (HIWORD(wp) == EN_KILLFOCUS) ShowHex(d, i); /* недописанный код заменяется действующим */
            if (HIWORD(wp) != EN_CHANGE) return TRUE;
            GetDlgItemTextW(d, COLORS[i].edit, s, 16);
            if (ParseHex(s, &v) && v != g_cfg.color[i]) { g_cfg.color[i] = v; ColorChanged(d, i); }
            return TRUE;
        }
        case IDC_TOPMOST:
            EnableWindow(GetDlgItem(d, IDC_RESTTOP), IsDlgButtonChecked(d, IDC_TOPMOST) != BST_CHECKED);
            return TRUE;
        case IDC_FONT:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                LRESULT n = SendMessageW((HWND)lp, CB_GETCURSEL, 0, 0);
                if (n >= 0) g_cfg.fontIdx = (DWORD)SendMessageW((HWND)lp, CB_GETITEMDATA, n, 0);
                Relayout();
            }
            return TRUE;
        case IDOK:
            for (int i = 0; i < 3; i++) {
                BOOL ok;
                UINT v = GetDlgItemInt(d, MIN_EDITS[i], &ok, FALSE);
                if (ok && v) g_cfg.minutes[i] = Clamp(v, 1, 99);
            }
            g_cfg.autoNext = IsDlgButtonChecked(d, IDC_AUTONEXT) == BST_CHECKED;
            g_cfg.topmost = IsDlgButtonChecked(d, IDC_TOPMOST) == BST_CHECKED;
            g_cfg.restTop = IsDlgButtonChecked(d, IDC_RESTTOP) == BST_CHECKED;
            g_cfg.popup = IsDlgButtonChecked(d, IDC_POPUP) == BST_CHECKED;
            g_unpinned = FALSE;
            SaveConfig(&g_cfg);
            /* уже начатый этап досчитывает своё время */
            if (!g_running && g_left == g_len) SetPhase(g_phase, FALSE);
            EndDialog(d, IDOK);
            return TRUE;
        case IDCANCEL:
            g_cfg = before;
            EndDialog(d, IDCANCEL);
            return TRUE;
        }
    }
    return FALSE;
}

static void OpenSettings(void) {
    if (g_inDialog) return;
    g_inDialog = TRUE;
    DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_SETTINGS), g_wnd, SettingsProc, 0);
    g_inDialog = FALSE;
    g_lastMouse = GetTickCount64();
    ApplyChrome();
    ApplyTopmost();
    Relayout();
}

/* ---------------------------------------------------------------- input */

static void Do(int b) {
    switch (b) {
    case BT_RESET: SetPhase(g_phase, FALSE); break;
    case BT_START: ToggleRun(); break;
    case BT_NEXT: NextPhase(FALSE); ShowPhase(); break;
    case BT_PIN:
        if (OnTop()) { g_cfg.topmost = FALSE; g_unpinned = TRUE; } else g_cfg.topmost = TRUE;
        ApplyTopmost();
        SaveConfig(&g_cfg);
        break;
    case BT_FULL: ToggleFull(); break;
    case BT_SETTINGS: OpenSettings(); break;
    }
    Refresh(TRUE);
}

static int HitButton(LPARAM lp) {
    POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
    for (int i = 0; i < BT_COUNT && !g_uiHidden; i++) if (PtInRect(&g_btn[i], p)) return i;
    return BT_NONE;
}

static void ShowMenu(POINT p) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, 0, BT_START + 1, g_running ? L"Пауза\tПробел" : L"Старт\tПробел");
    AppendMenuW(m, 0, BT_NEXT + 1, L"Следующий этап\tN");
    AppendMenuW(m, 0, BT_RESET + 1, L"Начать этап заново\tR");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, OnTop() ? MF_CHECKED : 0, BT_PIN + 1, L"Поверх других окон\tT");
    AppendMenuW(m, g_full ? MF_CHECKED : 0, BT_FULL + 1, L"На весь экран\tF11");
    AppendMenuW(m, 0, BT_SETTINGS + 1, L"Настройки…\tS");
    int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, g_wnd, NULL);
    DestroyMenu(m);
    if (c) Do(c - 1);
}

static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        g_wnd = h;
        SetPhase(PH_WORK, FALSE);
        SetTimer(h, 1, 15, NULL);
        return 0;
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) Relayout();
        return 0;
    case WM_DPICHANGED: {
        const RECT *r = (const RECT *)lp;
        SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        Relayout();
        return 0;
    }
    case WM_GETMINMAXINFO: {
        UINT dpi = GetDpiForWindow(h);
        RECT r = { 0, 0, MulDiv(230, dpi, 96), MulDiv(185, dpi, 96) };
        AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
        ((MINMAXINFO *)lp)->ptMinTrackSize = (POINT){ r.right - r.left, r.bottom - r.top };
        return 0;
    }
    case WM_TIMER: OnTimer(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: Paint(); return 0;
    case WM_SETCURSOR:
        if (g_uiHidden && LOWORD(lp) == HTCLIENT) { SetCursor(NULL); return TRUE; }
        break;
    case WM_MOUSEMOVE: {
        POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (p.x != g_lastPt.x || p.y != g_lastPt.y) { /* Windows шлёт и «пустые» движения */
            g_lastPt = p;
            g_lastMouse = GetTickCount64();
            if (g_uiHidden) { g_uiHidden = FALSE; SetCursor(LoadCursorW(NULL, IDC_ARROW)); InvalidateRect(h, NULL, FALSE); }
        }
        int b = HitButton(lp);
        if (b != g_hot) { g_hot = b; InvalidateRect(h, NULL, FALSE); }
        TRACKMOUSEEVENT t = { sizeof(t), TME_LEAVE, h, 0 };
        TrackMouseEvent(&t);
        return 0;
    }
    case WM_MOUSELEAVE:
        if (g_hot != BT_NONE) { g_hot = BT_NONE; InvalidateRect(h, NULL, FALSE); }
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        int b = HitButton(lp);
        if (b != BT_NONE) { g_down = g_hot = b; SetCapture(h); InvalidateRect(h, NULL, FALSE); }
        else if (msg == WM_LBUTTONDBLCLK) Do(BT_FULL);
        else if (!g_full) SendMessageW(h, WM_NCLBUTTONDOWN, HTCAPTION, 0); /* тащить за любое место */
        return 0;
    }
    case WM_LBUTTONUP: {
        int b = g_down;
        if (b == BT_NONE) return 0;
        ReleaseCapture();
        g_down = BT_NONE;
        if (HitButton(lp) == b) Do(b); else InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_CAPTURECHANGED: g_down = BT_NONE; return 0;
    case WM_CONTEXTMENU: {
        POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        RECT cr;
        GetClientRect(h, &cr);
        if (lp == -1) { p = (POINT){ cr.right / 2, cr.bottom / 2 }; ClientToScreen(h, &p); }
        else { POINT c = p; ScreenToClient(h, &c); if (!PtInRect(&cr, c)) break; }
        ShowMenu(p);
        return 0;
    }
    case WM_KEYDOWN:
        if (lp & (1 << 30)) return 0; /* удержание клавиши */
        switch (wp) {
        case VK_SPACE: Do(BT_START); break;
        case 'N': case VK_RIGHT: Do(BT_NEXT); break;
        case 'R': Do(BT_RESET); break;
        case 'T': Do(BT_PIN); break;
        case 'S': Do(BT_SETTINGS); break;
        case VK_F11: Do(BT_FULL); break;
        case VK_ESCAPE: if (g_full) Do(BT_FULL); break;
        }
        return 0;
    case WM_ENDSESSION:
        if (wp) SavePlacement();
        return 0;
    case WM_DESTROY:
        SavePlacement();
        FreeLayout();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

/* Первый запуск — правый нижний угол над панелью задач, дальше — где оставили. */
static void PlaceWindow(void) {
    RECT r, wa;
    DWORD sz = sizeof(r);
    if (RegGetValueW(HKEY_CURRENT_USER, REG_KEY, L"Window", RRF_RT_REG_BINARY, NULL, &r, &sz) == ERROR_SUCCESS
        && sz == sizeof(r) && r.right > r.left && r.bottom > r.top && MonitorFromRect(&r, MONITOR_DEFAULTTONULL)) {
        WINDOWPLACEMENT p = { .length = sizeof(p), .showCmd = SW_SHOWNORMAL, .rcNormalPosition = r };
        SetWindowPlacement(g_wnd, &p);
        return;
    }
    UINT dpi = GetDpiForWindow(g_wnd);
    r = (RECT){ 0, 0, MulDiv(340, dpi, 96), MulDiv(270, dpi, 96) };
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    int w = r.right - r.left, h = r.bottom - r.top, m = MulDiv(12, dpi, 96);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    SetWindowPos(g_wnd, NULL, wa.right - w - m, wa.bottom - h - m, w, h, SWP_NOZORDER);
}

/* --------------------------------------------------------------- установка */

#define REG_UNINST L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\FlipPomodoro"
#define PATH_LEN 1024

static BOOL KnownPath(const KNOWNFOLDERID *id, const wchar_t *tail, wchar_t *out) {
    PWSTR p = NULL;
    BOOL ok = SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, NULL, &p)) &&
              wcslen(p) + wcslen(tail) < PATH_LEN;
    if (ok) { wcscpy(out, p); wcscat(out, tail); }
    CoTaskMemFree(p);
    return ok;
}

static BOOL InstalledDir(wchar_t *out) { return KnownPath(&FOLDERID_UserProgramFiles, L"\\FlipPomodoro", out); }
static BOOL InstalledExe(wchar_t *out) { return KnownPath(&FOLDERID_UserProgramFiles, L"\\FlipPomodoro\\FlipPomodoro.exe", out); }

static BYTE *ReadAll(const wchar_t *path, DWORD *size) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    DWORD n = GetFileSize(f, NULL), got = 0;
    BYTE *b = n && n != INVALID_FILE_SIZE ? HeapAlloc(GetProcessHeap(), 0, n) : NULL;
    if (b && (!ReadFile(f, b, n, &got, NULL) || got != n)) { HeapFree(GetProcessHeap(), 0, b); b = NULL; }
    CloseHandle(f);
    *size = n;
    return b;
}

/* Программа могла только что закрыться и ещё держать файл — несколько попыток. */
static BOOL WriteAll(const wchar_t *path, const BYTE *b, DWORD n) {
    for (int i = 0; i < 20; i++) {
        HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            DWORD put = 0;
            BOOL ok = WriteFile(f, b, n, &put, NULL) && put == n;
            return CloseHandle(f) && ok;
        }
        Sleep(150);
    }
    return FALSE;
}

static BOOL MakeShortcut(const wchar_t *lnk, const wchar_t *exe, const wchar_t *dir) {
    IShellLinkW *sl; IPersistFile *pf;
    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&sl))) return FALSE;
    IShellLinkW_SetPath(sl, exe);
    IShellLinkW_SetWorkingDirectory(sl, dir);
    IShellLinkW_SetIconLocation(sl, exe, 0);
    IShellLinkW_SetDescription(sl, L"Помодоро-таймер");
    HRESULT hr = IShellLinkW_QueryInterface(sl, &IID_IPersistFile, (void **)&pf);
    if (SUCCEEDED(hr)) { hr = IPersistFile_Save(pf, lnk, TRUE); IPersistFile_Release(pf); }
    IShellLinkW_Release(sl);
    if (SUCCEEDED(hr)) SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW, lnk, NULL);
    return SUCCEEDED(hr);
}

static void CloseRunning(void) {
    HWND w = FindWindowW(WND_CLASS, NULL);
    if (!w) return;
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, pid);
    PostMessageW(w, WM_CLOSE, 0, 0);
    if (p) { WaitForSingleObject(p, 5000); CloseHandle(p); }
}

static void SetStr(HKEY k, const wchar_t *name, const wchar_t *v) {
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)v, (DWORD)((wcslen(v) + 1) * sizeof(*v)));
}

/* Копирует себя в папку пользователя, создаёт иконки, запускает установленную копию. */
static BOOL Install(const wchar_t *self, const wchar_t *exe) {
    wchar_t dir[PATH_LEN], lnk[PATH_LEN], cmd[PATH_LEN + 32];
    DWORD n = 0, old = 0;
    if (!InstalledDir(dir)) return FALSE;
    BYTE *b = ReadAll(self, &n);
    if (!b) return FALSE;
    CloseRunning();
    CreateDirectoryW(dir, NULL);
    BYTE *was = ReadAll(exe, &old);
    BOOL ok = (was && old == n && !memcmp(was, b, n)) || WriteAll(exe, b, n);
    if (was) HeapFree(GetProcessHeap(), 0, was);
    HeapFree(GetProcessHeap(), 0, b);
    if (!ok) return FALSE;

    if (KnownPath(&FOLDERID_Programs, L"\\FlipPomodoro.lnk", lnk)) MakeShortcut(lnk, exe, dir);
    BOOL icon = KnownPath(&FOLDERID_Desktop, L"\\FlipPomodoro.lnk", lnk) && MakeShortcut(lnk, exe, dir);

    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_UNINST, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL) == ERROR_SUCCESS) {
        DWORD one = 1;
        SetStr(k, L"DisplayName", APP_NAME);
        SetStr(k, L"DisplayVersion", L"1.2.0");
        SetStr(k, L"Publisher", L"ARTEZ WEB Custom");
        SetStr(k, L"DisplayIcon", exe);
        SetStr(k, L"InstallLocation", dir);
        swprintf(cmd, COUNT(cmd), L"\"%ls\" /uninstall", exe);
        SetStr(k, L"UninstallString", cmd);
        RegSetValueExW(k, L"NoModify", 0, REG_DWORD, (BYTE *)&one, sizeof(one));
        RegSetValueExW(k, L"NoRepair", 0, REG_DWORD, (BYTE *)&one, sizeof(one));
        RegCloseKey(k);
    }
    if (!icon) MessageBoxW(NULL, L"Программа установлена, но иконку на рабочем столе создать не удалось. "
                                 L"FlipPomodoro есть в меню «Пуск».", APP_NAME, MB_ICONWARNING);

    STARTUPINFOW si = { .cb = sizeof(si) }; PROCESS_INFORMATION pi;
    swprintf(cmd, COUNT(cmd), L"\"%ls\"", exe);
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, dir, &si, &pi)) return FALSE;
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return TRUE;
}

static int Uninstall(BOOL quiet) {
    wchar_t exe[PATH_LEN], dir[PATH_LEN], p[PATH_LEN], cmd[3 * PATH_LEN];
    if (!InstalledExe(exe) || !InstalledDir(dir)) return 1;
    if (!quiet && MessageBoxW(NULL, L"Удалить FlipPomodoro вместе с настройками?", APP_NAME,
                              MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
    CloseRunning();
    if (KnownPath(&FOLDERID_Programs, L"\\FlipPomodoro.lnk", p)) DeleteFileW(p);
    if (KnownPath(&FOLDERID_Desktop, L"\\FlipPomodoro.lnk", p)) {
        DeleteFileW(p);
        SHChangeNotify(SHCNE_DELETE, SHCNF_PATHW, p, NULL);
    }
    RegDeleteTreeW(HKEY_CURRENT_USER, REG_KEY);
    RegDeleteTreeW(HKEY_CURRENT_USER, REG_UNINST);

    /* сам себя запущенный файл удалить не может: это сделает cmd через пару секунд */
    wchar_t sys[MAX_PATH], shell[MAX_PATH + 16];
    GetSystemDirectoryW(sys, MAX_PATH);
    swprintf(shell, COUNT(shell), L"%ls\\cmd.exe", sys);
    swprintf(cmd, COUNT(cmd), L"cmd.exe /d /c \"ping -n 3 127.0.0.1 >nul & del /q \"%ls\" & rmdir \"%ls\"\"", exe, dir);
    STARTUPINFOW si = { .cb = sizeof(si) }; PROCESS_INFORMATION pi;
    if (CreateProcessW(shell, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, sys, &si, &pi)) {
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    return 0;
}

/* TRUE — эта копия своё дело сделала и должна выйти. */
static BOOL OfferInstall(void) {
    wchar_t self[PATH_LEN], exe[PATH_LEN];
    DWORD n = GetModuleFileNameW(NULL, self, PATH_LEN);
    if (!n || n >= PATH_LEN || !InstalledExe(exe) || !_wcsicmp(self, exe)) return FALSE;

    if (GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES) {
        enum { B_INSTALL = 101, B_RUN = 102 };
        TASKDIALOG_BUTTON bt[] = { { B_INSTALL, L"Установить" }, { B_RUN, L"Запустить без установки" } };
        TASKDIALOGCONFIG tc = { .cbSize = sizeof(tc), .hInstance = g_inst,
            .dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT,
            .pszWindowTitle = APP_NAME, .pszMainIcon = MAKEINTRESOURCEW(IDI_APP),
            .pszMainInstruction = L"Установить FlipPomodoro?",
            .pszContent = L"На рабочем столе и в меню «Пуск» появится иконка. Дальше запускайте таймер с неё.\n"
                          L"Скачанный файл после этого можно удалить.",
            .cButtons = COUNT(bt), .pButtons = bt, .nDefaultButton = B_INSTALL };
        int b = 0;
        if (FAILED(TaskDialogIndirect(&tc, &b, NULL, NULL))) return FALSE;
        if (b == B_RUN) return FALSE;
        if (b != B_INSTALL) return TRUE;
    }
    if (Install(self, exe)) return TRUE;
    MessageBoxW(NULL, L"Установить не получилось. Таймер запустится без установки.", APP_NAME, MB_ICONWARNING);
    return FALSE;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmd, int show) {
    (void)prev;
    g_inst = inst;
    g_fast = wcsstr(cmd, L"/fast") != NULL;

    HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (wcsstr(cmd, L"/uninstall")) return Uninstall(wcsstr(cmd, L"/quiet") != NULL);
    if (!wcsstr(cmd, L"/portable") && OfferInstall()) return 0;

    CreateMutexW(NULL, FALSE, L"FlipPomodoro.Single");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND w = FindWindowW(WND_CLASS, NULL);
        if (w) { if (IsIconic(w)) ShowWindow(w, SW_RESTORE); SetForegroundWindow(w); }
        return 0;
    }

    GdiplusStartupInput gi = { .GdiplusVersion = 1 };
    ULONG_PTR tok;
    if (GdiplusStartup(&tok, &gi, NULL) != Ok) return 1;
    INITCOMMONCONTROLSEX ic = { sizeof(ic), ICC_BAR_CLASSES | ICC_UPDOWN_CLASS | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&ic);
    LoadFonts();
    LoadConfig(&g_cfg);

    WNDCLASSEXW wc = { .cbSize = sizeof(wc), .style = CS_DBLCLKS, .lpfnWndProc = WndProc, .hInstance = inst,
        .hCursor = LoadCursorW(NULL, IDC_ARROW), .lpszClassName = WND_CLASS,
        .hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_APP)),
        .hIconSm = LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
                              GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0) };
    RegisterClassExW(&wc);
    if (!CreateWindowExW(0, WND_CLASS, APP_NAME, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 340, 300,
                         NULL, NULL, inst, NULL)) return 1;
    ApplyChrome();
    PlaceWindow();
    ApplyTopmost();
    ShowWindow(g_wnd, show);

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    PlaySoundW(NULL, NULL, 0);
    GdiplusShutdown(tok);
    if (SUCCEEDED(com)) CoUninitialize();
    return 0;
}
