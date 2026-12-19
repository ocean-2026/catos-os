/*
 * initstate.c -- v2.91 first-time setup transactional state (see initstate.h).
 */
#include "initstate.h"
#include "fs.h"
#include "user.h"
#include "serial_log.h"

#define INIT_STATE_PATH  "/etc/init.state"
#define INIT_STAGE_PATH  "/etc/init.state.tmp"

static int g_phase_done;   /* cached: 1 = committed done */
static int g_loaded;

static int parse_phase_done(const char *buf, int n) {
    /* accept either `phase=done` line or a bare `done` token; anything else
     * (absent file, truncated, pending) counts as not-done. */
    if (n <= 0) return 0;
    for (int i = 0; i < n; i++) {
        if (buf[i] == 'd' && i + 3 < n && buf[i + 1] == 'o' &&
            buf[i + 2] == 'n' && buf[i + 3] == 'e') {
            return 1;
        }
    }
    return 0;
}

static uint32_t slen(const char *s) { uint32_t n = 0; while (s && s[n]) n++; return n; }

static void write_phase(const char *phase) {
    /* Stage first: write the staging file, swap it over the final marker only
     * after the staging write succeeded.  A crash in between leaves the old
     * final phase in place (pending), so the next boot re-enters setup. */
    if (fs_write_text(INIT_STAGE_PATH, phase, slen(phase)) != 0) {
        ser_write("INIT: stage write failed\n");
        return;
    }
    (void)fs_delete(INIT_STATE_PATH);
    if (fs_write_text(INIT_STATE_PATH, phase, slen(phase)) != 0) {
        ser_write("INIT: final marker write failed\n");
        return;
    }
    (void)fs_delete(INIT_STAGE_PATH);
}

void initstate_init(void) {
    g_loaded = 1;
    static char buf[128];
    int n = fs_fs_ready() ? fs_read_text(INIT_STATE_PATH, buf, sizeof(buf) - 1) : 0;
    if (n <= 0) {
        /* Fresh volume: no committed marker yet.  Seed `pending` so a later
         * crash before `done` still reports setup as unfinished. */
        g_phase_done = 0;
        if (fs_fs_ready()) write_phase("phase=pending\n");
        ser_write("INIT: phase=pending (fresh first-boot)\n");
        return;
    }
    g_phase_done = parse_phase_done(buf, n);
    ser_write(g_phase_done ? "INIT: phase=done\n" : "INIT: phase=pending\n");
}

int initstate_is_done(void)  { return g_phase_done; }
int initstate_pending(void)  { return g_loaded && !g_phase_done; }
const char *initstate_phase(void) { return g_phase_done ? "done" : "pending"; }

void initstate_maybe_complete(void) {
    if (g_phase_done) return;
    int have_regular = 0, have_pw = 0;
    for (int i = 0; i < MAX_USERS; i++) {
        user_rec_t *u = user_at(i);
        if (!u || !u->used) continue;
        if (u->uid != UID_SYSTEM) have_regular = 1;
        if (user_pw_is_set(u)) have_pw = 1;
    }
    if (have_regular && have_pw) initstate_commit_done();
}

void initstate_commit_done(void) {
    write_phase("phase=done\n");
    g_phase_done = 1;
    /* The built-in system account becomes hidden once setup commits.  It is
     * still resolvable only by a privileged caller afterwards. */
    user_rec_t *sys = user_by_name("system");
    if (sys) {
        user_set_hidden(sys, 1);
        user_save();
    }
    ser_write("INIT: committed done; system account hidden\n");
}
