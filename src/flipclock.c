/*
 * FlipClock.scr — скринсейвер «перекидные часы» для Windows 10/11.
 * Разработчик: ARTEZ WEB Custom, © 2026.
 * Чистый Win32 API + GDI, без зависимостей и без интернета.
 *
 * Аргументы (стандарт Windows для .scr):
 *   /s            — запуск заставки на весь экран (на всех мониторах)
 *   /p <hwnd>     — маленькое превью в окне «Параметры заставки»
 *   /c[:hwnd]     — окно настроек
 *   (без аргументов) — окно настроек
 *
 * Настройки хранятся в HKCU\Software\FlipClockScreensaver.
 */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define _WIN32_WINNT 0x0A00
#define WINVER 0x0A00
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <commdlg.h>
#include <gdiplus.h>
#include <math.h>
#include <stdio.h>
#include <wchar.h>
#include "resource.h"

#define REG_KEY L"Software\\FlipClockScreensaver"
#define WND_CLASS L"FlipClockSaverWnd"
#define ANIM_MS 600
#define MAX_CARDS 3
enum { SEC_NONE = 0, SEC_TILE = 1, SEC_CORNER = 2, SEC_BAR = 3 };
#define SS 4 /* масштаб, в котором строятся контуры цифр */

/* Список шрифтов. Roboto Condensed и Barlow Condensed (лицензия OFL) встроены
   в .scr и работают без установки. Helvetica Neue LT Std 77 Bold Condensed —
   коммерческий шрифт: используется, только если он установлен в Windows. */
#define FONT_HELVETICA 0
#define FONT_ROBOTO    1
static const wchar_t *FONT_NAMES[] = {
    L"Helvetica Neue LT Std 77 Bold Condensed",
    L"Roboto Condensed Bold",
    L"Barlow Condensed Bold",
    L"Segoe UI Bold",
    L"Arial Bold",
};
static const wchar_t *FONT_FACES[] = {
    NULL, /* ищется среди установленных, см. HELV_CANDIDATES */
    L"FlipClock Roboto Condensed",
    L"FlipClock Barlow Condensed",
    L"Segoe UI",
    L"Arial",
};
static const wchar_t *HELV_CANDIDATES[] = {
    L"HelveticaNeueLT Std Cond", L"Helvetica Neue LT Std Cond",
    L"HelveticaNeueLT Std Bold Cond", L"Helvetica Neue LT Std 77 Bold Condensed",
    L"HelveticaNeue LT 77 BoldCn", L"Helvetica Neue Condensed Bold",
    L"Helvetica Neue Condensed", L"HelveticaNeue-CondensedBold",
};
static const wchar_t *g_helvFace; /* найденное имя или NULL */
#define FONT_COUNT (int)(sizeof(FONT_NAMES) / sizeof(FONT_NAMES[0]))
#define FONT_CUSTOM FONT_COUNT /* последний пункт списка — «Свой шрифт» */

typedef struct {
    DWORD use24h;     /* 1 = 24 часа, 0 = 12 часов с AM/PM */
    DWORD secStyle;   /* секунды: 0 нет, 1 маленькая плитка, 2 в углу плитки минут, 3 полоса */
    DWORD bgLevel;    /* 0..100 — яркость фона (0 = чисто чёрный) */
    DWORD cardLevel;  /* 0..100 — яркость плиток (0 = чисто чёрные) */
    DWORD sizePct;    /* 30..100 — ширина часов в % от ширины экрана */
    DWORD fontIdx;    /* индекс в FONT_NAMES или FONT_CUSTOM */
    wchar_t customFace[LF_FACESIZE]; /* свой шрифт, выбранный из установленных */
    DWORD customWeight;              /* его насыщенность (400 обычный, 700 жирный…) */
    DWORD customItalic;
    DWORD padPct;     /* 0..100 — поля плитки вокруг цифр, % от высоты цифр */
    DWORD digitLevel; /* 20..100 — яркость цифр */
} Config;

static Config g_cfg = { 1, 0, 0, 30, 80, FONT_ROBOTO, L"", FW_BOLD, 0, 30, 94 };

enum { MODE_SAVER, MODE_PREVIEW, MODE_CONFIG_PREVIEW };

typedef struct {
    wchar_t cur[8];   /* большие цифры */
    wchar_t sub[4];   /* мелкая подпись в правом нижнем углу (секунды, стиль B) */
    DWORD animStart;
    BOOL animating;
    /* положение и размер плитки, её шрифт */
    int x, y, w, h;
    HFONT font;       /* создан в SS раз крупнее */
    float baseY;
    /* два готовых (уже отрисованных) изображения плитки: текущее и предыдущее */
    HDC dc[2]; HBITMAP bmp[2], obmp[2];
    int ci;
} Card;

typedef struct {
    int mode;
    POINT mouseStart;
    BOOL mouseInit;
    /* раскладка */
    int cw, ch;
    int nCards;
    HFONT fSmall;     /* AM/PM и секунды в углу (в SS раз крупнее) */
    RECT bar;         /* полоса секунд (стиль C) */
    int barFill;      /* последняя нарисованная ширина заполнения */
    /* буферы */
    HDC backDC;  HBITMAP backBmp, backOld;
    Card cards[MAX_CARDS];
    wchar_t ampm[4];
    Config layoutCfg;
} State;

static HINSTANCE g_hInst;
static int g_openWindows;

/* ---------------------------------------------------------------- config */

