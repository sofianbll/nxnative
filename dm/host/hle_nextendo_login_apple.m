// SPDX-License-Identifier: MIT
// Supplies the Nextendo credential (dm_nextendo_set_credential_provider, hle_nextendo_apple.m) from this device's saved sign-in
// (nextendo_login_apple.inc). The Mac signs in with dm/tools/nextendo_login.m, the iPhone on the game's settings screen
// (dm/ios/Sources/NextendoSignIn.m). A record is reused until two minutes before its game token expires. After a failed fetch
// the next attempt waits 30 seconds; meanwhile the current record serves until its own expiry, and with none the game sees no account
// rather than a made-up one.
// Nextendo is never needed to play: the fetch runs on a queue of its own, started at the start of the Nextendo session
// (dm_nextendo_login_prefetch, hle_nextendo_social_apple.m), and a game's call waits for it GAME_WAIT seconds at most, then goes on
// with what there is (no account: the game shows its own offline error). A record about to expire serves while the next one is fetched.
// The refresh's OAuth access token is kept beside it, in memory only and never logged: /api/me, /api/friends and /api/presence take it
// (dm_nextendo_login_access; /api/me refuses the nx2 game token). /api/online-status takes the nx2 game token instead (hle_nextendo_apple.m
// dm_nextendo_api_bearer) and says why Nextendo refuses online play (dm_nextendo_login_online_check), which a game's own login cannot show:
// the NEX protocol carries no reason.
#include <TargetConditionals.h>
#if TARGET_OS_OSX || TARGET_OS_IOS
#import "nextendo_login_apple.inc"
#include "nextendo_account.h"
#include "nextendo_social.h"
#import "nextendo_api_apple.h"
#include <dispatch/dispatch.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>

void dm_guest_host_wait_begin(void);
void dm_guest_host_wait_end(void);
void dm_nextendo_login_online_check(const char *when);
void dm_nextendo_session_start(void);   // hle_nextendo_social_apple.m (loader.c has a weak empty default)

enum { ACCESS_LIFE = 50 * 60 };   // Nextendo's access tokens live an hour; one older than this is renewed first
static const double GAME_WAIT = 2;      // seconds a game's call waits for a fetch in flight when it has nothing to serve
static const double PREFETCH_WAIT = 30; // a background caller's bound: the fetch's own requests end sooner (kNxTimeout each)

static struct {
    pthread_mutex_t lock;
    pthread_cond_t fetched;     // broadcast when a fetch ends
    bool fetching;              // one fetch at a time, off the lock
    NSData *json;               // the current record, encoded
    NSTimeInterval expires;     // its game token's expiry
    NSTimeInterval next_try;    // no fetch before this after a failure
    NSString *access;           // the refresh's access token, and when it was issued
    NSTimeInterval access_at;
    NSString *username;         // the last successful sign-in, without exposing the credential
} g_cache = {.lock = PTHREAD_MUTEX_INITIALIZER, .fetched = PTHREAD_COND_INITIALIZER};
// The fetch itself: the saved sign-in to a game record (nextendo_login_apple.inc); tests put a stand-in here
static NSDictionary *(*g_fetch)(NSString **error, NSString **access) = nxl_game_record_access;
static _Atomic int g_display_online = -1;   // unknown, denied or allowed by the last online-status reply

int dm_nextendo_login_display(char username[33], int *online) { @autoreleasepool {
    *username = 0; *online = -1;
    if (pthread_mutex_trylock(&g_cache.lock)) return 0;
    NSString *name = g_cache.expires > nxl_now() && g_cache.json ? g_cache.username : nil;
    const char *text = name.UTF8String; size_t n = text ? strlen(text) : 0;
    if (n > 32) { n = 32; while (n && ((unsigned char)text[n] & 0xc0) == 0x80) n--; }
    if (n) { memcpy(username,text,n); username[n]=0; *online=atomic_load(&g_display_online); }
    pthread_mutex_unlock(&g_cache.lock);
    return n != 0;
} }

