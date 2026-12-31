#include "instance.h"
#include "game.h"
#include "options.h"
#include "prism.h"

#include <windows.h>
#include <psapi.h>
#include <yyjson.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LOG_LINES 400
#define LINE_MAX_LEN 8192
/* The first exit after a mod change writes the startup cache, which takes a while. */
#define STOP_TIMEOUT_MS 60000
/* Loading uses many cores, so more games at once than this only slow each other down. */
#define LOADING_SLOTS 2
#define LOADING_TIMEOUT_MS 120000
/* A hidden game uses little of its memory. The first trim waits until the game has freed what it can by itself. */
#define TRIM_DELAY_MS 5000
#define TRIM_INTERVAL_MS 60000

struct Instance {
    InstanceConfig cfg; /* only changes while stopped, from the UI thread */
    HANDLE thread;      /* owned by the UI thread */
    bool prepare_only;  /* only changes while there is no thread */

    CRITICAL_SECTION lock; /* guards everything below */
    InstanceState state;
    bool visible;
    char detail[HY_ERR_MAX];
    HANDLE process, job, stdin_wr;
    DWORD pid;
    ULONGLONG stop_requested; /* tick count, 0 if not stopping */
    ULONGLONG last_cpu, last_wall;
    ULONGLONG next_trim; /* tick count, 0 while the game is loading or visible */
    unsigned picture_version;
    char *log[LOG_LINES];
    unsigned log_version;
};

static Instance *g_instances[MAX_INSTANCES];
static int g_count;
static CRITICAL_SECTION g_prepare_lock; /* two instances must not download the same file at once */

static CRITICAL_SECTION g_slot_lock; /* guards g_slots; never taken while holding an instance lock */
static CONDITION_VARIABLE g_slot_free;
static struct {
    const Instance *owner;
    ULONGLONG since;
} g_slots[LOADING_SLOTS];

const char *state_text(InstanceState s)
{
    static const char *const names[] = {"Stopped", "Waiting", "Preparing", "Loading", "Main menu", "Connecting",
                                        "In world", "Disconnected", "Stopping", "Failed"};
    return names[s];
}

/* ---- configuration ---- */

const char *config_problem(const InstanceConfig *c)
{
    if (!valid_instance_name(c->name))
        return "Names can use letters, numbers, spaces, - and _ (up to 48 characters).";
    if (!valid_version(c->version))
        return "Enter a Minecraft version, for example 26.3.";
    if (!valid_username(c->username))
        return "Player names are 3 to 16 letters, numbers or underscores.";
    if (*c->server && !valid_server(c->server))
        return "Enter the server as host or host:port.";
    if (*c->account && !valid_account_id(c->account))
        return "The linked account is not valid. Choose it again.";
    if (*c->server && !*c->account && !is_loopback_server(c->server))
        return "Offline accounts can only join a server on this PC. Choose one of your Prism accounts instead.";
    if (c->max_heap_mb < 256 || c->max_heap_mb > 16384)
        return "The Java memory limit must be between 256 and 16384 MB.";
    return NULL;
}

static char *config_path(const char *name)
{
    return str_format("%s\\instances\\%s\\instance.json", hydra_home(), name);
}

char *instance_dir_for(const char *name)
{
    return str_format("%s\\instances\\%s\\game", hydra_home(), name);
}

char *instance_dir(const Instance *in) { return instance_dir_for(in->cfg.name); }

static bool save_config(const InstanceConfig *c)
{
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_str(doc, root, "version", c->version);
    yyjson_mut_obj_add_str(doc, root, "username", c->username);
    yyjson_mut_obj_add_str(doc, root, "account", c->account);
    yyjson_mut_obj_add_str(doc, root, "server", c->server);
    yyjson_mut_obj_add_int(doc, root, "max_heap_mb", c->max_heap_mb);
    yyjson_mut_obj_add_bool(doc, root, "low_graphics", c->low_graphics);
    yyjson_mut_obj_add_bool(doc, root, "vulkan", c->vulkan);
    size_t len = 0;
    char *text = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY, &len);
    char *path = config_path(c->name);
    bool ok = text && file_write(path, text, len);
    free(path);
    free(text);
    yyjson_mut_doc_free(doc);
    return ok;
}