static DWORD clampDW(DWORD v, DWORD lo, DWORD hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void LoadConfig(Config *c) {
    HKEY k;
    *c = (Config){ 1, 0, 0, 30, 80, FONT_ROBOTO, L"", FW_BOLD, 0, 30, 94 };
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, KEY_READ, &k) != ERROR_SUCCESS) return;
    struct { const wchar_t *name; DWORD *dst; } items[] = {
        { L"Use24h", &c->use24h }, { L"SecondsStyle", &c->secStyle },
        { L"Background", &c->bgLevel }, { L"SizePercent", &c->sizePct },
        { L"FontId", &c->fontIdx }, { L"TileBrightness", &c->cardLevel },
        { L"TilePadding", &c->padPct }, { L"DigitBrightness", &c->digitLevel },
    };
    for (int i = 0; i < 8; i++) {
        DWORD v, sz = sizeof(v), type;
        if (RegQueryValueExW(k, items[i].name, NULL, &type, (BYTE *)&v, &sz) == ERROR_SUCCESS && type == REG_DWORD)
            *items[i].dst = v;
    }
    c->use24h = c->use24h ? 1 : 0;
    if (c->secStyle > SEC_BAR) c->secStyle = SEC_NONE;
    c->bgLevel = clampDW(c->bgLevel, 0, 100);
    c->cardLevel = clampDW(c->cardLevel, 0, 100);
    c->padPct = clampDW(c->padPct, 0, 100);
    c->digitLevel = clampDW(c->digitLevel, 20, 100);
    c->sizePct = clampDW(c->sizePct, 30, 100);
    {
        DWORD sz = sizeof(c->customFace), type;
        c->customFace[0] = 0;
        if (RegQueryValueExW(k, L"CustomFont", NULL, &type, (BYTE *)c->customFace, &sz) != ERROR_SUCCESS || type != REG_SZ)
            c->customFace[0] = 0;
        c->customFace[LF_FACESIZE - 1] = 0;
        DWORD v; sz = sizeof(v);
        c->customWeight = FW_BOLD;
        if (RegQueryValueExW(k, L"CustomWeight", NULL, &type, (BYTE *)&v, &sz) == ERROR_SUCCESS && type == REG_DWORD)
            c->customWeight = clampDW(v, 100, 900);
        sz = sizeof(v);
        c->customItalic = 0;
        if (RegQueryValueExW(k, L"CustomItalic", NULL, &type, (BYTE *)&v, &sz) == ERROR_SUCCESS && type == REG_DWORD)
            c->customItalic = v ? 1 : 0;
    }
    if (c->fontIdx > (DWORD)FONT_CUSTOM || (c->fontIdx == (DWORD)FONT_CUSTOM && !c->customFace[0]))
        c->fontIdx = FONT_ROBOTO;
    RegCloseKey(k);
}

static void SaveConfig(const Config *c) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL) != ERROR_SUCCESS) return;
    RegSetValueExW(k, L"Use24h", 0, REG_DWORD, (const BYTE *)&c->use24h, sizeof(DWORD));
    RegSetValueExW(k, L"SecondsStyle", 0, REG_DWORD, (const BYTE *)&c->secStyle, sizeof(DWORD));
    RegSetValueExW(k, L"Background", 0, REG_DWORD, (const BYTE *)&c->bgLevel, sizeof(DWORD));
    RegSetValueExW(k, L"SizePercent", 0, REG_DWORD, (const BYTE *)&c->sizePct, sizeof(DWORD));
    RegSetValueExW(k, L"TileBrightness", 0, REG_DWORD, (const BYTE *)&c->cardLevel, sizeof(DWORD));
    RegSetValueExW(k, L"TilePadding", 0, REG_DWORD, (const BYTE *)&c->padPct, sizeof(DWORD));
    RegSetValueExW(k, L"DigitBrightness", 0, REG_DWORD, (const BYTE *)&c->digitLevel, sizeof(DWORD));
    RegSetValueExW(k, L"FontId", 0, REG_DWORD, (const BYTE *)&c->fontIdx, sizeof(DWORD));
    RegSetValueExW(k, L"CustomFont", 0, REG_SZ, (const BYTE *)c->customFace, (DWORD)((wcslen(c->customFace) + 1) * sizeof(wchar_t)));
    RegSetValueExW(k, L"CustomWeight", 0, REG_DWORD, (const BYTE *)&c->customWeight, sizeof(DWORD));
    RegSetValueExW(k, L"CustomItalic", 0, REG_DWORD, (const BYTE *)&c->customItalic, sizeof(DWORD));
    RegCloseKey(k);
}

/* ---------------------------------------------------------------- fonts */

static int CALLBACK FontFound(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type, LPARAM lp) {
    (void)lf; (void)tm; (void)type;
    *(BOOL *)lp = TRUE;
    return 0;
}

static BOOL FontInstalled(const wchar_t *face) {
    LOGFONTW lf = { 0 };
    lf.lfCharSet = DEFAULT_CHARSET;
    wcsncpy(lf.lfFaceName, face, LF_FACESIZE - 1);
    BOOL found = FALSE;
    HDC dc = GetDC(NULL);
    EnumFontFamiliesExW(dc, &lf, FontFound, (LPARAM)&found, 0);
    ReleaseDC(NULL, dc);
    return found;
}

