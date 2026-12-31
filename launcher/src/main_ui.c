/* The launcher window. Everything goes through instance.h; nothing here touches processes or files directly. */
#include "game.h"
#include "instance.h"
#include "prism.h"
#include "update.h"
#include "../res/resource.h"

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { ID_LIST = 1000, ID_LOG, ID_NEW, ID_EDIT, ID_START, ID_STOP, ID_VIEW, ID_MODS, ID_IMPORT, ID_UPDATE, ID_IMPORT_FIRST = 2000 };
enum { WM_IMPORT_DONE = WM_APP + 1, WM_UPDATE_DONE };
enum { TIMER_REFRESH = 1, TIMER_UPDATE, REFRESH_MS = 1000, UPDATE_MS = 6 * 60 * 60 * 1000 };

static const struct { int id; const wchar_t *text; } BUTTONS[] = {
    {ID_NEW, L"New"}, {ID_EDIT, L"Edit"}, {ID_START, L"Start"}, {ID_STOP, L"Stop"},
    {ID_VIEW, L"View"}, {ID_MODS, L"Mods folder"}, {ID_IMPORT, L"Import"}, {ID_UPDATE, L"Update"}};
static const struct { const wchar_t *text; int width; } COLUMNS[] = {
    {L"Name", 130}, {L"Version", 65}, {L"Player", 110}, {L"Server", 130},
    {L"Status", 100}, {L"Details", 230}, {L"RAM", 75}, {L"CPU", 55}};
#define BUTTON_COUNT ((int)(sizeof BUTTONS / sizeof *BUTTONS))
#define COLUMN_COUNT ((int)(sizeof COLUMNS / sizeof *COLUMNS))

static HWND g_main, g_list, g_log, g_status, g_buttons[BUTTON_COUNT];
static HFONT g_font, g_mono;
static int g_dpi = 96;
static const Instance *g_log_owner;
static unsigned g_log_version;

/* One import at a time. The worker only touches this; the window creates the instance once it is done. */
static struct {
    HANDLE thread;
    PrismInstance source;
    InstanceConfig cfg;
    CopyProgress progress;
    bool ok;
    char err[HY_ERR_MAX];
} g_import;

/* One check or download at a time. The worker only touches this, and the window only reads it once the thread is done. */
static struct {
    HANDLE thread;
    bool downloading;
    bool found;
    Update latest;
    char *installer;
    char err[HY_ERR_MAX];
} g_update;
static char g_new_version[32]; /* empty until a newer version is found */
static char *g_installer;      /* started once Hydra has closed */

static int px(int v) { return MulDiv(v, g_dpi, 96); }

static void set_text(HWND h, const char *s)
{
    wchar_t *w = to_wide(s), old[HY_ERR_MAX];
    if (GetWindowTextLengthW(h) >= HY_ERR_MAX || (GetWindowTextW(h, old, HY_ERR_MAX), wcscmp(old, w) != 0))
        SetWindowTextW(h, w);
    free(w);
}

static void show_error(HWND owner, const char *msg)
{
    wchar_t *w = to_wide(msg);
    MessageBoxW(owner, w, L"Hydra", MB_ICONWARNING);
    free(w);
}

static Instance *selected(void)
{
    return instance_at(ListView_GetNextItem(g_list, -1, LVNI_SELECTED));
}

static void set_cell(int row, int col, const char *text)
{
    wchar_t *w = to_wide(text), old[HY_ERR_MAX];
    ListView_GetItemText(g_list, row, col, old, HY_ERR_MAX);
    if (wcscmp(old, w) != 0)
        ListView_SetItemText(g_list, row, col, w);
    free(w);
}

