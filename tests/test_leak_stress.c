#include "../src/main.h"
#include "../src/util.h"
#include "../src/config.h"
#include "../src/process.h"
#include <stdlib.h>
#include <sys/wait.h>

static int test_child_leak_detection(void) {
    pid_t child = fork();
    if (child < 0) { perror("fork"); return 1; }

    if (child == 0) {
        size_t total = 0;
        void *ptrs[100];
        for (int i = 0; i < 30 && total < 300 * 1024 * 1024; i++) {
            size_t sz = 10 * 1024 * 1024;
            ptrs[i] = malloc(sz);
            if (ptrs[i]) {
                memset(ptrs[i], 0xAA, sz);
                total += sz;
            }
            usleep(200000);
        }
        for (int i = 0; i < 30 && ptrs[i]; i++) free(ptrs[i]);
        _exit(0);
    }

    usleep(500000);

    process_history_t ph;
    memset(&ph, 0, sizeof(ph));
    ph.pid = child;
    ph.active = true;
    ring_buffer_u64_init(&ph.rss_history);
    strcpy(ph.name, "leak_child");
    ph.sample_count = 0;

    bool detected = false;
    for (int i = 0; i < 15; i++) {
        char path[256];
        snprintf(path, sizeof(path), "/proc/%d/statm", child);
        FILE *fp = fopen(path, "r");
        if (!fp) { usleep(200000); continue; }
        unsigned long size, resident;
        if (fscanf(fp, "%lu %lu", &size, &resident) == 2) {
            uint64_t rss = resident * (uint64_t)sysconf(_SC_PAGESIZE);
            ring_buffer_u64_push(&ph.rss_history, rss);
            ph.sample_count++;

            if (ph.sample_count >= 5) {
                int cnt = ring_buffer_u64_count(&ph.rss_history);
                int head = ph.rss_history.head;
                int tail = (head - cnt + WINDOW_SIZE) % WINDOW_SIZE;
                uint64_t oldest = ph.rss_history.samples[tail];
                uint64_t newest = ph.rss_history.samples[(head - 1 + WINDOW_SIZE) % WINDOW_SIZE];
                if (oldest > 0 && newest > oldest) {
                    double growth = ((double)newest - (double)oldest) / (double)oldest * 100.0;
                    if (growth > 20.0) detected = true;
                }
            }
        }
        fclose(fp);
        usleep(200000);
    }

    int status;
    waitpid(child, &status, 0);

    if (detected) {
        printf("  PASS: child PID %d leak detected\n", child);
    } else {
        printf("  FAIL: child PID %d leak NOT detected\n", child);
        return 1;
    }

    uint64_t rss_kb = ph.rss_history.samples[(ph.rss_history.head - 1 + WINDOW_SIZE) % WINDOW_SIZE] / 1024;
    printf("  peak rss=%lu KB\n", (unsigned long)rss_kb);
    return 0;
}

int main(void) {
    printf("=== test_leak_stress ===\n");
    int ret = test_child_leak_detection();
    if (ret == 0) printf("=== All leak stress tests passed ===\n");
    return ret;
}
