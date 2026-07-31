#include "log.h"
#include <stdarg.h>
#include <sys/stat.h>

#define MAX_LOG_SIZE (10 * 1024 * 1024)

static FILE *log_fp = NULL;
static char log_path[512] = {0};
static int write_count = 0;

static void mkdir_p(char *path) {
    for (char *p = path + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(path, 0755);
            *p = '/';
        }
    }
    mkdir(path, 0755);
}

void log_init(const char *path) {
    strncpy(log_path, path, sizeof(log_path) - 1);

    char dir[512];
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) {
        *slash = '\0';
        if (dir[0]) mkdir_p(dir);
    }

    log_fp = fopen(path, "a");
    if (!log_fp) {
        fprintf(stderr, "[log] Could not open %s: %s\n", path, strerror(errno));
    }
}

void log_reopen(void) {
    if (log_fp) fclose(log_fp);
    log_fp = NULL;
    if (log_path[0]) {
        log_fp = fopen(log_path, "a");
        if (log_fp) {
            fprintf(stderr, "[log] Reopened %s\n", log_path);
            log_write("log reopened");
        }
    }
}

static void log_rotate(void) {
    if (!log_fp || !log_path[0]) return;
    fclose(log_fp);
    log_fp = NULL;

    char old[600], newer[600];
    for (int i = 3; i >= 1; i--) {
        snprintf(old, sizeof(old), "%s.%d", log_path, i);
        struct stat st;
        if (stat(old, &st) == 0) {
            if (i == 3) {
                remove(old);
            } else {
                snprintf(newer, sizeof(newer), "%s.%d", log_path, i + 1);
                rename(old, newer);
            }
        }
    }
    snprintf(newer, sizeof(newer), "%s.1", log_path);
    rename(log_path, newer);

    log_fp = fopen(log_path, "a");
    if (log_fp) {
        fprintf(stderr, "[log] Rotated (backup: %s)\n", newer);
        write_count = 0;
    }
}

void log_write(const char *format, ...) {
    if (!log_fp) return;

    if (++write_count >= 100) {
        write_count = 0;
        struct stat st;
        if (stat(log_path, &st) == 0 && st.st_size > MAX_LOG_SIZE) {
            log_rotate();
            if (!log_fp) return;
        }
    }

    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    fprintf(log_fp, "[%04d-%02d-%02d %02d:%02d:%02d] ",
            tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday,
            tm->tm_hour, tm->tm_min, tm->tm_sec);

    va_list args;
    va_start(args, format);
    vfprintf(log_fp, format, args);
    va_end(args);

    fprintf(log_fp, "\n");
    fflush(log_fp);
}

void log_close(void) {
    if (log_fp) {
        fclose(log_fp);
        log_fp = NULL;
    }
}