static void refresh(void)
{
    double total = 0;
    int running = 0;
    char preparing[96] = "";
    Instance *sel = selected();
    InstanceStatus sel_status = {0};

    for (int i = 0; i < instance_count(); i++) {
        Instance *in = instance_at(i);
        const InstanceConfig *c = instance_config(in);
        InstanceStatus s = instance_status(in);
        char ram[32] = "", cpu[32] = "", state[64];
        if (i >= ListView_GetItemCount(g_list)) {
            LVITEMW item = {.mask = LVIF_TEXT, .iItem = i, .pszText = L""};
            ListView_InsertItem(g_list, &item);
        }
        if (s.pid) {
            snprintf(ram, sizeof ram, "%.0f MB", s.ram_mb);
            snprintf(cpu, sizeof cpu, "%.1f%%", s.cpu_percent);
            total += s.ram_mb;
            running++;
        }
        if (s.state == ST_PREPARING && *s.detail && !*preparing)
            snprintf(preparing, sizeof preparing, "%.40s: %.50s", c->name, s.detail);
        snprintf(state, sizeof state, "%s%s", state_text(s.state), s.visible ? " (viewing)" : "");
        char player[32];
        snprintf(player, sizeof player, "%s%s", c->username, *c->account ? "" : " (offline)");
        const char *cells[COLUMN_COUNT] = {c->name, c->version, player, c->server, state, s.detail, ram, cpu};
        for (int col = 0; col < COLUMN_COUNT; col++)
            set_cell(i, col, cells[col]);
        if (in == sel)
            sel_status = s;
    }

    bool busy = sel && instance_running(sel);
    bool enabled[BUTTON_COUNT] = {true, sel && !busy, sel && !busy, busy && sel_status.state != ST_STOPPING,
                                  sel_status.pid != 0 && sel_status.state != ST_STOPPING, sel != NULL, g_import.thread == NULL,
                                  g_import.thread == NULL && g_update.thread == NULL};
    for (int i = 0; i < BUTTON_COUNT; i++)
        if ((IsWindowEnabled(g_buttons[i]) != 0) != enabled[i])
            EnableWindow(g_buttons[i], enabled[i]);
    set_text(g_buttons[4], sel_status.visible ? "Hide" : "View");

    if (*g_new_version && !IsWindowVisible(g_buttons[BUTTON_COUNT - 1]))
        ShowWindow(g_buttons[BUTTON_COUNT - 1], SW_SHOW);

    char summary[192];
    if (g_import.thread)
        snprintf(summary, sizeof summary, "Importing %s: %ld files, %ld MB copied", g_import.cfg.name,
                 g_import.progress.files, g_import.progress.megabytes);
    else if (g_update.thread && g_update.downloading)
        snprintf(summary, sizeof summary, "Downloading Hydra %s", g_new_version);
    else if (*preparing)
        snprintf(summary, sizeof summary, "%s", preparing);
    else
        snprintf(summary, sizeof summary, "%d running, %.0f MB in total%s%s%s", running, total,
                 *g_new_version ? ". Hydra " : "", g_new_version, *g_new_version ? " is available" : "");
    set_text(g_status, summary);

    if (sel != g_log_owner || (sel && sel_status.log_version != g_log_version)) {
        char *text = sel ? instance_log(sel) : str_dup("");
        wchar_t *w = to_wide(text);
        SetWindowTextW(g_log, w);
        SendMessageW(g_log, EM_SETSEL, wcslen(w), wcslen(w));
        SendMessageW(g_log, EM_SCROLLCARET, 0, 0);
        free(w);
        free(text);
        g_log_owner = sel;
        g_log_version = sel_status.log_version;
    }
}

/* ---- instance dialog ---- */

static void get_field(HWND dlg, int id, char *out, size_t size)
{
    wchar_t w[512];
    GetDlgItemTextW(dlg, id, w, 512);
    char *s = from_wide(w);
    snprintf(out, size, "%s", s);
    free(s);
}