static void store_locked(NSDictionary *record, NSString *access, NSString *why, NSTimeInterval now) {
    NSData *json = record ? [NSJSONSerialization dataWithJSONObject:record options:0 error:nil] : nil;
    if (!json) {   // the current record, if any, serves until its own expiry (provide_credential checks it)
        g_cache.next_try = now + 30;
        fprintf(stderr, "[dm] [RED] nextendo: no %sgame credential: %s\n", g_cache.json && g_cache.expires > now ? "new " : "", (why ?: @"the record could not be encoded").UTF8String);
        return;
    }
    g_cache.json = json; g_cache.expires = [record[@"expires_at"] doubleValue]; g_cache.next_try = 0;
    NSString *name = record[@"identity"][@"username"];
    if (![name isEqualToString:g_cache.username]) atomic_store(&g_display_online,-1);
    g_cache.username = name;
    g_cache.access = access; g_cache.access_at = now;
    fprintf(stderr, "[dm] nextendo: signed in as %s\n", [record[@"identity"][@"username"] UTF8String]);
}

// Starts a fetch on a queue unless one runs or the last failure is under 30 s old. The network round trips run without the lock
static void fetch_start_locked(NSTimeInterval now) {
    if (g_cache.fetching || now < g_cache.next_try) return;
    g_cache.fetching = true;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{ @autoreleasepool {
        NSString *why = nil, *access = nil;
        NSDictionary *record = g_fetch(&why, &access);
        pthread_mutex_lock(&g_cache.lock);
        store_locked(record, record ? access : nil, why, nxl_now());
        g_cache.fetching = false;
        pthread_cond_broadcast(&g_cache.fetched);
        pthread_mutex_unlock(&g_cache.lock);
    } });
}

// Waits up to `seconds` for the fetch in flight, if any (the caller holds the lock)
static void fetch_wait_locked(double seconds) {
    struct timeval tv; gettimeofday(&tv, NULL);
    double end = tv.tv_sec + tv.tv_usec / 1e6 + seconds;
    struct timespec until = {.tv_sec = (time_t)end, .tv_nsec = (long)((end - floor(end)) * 1e9)};
    while (g_cache.fetching && pthread_cond_timedwait(&g_cache.fetched, &g_cache.lock, &until) != ETIMEDOUT) {}
}

static bool record_usable_locked(NSTimeInterval now) { return g_cache.json && g_cache.expires > now; }

static bool provide_credential(uint8_t *buffer, size_t capacity, size_t *size) { @autoreleasepool {
    dm_guest_host_wait_begin();   // a caller may wait GAME_WAIT for a fetch in flight: its guest core is free meanwhile
    pthread_mutex_lock(&g_cache.lock);
    NSTimeInterval now = nxl_now();
    if (!g_cache.json || g_cache.expires - now < 120) {
        fetch_start_locked(now);
        if (!record_usable_locked(now)) { fetch_wait_locked(GAME_WAIT); now = nxl_now(); }
    }
    bool usable = record_usable_locked(now) && g_cache.json.length <= capacity;
    if (usable) { memcpy(buffer, g_cache.json.bytes, g_cache.json.length); *size = g_cache.json.length; }
    pthread_mutex_unlock(&g_cache.lock);
    dm_guest_host_wait_end();
    // The first game credential also asks once whether Nextendo will let this account play (on a queue: the game does not wait), and starts the
    // Nextendo session (the account's Mii) if the module load did not: on the iPhone the modules can load before the launcher has set
    // DM_NETWORK, and then loader.c's nextendo_main saw no Nextendo (Mario Kart 8 Deluxe, 2026-11-14). It starts once either way
    static atomic_bool asked;
    if (usable && !atomic_exchange(&asked, true)) {
        dm_nextendo_presence_start();
        dm_nextendo_session_start();
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{ dm_nextendo_login_online_check("at the game's first sign-in"); });
    }
    return usable;
} }

