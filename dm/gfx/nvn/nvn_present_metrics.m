#include <TargetConditionals.h>
#if TARGET_OS_OSX
#include "nvn_present_metrics.h"
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

enum { batch_size = 120, batch_limit = 120 };
_Atomic bool nvn_present_metrics_active;
static pthread_mutex_t metrics_lock = PTHREAD_MUTEX_INITIALIZER;
static int metrics_fd = -1;
static unsigned discarded, count, batches;
static uint64_t first_us, times[batch_size];

// Called once, before the renderer starts submitting drawables.
void nvn_present_metrics_open(const char *path) {
    if (!path || path[0] != '/') return;
    metrics_fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (metrics_fd >= 0)
        atomic_store_explicit(&nvn_present_metrics_active, true, memory_order_release);
}

static void metrics_stop(void) {
    atomic_store_explicit(&nvn_present_metrics_active, false, memory_order_relaxed);
    close(metrics_fd);
    metrics_fd = -1;
}

static void metrics_write(const char *line, size_t length) {
    ssize_t written;
    do { written = write(metrics_fd, line, length); } while (written < 0 && errno == EINTR);
    if (written != (ssize_t)length) metrics_stop();
}

static int compare_us(const void *a, const void *b) {
    uint64_t left = *(const uint64_t *)a, right = *(const uint64_t *)b;
    return (left > right) - (left < right);
}

static void report_cadence(void) {
    qsort(times, count, sizeof *times, compare_us);
    unsigned intervals = 0, long_gaps = 0;
    for (unsigned i = 1; i < count; ++i) {
        uint64_t gap = times[i] - times[i - 1];
        if (!gap) continue;  // Two drawables on the same display tick make one interval.
        times[intervals++] = gap;
        if (gap > 50000) ++long_gaps;
    }
    qsort(times, intervals, sizeof *times, compare_us);
    uint64_t p50 = intervals ? times[(intervals - 1) / 2] : 0;
    uint64_t p95 = intervals ? times[intervals - 1 - intervals / 20] : 0;
    uint64_t max = intervals ? times[intervals - 1] : 0;
    char line[128];
    int n = snprintf(line, sizeof line, "NXPM1 cadence %u %" PRIu64 " %" PRIu64 " %" PRIu64 " %u %u\n",
                     intervals, p50, p95, max, long_gaps, discarded);
    metrics_write(line, (size_t)n);
    count = discarded = 0;
    if (++batches == batch_limit && metrics_fd >= 0) metrics_stop();
}

void nvn_present_metrics_record(double seconds) {
    if (!(seconds >= 0 && seconds < 1e10)) return;
    uint64_t us = (uint64_t)llround(seconds * 1e6);
    pthread_mutex_lock(&metrics_lock);
    if (metrics_fd >= 0) {
        if (!us) ++discarded;
        else {
            times[count++] = us;
            if (!first_us || us < first_us) {
                first_us = us;
                char line[48];
                int n = snprintf(line, sizeof line, "NXPM1 first %" PRIu64 "\n", first_us);
                metrics_write(line, (size_t)n);
            }
        }
        if (count + discarded == batch_size && metrics_fd >= 0) report_cadence();
    }
    pthread_mutex_unlock(&metrics_lock);
}

#endif