static INT_PTR CALLBACK instance_dialog(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_INITDIALOG) {
        Instance *in = (Instance *)lp;
        InstanceConfig c = {.version = HYDRA_GAME_VERSION, .server = "localhost", .max_heap_mb = 1024, .vulkan = true};
        SetWindowLongPtrW(dlg, GWLP_USERDATA, lp);
        SetWindowTextW(dlg, in ? L"Edit instance" : L"New instance");
        if (in)
            c = *instance_config(in);
        set_text(GetDlgItem(dlg, IDC_NAME), c.name);
        set_text(GetDlgItem(dlg, IDC_VERSION), c.version);
        PrismAccount accounts[MAX_PRISM_ACCOUNTS];
        int n = prism_accounts(accounts, MAX_PRISM_ACCOUNTS);
        for (int i = 0; i < n; i++) {
            wchar_t *w = to_wide(accounts[i].name);
            SendDlgItemMessageW(dlg, IDC_USERNAME, CB_ADDSTRING, 0, (LPARAM)w);
            free(w);
            if (!in && accounts[i].active)
                memcpy(c.username, accounts[i].name, sizeof c.username);
        }
        set_text(GetDlgItem(dlg, IDC_USERNAME), c.username);
        set_text(GetDlgItem(dlg, IDC_SERVER), c.server);
        SetDlgItemInt(dlg, IDC_HEAP, (UINT)c.max_heap_mb, FALSE);
        CheckDlgButton(dlg, IDC_VULKAN, c.vulkan ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dlg, IDC_LOW_GRAPHICS, c.low_graphics ? BST_CHECKED : BST_UNCHECKED);
        EnableWindow(GetDlgItem(dlg, IDC_NAME), in == NULL);
        return TRUE;
    }
    if (msg != WM_COMMAND)
        return FALSE;
    if (LOWORD(wp) == IDCANCEL) {
        EndDialog(dlg, 0);
        return TRUE;
    }
    if (LOWORD(wp) != IDOK)
        return FALSE;
    Instance *in = (Instance *)GetWindowLongPtrW(dlg, GWLP_USERDATA);
    InstanceConfig c = {0};
    char err[HY_ERR_MAX] = "";
    get_field(dlg, IDC_NAME, c.name, sizeof c.name);
    get_field(dlg, IDC_VERSION, c.version, sizeof c.version);
    get_field(dlg, IDC_USERNAME, c.username, sizeof c.username);
    PrismAccount accounts[MAX_PRISM_ACCOUNTS];
    int n = prism_accounts(accounts, MAX_PRISM_ACCOUNTS);
    for (int i = 0; i < n; i++) {
        if (_stricmp(accounts[i].name, c.username) == 0) {
            memcpy(c.username, accounts[i].name, sizeof c.username);
            memcpy(c.account, accounts[i].uuid, sizeof c.account);
        }
    }
    get_field(dlg, IDC_SERVER, c.server, sizeof c.server);
    c.max_heap_mb = (int)GetDlgItemInt(dlg, IDC_HEAP, NULL, FALSE);
    c.vulkan = IsDlgButtonChecked(dlg, IDC_VULKAN) == BST_CHECKED;
    c.low_graphics = IsDlgButtonChecked(dlg, IDC_LOW_GRAPHICS) == BST_CHECKED;
    if (in ? instance_update(in, &c, err) : instance_create(&c, err) != NULL)
        EndDialog(dlg, 1);
    else
        show_error(dlg, err);
    return TRUE;
}

/* Gets the game right away, so the first start does not have to. */
static void prepare(Instance *in)
{
    char err[HY_ERR_MAX];
    if (in && !instance_prepare(in, err))
        show_error(g_main, err);
    refresh();
}

