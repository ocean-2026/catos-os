/*
 * posix_proc.h -- v2.83 minimal POSIX process-compat layer (posix-1206).
 *
 * Scope is intentionally a minimum closed loop, NOT full POSIX:
 *   fork  (address-space + redirect/fd copy, clone variant on task_t)
 *   exec  (replace the current task's image with a .ce, reuse the loader)
 *   waitpid (reap a child; report normal exit code vs. signal termination)
 *   SIGCHLD informational notice to the parent on child exit.
 *
 * The compatibility layer lives in src/posix_proc.c.  Existing syscall
 * numbers and their semantics are unchanged; the three process calls are
 * appended at the end of the syscall enum (append-only).  sec.c caps and
 * the scheduler are not modified.
 */
#ifndef POSIX_PROC_H
#define POSIX_PROC_H

#include <stdint.h>
#include "task.h"

/* Minimal signal numbers for this layer.  Existing job-control signals in
 * task.h keep their historical values; POSIX_SIGKILL is a fresh, non-
 * colliding local value used to record "killed / fault-terminated". */
#define POSIX_SIGKILL  10

/* ---- waitpid() status word (copied back to ring3) -----------------------
 * Bit 31: 1 = child was terminated by a signal; low 7 bits = signal number.
 *         0 = child exited normally; low 8 bits = exit status.
 * This mirrors the WIFEXITED / WIFSIGNALED split without encoding the
 * classical Unix wait(2) bit layout. */
#define POSIX_W_SIGNALED   0x80000000u
#define POSIX_WIFSIGNALED(s) (((uint32_t)(s) & POSIX_W_SIGNALED) != 0u)
#define POSIX_WIFEXITED(s)   (!POSIX_WIFSIGNALED(s))
#define POSIX_WEXITSTATUS(s) ((int)(((uint32_t)(s)) & 0xFFu))
#define POSIX_WTERMSIG(s)    ((int)(((uint32_t)(s)) & 0x7Fu))

/* fork(): parent returns the child tid (>0); child returns 0.  Negative is
 * an errno-style failure.  Only valid from a ring3 CE task. */
int posix_fork(task_t *cur, int_frame_t *f);

/* exec(): replace the current task's image with `path`.  Does not return
 * to the old image on success; negative errno on failure. */
int posix_exec_current(task_t *cur, const char *path, int argc,
                       char **argv);

/* waitpid(): block until `pid` exits, reap it, fill *status_u (may be 0).
 * Returns the reaped pid, or negative errno. */
int posix_waitpid(task_t *cur, int pid, uint32_t *status_u, int options);

#endif /* POSIX_PROC_H */