static void LoadFonts(void) {
    /* встроенные шрифты — только для этого процесса, в систему не ставятся */
    static const int ids[] = { IDR_FONT_ROBOTO, IDR_FONT_BARLOW };
    for (int i = 0; i < 2; i++) {
        HRSRC r = FindResourceW(g_hInst, MAKEINTRESOURCEW(ids[i]), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
        if (!r) continue;
        HGLOBAL h = LoadResource(g_hInst, r);
        DWORD n = 0;
        if (h) AddFontMemResourceEx(LockResource(h), SizeofResource(g_hInst, r), NULL, &n);
    }
    for (size_t i = 0; i < sizeof(HELV_CANDIDATES) / sizeof(HELV_CANDIDATES[0]); i++)
        if (FontInstalled(HELV_CANDIDATES[i])) { g_helvFace = HELV_CANDIDATES[i]; break; }
}

static const wchar_t *ResolveFace(DWORD idx) {
    if (idx == FONT_HELVETICA) return g_helvFace ? g_helvFace : FONT_FACES[FONT_ROBOTO];
    if (idx == (DWORD)FONT_CUSTOM && g_cfg.customFace[0]) return g_cfg.customFace;
    if (idx >= (DWORD)FONT_COUNT) idx = FONT_ROBOTO;
    return FONT_FACES[idx];
}

static COLORREF BgColor(const Config *c) { int g = (int)c->bgLevel * 64 / 100; return RGB(g, g, g); }
static COLORREF CardColor(const Config *c) { int g = (int)c->cardLevel * 80 / 100; return RGB(g, g, g); }
static COLORREF DigitColor(const Config *c) { int g = (int)c->digitLevel * 255 / 100; return RGB(g, g, g); }
static ARGB ToARGB(COLORREF c) { return 0xFF000000u | ((ARGB)GetRValue(c) << 16) | ((ARGB)GetGValue(c) << 8) | GetBValue(c); }

/* ---------------------------------------------------------------- layout */

static void FreeDC(HDC *dc, HBITMAP *bmp, HBITMAP *old) {
    if (*dc) { SelectObject(*dc, *old); DeleteObject(*bmp); DeleteDC(*dc); }
    *dc = NULL; *bmp = NULL; *old = NULL;
}

static void MakeDC(HDC ref, int w, int h, HDC *dc, HBITMAP *bmp, HBITMAP *old) {
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    *dc = CreateCompatibleDC(ref);
    *bmp = CreateCompatibleBitmap(ref, w, h);
    *old = (HBITMAP)SelectObject(*dc, *bmp);
}

static void FreeLayout(State *s) {
    FreeDC(&s->backDC, &s->backBmp, &s->backOld);
    for (int i = 0; i < MAX_CARDS; i++) {
        for (int j = 0; j < 2; j++)
            FreeDC(&s->cards[i].dc[j], &s->cards[i].bmp[j], &s->cards[i].obmp[j]);
        if (s->cards[i].font) DeleteObject(s->cards[i].font);
        s->cards[i].font = NULL;
    }
    if (s->fSmall) DeleteObject(s->fSmall);
    s->fSmall = NULL;
}

static HFONT MakeFont(int em, const wchar_t *face) {
    BOOL custom = g_cfg.fontIdx == (DWORD)FONT_CUSTOM && g_cfg.customFace[0];
    int weight = custom ? (int)g_cfg.customWeight : FW_BOLD;
    DWORD italic = custom ? g_cfg.customItalic : 0;
    return CreateFontW(-em, 0, 0, 0, weight, italic, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, face);
}

/* Верх/низ контуров цифр относительно базовой линии (вверх = +) и ширина пары цифр. */
static void MeasureDigits(HDC dc, int *top, int *bottom, int *pairW) {
    static const MAT2 id = { {0, 1}, {0, 0}, {0, 0}, {0, 1} };
    int t = -100000, b = 100000, maxAdv = 0;
    for (wchar_t c = L'0'; c <= L'9'; c++) {
        GLYPHMETRICS gm;
        if (GetGlyphOutlineW(dc, c, GGO_METRICS, &gm, 0, NULL, &id) != GDI_ERROR) {
            int gt = gm.gmptGlyphOrigin.y, gb = gm.gmptGlyphOrigin.y - (int)gm.gmBlackBoxY;
            if (gt > t) t = gt;
            if (gb < b) b = gb;
        }
        SIZE sz;
        wchar_t two[2] = { c, c };
        GetTextExtentPoint32W(dc, two, 2, &sz);
        if (sz.cx > maxAdv) maxAdv = sz.cx;
    }
    if (t < b) { TEXTMETRICW tm; GetTextMetricsW(dc, &tm); t = tm.tmAscent - tm.tmInternalLeading; b = 0; }
    *top = t; *bottom = b; *pairW = maxAdv;
}

/* Габариты цифр шрифта: верх/низ относительно базовой линии и наибольшая
   ширина «чернил» пары цифр (без пустых полей по бокам символов). */
static void MeasureInk(HDC dc, int *top, int *bottom, int *inkW) {
    int pairW;
    MeasureDigits(dc, top, bottom, &pairW);
    ABC abc[10];
    int best = 0;
    if (GetCharABCWidthsW(dc, L'0', L'9', abc)) {
        for (int i = 0; i < 10; i++)
            for (int j = 0; j < 10; j++) {
                int w = (int)abc[i].abcB + abc[i].abcC + abc[j].abcA + (int)abc[j].abcB;
                if (w > best) best = w;
            }
    }
    *inkW = best > 0 ? best : (int)(pairW * 0.9);
}

static void SetupCardFont(HDC mdc, Card *cd, const wchar_t *face, double em) {
    int top, bottom, pairW;
    int e = (int)(em * SS + 0.5);
    if (e < 2 * SS) e = 2 * SS;
    cd->font = MakeFont(e, face);
    HFONT o = SelectObject(mdc, cd->font);
    MeasureDigits(mdc, &top, &bottom, &pairW);
    SelectObject(mdc, o);
    /* базовая линия так, чтобы середина цифр совпала с линией сгиба */
    cd->baseY = cd->h / 2.0f + (top + bottom) / (2.0f * SS);
}

/* Плитка подстраивается под цифры выбранного шрифта: её размер = габарит
   цифр + поля (ползунок «Поля плитки»). Затем всё вместе масштабируется
   под «Размер часов» и экран. */
static void DoLayout(HWND hwnd, State *s) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    FreeLayout(s);
    s->layoutCfg = g_cfg;
    s->cw = rc.right - rc.left;
    s->ch = rc.bottom - rc.top;
    int style = (int)g_cfg.secStyle;
    s->nCards = style == SEC_TILE ? 3 : 2;

    HDC wdc = GetDC(hwnd);
    HDC mdc = CreateCompatibleDC(wdc);
    const wchar_t *face = ResolveFace(g_cfg.fontIdx);

    /* меряем шрифт в эталонном размере 1000 px */
    const double REF = 1000.0;
    int top, bottom, inkW;
    HFONT f = MakeFont((int)REF, face);
    HFONT o = SelectObject(mdc, f);
    MeasureInk(mdc, &top, &bottom, &inkW);
    SelectObject(mdc, o);
    DeleteObject(f);
    double dh = top - bottom;
    if (dh < 50) dh = 700;
    if (inkW < 50) inkW = 1000;
    double pad = dh * (0.06 + 0.54 * g_cfg.padPct / 100.0); /* 0% → 6%, 100% → 60% высоты цифр */
    double tW = inkW + 2 * pad, tH = dh + 2 * pad;

    const double gapK = 0.06;                     /* промежуток, доля ширины плитки */
    const double smallK = 0.36;                   /* плитка секунд (стиль A) */
    const double barGapK = 0.065, barK = 0.011;   /* полоса (стиль C), доли высоты */
    double gapU = tW * gapK;
    double unitsW = 2 * tW + gapU + (style == SEC_TILE ? gapU + smallK * tW : 0);
    double unitsH = tH * (1 + (style == SEC_BAR ? barGapK + barK : 0));
    double k = s->cw * (g_cfg.sizePct / 100.0) / unitsW;
    if (unitsH * k > s->ch * 0.9) k = s->ch * 0.9 / unitsH;
    if (k <= 0) k = 0.01;

    int W = (int)(tW * k), H = (int)(tH * k), gap = (int)(gapU * k);
    if (W < 4) W = 4;
    if (H < 4) H = 4;
    int x0 = (s->cw - (int)(unitsW * k)) / 2;
    int y0 = (s->ch - (int)(unitsH * k)) / 2;
    double em = REF * k;

    for (int i = 0; i < 2; i++) {
        Card *cd = &s->cards[i];
        cd->x = x0 + i * (W + gap); cd->y = y0; cd->w = W; cd->h = H;
    }
    if (style == SEC_TILE) {
        Card *cd = &s->cards[2];
        cd->w = (int)(W * smallK); cd->h = (int)(H * smallK);
        cd->x = x0 + 2 * (W + gap); cd->y = y0 + H - cd->h;
    }
    SetRectEmpty(&s->bar);
    if (style == SEC_BAR) {
        int th = (int)(H * barK); if (th < 2) th = 2;
        int by = y0 + H + (int)(H * barGapK);
        SetRect(&s->bar, x0, by, x0 + 2 * W + gap, by + th);
    }
    s->barFill = -1;

    MakeDC(wdc, s->cw, s->ch, &s->backDC, &s->backBmp, &s->backOld);
    for (int i = 0; i < s->nCards; i++)
        for (int j = 0; j < 2; j++)
            MakeDC(wdc, s->cards[i].w, s->cards[i].h, &s->cards[i].dc[j], &s->cards[i].bmp[j], &s->cards[i].obmp[j]);
    ReleaseDC(hwnd, wdc);

    for (int i = 0; i < s->nCards; i++)
        SetupCardFont(mdc, &s->cards[i], face, i < 2 ? em : em * smallK);
    DeleteDC(mdc);

    int smEm = (int)(dh * k * 0.13);
    if (smEm < 3) smEm = 3;
    s->fSmall = MakeFont(smEm * SS, face);

    for (int i = 0; i < MAX_CARDS; i++) {
        s->cards[i].animating = FALSE;
        s->cards[i].cur[0] = 0;
        s->cards[i].sub[0] = 0;
    }
}

