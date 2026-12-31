/* Command-line front end, used by the build and the end-to-end tests. */
#include "game.h"
#include "instance.h"
#include "prism.h"

#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int usage(void)
{
    fputs("hydra-cli list\n"
          "hydra-cli create <name> <version> <player> [server] [heap MB]\n"
          "hydra-cli run <name>...            then type: show|hide|stop|start|log|picture <name>, or quit\n"
          "hydra-cli link <name> <Prism account>\n"
          "hydra-cli prism                    lists Prism accounts and instances\n"
          "hydra-cli import <Prism instance> <Prism account>\n"
          "hydra-cli classpath <version> <output file>\n", stderr);
    return 2;
}

/* Writes a javac argument file. */
static int write_classpath(const char *version, const char *out)
{
    char err[HY_ERR_MAX] = "";
    char *cp = valid_version(version) ? game_classpath(version, err) : NULL;
    if (!cp) {
        fprintf(stderr, "%s\n", *err ? err : "Invalid version");
        return 1;
    }
    char *slashes = str_replace(cp, "\\", "/"), *text = str_format("-cp \"%s\"\n", slashes);
    bool ok = file_write(out, text, strlen(text));
    free(text);
    free(slashes);
    free(cp);
    return ok ? 0 : 1;
}

static bool set_account(InstanceConfig *c, const char *name)
{
    PrismAccount accounts[MAX_PRISM_ACCOUNTS];
    int n = prism_accounts(accounts, MAX_PRISM_ACCOUNTS);
    for (int i = 0; i < n; i++) {
        if (_stricmp(accounts[i].name, name) != 0)
            continue;
        memcpy(c->username, accounts[i].name, sizeof c->username);
        memcpy(c->account, accounts[i].uuid, sizeof c->account);
        return true;
    }
    fprintf(stderr, "No Prism account called %s\n", name);
    return false;
}

static int list_prism(void)
{
    static PrismInstance instances[MAX_PRISM_INSTANCES];
    PrismAccount accounts[MAX_PRISM_ACCOUNTS];
    int n = prism_accounts(accounts, MAX_PRISM_ACCOUNTS);
    for (int i = 0; i < n; i++)
        printf("account %s%s%s\n", accounts[i].name, accounts[i].active ? " (default)" : "",
               accounts[i].expired ? " (login expired)" : "");
    n = prism_instances(instances, MAX_PRISM_INSTANCES);
    for (int i = 0; i < n; i++)
        printf("instance %s | %s | %s\n", instances[i].folder, instances[i].version,
               instances[i].unsupported ? instances[i].unsupported : "can be imported");
    return 0;
}

static int import_prism(const char *folder, const char *account)
{
    static PrismInstance instances[MAX_PRISM_INSTANCES];
    int n = prism_instances(instances, MAX_PRISM_INSTANCES);
    for (int i = 0; i < n; i++) {
        PrismInstance *p = &instances[i];
        InstanceConfig c;
        CopyProgress progress = {0};
        char err[HY_ERR_MAX] = "";
        if (_stricmp(p->folder, folder) != 0)
            continue;
        if (p->unsupported) {
            fprintf(stderr, "%s cannot be imported: %s\n", folder, p->unsupported);
            return 1;
        }
        config_from_prism(p, &c);
        if (!set_account(&c, account))
            return 1;
        char *dir = instance_dir_for(c.name);
        bool ok = prism_copy(p, dir, &progress, err) && instance_create(&c, err);
        free(dir);
        printf("%s: %ld files, %ld MB, %ld skipped\n", ok ? "imported" : err, progress.files, progress.megabytes,
               progress.skipped);
        return ok ? 0 : 1;
    }
    fprintf(stderr, "No Prism instance called %s\n", folder);
    return 1;
}

