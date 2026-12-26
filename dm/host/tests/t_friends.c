// friends service unit test: presence is accepted (Twelve Minutes stops its start-up on a failed UserPresence::Initialize, seedds/nxnative#217) and the notification queue opens
// empty (Beach Buggy Racing 2 stops its start-up on a failed NotificationQueue::Initialize),
// while the calls that would reach the service still fail. Expected results are hand-written, not taken from the implementation.
#include "../hle_friends.c"
#include "t_gate_fixture.h"
#include <mach-o/getsect.h>
void thr_svc_enter(uint64_t *regs, uint64_t pc) { assert(regs && pc); }
void thr_svc_leave(void) {}
int dm_guest_as_contains(uintptr_t address) { (void)address; return 0; }
uint64_t gate_dispatch(uint64_t ret, uint64_t *regs) { (void)ret; (void)regs; abort(); }
uint64_t unimpl_c(unsigned index, uint64_t *regs) { (void)index; (void)regs; abort(); }
void dm_thread_returned(void) { abort(); }
void hle_bind_system_event(void *g, int autoclear) { (void)g; (void)autoclear; }
void hle_signal_system_event(void *g) { (void)g; }
// the local user here (t_nextendo_off.c has the offline Nextendo provider); the presence and key checks below use another Uid
static const uint8_t k_local[16] = {2};
int dm_account_uid_exists(const void *uid) { return uid && !memcmp(uid, k_local, sizeof k_local); }
extern const struct mach_header_64 _mh_execute_header;
static int checks, fails;
#define CHECK(c, s) do { checks++; int ok = !!(c); fails += !ok; printf("%s %s\n", ok ? "✓" : "✗", s); } while (0)
static void *hook(const char *name) {
    unsigned long bytes = 0;
    const hle_force_ent *entries = (const hle_force_ent *)getsectiondata(&_mh_execute_header, "__DATA", "swforce", &bytes);
    void *fn = NULL; unsigned count = 0;
    for (size_t i = 0; entries && i < bytes / sizeof *entries; i++) {
        if (strcmp(entries[i].name, name)) continue;
        count++; fn = entries[i].fn;
    }
    CHECK(count == 1 && fn, name);
    return count == 1 ? fn : NULL;
}
int main(void) {
    fixture_gate_prepare();
    uint8_t presence[0x100] = {0}, uid[16] = {1};
    CHECK(h_fr_UpInit(presence, uid) == RES_OK, "UserPresence::Initialize succeeds");
    CHECK(h_fr_UpDesc(presence, "in game") == RES_OK, "UserPresence::SetDescription succeeds");
    CHECK(h_fr_UpCommit(presence) == RES_OK, "UserPresence::Commit succeeds");
    CHECK(h_fr_NqInit(presence, uid) == RES_OK, "NotificationQueue::Initialize succeeds (Beach Buggy Racing 2 stops its start-up otherwise)");
    uint8_t info[0x200] = {0};
    CHECK(h_fr_NqPop(presence, info) != RES_OK, "NotificationQueue::Pop finds no notification");
    CHECK(h_fr_OpenSession(uid) == RES_FAIL, "DeclareOpenOnlinePlaySession still fails");
    // Resolve the actual takeovers: a missing or misspelled overload would run the SDK's friends client instead (PR #2162, issue #3177).
    // The Uid form is a wait entry (HLE_FORCE_WAIT): its table function is the gate into entry.S, which only a guest thread may enter, so the check calls the hook itself
    Result (*key_uid)(void *, const void *, unsigned) = hook("_ZN2nn7friends29GetPlayHistoryRegistrationKeyEPNS0_26PlayHistoryRegistrationKeyERKNS_7account3UidEb") ? h_fr_GetPHKey : NULL;
    Result (*key_no_uid)(void *, int) = hook("_ZN2nn7friends29GetPlayHistoryRegistrationKeyEPNS0_26PlayHistoryRegistrationKeyEb");
    // The shared provider hooks still fail with no entries while offline and never touch client storage.
    if (hook("_ZN2nn7friends13GetFriendListEPiPNS_7account23NetworkServiceAccountIdEiiRKNS0_12FriendFilterE") &&
        hook("_ZN2nn7friends13GetFriendListEPiPNS_7account23NetworkServiceAccountIdERKNS2_3UidEiiRKNS0_12FriendFilterE")) {
        uint64_t output = 0x123456789abcdef0;
        uint8_t filter[16] = {0};
        int count = 7;
        CHECK(h_fr_GetFriendIds(&count, &output, 0, 1, filter) == RES_FAIL && count == 0, "friend IDs remain unavailable offline");
        count = 7;
        CHECK(h_fr_GetFriendIdsUid(&count, &output, k_local, 0, 1, filter) == RES_FAIL && count == 0, "per-user friend IDs remain unavailable offline");
        CHECK(output == 0x123456789abcdef0, "unavailable ID lists leave client storage untouched");
        count = 7;
        CHECK(h_fr_GetFriendIds(&count, NULL, 0, 0, filter) == RES_FAIL && count == 0, "zero-capacity ID query remains empty");
        count = 7;
        CHECK(h_fr_GetFriendIdsUid(&count, NULL, k_local, 0, 0, filter) == RES_FAIL && count == 0, "zero-capacity per-user ID query remains empty");
    }
    uint8_t key[0x100], before[sizeof key];
    memset(before, 0xa5, sizeof before);
    const int local_args[] = {0, 1, 0x100, 0x101};   // guest bools may leave the upper register bits set (hle.h)
    for (size_t i = 0; i < sizeof local_args / sizeof *local_args; i++) {
        if (key_uid) {
            memcpy(key, before, sizeof key);
            // The Uid form is the host's own key (hle_friends_history.c, t_friends_history): a Uid other than the local user's is refused and the key cleared
            CHECK(key_uid(key, uid, local_args[i]) == DM_FRIENDS_HISTORY_INVALID_UID, "play history key for another Uid is refused");
            CHECK(!memcmp(key + DM_FRIENDS_HISTORY_KEY_SIZE, before + DM_FRIENDS_HISTORY_KEY_SIZE, sizeof key - DM_FRIENDS_HISTORY_KEY_SIZE), "the refusal writes only the key's 64 bytes");
        }
        if (key_no_uid) {
            memcpy(key, before, sizeof key);
            CHECK(key_no_uid(key, local_args[i]) == RES_FAIL, "play history key without Uid is unavailable");
            CHECK(!memcmp(key, before, sizeof key), "failed key query without Uid leaves output untouched");
        }
    }
    // Blocked-user list availability, no-Uid forms, and methods on cut objects (issue #3177).
    uint8_t ctx[0x40], obj[0x40], ids[16] = {2};
    memset(ctx, 0x5a, sizeof ctx);
    memset(obj, 0x5a, sizeof obj);
    Result (*ac_cancel)(void *) = hook("_ZN2nn7friends12AsyncContext6CancelEv") ? h_fr_AcCancel : NULL;
    if (ac_cancel) CHECK(ac_cancel(ctx) == RES_OK, "AsyncContext::Cancel succeeds");
    Result (*up_init_nouid)(void *) = hook("_ZN2nn7friends12UserPresence10InitializeEv");
    if (up_init_nouid) CHECK(up_init_nouid(presence) == RES_OK, "UserPresence::Initialize without Uid succeeds");
    Result (*open_nouid)(void) = hook("_ZN2nn7friends28DeclareOpenOnlinePlaySessionEv");
    Result (*close_nouid)(void) = hook("_ZN2nn7friends29DeclareCloseOnlinePlaySessionEv");
    if (open_nouid) CHECK(open_nouid() == RES_FAIL, "DeclareOpenOnlinePlaySession without Uid fails");
    if (close_nouid) CHECK(close_nouid() == RES_FAIL, "DeclareCloseOnlinePlaySession without Uid fails");
    Result (*prof_nouid)(void *, void *, const void *, int) =
        hook("_ZN2nn7friends14GetProfileListEPNS0_12AsyncContextEPNS0_7ProfileEPKNS_7account23NetworkServiceAccountIdEi");
    if (prof_nouid) {
        CHECK(prof_nouid(ctx, obj, ids, 1) == RES_FAIL, "GetProfileList without Uid fails");
        CHECK(!memcmp(obj, ctx, sizeof obj), "failed GetProfileList leaves output untouched");
    }
    Result (*upd_nouid)(void *, const void *, int) =
        hook("_ZN2nn7friends16UpdateFriendInfoEPNS0_6FriendEPKNS_7account23NetworkServiceAccountIdEi");
    if (upd_nouid) {
        CHECK(upd_nouid(obj, ids, 1) == RES_FAIL, "UpdateFriendInfo without Uid fails");
        CHECK(!memcmp(obj, ctx, sizeof obj), "failed UpdateFriendInfo leaves friend untouched");
    }
    Result (*fr_upd)(void *) = hook("_ZN2nn7friends6Friend6UpdateEv");
    if (fr_upd) CHECK(fr_upd(obj) == RES_FAIL, "Friend::Update fails");
    Result (*prof_img_url)(const void *, char *, int) =
        hook("_ZNK2nn7friends7Profile18GetProfileImageUrlEPNS0_3UrlENS0_9ImageSizeE");
    if (prof_img_url) {
        char url[160];
        memset(url, 'x', sizeof url);
        CHECK(prof_img_url(obj, url, 128) == RES_OK && url[0] == '\0', "Profile::GetProfileImageUrl succeeds with empty URL offline");
        CHECK(prof_img_url(obj, NULL, 128) == RES_OK, "Profile::GetProfileImageUrl tolerates null output");
    }
    Result (*nq_init_nouid)(void *) = hook("_ZN2nn7friends17NotificationQueue10InitializeEv");
    Result (*nq_clear)(void *) = hook("_ZN2nn7friends17NotificationQueue5ClearEv");
    void (*nq_fini)(void *) = hook("_ZN2nn7friends17NotificationQueue8FinalizeEv");
    if (nq_init_nouid) CHECK(nq_init_nouid(obj) == RES_OK, "NotificationQueue::Initialize without Uid succeeds");
    if (nq_clear) CHECK(nq_clear(obj) == RES_OK, "NotificationQueue::Clear succeeds on the empty queue");
    if (nq_fini) { nq_fini(obj); CHECK(!memcmp(obj, ctx, sizeof obj), "NotificationQueue::Finalize leaves cut object untouched"); }
    Result (*fl_get_nouid)(int *, void *, int, int, const void *) =
        hook("_ZN2nn7friends13GetFriendListEPiPNS0_6FriendEiiRKNS0_12FriendFilterE");
    if (fl_get_nouid) {
        int count = 7;
        uint8_t filter[32] = {0};
        CHECK(fl_get_nouid(&count, obj, 0, 1, filter) == RES_OK && count == 0, "GetFriendList without Uid succeeds empty");
        CHECK(!memcmp(obj, ctx, sizeof obj), "empty GetFriendList leaves output untouched");
    }
    int friend_count = 7;
    uint8_t friend_filter[32] = {0};
    CHECK(h_fr_GetFriendListUid(&friend_count, obj, k_local, 0, 1, friend_filter) == RES_OK && friend_count == 0,
          "GetFriendList with Uid succeeds empty offline");
    CHECK(!memcmp(obj, ctx, sizeof obj), "empty per-user GetFriendList leaves output untouched");
    Result (*fl_ensure_nouid)(void *) = hook("_ZN2nn7friends25EnsureFriendListAvailableEPNS0_12AsyncContextE");
    Result (*fl_avail_nouid)(uint8_t *) = hook("_ZN2nn7friends27CheckFriendListAvailabilityEPb");
    if (fl_ensure_nouid) CHECK(fl_ensure_nouid(ctx) == RES_FAIL, "EnsureFriendListAvailable without Uid fails");
    if (fl_avail_nouid) {
        uint8_t avail = 1;
        CHECK(fl_avail_nouid(&avail) == RES_OK && avail == 0, "CheckFriendListAvailability without Uid reports unavailable");
        CHECK(fl_avail_nouid(NULL) == RES_OK, "CheckFriendListAvailability without Uid tolerates null");
    }
    Result (*bl_ensure_nouid)(void *) = hook("_ZN2nn7friends30EnsureBlockedUserListAvailableEPNS0_12AsyncContextE");
    Result (*bl_ensure)(void *, const void *) = hook("_ZN2nn7friends30EnsureBlockedUserListAvailableEPNS0_12AsyncContextERKNS_7account3UidE");
    Result (*bl_avail_nouid)(uint8_t *) = hook("_ZN2nn7friends32CheckBlockedUserListAvailabilityEPb");
    Result (*bl_avail)(uint8_t *, const void *) = hook("_ZN2nn7friends32CheckBlockedUserListAvailabilityEPbRKNS_7account3UidE");
    if (bl_ensure_nouid) CHECK(bl_ensure_nouid(ctx) == RES_FAIL, "EnsureBlockedUserListAvailable without Uid fails");
    if (bl_ensure) CHECK(bl_ensure(ctx, uid) == RES_FAIL, "EnsureBlockedUserListAvailable with Uid fails");
    if (bl_avail_nouid) {
        uint8_t avail = 1;
        CHECK(bl_avail_nouid(&avail) == RES_OK && avail == 0, "CheckBlockedUserListAvailability without Uid reports unavailable");
        CHECK(bl_avail_nouid(NULL) == RES_OK, "CheckBlockedUserListAvailability without Uid tolerates null");
    }
    if (bl_avail) {
        uint8_t avail = 1;
        CHECK(bl_avail(&avail, uid) == RES_OK && avail == 0, "CheckBlockedUserListAvailability with Uid reports unavailable");
        CHECK(bl_avail(NULL, uid) == RES_OK, "CheckBlockedUserListAvailability with Uid tolerates null");
    }
    printf("t_friends: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