/* ---------------------------------------------------------------- drawing */

/* Контур текста через GDI-путь (работает с любыми шрифтами, в т.ч. OpenType/CFF
   и встроенными), шрифт в SS раз крупнее — затем точки делятся на SS,
   чтобы получить дробные координаты для сглаживания. */
static void AddTextPath(GpPath *path, HDC dc, HFONT font, float x, float y, UINT align, const wchar_t *text, BOOL inkCenterX) {
    HFONT of = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextAlign(dc, TA_BASELINE | align);
    BeginPath(dc);
    TextOutW(dc, (int)(x * SS), (int)(y * SS), text, (int)wcslen(text));
    EndPath(dc);
    SelectObject(dc, of);
    int n = GetPath(dc, NULL, NULL, 0);
    if (n <= 0) { AbortPath(dc); return; }
    POINT *pt = (POINT *)malloc(sizeof(POINT) * n);
    BYTE *ty = (BYTE *)malloc(n);
    GpPointF *gp = (GpPointF *)malloc(sizeof(GpPointF) * n);
    BYTE *gt = (BYTE *)malloc(n);
    n = GetPath(dc, pt, ty, n);
    for (int i = 0; i < n; i++) {
        gp[i].X = pt[i].x / (float)SS;
        gp[i].Y = pt[i].y / (float)SS;
        BYTE t = ty[i] & ~PT_CLOSEFIGURE, o;
        if (t == PT_MOVETO) o = PathPointTypeStart;
        else if (t == PT_BEZIERTO) o = PathPointTypeBezier;
        else o = PathPointTypeLine;
        if (ty[i] & PT_CLOSEFIGURE) o |= PathPointTypeCloseSubpath;
        gt[i] = o;
    }
    if (n > 0 && inkCenterX) {
        /* центрируем по реальному контуру цифр, а не по ширине символов */
        float mn = gp[0].X, mx = gp[0].X;
        for (int i = 1; i < n; i++) { if (gp[i].X < mn) mn = gp[i].X; if (gp[i].X > mx) mx = gp[i].X; }
        float dx = x - (mn + mx) / 2;
        for (int i = 0; i < n; i++) gp[i].X += dx;
    }
    if (n > 0) {
        GpPath *tmp = NULL;
        if (GdipCreatePath2(gp, gt, n, FillModeWinding, &tmp) == Ok) {
            GdipAddPathPath(path, tmp, FALSE);
            GdipDeletePath(tmp);
        }
    }
    free(pt); free(ty); free(gp); free(gt);
}

/* Рисует одну плитку целиком (со сглаживанием GDI+) в память. Вызывается
   только при смене цифр, поэтому анимация дальше лишь копирует готовые картинки. */
static void RenderCard(State *s, Card *cd, HDC dc, BOOL hoursCard) {
    const Config *c = &s->layoutCfg;
    float W = (float)cd->w, H = (float)cd->h;
    GpGraphics *g = NULL;
    if (GdipCreateFromHDC(dc, &g) != Ok) return;
    if (GdipSetSmoothingMode(g, SmoothingModeAntiAlias8x8) != Ok)
        GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
    GdipSetPixelOffsetMode(g, PixelOffsetModeHalf);
    GdipSetCompositingQuality(g, CompositingQualityHighQuality);
    GdipGraphicsClear(g, ToARGB(BgColor(c)));

    GpSolidFill *br = NULL;
    GpPath *path = NULL;
    if (CardColor(c) != BgColor(c)) {
        float r = W / 16.0f, d = 2 * r;
        GdipCreatePath(FillModeAlternate, &path);
        GdipAddPathArc(path, 0, 0, d, d, 180, 90);
        GdipAddPathArc(path, W - d, 0, d, d, 270, 90);
        GdipAddPathArc(path, W - d, H - d, d, d, 0, 90);
        GdipAddPathArc(path, 0, H - d, d, d, 90, 90);
        GdipClosePathFigure(path);
        GdipCreateSolidFill(ToARGB(CardColor(c)), &br);
        GdipFillPath(g, (GpBrush *)br, path);
        GdipDeleteBrush((GpBrush *)br);
        GdipDeletePath(path);
    }

    GdipCreatePath(FillModeWinding, &path);
    AddTextPath(path, dc, cd->font, W / 2, cd->baseY, TA_CENTER, cd->cur, TRUE);
    if (hoursCard && !c->use24h && s->ampm[0])
        AddTextPath(path, dc, s->fSmall, W * 0.07f, H * 0.92f, TA_LEFT, s->ampm, FALSE);
    if (cd->sub[0])
        AddTextPath(path, dc, s->fSmall, W * 0.93f, H * 0.92f, TA_RIGHT, cd->sub, FALSE);
    GdipCreateSolidFill(ToARGB(DigitColor(c)), &br);
    GdipFillPath(g, (GpBrush *)br, path);
    GdipDeleteBrush((GpBrush *)br);
    GdipDeletePath(path);
    GdipDeleteGraphics(g);
}

static void DrawSplit(State *s, HDC dc, const Card *cd) {
    int t = cd->h / 110;
    if (t < 1) t = 1;
    RECT r = { cd->x, cd->y + cd->h / 2 - t / 2, cd->x + cd->w, cd->y + cd->h / 2 - t / 2 + t };
    HBRUSH b = CreateSolidBrush(BgColor(&s->layoutCfg));
    FillRect(dc, &r, b);
    DeleteObject(b);
}

