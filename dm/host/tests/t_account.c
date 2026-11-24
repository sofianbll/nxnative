// Account contracts: persistent registration, explicit choices and live sessions.
#include "../hle_account.c"
#include <assert.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

void hle_signal_system_event(void *g) { (void)g; }
void dm_applet_enter(const char *name) { (void)name; }
void dm_applet_leave(void) {}
int dm_guest_as_contains(uintptr_t a) { (void)a; return 0; }
static int waiting;
void dm_thread_native_wait(int entering) { waiting += entering ? 1 : -1; assert(waiting >= 0); }
static dm_net_mode_t mode = DM_NET_OFFLINE;
dm_net_mode_t dm_net_mode(void) { return mode; }
uint32_t dm_nextendo_account_username(char output[33]) {
    assert(dm_net_nextendo_enabled()); strcpy(output, "synthetic_online"); return RES_OK;
}
static int choice, calls, can_create, can_skip, shown;
static unsigned choices, shown_open;
static char shown_nick[DM_USERS][33];
int front_user_select(const front_user *users, int n, int create, int skip) {
    assert(waiting == 1); calls++; can_create = create; can_skip = skip; shown = n; choices = shown_open = 0;
    for (int i = 0; i < n; i++) {
        int slot = users[i].slot;
        choices |= 1u << slot; if (users[i].open) shown_open |= 1u << slot;
        memcpy(shown_nick[slot], users[i].nickname, 33);
    }
    return choice;
}
static void expect_nick(const Uid *uid, const char *name) {
    char nick[33]; memset(nick, 0x7f, sizeof nick);
    assert(h_acc_GetNick(nick, uid) == RES_OK && nick[32] == 0 && !strcmp(nick, name));
}
static void check_names(const char *save) {
    Uid u2 = user_uid(1), u8 = user_uid(7), out;
    expect_nick(&k_uid, "Player"); expect_nick(&u2, "Player 2");
    setenv("DM_NICK", "Launch", 1);
    setenv("DM_USER_1_NAME", "Ignored", 1);
    setenv("DM_USER_2_NAME", "Jos\xc3\xa9 \xe6\x97\xa5 \xf0\x9f\x98\x80", 1);
    setenv("DM_USER_8_NAME", "Last", 1);
    char nick[33]; assert(h_acc_GetNick(nick, &u8) == RES_FAIL);  // does not register
    for (mode = DM_NET_OFFLINE; mode <= DM_NET_AUTO; mode++) {
        if (mode == DM_NET_NEXTENDO) continue;
        expect_nick(&k_uid, "Launch"); expect_nick(&u2, "Jos\xc3\xa9 \xe6\x97\xa5 \xf0\x9f\x98\x80");
        choice = 1; assert(h_acc_ShowSel(&out, NULL) == RES_OK && dm_uid_user(&out) == 1);
        assert(!strcmp(shown_nick[0], "Launch") && !strcmp(shown_nick[1], "Jos\xc3\xa9 \xe6\x97\xa5 \xf0\x9f\x98\x80"));
        assert(!(choices & (1u << 7)));
    }
    mode = DM_NET_AUTO; setenv("DM_NEXTENDO_ROUTES", "/synthetic/unused", 1);
    expect_nick(&k_uid, "Launch"); expect_nick(&u2, "Player 2");
    assert(h_acc_ShowSel(&out, NULL) == RES_OK && !strcmp(shown_nick[1], "Player 2"));
    unsetenv("DM_NICK"); expect_nick(&k_uid, "synthetic_online");
    unsetenv("DM_NEXTENDO_ROUTES"); mode = DM_NET_OFFLINE;
    const char prefix[] = "123456789012345678901234567890";
    char value[64]; snprintf(value, sizeof value, "%s\xc3\xa9x", prefix);
    setenv("DM_USER_2_NAME", value, 1); expect_nick(&u2, "123456789012345678901234567890\xc3\xa9");
    snprintf(value, sizeof value, "%s\xf0\x9f\x98\x80" "x", prefix);
    setenv("DM_USER_2_NAME", value, 1); expect_nick(&u2, prefix);
    setenv("DM_NICK", value, 1); expect_nick(&k_uid, prefix); unsetenv("DM_NICK");
    const char *bad[] = {"", "\x80", "\xc0\x80", "\xe0\x9f\x80", "\xed\xa0\x80", "\xf0\x8f\xbf\xbf",
                         "\xf4\x90\x80\x80", "\xf5\x80\x80\x80", "\xe2x", "\xf0\x9f",
                         "123456789012345678901234567890123\xff"};
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) {
        setenv("DM_USER_2_NAME", bad[i], 1); expect_nick(&u2, "Player 2");
    }
    // Use a second synthetic store to cover the last slot without changing the restart fixture.
    char other[1100], registry[1110];
    snprintf(other, sizeof other, "%s.names", save); setenv("DM_SAVE", other, 1);
    assert(dm_account_create_user(7) == 0); expect_nick(&u8, "Last");
    choice = 7; assert(h_acc_ShowSel(&out, NULL) == RES_OK && dm_uid_user(&out) == 7);
    assert(!strcmp(shown_nick[7], "Last"));
    snprintf(registry, sizeof registry, "%s.users", other); assert(!unlink(registry));
    setenv("DM_SAVE", save, 1);
    unsetenv("DM_USER_1_NAME"); unsetenv("DM_USER_2_NAME"); unsetenv("DM_USER_8_NAME");
}
static void *session_thread(void *unused) {
    (void)unused;
    for (int i = 0; i < 100; i++) {
        UserHandle h; assert(h_acc_OpenUser(&h, &k_uid) == RES_OK); h_acc_CloseUser(&h); h_acc_CloseUser(&h);
    }
    return NULL;
}
static void child(const char *exe, const char *mode, const char *save) {
    pid_t pid = fork(); assert(pid >= 0);
    if (!pid) { execl(exe, exe, mode, save, NULL); _exit(127); }
    int status; assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
}
int main(int argc, char **argv) {
    if (argc == 3) {
        setenv("DM_SAVE", argv[2], 1);
        int n; Uid list[8], u2 = user_uid(1), out;
        uint8_t exists;
        if (!strcmp(argv[1], "--restart")) {
            assert(h_acc_ListAll(&n, list, 8) == RES_OK && n == 3);
            assert(h_acc_Exists(&exists, &u2) == RES_OK && exists);
            assert(h_acc_ListOpen(&n, list, 8) == RES_OK && n == 0);
            assert(h_acc_LastOpened(&out) == RES_OK && !memcmp(&out, &k_uid, 16));
        } else if (!strcmp(argv[1], "--picked")) {   // the game shows the selector first and opens the chosen user 2
            UserHandle h1, h2;
            assert(!dm_account_uid_exists(&k_uid) && !dm_account_copy_uid(&out));   // no active user before an open
            assert(h_acc_OpenUser(&h2, &u2) == RES_OK && dm_account_uid_exists(&u2) && !dm_account_uid_exists(&k_uid));
            assert(h_acc_OpenPre(&h1) == RES_OK && dm_account_uid_exists(&u2) && !dm_account_uid_exists(&k_uid));   // a later open does not move it
            h_acc_CloseUser(&h2); assert(dm_account_copy_uid(&out) && !memcmp(&out, &u2, 16));   // nor does closing it
            uint8_t avail = 7; assert(h_acc_NsaAvail(&avail, &h1) == RES_OK && !avail);   // another user has no network account
            mode = DM_NET_NEXTENDO; setenv("DM_USER_2_NAME", "Local only", 1);
            expect_nick(&u2, "synthetic_online"); expect_nick(&k_uid, "Player");
            setenv("DM_NICK", "Launch override", 1);
            expect_nick(&u2, "synthetic_online"); expect_nick(&k_uid, "Launch override");
        } else if (!strcmp(argv[1], "--corrupt")) {
            assert(h_acc_ListAll(&n, list, 8) == RES_FAIL && n == 0);
            choice = FRONT_USER_CREATE; assert(h_acc_ShowCreator() == RES_FAIL && calls == 0);
        } else {
            choice = FRONT_USER_CREATE;
            assert(h_acc_ShowCreator() == RES_FAIL); // missing parent, never publish an unpersisted user
            assert(h_acc_Exists(&exists, &u2) == RES_OK && !exists);
        }
        return 0;
    }
    const char *tmp = getenv("TMPDIR"); char root[768], save[1024], path[1100];
    snprintf(root, sizeof root, "%s/t_account.XXXXXX", tmp && *tmp ? tmp : "/tmp"); assert(mkdtemp(root));
    snprintf(save, sizeof save, "%s/save", root); setenv("DM_SAVE", save, 1);
    Uid out, list[8]; UserHandle h, other; int n;
    assert(h_acc_ListOpen(&n, list, 8) == RES_OK && n == 0);
    assert(!dm_account_uid_exists(&k_uid));
    assert(h_acc_TryOpenPre(&h) && h_acc_OpenPre(&other) == RES_OK && h.v[2] != other.v[2]);
    assert(dm_account_uid_exists(&k_uid));   // the launch user, opened first, is the active user
    assert(h_acc_ListOpen(&n, list, 8) == RES_OK && n == 1);
    h_acc_CloseUser(&h); h_acc_CloseUser(&h);
    assert(h_acc_ListOpen(&n, list, 8) == RES_OK && n == 1);
    h_acc_CloseUser(&other);
    assert(h_acc_ListOpen(&n, list, 8) == RES_OK && n == 0);
    // SDK GetUserId copies even foreign/empty handles, without validating a token.
    const uint64_t third[] = {2, 8, 0, UINT64_MAX};
    for (unsigned i = 0; i < sizeof third / sizeof third[0]; i++) {
        h = (UserHandle){{0x7012222b20, 0x400000001, third[i]}};
        assert(h_acc_GetUserId(&out, &h) == RES_OK && out.v[0] == h.v[0] && out.v[1] == h.v[1] && h.v[2] == third[i]);
        h_acc_CloseUser(&h);
        h.v[0] = h.v[1] = 0; assert(h_acc_GetUserId(&out, &h) == RES_OK && !out.v[0] && !out.v[1]);
    }
    uint8_t settings[0x88] = {0};
    // Even one user must be chosen explicitly unless the game allows skipping UI.
    choice = FRONT_USER_CANCEL; out = user_uid(7);
    assert(h_acc_ShowSel(&out, settings) == RES_ACC_CANCELED && dm_uid_user(&out) == 7 && calls == 1 && shown == 1 && can_create);
    settings[0x80] = 1;
    assert(h_acc_ShowSel(&out, settings) == RES_OK && dm_uid_user(&out) == 0 && calls == 1);
    settings[0x83] = 1;
    assert(h_acc_ShowSel(&out, settings) == RES_ACC_CANCELED && calls == 2);
    memset(settings, 0, sizeof settings); settings[0x82] = 1; choice = FRONT_USER_SKIP;
    assert(h_acc_ShowSel(&out, settings) == RES_OK && !out.v[0] && !out.v[1] && can_skip);
    settings[0x82] = 0;
    assert(h_acc_ShowSel(&out, settings) == RES_ACC_CANCELED && !can_skip);
    // A newly made UID is excluded too: skip slots 1 and 2, create slot 3 only.
    Uid u2 = user_uid(1), u3 = user_uid(2);
    memcpy(settings, &k_uid, 16); memcpy(settings + 16, &u2, 16); choice = FRONT_USER_CREATE;
    assert(h_acc_ShowSel(&out, settings) == RES_OK && dm_uid_user(&out) == 2 && shown == 0);
    assert(h_acc_ListOpen(&n, list, 8) == RES_OK && n == 0);
    assert(h_acc_ListAll(&n, list, 8) == RES_OK && n == 2 && dm_uid_user(&list[1]) == 2);
    assert(h_acc_OpenUser(&h, &u2) == RES_FAIL);
    assert(h_acc_OpenUser(&h, &u3) == RES_OK && h_acc_OpenUser(&other, &u3) == RES_OK);
    assert(h_acc_LastOpened(&out) == RES_OK && !memcmp(&out, &u3, 16) && !dm_account_uid_exists(&u3) && dm_account_uid_exists(&k_uid));
    assert(h_acc_EnsureNsa(&h) == 0x27c); // ResultCancelledByUser for an open local account
    h_acc_CloseUser(&h); h_acc_CloseUser(&h);
    assert(h_acc_ListOpen(&n, list, 8) == RES_OK && n == 1 && dm_uid_user(list) == 2);
    memset(settings, 0, sizeof settings); choice = 2;
    assert(h_acc_ShowSel(&out, settings) == RES_OK && shown_open == 4);
    h_acc_CloseUser(&other);
    assert(h_acc_ListOpen(&n, list, 8) == RES_OK && n == 0);
    // Creation has real cancellation and durable registration, but opens no session.
    choice = FRONT_USER_CANCEL; assert(h_acc_ShowCreator() == RES_ACC_CANCELED);
    choice = FRONT_USER_CREATE; assert(h_acc_ShowCreator() == RES_OK);
    char nick[33]; assert(h_acc_GetNick(nick, &u2) == RES_OK && !strcmp(nick, "Player 2"));
    assert(h_acc_ListQual(&n, list, 1) == RES_OK && n == 1);
    assert(h_acc_ListAll(&n, NULL, 8) == RES_OK && n == 0);
    assert(h_acc_UserCount(&n) == RES_OK && n == 3);
    // Exclusions cannot be bypassed by a stale or faulty front-end answer.
    memcpy(settings, &u2, 16); choice = 1;
    assert(h_acc_ShowSel(&out, settings) == RES_ACC_CANCELED && !(choices & 2));
    for (int i = 0; i < 8; i++) { Uid u = user_uid(i); memcpy(settings + i * 16, &u, 16); }
    int before = calls; choice = FRONT_USER_CREATE;
    assert(h_acc_ShowSel(&out, settings) == RES_ACC_CANCELED && calls == before);
    memset(settings, 0, sizeof settings); settings[0x81] = 1;
    assert(h_acc_ShowSel(&out, settings) == RES_FAIL && calls == before);
    settings[0x84] = 1; choice = 1;
    assert(h_acc_ShowSel(&out, settings) == RES_OK && dm_uid_user(&out) == 1);
    pthread_t threads[4];
    for (int i = 0; i < 4; i++) assert(!pthread_create(&threads[i], NULL, session_thread, NULL));
    for (int i = 0; i < 4; i++) assert(!pthread_join(threads[i], NULL));
    assert(h_acc_ListOpen(&n, list, 8) == RES_OK && n == 0 && waiting == 0);
    child(argv[0], "--restart", save);
    child(argv[0], "--picked", save);
    check_names(save);
    snprintf(path, sizeof path, "%s.users", save); FILE *f = fopen(path, "w"); assert(f); fputs("broken registry\n", f); fclose(f);
    child(argv[0], "--corrupt", save);
    unlink(path);
    snprintf(path, sizeof path, "%s/missing/save", root); child(argv[0], "--unwritable", path);
    rmdir(root);
    puts("t_account: OK (selection, sessions, persistence, local UTF-8 and unchanged Nextendo names)");
    return 0;
}