static void open_dialog(Instance *in)
{
    char version[sizeof((InstanceConfig *)0)->version] = "";
    if (in)
        memcpy(version, instance_config(in)->version, sizeof version);
    if (DialogBoxParamW(NULL, MAKEINTRESOURCEW(IDD_INSTANCE), g_main, instance_dialog, (LPARAM)in) != 1)
        return;
    if (!in)
        prepare(instance_at(instance_count() - 1));
    else if (strcmp(version, instance_config(in)->version) != 0)
        prepare(in);
    else
        refresh();
    if (!in) {
        int last = instance_count() - 1;
        ListView_SetItemState(g_list, last, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    }
}

static void open_mods_folder(const Instance *in)
{
    char *dir = instance_dir(in), *mods = str_format("%s\\mods", dir);
    wchar_t *w = to_wide(mods);
    make_dirs(mods);
    ShellExecuteW(g_main, L"open", w, NULL, NULL, SW_SHOWNORMAL);
    free(w);
    free(mods);
    free(dir);
}

static DWORD WINAPI run_import(void *arg)
{
    (void)arg;
    char *dir = instance_dir_for(g_import.cfg.name);
    g_import.ok = prism_copy(&g_import.source, dir, &g_import.progress, g_import.err);
    free(dir);
    PostMessageW(g_main, WM_IMPORT_DONE, 0, 0);
    return 0;
}

/* Shows Prism's instances under the button and starts copying the chosen one. */
static void choose_import(void)
{
    static PrismInstance found[MAX_PRISM_INSTANCES];
    int n = prism_instances(found, MAX_PRISM_INSTANCES);
    if (g_import.thread)
        return;
    if (n == 0) {
        show_error(g_main, "No Prism Launcher instances were found on this PC.");
        return;
    }
    HMENU menu = CreatePopupMenu();
    for (int i = 0; i < n; i++) {
        const char *why = found[i].unsupported;
        char *text = str_format("%s  (%s%s%s)", found[i].folder, found[i].version, why ? ", " : "", why ? why : "");
        wchar_t *w = to_wide(text);
        AppendMenuW(menu, MF_STRING | (why ? MF_GRAYED : 0), (UINT_PTR)(ID_IMPORT_FIRST + i), w);
        free(w);
        free(text);
    }
    RECT r;
    GetWindowRect(GetDlgItem(g_main, ID_IMPORT), &r);
    int id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, r.left, r.bottom, 0, g_main, NULL);
    DestroyMenu(menu);
    if (id < ID_IMPORT_FIRST)
        return;

    memset(&g_import, 0, sizeof g_import);
    g_import.source = found[id - ID_IMPORT_FIRST];
    config_from_prism(&g_import.source, &g_import.cfg);
    PrismAccount accounts[MAX_PRISM_ACCOUNTS];
    int count = prism_accounts(accounts, MAX_PRISM_ACCOUNTS);
    for (int i = 0; i < count; i++) {
        if (accounts[i].active) {
            memcpy(g_import.cfg.username, accounts[i].name, sizeof accounts[i].name);
            memcpy(g_import.cfg.account, accounts[i].uuid, sizeof accounts[i].uuid);
        }
    }
    g_import.thread = CreateThread(NULL, 0, run_import, NULL, 0, NULL);
    if (!g_import.thread)
        show_error(g_main, "Could not start the import.");
}

static void finish_import(void)
{
    if (!g_import.thread)
        return;
    WaitForSingleObject(g_import.thread, INFINITE);
    CloseHandle(g_import.thread);
    g_import.thread = NULL;
    Instance *in = g_import.ok ? instance_create(&g_import.cfg, g_import.err) : NULL;
    if (!in)
        show_error(g_main, g_import.err);
    prepare(in);
    if (in && g_import.progress.skipped) {
        char msg[256];
        snprintf(msg, sizeof msg, "%s was imported, but %ld files could not be read. "
                 "If the game is open in Prism, close it and import again.", g_import.cfg.name, g_import.progress.skipped);
        show_error(g_main, msg);
    }
    refresh();
}

static DWORD WINAPI run_update(void *arg)
{
    (void)arg;
    if (g_update.downloading)
        g_update.installer = update_download(&g_update.latest, g_update.err);
    else
        g_update.found = update_check(&g_update.latest, g_update.err);
    PostMessageW(g_main, WM_UPDATE_DONE, 0, 0);
    return 0;
}

static void start_update(bool download)
{
    if (g_update.thread)
        return;
    g_update.downloading = download;
    g_update.installer = NULL;
    g_update.found = false;
    g_update.thread = CreateThread(NULL, 0, run_update, NULL, 0, NULL);
}