/* Доля прошедшей минуты, в пикселях полосы */
static int BarFill(const State *s) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    double f = (st.wSecond * 1000 + st.wMilliseconds) / 60000.0;
    return (int)((s->bar.right - s->bar.left) * f * 4); /* в 1/4 пикселя */
}

static void DrawBar(State *s, HDC dc) {
    if (IsRectEmpty(&s->bar)) return;
    GpGraphics *g = NULL;
    if (GdipCreateFromHDC(dc, &g) != Ok) return;
    GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
    GdipSetPixelOffsetMode(g, PixelOffsetModeHalf);
    float x = (float)s->bar.left, y = (float)s->bar.top;
    float w = (float)(s->bar.right - s->bar.left), h = (float)(s->bar.bottom - s->bar.top);
    float fill = s->barFill / 4.0f;
    GpSolidFill *br;
    GpPath *p;
    int bg = GetRValue(BgColor(&s->layoutCfg));
    int tg = bg + 34; /* дорожка чуть светлее фона */
    for (int pass = 0; pass < 2; pass++) {
        float ww = pass == 0 ? w : fill;
        if (ww < h) { if (pass == 0) continue; else break; }
        GdipCreatePath(FillModeWinding, &p);
        GdipAddPathArc(p, x, y, h, h, 90, 180);
        GdipAddPathArc(p, x + ww - h, y, h, h, 270, 180);
        GdipClosePathFigure(p);
        GdipCreateSolidFill(pass == 0 ? ToARGB(RGB(tg, tg, tg)) : ToARGB(DigitColor(&s->layoutCfg)), &br);
        GdipFillPath(g, (GpBrush *)br, p);
        GdipDeleteBrush((GpBrush *)br);
        GdipDeletePath(p);
    }
    GdipDeleteGraphics(g);
}

static void Paint(HWND hwnd, State *s) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    if (!s->backDC) { EndPaint(hwnd, &ps); return; }

    RECT all = { 0, 0, s->cw, s->ch };
    HBRUSH bg = CreateSolidBrush(BgColor(&s->layoutCfg));
    FillRect(s->backDC, &all, bg);
    DeleteObject(bg);

    SetStretchBltMode(s->backDC, HALFTONE);
    SetBrushOrgEx(s->backDC, 0, 0, NULL);

    DWORD now = GetTickCount();
    for (int i = 0; i < s->nCards; i++) {
        Card *cd = &s->cards[i];
        int x = cd->x, y = cd->y, W = cd->w, H = cd->h, half = H / 2;
        HDC nw = cd->dc[cd->ci], od = cd->dc[cd->ci ^ 1];
        if (!cd->animating) {
            BitBlt(s->backDC, x, y, W, H, nw, 0, 0, SRCCOPY);
        } else {
            double t = (now - cd->animStart) / (double)ANIM_MS;
            if (t >= 1.0) { t = 1.0; cd->animating = FALSE; }
            /* верхняя половина — новое значение, нижняя — старое */
            BitBlt(s->backDC, x, y, W, half, nw, 0, 0, SRCCOPY);
            BitBlt(s->backDC, x, y + half, W, H - half, od, 0, half, SRCCOPY);
            /* лёгкое ускорение, как у настоящей пластинки */
            double e = t * t * (3 - 2 * t);
            if (e < 0.5) {
                int fh = (int)(half * cos(M_PI * e));
                if (fh > 0)
                    StretchBlt(s->backDC, x, y + half - fh, W, fh, od, 0, 0, W, half, SRCCOPY);
            } else {
                int fh = (int)(half * -cos(M_PI * e));
                if (fh > 0)
                    StretchBlt(s->backDC, x, y + half, W, fh, nw, 0, half, W, H - half, SRCCOPY);
            }
        }
        DrawSplit(s, s->backDC, cd);
    }
    DrawBar(s, s->backDC);

    RECT r = ps.rcPaint;
    BitBlt(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, s->backDC, r.left, r.top, SRCCOPY);
    EndPaint(hwnd, &ps);
}

/* Обновляет тексты плиток; при необходимости инвалидирует окно. */
static void Tick(HWND hwnd, State *s, BOOL initial) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    int style = (int)s->layoutCfg.secStyle;
    wchar_t txt[MAX_CARDS][8], sub[MAX_CARDS][4];
    wchar_t ampm[4] = L"";
    for (int i = 0; i < MAX_CARDS; i++) sub[i][0] = 0;
    if (s->layoutCfg.use24h) {
        swprintf(txt[0], 8, L"%02d", st.wHour);
    } else {
        int h = st.wHour % 12;
        if (h == 0) h = 12;
        swprintf(txt[0], 8, L"%d", h);
        wcscpy(ampm, st.wHour < 12 ? L"AM" : L"PM");
    }
    swprintf(txt[1], 8, L"%02d", st.wMinute);
    swprintf(txt[2], 8, L"%02d", st.wSecond);
    if (style == SEC_CORNER) swprintf(sub[1], 4, L"%02d", st.wSecond);

    BOOL dirty = FALSE;
    if (wcscmp(ampm, s->ampm) != 0) { wcscpy(s->ampm, ampm); dirty = TRUE; }
    for (int i = 0; i < s->nCards; i++) {
        Card *cd = &s->cards[i];
        BOOL mainChanged = wcscmp(cd->cur, txt[i]) != 0;
        BOOL subChanged = wcscmp(cd->sub, sub[i]) != 0;
        if (mainChanged) {
            if (initial || cd->cur[0] == 0) {
                cd->animating = FALSE;
            } else {
                cd->ci ^= 1; /* старое изображение остаётся во втором буфере */
                cd->animStart = GetTickCount();
                cd->animating = TRUE;
            }
        }
        if (mainChanged || subChanged) {
            wcscpy(cd->cur, txt[i]);
            wcscpy(cd->sub, sub[i]);
            RenderCard(s, cd, cd->dc[cd->ci], i == 0);
            dirty = TRUE;
        }
        if (cd->animating) dirty = TRUE;
    }
    if (dirty) {
        if (!IsRectEmpty(&s->bar)) s->barFill = BarFill(s);
        InvalidateRect(hwnd, NULL, FALSE);
    } else if (!IsRectEmpty(&s->bar)) {
        int f = BarFill(s);
        if (f != s->barFill) {
            s->barFill = f;
            RECT r = s->bar;
            InflateRect(&r, 2, 2);
            InvalidateRect(hwnd, &r, FALSE);
        }
    }
}

/* ---------------------------------------------------------------- window */

