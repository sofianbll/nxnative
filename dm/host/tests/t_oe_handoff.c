// A priority-44 guest waking a same-core priority-41 notification thread must return
// when PopNotificationMessage blocks. The notification is produced only afterwards.
#include "../dm.h"
static void *test_guest_sym(const char *name);
#define guest_sym test_guest_sym
#include "../hle_thread.c"
#ifndef HLE_OE_SOURCE
#define HLE_OE_SOURCE "../hle_oe.c"
#endif
#include HLE_OE_SOURCE
#undef guest_sym
#include <assert.h>
#include <unistd.h>

void dm_audio_suspend(int on) { (void)on; }
void guest_clock_freeze_for(int reason, int on) { (void)reason; (void)on; }
void dm_gfx_suspend(int on) { (void)on; }
void dm_hid_opmode_changed(void) {}   // hle_hid.c: the npads follow the console mode (hle_oe.c dm_set_opmode); not exercised here
void dm_gfx_quit_begin(void) {}   // nvn_mtl.m: the pipeline archive starts writing as a program ends (hle_oe.c); no graphics here
int dm_sdk_ounce(void) { return 0; }   // No SDK module or docked display in this notification fixture.
int dm_vi_docked_res(int *w, int *h) { (void)w; (void)h; return 0; }
unsigned dm_account_pushed_users(int *active) { (void)active; return 0; }
void dm_host_shutdown_then(const char *why, void (*then)(void *), void *arg) { (void)why; (void)then; (void)arg; }
void save_sync_forget_exit(void) {}
int save_sync_choice_used(void) { return 0; }
int front_fullscreen_handoff(void) { return -1; }
void dm_host_shutdown(const char *why) { (void)why; }

static thr_t *producer, *worker;
static uint32_t event_read;
static _Atomic uint32_t received;
static _Atomic int notification_waiting;

typedef struct { uint32_t write, read; } test_event;
static uint32_t create_event(void *p, int mode, int interprocess) {
    assert(mode == 1 && interprocess);
    uint64_t r[32] = {0};
    assert(svc_thread(0x45, r) && !r[0]);
    *(test_event *)p = (test_event){(uint32_t)r[1], (uint32_t)r[2]};
    return 0;
}
static uint32_t writable_event(const void *p) { return ((const test_event *)p)->write; }
static void wait_event(void *p) {
    test_event *event = p;
    uint64_t r[100] = {0, (uint64_t)&event->read, 1, (uint64_t)-1};
    // Exercise the SDK wait's SVC gate and consume its auto-clear event.
    thr_svc_enter(r, 0x100);
    atomic_store(&notification_waiting, 1);
    assert(svc_thread(0x18, r) && !r[0]);
    thr_svc_leave();
    r[0] = event->read;
    assert(svc_thread(0x17, r));
}
static void *test_guest_sym(const char *name) {
    if (!strcmp(name, "_ZN2nn2os17CreateSystemEventEPNS0_15SystemEventTypeENS0_14EventClearModeEb")) return create_event;
    if (!strcmp(name, "_ZN2nn2os30GetWritableHandleOfSystemEventEPKNS0_15SystemEventTypeE")) return writable_event;
    if (!strcmp(name, "_ZN2nn2os15WaitSystemEventEPNS0_15SystemEventTypeE")) return wait_event;
    return NULL;
}

static void *notification_worker(void *arg) {
    (void)arg;
    pthread_setspecific(g_keythr, worker);
    uint32_t handle = event_read;
    uint64_t r[32] = {0, (uint64_t)&handle, 1, (uint64_t)-1};
    svc_thread(0x18, r);
    assert(r[0] == 0);
    atomic_store(&received, h_oe_PopMsg());
    pthread_mutex_lock(&G);
    // The SystemEvent wake starts a new handoff, separate from the one released on block.
    assert(worker->native_wait == 0 && worker->nhand == 1 && thr_in_handoff(worker, producer));
    pthread_mutex_unlock(&G);
    thread_exit(worker);
    return NULL;
}

int main(void) {
    alarm(5);   // The old implementation never returns from the parent's SignalEvent.
    unsetenv("DM_OE_SCRIPT");
    setenv("DM_PREEMPT", "0", 1);
    svc_thread_main_init();
    producer = cur();
    producer->prio = 44; producer->core = 0; producer->mask = 1;
    dm_guest_host_wait_begin(); dm_guest_host_wait_begin();
    assert(producer->native_wait == 2 && !thr_runnable(producer));
    dm_guest_host_wait_end(); assert(producer->native_wait == 1 && !thr_runnable(producer));
    dm_guest_host_wait_end(); assert(producer->native_wait == 0 && thr_runnable(producer));

    uint64_t r[32] = {0};
    svc_thread(0x45, r); assert(r[0] == 0);
    uint32_t event_write = r[1]; event_read = r[2];
    worker = calloc(1, sizeof *worker); assert(worker);
    pthread_cond_init(&worker->cv, NULL); pthread_cond_init(&worker->pcv, NULL);
    worker->started = 1; worker->prio = 41; worker->core = 0; worker->mask = 1;
    pthread_mutex_lock(&G);
    worker->handle = h_new(O_THREAD, worker); worker->all = g_all; g_all = worker;
    pthread_mutex_unlock(&G);
    pthread_t thread; assert(!pthread_create(&thread, NULL, notification_worker, NULL));
    for (;;) {
        pthread_mutex_lock(&G); int waiting = worker->wkind == 4; pthread_mutex_unlock(&G);
        if (waiting) break;
        usleep(100);
    }
    r[0] = event_write; svc_thread(0x11, r);
    pthread_mutex_lock(&G);
    assert(atomic_load(&notification_waiting) && worker->wkind == 4 && worker->nhand == 0 && !thr_runnable(worker));
    pthread_mutex_unlock(&G);
    assert(atomic_load(&received) == 0 && g_mqn == 0);
    // No fabricated startup message and no timeout: only the real producer releases the pop.
    mq_push(15);
    dm_yield_to_core_peers(0);
    pthread_mutex_lock(&G);
    assert(worker->exited);
    pthread_mutex_unlock(&G);
    pthread_join(thread, NULL);
    assert(atomic_load(&received) == 15);
    uint32_t msg = 999;
    assert(!h_oe_TryPopMsg(&msg) && msg == 999);
    r[0] = worker->handle; svc_thread(0x16, r); worker = NULL;
    puts("PASS: SDK notification wait releases the same-core handoff; one real message delivered once; nested wait state balanced");
    return 0;
}
