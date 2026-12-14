// Verify DM_MTL_MAX_CONCURRENT_COMPILE enables MTLDevice.shouldMaximizeConcurrentCompilation by default and disables it when set to 0.
#include "../nvn/nvn_mtl.m"
#include <stdlib.h>

module_t *g_mod;
int g_nmod;
module_t *module_of(const void *p) { (void)p; return NULL; }
void *front_metal_layer(void) { return NULL; }
void svc_thread_dump(void) {}
uint64_t now_ns(void) { return bp_now(); }

static int g_checks, g_failed;
#define EXPECT_EQ(name, want, got) do { \
    int w_ = (int)(want), g_ = (int)(got); g_checks++; \
    printf("%s expected %d -> got %d %s\n", name, w_, g_, w_ == g_ ? "OK" : "FAIL"); \
    g_failed += w_ != g_; \
} while (0)

int main(void) { @autoreleasepool {
    const char *mc = getenv("DM_MTL_MAX_CONCURRENT_COMPILE");
    int want = (!mc || !*mc || atoi(mc) != 0);

    void *raw = mtl_device_classic();
    if (!raw || !g_dev) { fputs("FAIL: mtl_device_classic returned NULL\n", stderr); return 1; }
#if TARGET_OS_OSX
    if (@available(macOS 13.3, *)) {
        if ([g_dev respondsToSelector:@selector(shouldMaximizeConcurrentCompilation)])
            EXPECT_EQ("nvn_mtl shouldMaximizeConcurrentCompilation", want, g_dev.shouldMaximizeConcurrentCompilation);
    }
#endif
    printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed != 0;
} }