static LRESULT CALLBACK ClockProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    State *s = (State *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
    case WM_CREATE: {
        CREATESTRUCTW *cs = (CREATESTRUCTW *)lp;
        s = (State *)calloc(1, sizeof(State));
        s->mode = (int)(INT_PTR)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)s);
        g_openWindows++;
        SetTimer(hwnd, 1, 30, NULL);
        return 0;
    }
    case WM_SIZE:
        if (s && LOWORD(lp) > 0 && HIWORD(lp) > 0) {
            DoLayout(hwnd, s);
            Tick(hwnd, s, TRUE);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    case WM_APP: /* настройки изменились (живое превью в диалоге) */
        if (s) {
            DoLayout(hwnd, s);
            Tick(hwnd, s, TRUE);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    case WM_TIMER:
        if (s && s->backDC) Tick(hwnd, s, FALSE);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        if (s) Paint(hwnd, s);
        else ValidateRect(hwnd, NULL);
        return 0;
    case WM_SETCURSOR:
        if (s && s->mode == MODE_SAVER) { SetCursor(NULL); return TRUE; }
        break;
    case WM_MOUSEMOVE:
        if (s && s->mode == MODE_SAVER) {
            POINT p;
            GetCursorPos(&p);
            if (!s->mouseInit) { s->mouseStart = p; s->mouseInit = TRUE; }
            else if (abs(p.x - s->mouseStart.x) > 8 || abs(p.y - s->mouseStart.y) > 8)
                PostQuitMessage(0);
        }
        return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
    case WM_XBUTTONDOWN: case WM_MOUSEWHEEL:
        if (s && s->mode == MODE_SAVER) { PostQuitMessage(0); return 0; }
        break;
    case WM_ACTIVATEAPP:
        if (s && s->mode == MODE_SAVER && !wp) PostQuitMessage(0);
        break;
    case WM_SYSCOMMAND:
        if (s && s->mode == MODE_SAVER) {
            UINT c = (UINT)(wp & 0xFFF0);
            if (c == SC_SCREENSAVE || c == SC_CLOSE) return 0;
        }
        break;
    case WM_DESTROY: {
        int mode = s ? s->mode : MODE_SAVER;
        KillTimer(hwnd, 1);
        if (s) {
            FreeLayout(s);
            free(s);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        }
        if (--g_openWindows == 0 && mode != MODE_CONFIG_PREVIEW) PostQuitMessage(0);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void RegisterClock(void) {
    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = ClockProc;
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIconW(g_hInst, MAKEINTRESOURCEW(IDI_APP));
    wc.lpszClassName = WND_CLASS;
    RegisterClassW(&wc);
}

static BOOL CALLBACK MonitorEnum(HMONITOR mon, HDC dc, LPRECT r, LPARAM lp) {
    (void)mon; (void)dc; (void)lp;
    CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, WND_CLASS, L"FlipClock",
                    WS_POPUP | WS_VISIBLE, r->left, r->top, r->right - r->left, r->bottom - r->top,
                    NULL, NULL, g_hInst, (LPVOID)(INT_PTR)MODE_SAVER);
    return TRUE;
}

static int RunLoop(void) {
    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}

static int RunSaver(void) {
    /* не запускаем второй экземпляр */
    HANDLE mtx = CreateMutexW(NULL, TRUE, L"FlipClockSaver_Running");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    RegisterClock();
    EnumDisplayMonitors(NULL, NULL, MonitorEnum, 0);
    ShowCursor(FALSE);
    int r = RunLoop();
    ShowCursor(TRUE);
    if (mtx) CloseHandle(mtx);
    return r;
}

static int RunPreview(HWND parent) {
    if (!IsWindow(parent)) return 0;
    RegisterClock();
    RECT rc;
    GetClientRect(parent, &rc);
    HWND w = CreateWindowExW(0, WND_CLASS, L"FlipClockPreview", WS_CHILD | WS_VISIBLE,
                             0, 0, rc.right, rc.bottom, parent, NULL, g_hInst,
                             (LPVOID)(INT_PTR)MODE_PREVIEW);
    if (!w) return 0;
    return RunLoop();
}

/* ---------------------------------------------------------------- settings dialog */

static HWND g_prevWnd;
static Config g_saved;

static void SelfPath(wchar_t *buf, DWORD n) { GetModuleFileNameW(NULL, buf, n); }

static BOOL IsActiveSaver(void) {
    wchar_t cur[MAX_PATH * 2] = L"", me[MAX_PATH * 2], s1[MAX_PATH * 2], s2[MAX_PATH * 2];
    DWORD sz = sizeof(cur);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"SCRNSAVE.EXE",
                     RRF_RT_REG_SZ, NULL, cur, &sz) != ERROR_SUCCESS) return FALSE;
    SelfPath(me, MAX_PATH * 2);
    if (_wcsicmp(cur, me) == 0) return TRUE;
    if (GetShortPathNameW(cur, s1, MAX_PATH * 2) && GetShortPathNameW(me, s2, MAX_PATH * 2))
        return _wcsicmp(s1, s2) == 0;
    return FALSE;
}

static void UpdateLabels(HWND dlg) {
    wchar_t b[32];
    swprintf(b, 32, L"%u%%", (unsigned)g_cfg.bgLevel);
    SetDlgItemTextW(dlg, IDC_BGVAL, b);
    swprintf(b, 32, L"%u%%", (unsigned)g_cfg.cardLevel);
    SetDlgItemTextW(dlg, IDC_CARDVAL, b);
    swprintf(b, 32, L"%u%%", (unsigned)g_cfg.digitLevel);
    SetDlgItemTextW(dlg, IDC_DIGITVAL, b);
    swprintf(b, 32, L"%u%%", (unsigned)g_cfg.padPct);
    SetDlgItemTextW(dlg, IDC_PADVAL, b);
    swprintf(b, 32, L"%u%%", (unsigned)g_cfg.sizePct);
    SetDlgItemTextW(dlg, IDC_SIZEVAL, b);
}

