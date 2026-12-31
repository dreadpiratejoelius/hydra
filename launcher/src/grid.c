#include "grid.h"

#include <windowsx.h>
#include <dwmapi.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char name[49], line[300], center[HY_ERR_MAX];
    bool running;
    HBITMAP picture;
    unsigned long live_pid; /* 0 unless its window is open */
    HTHUMBNAIL live;        /* the window itself, drawn by Windows over the tile */
} Tile;

/* There is one grid, so its state is not tied to the window. */
static struct {
    HWND hwnd;
    HFONT font, bold;
    int dpi, count, selected, scroll;
    Tile tiles[MAX_INSTANCES];
} g = {.selected = -1};

static int px(int v) { return MulDiv(v, g.dpi, 96); }

/* ---- layout ---- */

typedef struct {
    int columns, tile_w, tile_h, picture_h, gap;
} Layout;

static Layout layout(void)
{
    RECT r;
    GetClientRect(g.hwnd, &r);
    Layout l = {.gap = px(10)};
    l.columns = (r.right - l.gap) / px(270);
    if (l.columns < 1)
        l.columns = 1;
    l.tile_w = (r.right - l.gap) / l.columns - l.gap;
    if (l.tile_w < px(60))
        l.tile_w = px(60);
    l.picture_h = l.tile_w * 9 / 16;
    l.tile_h = l.picture_h + px(44);
    return l;
}

static RECT tile_rect(const Layout *l, int i)
{
    int x = l->gap + i % l->columns * (l->tile_w + l->gap), y = l->gap + i / l->columns * (l->tile_h + l->gap) - g.scroll;
    return (RECT){x, y, x + l->tile_w, y + l->tile_h};
}

static int tile_at(int x, int y)
{
    Layout l = layout();
    POINT p = {x, y};
    for (int i = 0; i < g.count; i++) {
        RECT r = tile_rect(&l, i);
        if (PtInRect(&r, p))
            return i;
    }
    return -1;
}

static RECT fit(RECT into, int w, int h)
{
    int iw = into.right - into.left, ih = into.bottom - into.top;
    int fw = iw, fh = w > 0 ? MulDiv(h, iw, w) : ih;
    if (fh > ih) {
        fh = ih;
        fw = MulDiv(w, ih, h);
    }
    int x = into.left + (iw - fw) / 2, y = into.top + (ih - fh) / 2;
    return (RECT){x, y, x + fw, y + fh};
}

/* ---- live windows ---- */

typedef struct {
    DWORD pid;
    HWND found;
} WindowSearch;

static BOOL CALLBACK match_window(HWND hwnd, LPARAM lp)
{
    WindowSearch *s = (WindowSearch *)lp;
    DWORD pid = 0;
    RECT r;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != s->pid || !IsWindowVisible(hwnd) || !GetWindowRect(hwnd, &r) || r.right - r.left < 100)
        return TRUE;
    s->found = hwnd;
    return FALSE;
}

static void drop_live(Tile *t)
{
    if (t->live)
        DwmUnregisterThumbnail(t->live);
    t->live = NULL;
}

/* Windows draws these on top of the whole launcher window, so what is scrolled out of the grid is cut off here. */
static void place_live(void)
{
    HWND root = GetAncestor(g.hwnd, GA_ROOT);
    Layout l = layout();
    RECT area;
    bool shown = IsWindowVisible(g.hwnd) != 0;
    GetClientRect(g.hwnd, &area);
    for (int i = 0; i < g.count; i++) {
        Tile *t = &g.tiles[i];
        SIZE size;
        if (!t->live_pid || !shown) {
            drop_live(t);
            continue;
        }
        if (!t->live) {
            WindowSearch s = {.pid = t->live_pid};
            EnumWindows(match_window, (LPARAM)&s);
            if (!s.found || FAILED(DwmRegisterThumbnail(root, s.found, &t->live)))
                t->live = NULL;
        }
        if (!t->live)
            continue;
        if (FAILED(DwmQueryThumbnailSourceSize(t->live, &size)) || size.cx <= 0 || size.cy <= 0) {
            drop_live(t); /* the window was replaced; look for it again next time */
            continue;
        }
        RECT frame = tile_rect(&l, i), cut;
        frame.bottom = frame.top + l.picture_h;
        DWM_THUMBNAIL_PROPERTIES p = {.dwFlags = DWM_TNP_VISIBLE | DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE};
        RECT to = fit(frame, size.cx, size.cy);
        p.fVisible = IntersectRect(&cut, &to, &area);
        if (p.fVisible) {
            int height = to.bottom - to.top;
            p.rcSource = (RECT){0, MulDiv(cut.top - to.top, size.cy, height), size.cx, MulDiv(cut.bottom - to.top, size.cy, height)};
            MapWindowPoints(g.hwnd, root, (POINT *)&cut, 2);
            p.rcDestination = cut;
        }
        DwmUpdateThumbnailProperties(t->live, &p);
    }
}

