#include "process.h"
#include <stdlib.h>

static int cmp_rss_desc(const void *a, const void *b) {
    const process_info_t *pa = (const process_info_t *)a;
    const process_info_t *pb = (const process_info_t *)b;
    if (pb->rss_bytes > pa->rss_bytes) return 1;
    if (pb->rss_bytes < pa->rss_bytes) return -1;
    return 0;
}

int process_get_foreground_pid(void) {
    char buf[64];
    FILE *fp = popen("xdotool getactivewindow getwindowpid 2>/dev/null", "r");
    if (!fp) return -1;
    if (!fgets(buf, sizeof(buf), fp)) { pclose(fp); return -1; }
    pclose(fp);
    return atoi(buf);
}

static uint64_t read_file_u64(const char *path) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    char buf[64];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return 0;
    buf[n] = '\0';
    return (uint64_t)strtoull(buf, NULL, 10);
}

static void read_proc_statm(pid_t pid, uint64_t *rss_pages, uint64_t *vms_pages) {
    char path[MAX_PATH_LEN];
    snprintf(path, sizeof(path), "/proc/%d/statm", pid);
    FILE *fp = fopen(path, "r");
    if (!fp) { *rss_pages = 0; *vms_pages = 0; return; }
    unsigned long size, resident, shared, text, lib, data, dt;
    if (fscanf(fp, "%lu %lu %lu %lu %lu %lu %lu", &size, &resident, &shared, &text, &lib, &data, &dt) != 7) {
        *rss_pages = 0; *vms_pages = 0;
    } else {
        *vms_pages = size;
        *rss_pages = resident;
    }
    fclose(fp);
}

static void read_proc_status_name(pid_t pid, char *name, size_t name_len) {
    char path[MAX_PATH_LEN];
    snprintf(path, sizeof(path), "/proc/%d/status", pid);
    FILE *fp = fopen(path, "r");
    if (!fp) { name[0] = '\0'; return; }
    char line[256];
    while (fgets(line, sizeof(line), fp)) {
        if (strncmp(line, "Name:", 5) == 0) {
            char *p = line + 5;
            while (*p == ' ' || *p == '\t') p++;
            p[strcspn(p, "\n")] = '\0';
            strncpy(name, p, name_len - 1);
            name[name_len - 1] = '\0';
            fclose(fp);
            return;
        }
    }
    name[0] = '\0';
    fclose(fp);
}

static uint64_t read_proc_swap(pid_t pid) {
    char path[MAX_PATH_LEN];
    snprintf(path, sizeof(path), "/proc/%d/status", pid);
    FILE *fp = fopen(path, "r");
    if (!fp) return 0;
    char line[256];
    while (fgets(line, sizeof(line), fp)) {
        if (strncmp(line, "VmSwap:", 7) == 0) {
            unsigned long kb = 0;
            sscanf(line + 7, "%lu", &kb);
            fclose(fp);
            return (uint64_t)kb * 1024;
        }
    }
    fclose(fp);
    return 0;
}

static void read_oom(pid_t pid, int *score, int *adj) {
    char path[MAX_PATH_LEN];
    snprintf(path, sizeof(path), "/proc/%d/oom_score", pid);
    *score = (int)read_file_u64(path);
    snprintf(path, sizeof(path), "/proc/%d/oom_score_adj", pid);
    *adj = (int)read_file_u64(path);
}

static uint64_t get_cpu_ticks(pid_t pid) {
    char path[MAX_PATH_LEN];
    snprintf(path, sizeof(path), "/proc/%d/stat", pid);
    FILE *fp = fopen(path, "r");
    if (!fp) return 0;
    char buf[1024];
    if (!fgets(buf, sizeof(buf), fp)) { fclose(fp); return 0; }
    fclose(fp);
    char *sp = strrchr(buf, ')');
    if (!sp) return 0;
    sp += 2;
    unsigned long utime = 0, stime = 0;
    char *tok = sp;
    for (int i = 0; i < 11 && tok; i++) {
        while (*tok && !isspace((unsigned char)*tok)) tok++;
        while (*tok && isspace((unsigned char)*tok)) tok++;
        if (i == 11 - 2) utime = strtoul(tok, NULL, 10);
        if (i == 11 - 1) stime = strtoul(tok, NULL, 10);
    }
    return utime + stime;
}

static bool is_whitelisted(const char *name, const char list[][MAX_NAME_LEN], int count) {
    for (int i = 0; i < count; i++) {
        if (strcasecmp(name, list[i]) == 0) return true;
    }
    return false;
}

static priority_tier_t classify_process(const char *name, const rescue_config_t *cfg) {
    if (is_whitelisted(name, cfg->never_close, cfg->never_close_count))
        return PRIORITY_NEVER_CLOSE;
    if (is_whitelisted(name, cfg->close_first, cfg->close_first_count))
        return PRIORITY_CLOSE_FIRST;
    return PRIORITY_MIDDLE;
}

int process_enumerate(rescue_state_t *state) {
    DIR *d = opendir("/proc");
    if (!d) return -1;

    int fg_pid = process_get_foreground_pid();
    int count = 0;
    struct dirent *ent;

    while ((ent = readdir(d)) != NULL && count < MAX_PROCESSES) {
        if (!isdigit((unsigned char)ent->d_name[0])) continue;
        pid_t pid = (pid_t)atoi(ent->d_name);
        if (pid <= 1) continue;

        process_info_t *p = &state->processes[count];
        memset(p, 0, sizeof(*p));
        p->pid = pid;
        p->is_foreground = (pid == fg_pid);

        read_proc_status_name(pid, p->name, MAX_NAME_LEN);
        if (p->name[0] == '\0') continue;

        uint64_t rss_pages, vms_pages;
        read_proc_statm(pid, &rss_pages, &vms_pages);
        long page_size = sysconf(_SC_PAGESIZE);
        p->rss_bytes = rss_pages * (uint64_t)page_size;
        p->vms_bytes = vms_pages * (uint64_t)page_size;
        p->swap_bytes = read_proc_swap(pid);
        p->oom_score = 0;
        p->oom_score_adj = 0;
        read_oom(pid, &p->oom_score, &p->oom_score_adj);
        p->cpu_ticks = (int)get_cpu_ticks(pid);
        p->priority_tier = classify_process(p->name, &state->config);
        p->is_alive = true;

        count++;
    }
    closedir(d);

    state->process_count = count;
    qsort(state->processes, count, sizeof(process_info_t), cmp_rss_desc);
    process_update_priorities(state);
    return count;
}

void process_update_priorities(rescue_state_t *state) {
    for (int i = 0; i < state->process_count; i++) {
        state->processes[i].priority_tier =
            classify_process(state->processes[i].name, &state->config);
    }
}