static void ReadDialog(HWND dlg) {
    g_cfg.use24h = IsDlgButtonChecked(dlg, IDC_24H) == BST_CHECKED;
    LRESULT ss = SendDlgItemMessageW(dlg, IDC_SECSTYLE, CB_GETCURSEL, 0, 0);
    g_cfg.secStyle = (ss >= 0 && ss <= SEC_BAR) ? (DWORD)ss : SEC_NONE;
    g_cfg.bgLevel = (DWORD)SendDlgItemMessageW(dlg, IDC_BG, TBM_GETPOS, 0, 0);
    g_cfg.cardLevel = (DWORD)SendDlgItemMessageW(dlg, IDC_CARD, TBM_GETPOS, 0, 0);
    g_cfg.digitLevel = (DWORD)SendDlgItemMessageW(dlg, IDC_DIGIT, TBM_GETPOS, 0, 0);
    g_cfg.padPct = (DWORD)SendDlgItemMessageW(dlg, IDC_PAD, TBM_GETPOS, 0, 0);
    g_cfg.sizePct = (DWORD)SendDlgItemMessageW(dlg, IDC_SIZESLIDER, TBM_GETPOS, 0, 0);
    LRESULT f = SendDlgItemMessageW(dlg, IDC_FONT, CB_GETCURSEL, 0, 0);
    g_cfg.fontIdx = (f >= 0 && f <= FONT_CUSTOM) ? (DWORD)f : FONT_ROBOTO;
    if (g_cfg.fontIdx == (DWORD)FONT_CUSTOM && !g_cfg.customFace[0]) g_cfg.fontIdx = FONT_ROBOTO;
    UpdateLabels(dlg);
    if (g_prevWnd) SendMessageW(g_prevWnd, WM_APP, 0, 0);
}

static void SetCustomFontItem(HWND dlg) {
    wchar_t nm[128];
    if (g_cfg.customFace[0])
        swprintf(nm, 128, L"Свой: %ls", g_cfg.customFace);
    else
        wcscpy(nm, L"Свой шрифт…");
    HWND cb = GetDlgItem(dlg, IDC_FONT);
    LRESULT sel = SendMessageW(cb, CB_GETCURSEL, 0, 0);
    SendMessageW(cb, CB_DELETESTRING, FONT_CUSTOM, 0);
    SendMessageW(cb, CB_INSERTSTRING, FONT_CUSTOM, (LPARAM)nm);
    SendMessageW(cb, CB_SETCURSEL, sel, 0);
}

/* Стандартное окно Windows «Шрифт»: любые установленные масштабируемые шрифты
   (TrueType/OpenType) с выбором начертания. Размер не важен — подбирается сам. */
static void PickFont(HWND dlg) {
    LOGFONTW lf = { 0 };
    lf.lfHeight = -36;
    lf.lfCharSet = DEFAULT_CHARSET;
    if (g_cfg.customFace[0]) {
        wcsncpy(lf.lfFaceName, g_cfg.customFace, LF_FACESIZE - 1);
        lf.lfWeight = (LONG)g_cfg.customWeight;
        lf.lfItalic = (BYTE)g_cfg.customItalic;
    } else {
        wcscpy(lf.lfFaceName, L"Arial");
        lf.lfWeight = FW_BOLD;
    }
    CHOOSEFONTW cf = { 0 };
    cf.lStructSize = sizeof(cf);
    cf.hwndOwner = dlg;
    cf.lpLogFont = &lf;
    cf.Flags = CF_SCREENFONTS | CF_SCALABLEONLY | CF_NOVERTFONTS | CF_INITTOLOGFONTSTRUCT | CF_FORCEFONTEXIST;
    if (ChooseFontW(&cf)) {
        wcsncpy(g_cfg.customFace, lf.lfFaceName, LF_FACESIZE - 1);
        g_cfg.customFace[LF_FACESIZE - 1] = 0;
        g_cfg.customWeight = lf.lfWeight ? (DWORD)lf.lfWeight : FW_NORMAL;
        g_cfg.customItalic = lf.lfItalic ? 1 : 0;
        SetCustomFontItem(dlg);
        SendDlgItemMessageW(dlg, IDC_FONT, CB_SETCURSEL, FONT_CUSTOM, 0);
    } else if (!g_cfg.customFace[0]) {
        SendDlgItemMessageW(dlg, IDC_FONT, CB_SETCURSEL, g_cfg.fontIdx, 0);
    }
}