/* Asks first if anything is running. False if the user would rather keep it open. */
static bool close_launcher(const wchar_t *question)
{
    int running = 0;
    for (int i = 0; i < instance_count(); i++)
        running += instance_running(instance_at(i));
    if (running && MessageBoxW(g_main, question, L"Hydra", MB_ICONQUESTION | MB_OKCANCEL) != IDOK)
        return false;
    if (g_import.thread) {
        InterlockedExchange(&g_import.progress.cancel, 1);
        WaitForSingleObject(g_import.thread, INFINITE);
    }
    KillTimer(g_main, TIMER_REFRESH);
    KillTimer(g_main, TIMER_UPDATE);
    ShowWindow(g_main, SW_HIDE);
    instances_shutdown();
    DestroyWindow(g_main);
    return true;
}

static void finish_update(void)
{
    if (!g_update.thread)
        return;
    WaitForSingleObject(g_update.thread, INFINITE);
    CloseHandle(g_update.thread);
    g_update.thread = NULL;
    if (g_update.found) {
        snprintf(g_new_version, sizeof g_new_version, "%s", g_update.latest.version);
    } else if (g_update.downloading && !g_update.installer) {
        show_error(g_main, g_update.err);
    } else if (g_update.installer) {
        /* An import may have started during the download, and closing would cancel it. */
        g_installer = g_update.installer;
        if (!g_import.thread && close_launcher(L"Updating stops every running instance. Update now?"))
            return;
        free(g_installer);
        g_installer = NULL;
    }
    refresh();
}

/* The installer refuses to run while Hydra is open, so this comes last. It opens Hydra again when it is done. */
static void run_installer(void)
{
    char *text = str_format("\"%s\" /SILENT /NORESTART /RELAUNCH=1", g_installer);
    wchar_t *command = to_wide(text);
    STARTUPINFOW si = {.cb = sizeof si};
    PROCESS_INFORMATION pi;
    if (CreateProcessW(NULL, command, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    } else {
        MessageBoxW(NULL, L"The update could not be started. Open Hydra to try again.", L"Hydra", MB_ICONWARNING);
    }
    free(command);
    free(text);
}

static void on_command(int id)
{
    Instance *in = selected();
    char err[HY_ERR_MAX];
    if (id == ID_NEW) {
        open_dialog(NULL);
    } else if (id == ID_IMPORT) {
        choose_import();
    } else if (id == ID_UPDATE) {
        if (update_can_install())
            start_update(true);
        else
            ShellExecuteW(g_main, L"open", L"" UPDATE_PAGE, NULL, NULL, SW_SHOWNORMAL);
    } else if (in) {
        switch (id) {
        case ID_EDIT: open_dialog(in); break;
        case ID_START:
            if (!instance_start(in, err))
                show_error(g_main, err);
            break;
        case ID_STOP: instance_stop(in); break;
        case ID_VIEW: instance_set_visible(in, !instance_status(in).visible); break;
        case ID_MODS: open_mods_folder(in); break;
        }
    }
    refresh();
}

/* ---- main window ---- */

static void create_controls(HWND hwnd)
{
    HINSTANCE inst = GetModuleHandleW(NULL);
    NONCLIENTMETRICSW ncm = {.cbSize = sizeof ncm};
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
    g_font = CreateFontIndirectW(&ncm.lfMessageFont);
    g_mono = CreateFontW(-px(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY,
                         FIXED_PITCH, L"Consolas");
    for (int i = 0; i < BUTTON_COUNT; i++) {
        g_buttons[i] = CreateWindowExW(0, L"BUTTON", BUTTONS[i].text, WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                       0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)BUTTONS[i].id, inst, NULL);
        SendMessageW(g_buttons[i], WM_SETFONT, (WPARAM)g_font, 0);
    }
    ShowWindow(g_buttons[BUTTON_COUNT - 1], SW_HIDE); /* until there is an update */
    g_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                             0, 0, 0, 0, hwnd, (HMENU)ID_LIST, inst, NULL);
    ListView_SetExtendedListViewStyle(g_list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    for (int i = 0; i < COLUMN_COUNT; i++) {
        LVCOLUMNW col = {.mask = LVCF_TEXT | LVCF_WIDTH, .cx = px(COLUMNS[i].width), .pszText = (wchar_t *)COLUMNS[i].text};
        ListView_InsertColumn(g_list, i, &col);
    }
    g_log = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                            WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_AUTOHSCROLL,
                            0, 0, 0, 0, hwnd, (HMENU)ID_LOG, inst, NULL);
    SendMessageW(g_log, EM_SETLIMITTEXT, 0, 0);
    SendMessageW(g_log, WM_SETFONT, (WPARAM)g_mono, 0);
    g_status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hwnd, NULL, inst, NULL);
    SendMessageW(g_status, WM_SETFONT, (WPARAM)g_font, 0);
}

