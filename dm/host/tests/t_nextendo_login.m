// The host's Nextendo sign-in (hle_nextendo_login_apple.m) without Nextendo: Nextendo is never needed to play, so a game's account call waits
// GAME_WAIT (2 s) at most for a fetch in flight, the start of the session fetches ahead, a failure is not retried for 30 s, a record about to expire
// serves while the next one is fetched, and the refresh lock is bounded. The fetch is a stand-in (g_fetch): no request leaves this machine.
#import <Foundation/Foundation.h>
#include <stdatomic.h>
#include <sys/file.h>
#import "../hle_nextendo_login_apple.m"

static int checks, failures;
#define CHECK(value, message) do { checks++; if (!(value)) { failures++; fprintf(stderr, "FAIL line %d: %s\n", __LINE__, message); } } while (0)
void dm_guest_host_wait_begin(void) {}
void dm_guest_host_wait_end(void) {}
void dm_nextendo_presence_start(void) {}
void dm_nextendo_session_start(void) {}
void dm_nextendo_set_credential_provider(dm_nextendo_credential_provider provider) { (void)provider; }
NSString *dm_nextendo_api_bearer(const char *resource) { (void)resource; return nil; }

static _Atomic int fetches;
static double fetchDelay, fetchLife;   // seconds the stand-in takes, and its record's life (0: it fails)
static NSDictionary *standIn(NSString **error, NSString **access) {
    atomic_fetch_add(&fetches, 1);
    usleep((useconds_t)(fetchDelay * 1e6));
    if (fetchLife <= 0) { *error = @"Nextendo did not answer in time"; return nil; }
    *access = @"synthetic-access";
    return @{@"expires_at": @(nxl_now() + fetchLife), @"identity": @{@"username": @"synthetic_user"}};
}
static double now_s(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e9; }
static void reset(double delay, double life) {   // after the fetch in flight, if any
    pthread_mutex_lock(&g_cache.lock);
    fetch_wait_locked(30);
    g_cache.json = nil; g_cache.expires = 0; g_cache.next_try = 0; g_cache.access = nil; g_cache.access_at = 0;
    pthread_mutex_unlock(&g_cache.lock);
    fetchDelay = delay; fetchLife = life; atomic_store(&fetches, 0);
}
static bool credential(double *took) {
    uint8_t buffer[4096]; size_t size = 0; double t = now_s();
    bool ok = provide_credential(buffer, sizeof buffer, &size);
    *took = now_s() - t; return ok;
}

int main(void) { @autoreleasepool {
    g_fetch = standIn;
    double took;

    reset(4, 3600);   // a silent server: the game goes on after GAME_WAIT, the record comes later
    CHECK(!credential(&took) && took >= 1.8 && took < 2.6, "a game's call waits about 2 s at most for a slow sign-in, then has no account");
    usleep(2300 * 1000);
    CHECK(credential(&took) && took < 0.1 && atomic_load(&fetches) == 1, "the background fetch's record serves the next call at once");

    reset(0.3, 3600);   // the start of the session fetches ahead
    double t = now_s(); dm_nextendo_login_prefetch();
    CHECK(now_s() - t < 2, "the prefetch ends with its fetch");
    CHECK(credential(&took) && took < 0.1 && atomic_load(&fetches) == 1, "after the prefetch the game's first call finds the record ready");
    CHECK([dm_nextendo_login_access() isEqual:@"synthetic-access"], "the prefetch keeps the access token for the account API");

    reset(0, 0);   // no network: an immediate failure, then no retry for 30 s
    CHECK(!credential(&took) && took < 0.5, "without Nextendo the game's call fails at once");
    CHECK(!credential(&took) && took < 0.1 && atomic_load(&fetches) == 1, "a failure is not retried at once");
    CHECK(!dm_nextendo_login_access() && atomic_load(&fetches) == 1, "nor by the account API");

    reset(3, 3600);   // a record about to expire serves while the next one is fetched
    pthread_mutex_lock(&g_cache.lock);
    g_cache.json = [NSJSONSerialization dataWithJSONObject:@{@"expires_at": @(nxl_now() + 60)} options:0 error:nil]; g_cache.expires = nxl_now() + 60;
    pthread_mutex_unlock(&g_cache.lock);
    CHECK(credential(&took) && took < 0.1, "a record that expires in a minute serves without waiting for its renewal");
    CHECK(atomic_load(&fetches) == 1 || (usleep(100 * 1000), atomic_load(&fetches) == 1), "and its renewal runs in the background");
    reset(0, 3600);

    // M4: the refresh lock is bounded, and a busy lock means no refresh (a second refresh with the same token would be refused, and the token deleted)
    char dir[] = "/tmp/t_nextendo_login.XXXXXX"; CHECK(mkdtemp(dir) != NULL, "a scratch sign-in folder");
    setenv("DM_NEXTENDO_LOGIN_DIR", dir, 1);
    int holder = open([@(dir) stringByAppendingPathComponent:@".lock"].fileSystemRepresentation, O_RDWR | O_CREAT, 0600);
    CHECK(holder >= 0 && !flock(holder, LOCK_EX), "another process holds the refresh lock");
    t = now_s(); int fd = nxl_lock_within(0.3);
    CHECK(fd == kNxLockBusy && now_s() - t >= 0.25 && now_s() - t < 1, "the refresh lock waits its bound, then gives up");
    flock(holder, LOCK_UN);
    fd = nxl_lock_within(0.3); CHECK(fd >= 0, "a free refresh lock is taken"); if (fd >= 0) close(fd);
    close(holder);
    unlink([@(dir) stringByAppendingPathComponent:@".lock"].fileSystemRepresentation); rmdir(dir);
    CHECK(kNxTimeout <= 5 && GAME_WAIT <= 2, "each request ends within 5 s and a game waits 2 s at most");

    printf("nextendo login: %d checks, %d failures\n", checks, failures);
    return failures != 0;
} }