static INT_PTR CALLBACK ConfigProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    (void)lp;
    switch (msg) {
    case WM_INITDIALOG: {
        HICON ic = LoadIconW(g_hInst, MAKEINTRESOURCEW(IDI_APP));
        SendMessageW(dlg, WM_SETICON, ICON_BIG, (LPARAM)ic);
        SendMessageW(dlg, WM_SETICON, ICON_SMALL, (LPARAM)ic);

        CheckRadioButton(dlg, IDC_24H, IDC_12H, g_cfg.use24h ? IDC_24H : IDC_12H);
        static const wchar_t *secNames[] = { L"нет", L"маленькая плитка", L"в углу, как AM/PM", L"полоса под часами" };
        for (int i = 0; i <= SEC_BAR; i++)
            SendDlgItemMessageW(dlg, IDC_SECSTYLE, CB_ADDSTRING, 0, (LPARAM)secNames[i]);
        SendDlgItemMessageW(dlg, IDC_SECSTYLE, CB_SETCURSEL, g_cfg.secStyle, 0);
        SendDlgItemMessageW(dlg, IDC_BG, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
        SendDlgItemMessageW(dlg, IDC_BG, TBM_SETTICFREQ, 10, 0);
        SendDlgItemMessageW(dlg, IDC_BG, TBM_SETPOS, TRUE, g_cfg.bgLevel);
        SendDlgItemMessageW(dlg, IDC_CARD, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
        SendDlgItemMessageW(dlg, IDC_CARD, TBM_SETTICFREQ, 10, 0);
        SendDlgItemMessageW(dlg, IDC_CARD, TBM_SETPOS, TRUE, g_cfg.cardLevel);
        SendDlgItemMessageW(dlg, IDC_DIGIT, TBM_SETRANGE, TRUE, MAKELPARAM(20, 100));
        SendDlgItemMessageW(dlg, IDC_DIGIT, TBM_SETTICFREQ, 10, 0);
        SendDlgItemMessageW(dlg, IDC_DIGIT, TBM_SETPOS, TRUE, g_cfg.digitLevel);
        SendDlgItemMessageW(dlg, IDC_PAD, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
        SendDlgItemMessageW(dlg, IDC_PAD, TBM_SETTICFREQ, 10, 0);
        SendDlgItemMessageW(dlg, IDC_PAD, TBM_SETPOS, TRUE, g_cfg.padPct);
        SendDlgItemMessageW(dlg, IDC_SIZESLIDER, TBM_SETRANGE, TRUE, MAKELPARAM(30, 100));
        SendDlgItemMessageW(dlg, IDC_SIZESLIDER, TBM_SETTICFREQ, 10, 0);
        SendDlgItemMessageW(dlg, IDC_SIZESLIDER, TBM_SETPOS, TRUE, g_cfg.sizePct);
        for (int i = 0; i < FONT_COUNT; i++) {
            wchar_t nm[128];
            if (i == FONT_HELVETICA && !g_helvFace)
                swprintf(nm, 128, L"%ls (не установлен)", FONT_NAMES[i]);
            else
                wcscpy(nm, FONT_NAMES[i]);
            SendDlgItemMessageW(dlg, IDC_FONT, CB_ADDSTRING, 0, (LPARAM)nm);
        }
        SendDlgItemMessageW(dlg, IDC_FONT, CB_ADDSTRING, 0, (LPARAM)L"");
        SetCustomFontItem(dlg);
        SendDlgItemMessageW(dlg, IDC_FONT, CB_SETCURSEL, g_cfg.fontIdx, 0);
        UpdateLabels(dlg);

        UINT tmo = 0;
        SystemParametersInfoW(SPI_GETSCREENSAVETIMEOUT, 0, &tmo, 0);
        UINT mins = tmo / 60;
        if (mins < 1) mins = 10;
        SendDlgItemMessageW(dlg, IDC_TIMEOUT_SPIN, UDM_SETRANGE32, 1, 999);
        SendDlgItemMessageW(dlg, IDC_TIMEOUT_SPIN, UDM_SETPOS32, 0, mins);
        BOOL secure = FALSE;
        SystemParametersInfoW(SPI_GETSCREENSAVESECURE, 0, &secure, 0);
        CheckDlgButton(dlg, IDC_SECURE, secure ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dlg, IDC_ACTIVATE, IsActiveSaver() ? BST_CHECKED : BST_UNCHECKED);

        /* живое превью на месте рамки IDC_PREVIEW */
        HWND frame = GetDlgItem(dlg, IDC_PREVIEW);
        RECT r;
        GetWindowRect(frame, &r);
        MapWindowPoints(NULL, dlg, (POINT *)&r, 2);
        g_prevWnd = CreateWindowExW(WS_EX_CLIENTEDGE, WND_CLASS, L"", WS_CHILD | WS_VISIBLE,
                                    r.left, r.top, r.right - r.left, r.bottom - r.top,
                                    dlg, NULL, g_hInst, (LPVOID)(INT_PTR)MODE_CONFIG_PREVIEW);
        ShowWindow(frame, SW_HIDE);
        return TRUE;
    }
    case WM_HSCROLL:
        ReadDialog(dlg);
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_24H: case IDC_12H:
            ReadDialog(dlg);
            return TRUE;
        case IDC_FONT:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                /* «Свой шрифт» без выбранного шрифта — сразу открываем выбор */
                if (SendDlgItemMessageW(dlg, IDC_FONT, CB_GETCURSEL, 0, 0) == FONT_CUSTOM && !g_cfg.customFace[0])
                    PickFont(dlg);
                ReadDialog(dlg);
            }
            return TRUE;
        case IDC_FONTPICK:
            PickFont(dlg);
            ReadDialog(dlg);
            return TRUE;
        case IDC_SECSTYLE:
            if (HIWORD(wp) == CBN_SELCHANGE) ReadDialog(dlg);
            return TRUE;
        case IDC_WINSETTINGS:
            ShellExecuteW(dlg, L"open", L"control.exe", L"desk.cpl,,@screensaver", NULL, SW_SHOWNORMAL);
            return TRUE;
        case IDC_TEST: {
            wchar_t me[MAX_PATH * 2];
            SelfPath(me, MAX_PATH * 2);
            ReadDialog(dlg);
            SaveConfig(&g_cfg);
            ShellExecuteW(dlg, L"open", me, L"/s", NULL, SW_SHOWNORMAL);
            return TRUE;
        }
        case IDOK: {
            ReadDialog(dlg);
            SaveConfig(&g_cfg);
            BOOL err = FALSE, ok = FALSE;
            UINT mins = (UINT)SendDlgItemMessageW(dlg, IDC_TIMEOUT_SPIN, UDM_GETPOS32, 0, (LPARAM)&err);
            if (err) mins = GetDlgItemInt(dlg, IDC_TIMEOUT, &ok, FALSE);
            if (mins >= 1 && mins <= 999)
                SystemParametersInfoW(SPI_SETSCREENSAVETIMEOUT, mins * 60, NULL, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
            BOOL secure = IsDlgButtonChecked(dlg, IDC_SECURE) == BST_CHECKED;
            SystemParametersInfoW(SPI_SETSCREENSAVESECURE, secure, NULL, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
            if (IsDlgButtonChecked(dlg, IDC_ACTIVATE) == BST_CHECKED) {
                wchar_t me[MAX_PATH * 2];
                SelfPath(me, MAX_PATH * 2);
                HKEY k;
                if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_SET_VALUE, &k) == ERROR_SUCCESS) {
                    RegSetValueExW(k, L"SCRNSAVE.EXE", 0, REG_SZ, (const BYTE *)me, (DWORD)((wcslen(me) + 1) * sizeof(wchar_t)));
                    RegCloseKey(k);
                }
                SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, TRUE, NULL, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
            }
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        case IDCANCEL:
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;
    case WM_DESTROY:
        if (g_prevWnd) { DestroyWindow(g_prevWnd); g_prevWnd = NULL; }
        break;
    }
    return FALSE;
}

static int RunConfig(HWND parent) {
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_BAR_CLASSES | ICC_UPDOWN_CLASS | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);
    RegisterClock();
    g_saved = g_cfg;
    DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_CONFIG), IsWindow(parent) ? parent : NULL, ConfigProc, 0);
    return 0;
}

/* ---------------------------------------------------------------- entry */

static HWND ParseHwnd(const wchar_t *p) {
    while (*p == L':' || *p == L' ' || *p == L'\t') p++;
    return (HWND)(INT_PTR)_wcstoui64(p, NULL, 10);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE prev, PWSTR cmd, int show) {
    (void)prev; (void)show;
    g_hInst = hInst;
    GdiplusStartupInput gsi = { 1, NULL, FALSE, FALSE };
    ULONG_PTR gtok;
    GdiplusStartup(&gtok, &gsi, NULL);
    LoadFonts();
    LoadConfig(&g_cfg);

    const wchar_t *p = cmd ? cmd : L"";
    while (*p == L' ' || *p == L'\t') p++;
    if (*p == L'/' || *p == L'-') {
        wchar_t sw = towlower(p[1]);
        const wchar_t *rest = p + 2;
        if (sw == L's') return RunSaver();
        if (sw == L'p' || sw == L'l') return RunPreview(ParseHwnd(rest));
        if (sw == L'c') {
            HWND parent = ParseHwnd(rest);
            return RunConfig(parent);
        }
    }
    return RunConfig(NULL);
}
