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
static int waiting, has_window = 1;
void *front_metal_layer(void) { return has_window ? (void *)1 : NULL; }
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
    for (int i = 2; i < DM_USERS; i++) {
        char key[24], name[12];
        snprintf(key, sizeof key, "DM_USER_%d_NAME", i + 1);
        snprintf(name, sizeof name, "Local %d", i + 1);
        setenv(key, name, 1);
    }
    char nick[33]; assert(h_acc_GetNick(nick, &u8) == RES_FAIL);  // names do not register users
    for (mode = DM_NET_OFFLINE; mode <= DM_NET_AUTO; mode++) {
        if (mode == DM_NET_NEXTENDO) continue;
        expect_nick(&k_uid, "Launch"); expect_nick(&u2, "Jos\xc3\xa9 \xe6\x97\xa5 \xf0\x9f\x98\x80");
        choice = 1; assert(h_acc_ShowSel(&out, NULL) == RES_OK && dm_uid_user(&out) == 1);
        assert(!strcmp(shown_nick[0], "Launch") && !strcmp(shown_nick[1], "Jos\xc3\xa9 \xe6\x97\xa5 \xf0\x9f\x98\x80"));
        assert(choices == 0x07 && shown == 3);  // fewer registered users than configured names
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
    for (int i = 2; i < DM_USERS; i++) {
        char key[24], name[12];
        Uid uid = user_uid(i);
        snprintf(key, sizeof key, "DM_USER_%d_NAME", i + 1);
        snprintf(name, sizeof name, "Local %d", i + 1);
        assert(h_acc_GetNick(nick, &uid) == RES_FAIL);
        assert(dm_account_create_user(i) == 0);
        expect_nick(&uid, name);
        choice = i; assert(h_acc_ShowSel(&out, NULL) == RES_OK && dm_uid_user(&out) == i);
        assert(!strcmp(shown_nick[i], name));
        unsetenv(key);
    }
    snprintf(registry, sizeof registry, "%s.users", other); assert(!unlink(registry));
    setenv("DM_SAVE", save, 1);
    unsetenv("DM_USER_1_NAME"); unsetenv("DM_USER_2_NAME");
}
static void expect_image(const Uid *uid, const void *bytes, size_t len) {
    uint64_t got = 0;
    assert(h_acc_LoadImage(&got, NULL, 0, uid) == RES_OK && got == len);
    unsigned char *out = malloc(len + 1); assert(out); out[len] = 0x7f;
    assert(h_acc_LoadImage(&got, out, len, uid) == RES_OK && got == len && out[len] == 0x7f && !memcmp(out, bytes, len));
    out[3] = 0x7f;
    assert(h_acc_LoadImage(NULL, out, 3, uid) == RES_OK && out[3] == 0x7f && !memcmp(out, bytes, 3));
    free(out);
}
static void write_image(const char *path, const void *bytes, size_t len) {
    FILE *f = fopen(path, "wb"); assert(f);
    assert(fwrite(bytes, 1, len, f) == len && !fclose(f));
}
static void check_images(const char *root) {
    size_t plain = sizeof k_profile_jpeg - 1;
    Uid u2 = user_uid(1), u8 = user_uid(7);
    expect_image(&k_uid, k_profile_jpeg, plain); expect_image(&u2, k_profile_jpeg, plain);
    expect_image(NULL, k_profile_jpeg, plain);
    char paths[DM_USERS][1024], key[24];
    for (int i = 0; i < DM_USERS; i++) {
        snprintf(paths[i], sizeof paths[i], "%s/image%d", root, i + 1);
        snprintf(key, sizeof key, "DM_USER_%d_IMAGE", i + 1);
        assert(!setenv(key, paths[i], 1));
    }
    // Add distinct legal comments to the host's known-good JPEG for two slots.
    unsigned char a[sizeof k_profile_jpeg + 5], b[sizeof a];
    memcpy(a, k_profile_jpeg, 2); memcpy(a + 2, "\xff\xfe\x00\x03" "A", 5);
    memcpy(a + 7, k_profile_jpeg + 2, plain - 2);
    memcpy(b, a, sizeof b - 1); b[6] = 'B';
    write_image(paths[0], a, sizeof a - 1); write_image(paths[1], b, sizeof b - 1);
    write_image(paths[2], "", 0);
    unsigned char wrong[sizeof a]; memcpy(wrong, a, sizeof a - 1);
    size_t sof = 0; while (sof + 8 < plain && (wrong[sof] != 0xff || wrong[sof + 1] != 0xc0)) sof++;
    assert(sof + 8 < plain && wrong[sof + 7] == 1 && wrong[sof + 8] == 0);
    wrong[sof + 8] = 1;
    write_image(paths[3], wrong, sizeof wrong - 1);
    write_image(paths[4], "not jpeg", 8);
    int fd = open(paths[5], O_WRONLY | O_CREAT | O_EXCL, 0600);
    assert(fd >= 0 && !ftruncate(fd, PROFILE_JPEG_MAX + 1) && !close(fd));
    write_image(paths[6], a, sizeof a - 3);  // truncated JPEG
    assert(!mkfifo(paths[7], 0600));        // must never block opening this
    expect_image(&u8, k_profile_jpeg, plain); // configured but not registered
    // Nextendo ignores the configured files both before and after a local load.
    mode = DM_NET_NEXTENDO;
    expect_image(&k_uid, k_profile_jpeg, plain); expect_image(&u2, k_profile_jpeg, plain);
    mode = DM_NET_OFFLINE;
    expect_image(&k_uid, a, sizeof a - 1); expect_image(&u2, b, sizeof b - 1);
    mode = DM_NET_NEXTENDO;
    expect_image(&k_uid, k_profile_jpeg, plain); expect_image(&u2, k_profile_jpeg, plain);
    mode = DM_NET_OFFLINE;
    // A size query cannot race a file replacement before the actual copy.
    assert(!unlink(paths[0])); expect_image(&k_uid, a, sizeof a - 1);
    for (int i = 3; i < DM_USERS; i++) assert(dm_account_create_user(i) == 0);
    FILE *log = tmpfile(); assert(log); int saved = dup(STDERR_FILENO);
    assert(saved >= 0 && dup2(fileno(log), STDERR_FILENO) == STDERR_FILENO);
    for (int i = 2; i < DM_USERS; i++) { Uid uid = user_uid(i); expect_image(&uid, k_profile_jpeg, plain); }
    fflush(stderr); assert(dup2(saved, STDERR_FILENO) == STDERR_FILENO && !close(saved));
    assert(fseek(log, 0, SEEK_SET) == 0);
    const char *reasons[] = {"file is empty or larger", "JPEG is not 256x256", "not a JPEG",
                             "file is empty or larger", "missing JPEG end marker", "not a regular file"};
    char line[256];
    for (int i = 0; i < 6; i++) assert(fgets(line, sizeof line, log) && strstr(line, "profile image ignored:") && strstr(line, reasons[i]));
    assert(!fgets(line, sizeof line, log)); fclose(log); // one rejection line per slot
    profile_image unused = {0};
    assert(!strcmp(load_profile_image(&unused, "relative.jpg"), "expected an absolute local path"));
    assert(!strcmp(load_profile_image(&unused, paths[0]), "cannot open the file"));
    assert(!strcmp(check_profile_jpeg((const uint8_t *)"\xff\xd8\xff\xd9", 4), "invalid JPEG"));
    for (int i = 1; i < DM_USERS; i++) assert(!unlink(paths[i]));
}
static void *session_thread(void *unused) {
    (void)unused;
    for (int i = 0; i < 100; i++) {
        UserHandle h; assert(h_acc_OpenUser(&h, &k_uid) == RES_OK); h_acc_CloseUser(&h); h_acc_CloseUser(&h);
    }
    return NULL;
}
struct pop_race_arg { UserHandle users[8]; int n; };
static void *pop_race_thread(void *p) {
    struct pop_race_arg *a = p;
    h_acc_PopOpen(&a->n, a->users, 8);
    h_acc_PushOpen();
    return NULL;
}
static void child_env(const char *exe, const char *mode, const char *save, const char *open_users) {
    pid_t pid = fork(); assert(pid >= 0);
    if (!pid) {
        if (open_users) setenv("DM_OPEN_USERS", open_users, 1); else unsetenv("DM_OPEN_USERS");
        execl(exe, exe, mode, save, NULL); _exit(127);
    }
    int status; assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
}
static void child(const char *exe, const char *mode, const char *save) { child_env(exe, mode, save, NULL); }
int main(int argc, char **argv) {
    unsetenv("DM_KEYS"); unsetenv("DM_CTL");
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
        } else if (!strcmp(argv[1], "--handoff")) {
            UserHandle users[8];
            h_acc_PopOpen(&n, users, 8);
            const char *open_users = getenv("DM_OPEN_USERS");
            assert(n == 2 && open_users && !strcmp(open_users, "5"));
            assert(dm_uid_user(&users[0]) == 0 && dm_uid_user(&users[1]) == 2 && users[0].v[2] != users[1].v[2]);
            Uid u3 = user_uid(2);
            assert(h_acc_LastOpened(&out) == RES_OK && !memcmp(&out, &u3, 16));
            h_acc_PopOpen(&n, users + 2, 6); assert(n == 0);
            assert(h_acc_ListOpen(&n, list, 8) == RES_OK && n == 2);
            h_acc_CloseUser(&users[0]); h_acc_CloseUser(&users[1]);
            assert(h_acc_ListOpen(&n, list, 8) == RES_OK && n == 0);
        } else if (!strcmp(argv[1], "--handoff-active")) {
            UserHandle users[2];
            h_acc_PopOpen(&n, users, 2);
            assert(n == 2 && dm_uid_user(&users[0]) == 0 && dm_uid_user(&users[1]) == 2);
            assert(!dm_account_uid_exists(&users[0]) && dm_account_uid_exists(&users[1]));
            h_acc_PushOpen();
            int active;
            assert(dm_account_pushed_users(&active) == 5 && active == 2);
        } else if (!strcmp(argv[1], "--handoff-race")) {
            struct pop_race_arg args[4] = {0}; pthread_t threads[4];
            for (int i = 0; i < 4; i++) assert(!pthread_create(&threads[i], NULL, pop_race_thread, &args[i]));
            for (int i = 0; i < 4; i++) assert(!pthread_join(threads[i], NULL));
            int total = 0, winners = 0;
            for (int i = 0; i < 4; i++) {
                total += args[i].n;
                if (args[i].n) {
                    winners++;
                    for (int j = 0; j < args[i].n; j++) h_acc_CloseUser(&args[i].users[j]);
                }
            }
            assert(winners == 1 && total == 2);
            assert(h_acc_ListOpen(&n, list, 8) == RES_OK && n == 0);
        } else if (!strcmp(argv[1], "--handoff-bounded")) {
            UserHandle users[2];
            h_acc_PopOpen(&n, users, 1); assert(n == 1 && dm_uid_user(&users[0]) == 0);
            h_acc_PopOpen(&n, users + 1, 1); assert(n == 0);
            h_acc_CloseUser(&users[0]);
            assert(h_acc_ListOpen(&n, list, 8) == RES_OK && n == 0);
        } else if (!strcmp(argv[1], "--handoff-unreg")) {
            UserHandle users[8];
            h_acc_PopOpen(&n, users, 8); assert(n == 1 && dm_uid_user(&users[0]) == 2);
            h_acc_CloseUser(&users[0]);
            assert(h_acc_ListOpen(&n, list, 8) == RES_OK && n == 0);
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
    // Strict parsing of DM_OPEN_USERS hex masks.
    assert(parse_open_users(NULL, NULL) == 0 && parse_open_users("", NULL) == 0 && parse_open_users("broken", NULL) == 0);
    assert(parse_open_users(" 1", NULL) == 0 && parse_open_users("+1", NULL) == 0 && parse_open_users("-1", NULL) == 0 && parse_open_users("-0", NULL) == 0);
    assert(parse_open_users("0x1", NULL) == 0 && parse_open_users("100", NULL) == 0 && parse_open_users("ffffffffffffffff", NULL) == 0);
    assert(parse_open_users("0", NULL) == 0 && parse_open_users("5", NULL) == 5 && parse_open_users("ff", NULL) == 0xff && parse_open_users("FF", NULL) == 0xff && parse_open_users("0005", NULL) == 5);
    assert(parse_open_users("5:2", NULL) == 0 && parse_open_users("5:30", NULL) == 0);
    // PushOpenUsers snapshots in memory without mutating environ or feeding same-process PopOpenUsers;
    // duplicate sessions deduplicate and the snapshot survives closing handles before ExecuteProgram.
    unsetenv("DM_OPEN_USERS");
    assert(dm_account_pushed_users(NULL) == 0);
    assert(h_acc_OpenUser(&h, &k_uid) == RES_OK && h_acc_OpenUser(&other, &u3) == RES_OK);
    UserHandle duplicate; assert(h_acc_OpenUser(&duplicate, &u3) == RES_OK);
    h_acc_PushOpen();
    assert(dm_account_pushed_users(NULL) == 0x5 && !getenv("DM_OPEN_USERS"));
    h_acc_CloseUser(&h); h_acc_CloseUser(&other); h_acc_CloseUser(&duplicate);
    assert(dm_account_pushed_users(NULL) == 0x5);
    UserHandle popped[2]; h_acc_PopOpen(&n, popped, 2); assert(n == 0);
    h_acc_PopOpen(NULL, NULL, 0);
    char mask_text[16]; snprintf(mask_text, sizeof mask_text, "%x", dm_account_pushed_users(NULL));
    child_env(argv[0], "--handoff", save, mask_text);
    child_env(argv[0], "--handoff-active", save, "5:3");
    child_env(argv[0], "--handoff-race", save, mask_text);
    child_env(argv[0], "--handoff-bounded", save, "ff");
    child_env(argv[0], "--handoff-unreg", save, "84");
    h_acc_PushOpen(); assert(dm_account_pushed_users(NULL) == 0);
    child(argv[0], "--picked", save);
    check_names(save);
    check_images(root);
    snprintf(path, sizeof path, "%s.users", save); FILE *f = fopen(path, "w"); assert(f); fputs("broken registry\n", f); fclose(f);
    child(argv[0], "--corrupt", save);
    unlink(path);
    snprintf(path, sizeof path, "%s/missing/save", root); child(argv[0], "--unwritable", path);
    rmdir(root);
    puts("t_account: OK (selection, sessions, persistence, local UTF-8 and JPEGs, unchanged Nextendo)");
    return 0;
}