static bool load_config(const char *name, InstanceConfig *c)
{
    size_t len = 0;
    char *path = config_path(name), *text = file_read(path, &len);
    yyjson_doc *doc = text ? yyjson_read(text, len, 0) : NULL;
    yyjson_val *root = yyjson_doc_get_root(doc);
    const char *version = yyjson_get_str(yyjson_obj_get(root, "version"));
    const char *username = yyjson_get_str(yyjson_obj_get(root, "username"));
    const char *account = yyjson_get_str(yyjson_obj_get(root, "account"));
    const char *server = yyjson_get_str(yyjson_obj_get(root, "server"));
    memset(c, 0, sizeof *c);
    snprintf(c->name, sizeof c->name, "%s", name);
    snprintf(c->version, sizeof c->version, "%s", version ? version : "");
    snprintf(c->username, sizeof c->username, "%s", username ? username : "");
    snprintf(c->account, sizeof c->account, "%s", account ? account : "");
    snprintf(c->server, sizeof c->server, "%s", server ? server : "");
    c->max_heap_mb = yyjson_get_int(yyjson_obj_get(root, "max_heap_mb"));
    c->low_graphics = yyjson_get_bool(yyjson_obj_get(root, "low_graphics"));
    c->vulkan = yyjson_get_bool(yyjson_obj_get(root, "vulkan"));
    yyjson_doc_free(doc);
    free(text);
    free(path);
    return config_problem(c) == NULL;
}

static Instance *add_instance(const InstanceConfig *cfg)
{
    if (g_count == MAX_INSTANCES)
        return NULL;
    Instance *in = calloc(1, sizeof *in);
    if (!in)
        return NULL;
    in->cfg = *cfg;
    InitializeCriticalSection(&in->lock);
    g_instances[g_count++] = in;
    return in;
}

void instances_init(void)
{
    InitializeCriticalSection(&g_prepare_lock);
    InitializeCriticalSection(&g_slot_lock);
    InitializeConditionVariable(&g_slot_free);
    minecraft_home(); /* fill the path caches before any thread starts */
    char *pattern = str_format("%s\\instances\\*", hydra_home());
    wchar_t *wpattern = to_wide(pattern);
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW(wpattern, &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            char *name = from_wide(fd.cFileName);
            InstanceConfig cfg;
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && valid_instance_name(name)
                && load_config(name, &cfg))
                add_instance(&cfg);
            free(name);
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
    free(wpattern);
    free(pattern);
}

int instance_count(void) { return g_count; }
Instance *instance_at(int i) { return i >= 0 && i < g_count ? g_instances[i] : NULL; }
const InstanceConfig *instance_config(const Instance *in) { return &in->cfg; }

Instance *instance_find(const char *name)
{
    for (int i = 0; i < g_count; i++)
        if (_stricmp(g_instances[i]->cfg.name, name) == 0)
            return g_instances[i];
    return NULL;
}

void config_from_prism(const PrismInstance *p, InstanceConfig *c)
{
    char base[41];
    memset(c, 0, sizeof *c);
    prism_suggest_name(p, base, sizeof base);
    snprintf(c->name, sizeof c->name, "%s", base);
    for (int i = 2; instance_find(c->name); i++)
        snprintf(c->name, sizeof c->name, "%s %d", base, i);
    snprintf(c->version, sizeof c->version, "%s", p->version);
    snprintf(c->username, sizeof c->username, "Player");
    /* Prism limits are usually set for playing one account in the foreground. */
    c->max_heap_mb = p->max_heap_mb >= 256 && p->max_heap_mb < 2048 ? p->max_heap_mb : 2048;
}

