/*
 * leak_stress.c — Synthetic memory hog for testing RESCUE
 *
 * Compile: gcc -O0 -o leak_stress leak_stress.c
 * Run:     ./leak_stress
 *
 * This program allocates memory in a loop, simulating a memory leak.
 * It grows by ~10MB every 2 seconds until killed or OOM'd.
 * Watch RESCUE detect and handle it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

#define ALLOC_SIZE (10 * 1024 * 1024)  /* 10 MB */
#define STEP_DELAY_S 2

static volatile int running = 1;

static void handle_signal(int sig) {
    (void)sig;
    running = 0;
    fprintf(stderr, "\n[leak_stress] Caught signal, exiting gracefully\n");
}

int main(void) {
    signal(SIGTERM, handle_signal);
    signal(SIGINT, handle_signal);

    fprintf(stderr, "[leak_stress] Starting memory leak simulation (PID %d)\n", getpid());
    fprintf(stderr, "[leak_stress] Allocating %d MB every %d seconds\n",
            ALLOC_SIZE / (1024 * 1024), STEP_DELAY_S);

    size_t total = 0;
    int count = 0;

    while (running) {
        void *p = malloc(ALLOC_SIZE);
        if (!p) {
            fprintf(stderr, "[leak_stress] malloc failed at %zu MB (OOM likely)\n",
                    total / (1024 * 1024));
            break;
        }
        memset(p, 0xAA, ALLOC_SIZE);
        total += ALLOC_SIZE;
        count++;
        fprintf(stderr, "[leak_stress] Alloc #%d: total = %zu MB\n",
                count, total / (1024 * 1024));
        sleep(STEP_DELAY_S);
    }

    fprintf(stderr, "[leak_stress] Exiting. Total allocated: %zu MB across %d blocks\n",
            total / (1024 * 1024), count);
    return 0;
}