// At the start of a Nextendo session, off the game's thread (hle_nextendo_social_apple.m dm_nextendo_session_start): starts the fetch
// and waits for it, so the game's first account call finds the record ready. Never call it on the game's thread
void dm_nextendo_login_prefetch(void) { @autoreleasepool {
    pthread_mutex_lock(&g_cache.lock);
    NSTimeInterval now = nxl_now();
    if (!g_cache.json || g_cache.expires - now < 120 || !g_cache.access || now - g_cache.access_at >= ACCESS_LIFE) fetch_start_locked(now);
    fetch_wait_locked(PREFETCH_WAIT);
    pthread_mutex_unlock(&g_cache.lock);
} }

// The access token for Nextendo's account API, renewed when older than ACCESS_LIFE; nil without a sign-in or while a refresh fails.
// Like a credential, it waits GAME_WAIT at most for a fetch in flight, and only when it has no token to give meanwhile
NSString *dm_nextendo_login_access(void) { @autoreleasepool {
    dm_guest_host_wait_begin();
    pthread_mutex_lock(&g_cache.lock);
    NSTimeInterval now = nxl_now();
    if (!g_cache.access || now - g_cache.access_at >= ACCESS_LIFE) {
        fetch_start_locked(now);
        if (!g_cache.access || now - g_cache.access_at >= ACCESS_LIFE + 600) { fetch_wait_locked(GAME_WAIT); now = nxl_now(); }
    }
    NSString *access = g_cache.access && now - g_cache.access_at < ACCESS_LIFE + 600 ? g_cache.access : nil;
    pthread_mutex_unlock(&g_cache.lock);
    dm_guest_host_wait_end();
    return access;
} }

// Asks /api/online-status whether this account may play online now and logs the answer when it changes: "allowed", the refusal in words
// (the gates Nextendo's game servers apply at a game's login: e-mail, Discord link, another device online, a disabled account), or that it
// could not be asked. when says what prompted it ("at the start", "after the game's error 2306-0807")
void dm_nextendo_login_online_check(const char *when) { @autoreleasepool {
    NSString *token = dm_nextendo_api_bearer("online-status");
    NSString *line;
    int status = -1;
    if (!token) line = @"[RED] nextendo: online status not asked: no game token (no sign-in, or its refresh failed)";
    else {
        NSMutableURLRequest *get = nxl_request(kNxOnlineStatusEndpoint, 8);
        [get setValue:[NSString stringWithFormat:@"Bearer %@", token] forHTTPHeaderField:@"Authorization"];
        NSString *why = nil;
        dm_guest_host_wait_begin(); NSDictionary *answer = nxl_send(get, &why); dm_guest_host_wait_end();
        if (!answer) line = [NSString stringWithFormat:@"[RED] nextendo: online status could not be asked: %@", why ?: @"no answer"];
        else if ([answer[@"allow"] isEqual:@YES]) { status = 1; line = @"nextendo: Nextendo allows online play for this account"; }
        else { if ([answer[@"allow"] isEqual:@NO]) status = 0; line = [@"[RED] nextendo: " stringByAppendingString:nxl_refusal_words(answer[@"reason"])]; }
    }
    atomic_store(&g_display_online,status);
    static pthread_mutex_t told_lock = PTHREAD_MUTEX_INITIALIZER; static NSString *told;
    pthread_mutex_lock(&told_lock); bool fresh = ![told isEqual:line]; if (fresh) told = line; pthread_mutex_unlock(&told_lock);
    if (fresh) fprintf(stderr, "[dm] %s (%s)\n", line.UTF8String, when ? when : "asked");
} }

// Nextendo's clock less this device's (nxl_note_server_date), for hle_nextendo_apple.m's credential checks and id token
double dm_nextendo_clock_offset(void) { return atomic_load(&nxl_clock_offset); }

__attribute__((constructor)) static void install_provider(void) { dm_nextendo_set_credential_provider(provide_credential); }
#endif