Instance *instance_create(const InstanceConfig *cfg, char err[HY_ERR_MAX])
{
    const char *problem = config_problem(cfg);
    if (!problem && !mod_for_version(cfg->version))
        problem = "Hydra supports Minecraft " SUPPORTED_VERSIONS ".";
    char *path = config_path(cfg->name);
    Instance *in = NULL;
    if (problem)
        snprintf(err, HY_ERR_MAX, "%s", problem);
    else if (instance_find(cfg->name) || file_exists(path))
        snprintf(err, HY_ERR_MAX, "An instance called %s already exists.", cfg->name);
    else if (g_count == MAX_INSTANCES)
        snprintf(err, HY_ERR_MAX, "There is a limit of %d instances.", MAX_INSTANCES);
    else if (!save_config(cfg))
        snprintf(err, HY_ERR_MAX, "Could not save %s", path);
    else if ((in = add_instance(cfg)) != NULL) {
        char *dir = instance_dir(in), *mods = str_format("%s\\mods", dir);
        make_dirs(mods);
        free(mods);
        free(dir);
    }
    free(path);
    return in;
}

bool instance_update(Instance *in, const InstanceConfig *cfg, char err[HY_ERR_MAX])
{
    const char *problem = config_problem(cfg);
    if (!problem && !mod_for_version(cfg->version))
        problem = "Hydra supports Minecraft " SUPPORTED_VERSIONS ".";
    if (!problem && instance_running(in))
        problem = "Stop the instance before changing it.";
    if (!problem && strcmp(cfg->name, in->cfg.name) != 0)
        problem = "The name cannot be changed.";
    if (!problem && !save_config(cfg))
        problem = "Could not save the settings.";
    if (problem) {
        snprintf(err, HY_ERR_MAX, "%s", problem);
        return false;
    }
    in->cfg = *cfg;
    return true;
}

bool instance_delete(Instance *in, char err[HY_ERR_MAX])
{
    if (instance_running(in)) {
        snprintf(err, HY_ERR_MAX, "Stop the instance before deleting it.");
        return false;
    }
    char *dir = str_format("%s\\instances\\%s", hydra_home(), in->cfg.name);
    bool ok = file_recycle(dir);
    if (!ok)
        snprintf(err, HY_ERR_MAX, "Could not move %s to the Recycle Bin. A file in it may be open.", dir);
    free(dir);
    if (!ok)
        return false;
    int i = 0;
    while (g_instances[i] != in)
        i++;
    g_count--;
    memmove(&g_instances[i], &g_instances[i + 1], (size_t)(g_count - i) * sizeof *g_instances);
    if (in->thread)
        CloseHandle(in->thread);
    DeleteCriticalSection(&in->lock);
    for (int l = 0; l < LOG_LINES; l++)
        free(in->log[l]);
    free(in);
    return true;
}

/* ---- running ---- */

static void add_log(Instance *in, const char *line)
{
    EnterCriticalSection(&in->lock);
    unsigned slot = in->log_version % LOG_LINES;
    free(in->log[slot]);
    in->log[slot] = str_dup(line);
    in->log_version++;
    LeaveCriticalSection(&in->lock);
}

static void set_state(Instance *in, InstanceState state, const char *detail)
{
    EnterCriticalSection(&in->lock);
    in->state = state;
    snprintf(in->detail, sizeof in->detail, "%s", detail);
    LeaveCriticalSection(&in->lock);
}

static bool stop_requested(Instance *in)
{
    EnterCriticalSection(&in->lock);
    bool stop = in->stop_requested != 0;
    LeaveCriticalSection(&in->lock);
    return stop;
}

/* Waits for a turn to load. A game that hangs while loading loses its turn after a while. */
static bool take_loading_slot(Instance *in)
{
    bool taken = false;
    EnterCriticalSection(&g_slot_lock);
    while (!taken && !stop_requested(in)) {
        for (int i = 0; i < LOADING_SLOTS && !taken; i++) {
            if (!g_slots[i].owner || GetTickCount64() - g_slots[i].since > LOADING_TIMEOUT_MS) {
                g_slots[i].owner = in;
                g_slots[i].since = GetTickCount64();
                taken = true;
            }
        }
        if (!taken)
            SleepConditionVariableCS(&g_slot_free, &g_slot_lock, 250);
    }
    LeaveCriticalSection(&g_slot_lock);
    return taken;
}