static void layout(int w, int h)
{
    int pad = px(8), fit = (w - pad * 2) / BUTTON_COUNT - px(6), bw = fit < px(92) ? fit : px(92), bh = px(28), line = px(20);
    for (int i = 0; i < BUTTON_COUNT; i++)
        MoveWindow(g_buttons[i], pad + i * (bw + px(6)), pad, bw, bh, TRUE);
    int top = pad * 2 + bh, room = h - top - line - pad * 2, list_h = room * 45 / 100;
    MoveWindow(g_list, pad, top, w - pad * 2, list_h, TRUE);
    MoveWindow(g_log, pad, top + list_h + pad, w - pad * 2, room - list_h - pad, TRUE);
    MoveWindow(g_status, pad, h - line - pad / 2, w - pad * 2, line, TRUE);
}

static LRESULT CALLBACK main_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        g_main = hwnd;
        create_controls(hwnd);
        SetTimer(hwnd, TIMER_REFRESH, REFRESH_MS, NULL);
        SetTimer(hwnd, TIMER_UPDATE, UPDATE_MS, NULL);
        start_update(false);
        refresh();
        return 0;
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED)
            layout(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_IMPORT_DONE:
        finish_import();
        return 0;
    case WM_UPDATE_DONE:
        finish_update();
        return 0;
    case WM_TIMER:
        if (wp == TIMER_UPDATE)
            start_update(false);
        else
            refresh();
        return 0;
    case WM_COMMAND:
        if (HIWORD(wp) == BN_CLICKED)
            on_command(LOWORD(wp));
        return 0;
    case WM_NOTIFY: {
        const NMHDR *hdr = (const NMHDR *)lp;
        if (hdr->idFrom == ID_LIST && hdr->code == NM_DBLCLK) {
            Instance *in = selected();
            if (in)
                on_command(instance_running(in) ? ID_VIEW : ID_START);
        } else if (hdr->idFrom == ID_LIST && hdr->code == LVN_ITEMCHANGED
                   && (((const NMLISTVIEW *)lp)->uChanged & LVIF_STATE)) {
            refresh();
        }
        return 0;
    }
    case WM_CLOSE:
        close_launcher(L"Closing Hydra stops every running instance. Close it?");
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR args, int show)
{
    (void)prev;
    (void)args;
    /* Two launchers would fight over the same instances. */
    HANDLE only = CreateMutexW(NULL, FALSE, L"Local\\HydraLauncher");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND other = FindWindowW(L"HydraMain", NULL);
        if (other)
            SetForegroundWindow(other);
        return 0;
    }
    INITCOMMONCONTROLSEX icc = {.dwSize = sizeof icc, .dwICC = ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&icc);
    g_dpi = (int)GetDpiForSystem();
    instances_init();
    update_clean_up();

    WNDCLASSW wc = {.lpfnWndProc = main_proc, .hInstance = inst, .lpszClassName = L"HydraMain",
                    .hCursor = LoadCursorW(NULL, IDC_ARROW), .hIcon = LoadIconW(NULL, IDI_APPLICATION),
                    .hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1)};
    RegisterClassW(&wc);
    HWND hwnd = CreateWindowExW(0, L"HydraMain", L"Hydra " HYDRA_VERSION, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT, px(960), px(600), NULL, NULL, inst, NULL);
    if (!hwnd)
        return 1;
    ShowWindow(hwnd, show);
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (g_installer) {
        if (only)
            CloseHandle(only);
        run_installer();
    }
    return (int)msg.wParam;
}