static DWORD WINAPI print_status(void *arg)
{
    HANDLE stop = arg;
    do {
        for (int i = 0; i < instance_count(); i++) {
            Instance *in = instance_at(i);
            InstanceStatus s = instance_status(in);
            if (s.state != ST_STOPPED)
                printf("status %s | %s | visible=%d | %.0f MB | %.1f%% | %s | picture %u\n", instance_config(in)->name,
                       state_text(s.state), s.visible, s.ram_mb, s.cpu_percent, s.detail, s.picture_version);
        }
        fflush(stdout);
    } while (WaitForSingleObject(stop, 1000) == WAIT_TIMEOUT);
    return 0;
}

static int run(int count, char **names)
{
    char line[256], err[HY_ERR_MAX];
    for (int i = 0; i < count; i++) {
        Instance *in = instance_find(names[i]);
        if (!in || !instance_start(in, err)) {
            fprintf(stderr, "%s: %s\n", names[i], in ? err : "no such instance");
            instances_shutdown();
            return 1;
        }
    }
    HANDLE stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    HANDLE printer = stop ? CreateThread(NULL, 0, print_status, stop, 0, NULL) : NULL;
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (strcmp(line, "quit") == 0)
            break;
        char *name = strchr(line, ' ');
        if (name)
            *name++ = '\0';
        Instance *in = name ? instance_find(name) : NULL;
        if (!in) {
            fprintf(stderr, "no such instance\n");
        } else if (strcmp(line, "show") == 0 || strcmp(line, "hide") == 0) {
            instance_set_visible(in, line[0] == 's');
        } else if (strcmp(line, "picture") == 0) {
            instance_request_picture(in);
        } else if (strcmp(line, "stop") == 0) {
            instance_stop(in);
        } else if (strcmp(line, "start") == 0) {
            if (!instance_start(in, err))
                fprintf(stderr, "%s\n", err);
        } else if (strcmp(line, "log") == 0) {
            char *log = instance_log(in);
            fputs(log, stdout);
            free(log);
        }
    }
    /* It reads the instances and prints, so it has to be gone before either is torn down. */
    if (printer) {
        SetEvent(stop);
        WaitForSingleObject(printer, INFINITE);
        CloseHandle(printer);
    }
    if (stop)
        CloseHandle(stop);
    instances_shutdown();
    puts("all stopped");
    return 0;
}

int main(int argc, char **argv)
{
    SetConsoleOutputCP(CP_UTF8);
    if (argc < 2)
        return usage();
    instances_init();
    if (strcmp(argv[1], "classpath") == 0 && argc == 4)
        return write_classpath(argv[2], argv[3]);
    if (strcmp(argv[1], "run") == 0 && argc >= 3)
        return run(argc - 2, argv + 2);
    if (strcmp(argv[1], "prism") == 0)
        return list_prism();
    if (strcmp(argv[1], "import") == 0 && argc == 4)
        return import_prism(argv[2], argv[3]);
    if (strcmp(argv[1], "link") == 0 && argc == 4) {
        Instance *in = instance_find(argv[2]);
        char err[HY_ERR_MAX] = "no such instance";
        InstanceConfig c;
        if (in)
            c = *instance_config(in);
        if (in && set_account(&c, argv[3]) && instance_update(in, &c, err))
            return 0;
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    if (strcmp(argv[1], "list") == 0) {
        for (int i = 0; i < instance_count(); i++)
            puts(instance_config(instance_at(i))->name);
        return 0;
    }
    if (strcmp(argv[1], "create") == 0 && argc >= 5 && argc <= 7) {
        InstanceConfig c = {.vulkan = true, .max_heap_mb = argc > 6 ? atoi(argv[6]) : 1024};
        char err[HY_ERR_MAX] = "";
        snprintf(c.name, sizeof c.name, "%s", argv[2]);
        snprintf(c.version, sizeof c.version, "%s", argv[3]);
        snprintf(c.username, sizeof c.username, "%s", argv[4]);
        snprintf(c.server, sizeof c.server, "%s", argc > 5 ? argv[5] : "");
        if (instance_create(&c, err))
            return 0;
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    return usage();
}