static void release_loading_slot(const Instance *in)
{
    EnterCriticalSection(&g_slot_lock);
    for (int i = 0; i < LOADING_SLOTS; i++) {
        if (g_slots[i].owner == in) {
            g_slots[i].owner = NULL;
            WakeAllConditionVariable(&g_slot_free);
        }
    }
    LeaveCriticalSection(&g_slot_lock);
}

static void handle_status(Instance *in, const char *json)
{
    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);
    yyjson_val *root = yyjson_doc_get_root(doc);
    const char *state = yyjson_get_str(yyjson_obj_get(root, "state"));
    if (yyjson_get_bool(yyjson_obj_get(root, "picture"))) {
        EnterCriticalSection(&in->lock);
        in->picture_version++;
        in->next_trim = 0; /* drawing brought memory back into RAM */
        LeaveCriticalSection(&in->lock);
    }
    if (state) {
        static const struct { const char *text; InstanceState state; } map[] = {
            {"loading", ST_LOADING}, {"menu", ST_MENU}, {"connecting", ST_CONNECTING},
            {"in_world", ST_IN_WORLD}, {"disconnected", ST_DISCONNECTED}};
        EnterCriticalSection(&in->lock);
        in->visible = yyjson_get_bool(yyjson_obj_get(root, "visible"));
        for (size_t i = 0; i < sizeof map / sizeof *map && in->state != ST_STOPPING; i++) {
            if (strcmp(state, map[i].text) != 0)
                continue;
            const char *reason = yyjson_get_str(yyjson_obj_get(root, "reason"));
            in->state = map[i].state;
            if (in->state == ST_IN_WORLD)
                snprintf(in->detail, sizeof in->detail, "%.0f HP at %.0f, %.0f, %.0f",
                         yyjson_get_num(yyjson_obj_get(root, "health")), yyjson_get_num(yyjson_obj_get(root, "x")),
                         yyjson_get_num(yyjson_obj_get(root, "y")), yyjson_get_num(yyjson_obj_get(root, "z")));
            else
                snprintf(in->detail, sizeof in->detail, "%s", reason ? reason : "");
        }
        LeaveCriticalSection(&in->lock);
        if (strcmp(state, "in_world") == 0 || strcmp(state, "menu") == 0 || strcmp(state, "disconnected") == 0)
            release_loading_slot(in);
    }
    yyjson_doc_free(doc);
}

static void read_output(Instance *in, HANDLE pipe)
{
    char buf[4096], *line = malloc(LINE_MAX_LEN + 1);
    size_t len = 0;
    DWORD n;
    while (line && ReadFile(pipe, buf, sizeof buf, &n, NULL) && n > 0) {
        for (DWORD i = 0; i < n; i++) {
            if (buf[i] != '\n') {
                if (len < LINE_MAX_LEN && buf[i] != '\r')
                    line[len++] = buf[i];
                continue;
            }
            line[len] = '\0';
            len = 0;
            if (strncmp(line, "@hydra ", 7) == 0)
                handle_status(in, line + 7);
            else
                add_log(in, line);
        }
    }
    free(line);
}

