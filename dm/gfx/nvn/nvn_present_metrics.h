#pragma once
#import <Metal/Metal.h>
#include <stdbool.h>
#include <stdatomic.h>

extern _Atomic bool nvn_present_metrics_active;
void nvn_present_metrics_open(const char *path);
void nvn_present_metrics_record(double seconds);

static inline void nvn_present_metrics_attach(id<MTLDrawable> drawable) {
    if (atomic_load_explicit(&nvn_present_metrics_active, memory_order_acquire))
        [drawable addPresentedHandler:^(id<MTLDrawable> d) { nvn_present_metrics_record(d.presentedTime); }];
}