/* ---- drawing ---- */

static void text(HDC dc, const char *s, RECT r, UINT format)
{
    wchar_t *w = to_wide(s);
    DrawTextW(dc, w, -1, &r, format | DT_NOPREFIX | DT_END_ELLIPSIS);
    free(w);
}

static void fill(HDC dc, const RECT *r, COLORREF color)
{
    SetDCBrushColor(dc, color);
    FillRect(dc, r, GetStockObject(DC_BRUSH));
}

static void draw_tile(HDC dc, const Layout *l, int i)
{
    const Tile *t = &g.tiles[i];
    RECT r = tile_rect(l, i), picture = r;
    picture.bottom = picture.top + l->picture_h;
    if (i == g.selected) {
        RECT edge = r;
        InflateRect(&edge, px(4), px(4));
        fill(dc, &edge, GetSysColor(COLOR_HIGHLIGHT));
        InflateRect(&edge, -px(2), -px(2));
        fill(dc, &edge, GetSysColor(COLOR_WINDOW));
    }
    if (t->running && (t->picture || t->live)) {
        fill(dc, &picture, RGB(0, 0, 0));
        BITMAP b;
        if (!t->live && GetObjectW(t->picture, sizeof b, &b)) {
            RECT to = fit(picture, b.bmWidth, b.bmHeight);
            HDC mem = CreateCompatibleDC(dc);
            HGDIOBJ old = SelectObject(mem, t->picture);
            SetStretchBltMode(dc, HALFTONE);
            SetBrushOrgEx(dc, 0, 0, NULL);
            StretchBlt(dc, to.left, to.top, to.right - to.left, to.bottom - to.top, mem, 0, 0, b.bmWidth, b.bmHeight, SRCCOPY);
            SelectObject(mem, old);
            DeleteDC(mem);
        }
    } else {
        fill(dc, &picture, t->running ? RGB(52, 58, 66) : RGB(205, 205, 205));
        SetTextColor(dc, t->running ? RGB(240, 240, 240) : RGB(90, 90, 90));
        RECT box = picture, measure;
        InflateRect(&box, -px(8), -px(8));
        measure = box;
        wchar_t *w = to_wide(t->center);
        DrawTextW(dc, w, -1, &measure, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
        free(w);
        int spare = (box.bottom - box.top) - (measure.bottom - measure.top);
        if (spare > 0)
            box.top += spare / 2;
        text(dc, t->center, box, DT_CENTER | DT_WORDBREAK);
    }
    RECT line = {r.left, picture.bottom + px(4), r.right, picture.bottom + px(22)};
    SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
    HGDIOBJ old = SelectObject(dc, g.bold);
    text(dc, t->name, line, DT_SINGLELINE);
    SelectObject(dc, old);
    OffsetRect(&line, 0, px(18));
    SetTextColor(dc, GetSysColor(COLOR_GRAYTEXT));
    text(dc, t->line, line, DT_SINGLELINE);
}

static void paint(void)
{
    PAINTSTRUCT ps;
    HDC window = BeginPaint(g.hwnd, &ps);
    RECT r;
    GetClientRect(g.hwnd, &r);
    HDC dc = CreateCompatibleDC(window);
    HBITMAP buffer = CreateCompatibleBitmap(window, r.right, r.bottom);
    HGDIOBJ old = SelectObject(dc, buffer), old_font = SelectObject(dc, g.font);
    Layout l = layout();
    fill(dc, &r, GetSysColor(COLOR_WINDOW));
    SetBkMode(dc, TRANSPARENT);
    for (int i = 0; i < g.count; i++) {
        RECT tile = tile_rect(&l, i);
        if (tile.bottom > 0 && tile.top < r.bottom)
            draw_tile(dc, &l, i);
    }
    BitBlt(window, 0, 0, r.right, r.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old_font);
    SelectObject(dc, old);
    DeleteObject(buffer);
    DeleteDC(dc);
    EndPaint(g.hwnd, &ps);
}

static void scroll_to(int y)
{
    RECT r;
    GetClientRect(g.hwnd, &r);
    Layout l = layout();
    int rows = (g.count + l.columns - 1) / l.columns, height = l.gap + rows * (l.tile_h + l.gap);
    int most = height > r.bottom ? height - r.bottom : 0;
    g.scroll = y < 0 ? 0 : y > most ? most : y;
    /* Kept in place when not needed: a bar that comes and goes changes the width, and with it the layout. */
    SCROLLINFO si = {.cbSize = sizeof si, .fMask = SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL,
                     .nMax = height > 0 ? height - 1 : 0, .nPage = (UINT)r.bottom, .nPos = g.scroll};
    SetScrollInfo(g.hwnd, SB_VERT, &si, TRUE);
    place_live();
    InvalidateRect(g.hwnd, NULL, FALSE);
}

static void show_tile(int i)
{
    RECT area;
    Layout l = layout();
    RECT r = tile_rect(&l, i);
    GetClientRect(g.hwnd, &area);
    if (r.top < l.gap)
        scroll_to(g.scroll + r.top - l.gap);
    else if (r.bottom > area.bottom - l.gap)
        scroll_to(g.scroll + r.bottom - area.bottom + l.gap);
}

/* ---- input ---- */

static void notify(UINT code, int tile)
{
    GridNotice n = {.hdr = {.hwndFrom = g.hwnd, .idFrom = (UINT_PTR)GetDlgCtrlID(g.hwnd), .code = code}, .tile = tile};
    SendMessageW(GetParent(g.hwnd), WM_NOTIFY, n.hdr.idFrom, (LPARAM)&n);
}

static void on_key(WPARAM key)
{
    int columns = layout().columns, to = g.selected;
    switch (key) {
    case VK_LEFT: to--; break;
    case VK_RIGHT: to++; break;
    case VK_UP: to -= columns; break;
    case VK_DOWN: to += columns; break;
    default: return;
    }
    if (g.selected < 0)
        to = 0;
    if (to >= 0 && to < g.count) {
        notify(NM_CLICK, to);
        show_tile(to);
    }
}

static void on_scroll(int request)
{
    RECT r;
    GetClientRect(g.hwnd, &r);
    SCROLLINFO si = {.cbSize = sizeof si, .fMask = SIF_TRACKPOS};
    switch (request) {
    case SB_LINEUP: scroll_to(g.scroll - px(40)); break;
    case SB_LINEDOWN: scroll_to(g.scroll + px(40)); break;
    case SB_PAGEUP: scroll_to(g.scroll - r.bottom); break;
    case SB_PAGEDOWN: scroll_to(g.scroll + r.bottom); break;
    case SB_THUMBTRACK:
        GetScrollInfo(g.hwnd, SB_VERT, &si);
        scroll_to(si.nTrackPos);
        break;
    }
}

static LRESULT CALLBACK grid_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_NCCREATE:
        g.hwnd = hwnd;
        break;
    case WM_PAINT: paint(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: scroll_to(g.scroll); return 0;
    case WM_SHOWWINDOW: PostMessageW(hwnd, WM_APP, 0, 0); return 0;
    case WM_APP: place_live(); return 0; /* once it really is shown or hidden */
    case WM_VSCROLL: on_scroll(LOWORD(wp)); return 0;
    case WM_MOUSEWHEEL: scroll_to(g.scroll - MulDiv(GET_WHEEL_DELTA_WPARAM(wp), px(120), WHEEL_DELTA)); return 0;
    case WM_GETDLGCODE: return DLGC_WANTARROWS;
    case WM_KEYDOWN: on_key(wp); return 0;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN: /* Windows then asks the parent for a menu */
        SetFocus(hwnd);
        notify(NM_CLICK, tile_at(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)));
        return 0;
    case WM_LBUTTONDBLCLK: notify(NM_DBLCLK, tile_at(GET_X_LPARAM(lp), GET_Y_LPARAM(lp))); return 0;
    case WM_DESTROY:
        for (int i = 0; i < g.count; i++) {
            drop_live(&g.tiles[i]);
            if (g.tiles[i].picture)
                DeleteObject(g.tiles[i].picture);
        }
        g.count = 0;
        DeleteObject(g.bold);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ---- from the launcher ---- */

HWND grid_create(HWND parent, int id, HFONT font, int dpi)
{
    HINSTANCE inst = GetModuleHandleW(NULL);
    LOGFONTW bold;
    WNDCLASSW wc = {.style = CS_DBLCLKS, .lpfnWndProc = grid_proc, .hInstance = inst, .lpszClassName = L"HydraGrid",
                    .hCursor = LoadCursorW(NULL, IDC_ARROW)};
    g.font = font;
    g.dpi = dpi;
    GetObjectW(font, sizeof bold, &bold);
    bold.lfWeight = FW_SEMIBOLD;
    g.bold = CreateFontIndirectW(&bold);
    RegisterClassW(&wc);
    return CreateWindowExW(WS_EX_CLIENTEDGE, L"HydraGrid", L"", WS_CHILD | WS_TABSTOP | WS_VSCROLL,
                           0, 0, 0, 0, parent, (HMENU)(INT_PTR)id, inst, NULL);
}

void grid_set_tile(HWND grid, int i, const InstanceConfig *config, const InstanceStatus *status)
{
    if (i < 0 || i >= MAX_INSTANCES)
        return;
    Tile *t = &g.tiles[i], new = *t;
    bool detail = *status->detail != '\0';
    new.running = status->state != ST_STOPPED && status->state != ST_FAILED;
    snprintf(new.name, sizeof new.name, "%s", config->name);
    snprintf(new.center, sizeof new.center, "%s%s%.400s", state_text(status->state), detail ? "\n" : "", status->detail);
    if (new.running)
        snprintf(new.line, sizeof new.line, "%s \xC2\xB7 %s%s%.200s", config->username, state_text(status->state),
                 detail ? " \xC2\xB7 " : "", status->detail);
    else
        snprintf(new.line, sizeof new.line, "%s \xC2\xB7 %s", config->username, config->version);
    new.live_pid = status->visible ? status->pid : 0;
    bool changed = i >= g.count || new.running != t->running || new.live_pid != t->live_pid || strcmp(new.name, t->name) != 0
        || strcmp(new.line, t->line) != 0 || strcmp(new.center, t->center) != 0;
    if (new.live_pid != t->live_pid) {
        drop_live(t);
        new.live = NULL;
    }
    *t = new;
    if (i >= g.count) {
        g.count = i + 1;
        scroll_to(g.scroll);
    }
    HTHUMBNAIL live = t->live;
    if (t->live_pid)
        place_live(); /* its window may have been resized */
    if (changed || live != t->live)
        InvalidateRect(grid, NULL, FALSE);
}

void grid_set_picture(HWND grid, int i, HBITMAP picture)
{
    if (i < 0 || i >= g.count) {
        if (picture)
            DeleteObject(picture);
        return;
    }
    if (g.tiles[i].picture)
        DeleteObject(g.tiles[i].picture);
    g.tiles[i].picture = picture;
    InvalidateRect(grid, NULL, FALSE);
}

void grid_remove(HWND grid, int i)
{
    if (i < 0 || i >= g.count)
        return;
    drop_live(&g.tiles[i]);
    if (g.tiles[i].picture)
        DeleteObject(g.tiles[i].picture);
    g.count--;
    memmove(&g.tiles[i], &g.tiles[i + 1], (size_t)(g.count - i) * sizeof *g.tiles);
    memset(&g.tiles[g.count], 0, sizeof *g.tiles);
    g.selected = -1;
    scroll_to(g.scroll);
    InvalidateRect(grid, NULL, FALSE);
}

POINT grid_tile_corner(HWND grid, int i)
{
    Layout l = layout();
    RECT r = tile_rect(&l, i);
    POINT p = {r.left, r.top + l.picture_h};
    ClientToScreen(grid, &p);
    return p;
}

void grid_select(HWND grid, int i)
{
    if (g.selected != i) {
        g.selected = i;
        InvalidateRect(grid, NULL, FALSE);
    }
}