/* Starts the game with only its own pipe ends inherited, inside a job that dies with the launcher. */
static bool spawn_game(Instance *in, const char *cmd, const char *dir, HANDLE *out_rd, char err[HY_ERR_MAX])
{
    SECURITY_ATTRIBUTES sa = {.nLength = sizeof sa, .bInheritHandle = TRUE};
    HANDLE in_rd = NULL, in_wr = NULL, rd = NULL, wr = NULL, job = NULL;
    STARTUPINFOEXW si = {.StartupInfo.cb = sizeof si};
    PROCESS_INFORMATION pi = {0};
    SIZE_T attr_size = 0;
    bool ok = false;

    InitializeProcThreadAttributeList(NULL, 1, 0, &attr_size);
    si.lpAttributeList = calloc(1, attr_size);
    if (!si.lpAttributeList || !InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &attr_size)) {
        free(si.lpAttributeList);
        snprintf(err, HY_ERR_MAX, "Could not prepare the game process");
        return false;
    }
    wchar_t *wcmd = to_wide(cmd), *wdir = to_wide(dir);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit = {
        .BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE};

    if (CreatePipe(&in_rd, &in_wr, &sa, 0) && CreatePipe(&rd, &wr, &sa, 0)
        && SetHandleInformation(in_wr, HANDLE_FLAG_INHERIT, 0) && SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0)
        && (job = CreateJobObjectW(NULL, NULL)) != NULL
        && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof limit)) {
        HANDLE inherit[] = {in_rd, wr};
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = in_rd;
        si.StartupInfo.hStdOutput = wr;
        si.StartupInfo.hStdError = wr;
        ok = UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                       inherit, sizeof inherit, NULL, NULL)
            && CreateProcessW(NULL, wcmd, NULL, NULL, TRUE,
                              CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT,
                              NULL, wdir, &si.StartupInfo, &pi);
        if (ok && !AssignProcessToJobObject(job, pi.hProcess)) {
            TerminateProcess(pi.hProcess, 1);
            ok = false;
        }
    }
    if (ok) {
        EnterCriticalSection(&in->lock);
        in->process = pi.hProcess;
        in->job = job;
        in->stdin_wr = in_wr;
        in->pid = pi.dwProcessId;
        in->last_cpu = in->last_wall = 0;
        LeaveCriticalSection(&in->lock);
        ResumeThread(pi.hThread);
        *out_rd = rd;
    } else {
        snprintf(err, HY_ERR_MAX, "Could not start Java (error %lu).",
                 GetLastError());
        if (pi.hProcess) CloseHandle(pi.hProcess);
        if (job) CloseHandle(job);
        if (in_wr) CloseHandle(in_wr);
        if (rd) CloseHandle(rd);
    }
    if (pi.hThread) CloseHandle(pi.hThread);
    if (in_rd) CloseHandle(in_rd);
    if (wr) CloseHandle(wr);
    DeleteProcThreadAttributeList(si.lpAttributeList);
    free(si.lpAttributeList);
    free(wcmd);
    free(wdir);
    return ok;
}

/* hydra.exe carries the mod inside itself; the command-line tool reads it from the file next to it. */
static bool install_mod(const char *version, const char *to, char err[HY_ERR_MAX])
{
    const char *build = mod_for_version(version);
    if (!build) {
        snprintf(err, HY_ERR_MAX, "Hydra does not support Minecraft %s", version);
        return false;
    }
    char *id = str_format("MOD_%s", build);
    for (char *p = id; *p; p++)
        if (*p == '.' || *p == '-')
            *p = '_';
    wchar_t *wid = to_wide(id), wexe[MAX_PATH];
    HRSRC res = FindResourceW(NULL, wid, L"JAR");
    HGLOBAL mem = res ? LoadResource(NULL, res) : NULL;
    const void *data = mem ? LockResource(mem) : NULL;
    free(wid);
    free(id);
    /* Left alone when unchanged, so its date does not invalidate the startup cache. */
    char sum[41];
    size_t len = data ? SizeofResource(NULL, res) : 0;
    bool found = data != NULL;
    bool ok = found && ((sha1_hex(data, len, sum) && file_sha1_matches(to, sum)) || file_write(to, data, len));
    DWORD n = found ? 0 : GetModuleFileNameW(NULL, wexe, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        char *exe = from_wide(wexe);
        *strrchr(exe, '\\') = '\0';
        char *from = str_format("%s\\hydra-mod-%s.jar", exe, build);
        char *jar = file_read(from, &len);
        found = jar != NULL;
        ok = found && ((sha1_hex(jar, len, sum) && file_sha1_matches(to, sum)) || file_write(to, jar, len));
        free(jar);
        free(from);
        free(exe);
    }
    if (!found)
        snprintf(err, HY_ERR_MAX, "The Hydra mod for Minecraft %s is missing", version);
    else if (!ok)
        snprintf(err, HY_ERR_MAX, "Could not write %s", to);
    return ok;
}

