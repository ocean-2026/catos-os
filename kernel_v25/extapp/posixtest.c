#include "ce_app.h"

/*
 * posixtest.ce -- posix-1206 minimal fork/exec/waitpid closed-loop probe.
 *
 * Three scenarios run in the parent process; each forks a child:
 *   T0-exit0   : child execs /bin/pecho0.ce, exits 0  -> waitpid: normal, code 0
 *   T1-exit7   : child execs /bin/pecho7.ce, exits 7  -> waitpid: normal, code 7
 *   T2-signaled: child spins in yield; parent kills it -> waitpid: signaled
 *
 * Status word contract (mirrors kernel posix_proc.h):
 *   bit 31 = 1  -> terminated by a signal; low 7 bits = signal number
 *   bit 31 = 0  -> exited normally; low 8 bits = exit status
 *
 * The probe prints one PASS/FAIL line per scenario and a SUMMARY line.  The
 * host driver greps the console for the three PASS lines and the SUMMARY.
 */

#define W_SIGNALED 0x80000000u

static void put_dec(catos_api_t *api, int v) {
    char b[12]; int i = 11;
    b[11] = 0;
    if (v == 0) { api->putc('0'); return; }
    int neg = 0;
    if (v < 0) { neg = 1; v = -v; }
    while (v > 0) { b[--i] = (char)('0' + (v % 10)); v /= 10; }
    if (neg) b[--i] = '-';
    api->write(&b[i]);
}

/* img = target image (ignored when expect_kill is set).
 * expect_code: required normal exit code.  Returns 1 on PASS, 0 on FAIL. */
static int scenario(catos_api_t *api, const char *img, int expect_kill,
                    int expect_code, const char *label) {
    int pid = api->posix_fork();
    if (pid < 0) {
        api->write(label); api->write(" FORK-ERR="); put_dec(api, pid);
        api->write("\n");
        return 0;
    }
    if (pid == 0) {
        /* child */
        if (expect_kill) {
            for (;;) api->yield();          /* spun until parent kills us */
        }
        char *av[2] = { (char *)img, 0 };
        int e = api->posix_exec(img, 1, av);
        api->write("exec failed rc="); put_dec(api, e); api->write("\n");
        api->exit(127);
    }

    /* parent */
    if (expect_kill) api->kill(pid);

    int status = -1;
    int r = api->posix_waitpid(pid, &status, 0);
    unsigned st = (unsigned)status;
    int ok;
    if (expect_kill) {
        ok = (r == pid) && ((st & W_SIGNALED) != 0u);
    } else {
        ok = (r == pid) && ((st & W_SIGNALED) == 0u) &&
             ((int)(st & 0xFFu) == expect_code);
    }

    api->write(label);
    api->write(ok ? " PASS " : " FAIL ");
    api->write("ret="); put_dec(api, r);
    api->write(" status="); put_dec(api, status);
    api->write("\n");
    return ok;
}

__attribute__((section(".text.ce_entry")))
int ce_main(int argc, char **argv) {
    (void)argc; (void)argv;
    catos_api_t *api = CE_API();

    int pass = 0, total = 0;

    total++;
    pass += scenario(api, "/bin/pecho0.ce", 0, 0, "T0-exit0");

    total++;
    pass += scenario(api, "/bin/pecho7.ce", 0, 7, "T1-exit7");

    total++;
    pass += scenario(api, 0, 1, 0, "T2-signaled");

    api->write("POSIXTEST SUMMARY "); put_dec(api, pass);
    api->write("/"); put_dec(api, total); api->write("\n");

    return (pass == total) ? 0 : 1;
}