/* Puts the Hydra mod in place, and first-run options so no welcome screen blocks a hidden game. */
static bool prepare_game_dir(const InstanceConfig *cfg, const char *dir, char err[HY_ERR_MAX])
{
    static const char defaults[] =
        "onboardAccessibility:false\nskipMultiplayerWarning:true\ntutorialStep:none\n"
        "graphicsPreset:\"custom\"\n" /* any other preset replaces the distances below */
        "renderDistance:6\nsimulationDistance:5\nmaxFps:60\n";
    char *mod = str_format("%s\\mods\\hydra-mod.jar", dir);
    char *options = str_format("%s\\options.txt", dir);
    bool ok = install_mod(cfg->version, mod, err);
    if (ok && !file_exists(options) && !file_write(options, defaults, sizeof defaults - 1)) {
        snprintf(err, HY_ERR_MAX, "Could not write %s", options);
        ok = false;
    }
    ok = ok && options_set_low_graphics(dir, cfg->low_graphics, version_number(cfg->version), err);
    if (ok && version_number(cfg->version) >= VERSION(26, 2, 0)) /* older versions only have OpenGL */
        ok = options_set_vulkan(dir, cfg->vulkan, err);
    free(options);
    free(mod);
    return ok;
}

/* The cache only fits one set of mods, so its name depends on them. Removes caches for other sets. */
static char *class_cache_path(const char *dir)
{
    unsigned long long h = 14695981039346656037ull; /* FNV-1a over the mod list */
    WIN32_FIND_DATAW fd;
    char *pattern = str_format("%s\\mods\\*.jar", dir), *path;
    wchar_t *w = to_wide(pattern);
    HANDLE find = FindFirstFileW(w, &fd); /* NTFS lists names in a fixed order */
    free(w);
    free(pattern);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            const DWORD facts[] = {fd.nFileSizeLow, fd.ftLastWriteTime.dwLowDateTime, fd.ftLastWriteTime.dwHighDateTime};
            for (const wchar_t *p = fd.cFileName; *p; p++)
                h = (h ^ *p) * 1099511628211ull;
            for (int i = 0; i < 3; i++)
                h = (h ^ facts[i]) * 1099511628211ull;
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
    path = str_format("%s\\hydra-classes-%016llx.jsa", dir, h);
    pattern = str_format("%s\\hydra-classes-*.jsa", dir);
    w = to_wide(pattern);
    find = FindFirstFileW(w, &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            char *name = from_wide(fd.cFileName), *old = str_format("%s\\%s", dir, name);
            wchar_t *wold = to_wide(old);
            if (_stricmp(old, path) != 0)
                DeleteFileW(wold);
            free(wold);
            free(old);
            free(name);
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
    free(w);
    free(pattern);
    return path;
}

static bool report_progress(void *ctx, const char *text)
{
    Instance *in = ctx;
    EnterCriticalSection(&in->lock);
    bool go_on = in->stop_requested == 0;
    if (go_on)
        snprintf(in->detail, sizeof in->detail, "%s", text);
    LeaveCriticalSection(&in->lock);
    return go_on;
}

/* Commands are a few bytes, so the write cannot block on a full pipe in practice. Caller holds the lock. */
static void send_command(Instance *in, const char *line)
{
    DWORD n;
    if (in->stdin_wr)
        WriteFile(in->stdin_wr, line, (DWORD)strlen(line), &n, NULL);
}

static DWORD WINAPI run_instance(void *arg)
{
    Instance *in = arg;
    char err[HY_ERR_MAX] = "";
    char *dir = instance_dir(in), *cmd = NULL, *token = NULL, *cache = NULL, name[17];
    HANDLE out = NULL;
    LaunchSpec spec = {.version = in->cfg.version, .username = in->cfg.username, .server = in->cfg.server,
                       .game_dir = dir, .max_heap_mb = in->cfg.max_heap_mb,
                       .progress = report_progress, .progress_ctx = in};

    if (!take_loading_slot(in)) {
        set_state(in, ST_STOPPED, "");
        free(dir);
        return 0;
    }
    EnterCriticalSection(&in->lock);
    if (in->state == ST_QUEUED)
        in->state = ST_PREPARING;
    LeaveCriticalSection(&in->lock);

    snprintf(name, sizeof name, "%s", in->cfg.username);
    bool account_ok = in->prepare_only || !*in->cfg.account || prism_login(in->cfg.account, name, &token, err);
    if (token) {
        spec.username = name; /* follows a rename */
        spec.uuid = in->cfg.account;
        spec.access_token = token;
    }
    bool turn = false;
    while (account_ok && !(turn = TryEnterCriticalSection(&g_prepare_lock)) && report_progress(in, "Waiting for another download"))
        Sleep(100);
    if (turn)
        report_progress(in, "");
    if (turn && prepare_game_dir(&in->cfg, dir, err)) {
        cache = class_cache_path(dir);
        spec.class_cache = cache;
        cmd = game_command_line(&spec, err);
    }
    if (turn)
        LeaveCriticalSection(&g_prepare_lock);

    if (stop_requested(in)) {
        set_state(in, ST_STOPPED, "");
    } else if (cmd && in->prepare_only) {
        set_state(in, ST_STOPPED, "Ready to start");
    } else if (!cmd || !spawn_game(in, cmd, dir, &out, err)) {
        add_log(in, err);
        set_state(in, ST_FAILED, err);
    } else {
        EnterCriticalSection(&in->lock);
        if (in->stop_requested)
            send_command(in, "stop\n"); /* asked while there was no process to tell */
        else
            in->state = ST_LOADING;
        in->detail[0] = '\0';
        LeaveCriticalSection(&in->lock);
        secret_free(cmd);
        secret_free(token);
        cmd = token = NULL;
        read_output(in, out);
        CloseHandle(out);
        DWORD code = 0;
        WaitForSingleObject(in->process, INFINITE);
        GetExitCodeProcess(in->process, &code);

        EnterCriticalSection(&in->lock);
        bool wanted = in->stop_requested != 0;
        CloseHandle(in->process);
        CloseHandle(in->stdin_wr);
        CloseHandle(in->job);
        in->process = in->stdin_wr = in->job = NULL;
        in->pid = 0;
        in->visible = false;
        in->picture_version = 0;
        LeaveCriticalSection(&in->lock);
        if (wanted || code == 0) {
            set_state(in, ST_STOPPED, "");
        } else {
            snprintf(err, sizeof err, "The game exited with code %lu. See the log.", code);
            set_state(in, ST_FAILED, err);
        }
    }
    release_loading_slot(in);
    secret_free(cmd);
    secret_free(token);
    free(cache);
    free(dir);
    return 0;
}

bool instance_running(Instance *in)
{
    return in->thread && WaitForSingleObject(in->thread, 0) == WAIT_TIMEOUT;
}

static bool start_thread(Instance *in, bool prepare_only, char err[HY_ERR_MAX])
{
    if (instance_running(in)) {
        snprintf(err, HY_ERR_MAX, "%s is already running.", in->cfg.name);
        return false;
    }
    if (in->thread)
        CloseHandle(in->thread);
    EnterCriticalSection(&in->lock);
    in->stop_requested = 0;
    in->visible = false;
    in->next_trim = 0;
    LeaveCriticalSection(&in->lock);
    set_state(in, ST_QUEUED, "");
    in->prepare_only = prepare_only;
    in->thread = CreateThread(NULL, 0, run_instance, in, 0, NULL);
    if (!in->thread) {
        snprintf(err, HY_ERR_MAX, "Could not start a thread (error %lu)", GetLastError());
        set_state(in, ST_FAILED, err);
        return false;
    }
    return true;
}

bool instance_start(Instance *in, char err[HY_ERR_MAX]) { return start_thread(in, false, err); }
bool instance_prepare(Instance *in, char err[HY_ERR_MAX]) { return start_thread(in, true, err); }

void instance_stop(Instance *in)
{
    if (!instance_running(in))
        return;
    EnterCriticalSection(&in->lock);
    if (!in->stop_requested) {
        in->stop_requested = GetTickCount64();
        in->state = ST_STOPPING;
        in->detail[0] = '\0';
        send_command(in, "stop\n");
    }
    LeaveCriticalSection(&in->lock);
}

void instance_set_visible(Instance *in, bool visible)
{
    EnterCriticalSection(&in->lock);
    if (visible && in->pid)
        AllowSetForegroundWindow(in->pid); /* lets the game window come to the front */
    send_command(in, visible ? "show\n" : "hide\n");
    LeaveCriticalSection(&in->lock);
}

void instance_request_picture(Instance *in)
{
    EnterCriticalSection(&in->lock);
    if (!in->visible && !in->stop_requested)
        send_command(in, "picture\n");
    LeaveCriticalSection(&in->lock);
}

char *instance_picture(const Instance *in)
{
    char *dir = instance_dir(in), *path = str_format("%s\\hydra-picture.png", dir);
    free(dir);
    return path;
}

static ULONGLONG filetime_value(FILETIME t)
{
    return ((ULONGLONG)t.dwHighDateTime << 32) | t.dwLowDateTime;
}

/* Moves the memory a hidden game is not using out of RAM. Windows brings back whatever the game touches again.
 * Caller holds the lock. */
static void trim_hidden_game(Instance *in)
{
    bool idle = !in->visible && (in->state == ST_IN_WORLD || in->state == ST_MENU || in->state == ST_DISCONNECTED);
    ULONGLONG now = GetTickCount64();
    if (!idle) {
        in->next_trim = 0;
    } else if (!in->next_trim) {
        in->next_trim = now + TRIM_DELAY_MS;
    } else if (now >= in->next_trim) {
        EmptyWorkingSet(in->process); /* only an optimization, so a failure does not matter */
        in->next_trim = now + TRIM_INTERVAL_MS;
    }
}

/* Private memory in RAM, the number Task Manager shows. Windows before 10 22H2 only tells how much is reserved. */
static double private_ram_mb(HANDLE process)
{
    PROCESS_MEMORY_COUNTERS_EX2 now = {.cb = sizeof now};
    if (GetProcessMemoryInfo(process, (PROCESS_MEMORY_COUNTERS *)&now, sizeof now))
        return (double)now.PrivateWorkingSetSize / (1024.0 * 1024.0);
    PROCESS_MEMORY_COUNTERS_EX old = {.cb = sizeof old};
    if (GetProcessMemoryInfo(process, (PROCESS_MEMORY_COUNTERS *)&old, sizeof old))
        return (double)old.PrivateUsage / (1024.0 * 1024.0);
    return 0;
}

InstanceStatus instance_status(Instance *in)
{
    InstanceStatus s = {0};
    EnterCriticalSection(&in->lock);
    if (in->stop_requested && in->job && GetTickCount64() - in->stop_requested > STOP_TIMEOUT_MS)
        TerminateJobObject(in->job, 1);
    s.state = in->state;
    s.visible = in->visible;
    s.pid = in->pid;
    s.log_version = in->log_version;
    s.picture_version = in->picture_version;
    memcpy(s.detail, in->detail, sizeof s.detail);
    if (in->process) {
        trim_hidden_game(in);
        s.ram_mb = private_ram_mb(in->process);
        FILETIME created, exited, kernel, user, now;
        if (GetProcessTimes(in->process, &created, &exited, &kernel, &user)) {
            GetSystemTimeAsFileTime(&now);
            ULONGLONG cpu = filetime_value(kernel) + filetime_value(user), wall = filetime_value(now);
            if (in->last_wall && wall > in->last_wall)
                s.cpu_percent = 100.0 * (double)(cpu - in->last_cpu) / (double)(wall - in->last_wall)
                              / (double)GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
            in->last_cpu = cpu;
            in->last_wall = wall;
        }
    }
    LeaveCriticalSection(&in->lock);
    return s;
}

char *instance_log(Instance *in)
{
    StrBuf sb = {0};
    sb_append(&sb, "");
    EnterCriticalSection(&in->lock);
    unsigned end = in->log_version, start = end > LOG_LINES ? end - LOG_LINES : 0;
    for (unsigned i = start; i < end; i++) {
        sb_append(&sb, in->log[i % LOG_LINES]);
        sb_append(&sb, "\r\n");
    }
    LeaveCriticalSection(&in->lock);
    return sb.data;
}

void instances_shutdown(void)
{
    for (int i = 0; i < g_count; i++)
        instance_stop(g_instances[i]);
    for (int i = 0; i < g_count; i++) {
        while (instance_running(g_instances[i])) {
            instance_status(g_instances[i]); /* enforces the stop timeout */
            Sleep(50);
        }
    }
}
