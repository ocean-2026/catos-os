#ifndef CATOS_INITSTATE_H
#define CATOS_INITSTATE_H

/*
 * initstate.h -- v2.91 first-time setup transactional state.
 *
 * A freshly installed CatOS has not completed first-time setup (set a
 * password and create at least one ordinary account) until it commits the
 * `done` marker.  While setup is pending:
 *   - the session auto-logs in as the built-in `system` account (no password);
 *   - every shutdown / reboot path is refused (menu, SAK, shell, syscall);
 *   - an abrupt power loss / reboot leaves the marker `pending`, so the next
 *     boot re-enters the first-init flow instead of continuing a half-setup
 *     machine.
 *
 * Persisted store: /etc/init.state (one line, `phase=<pending|done>`).
 * The write is staged through /etc/init.state.tmp before the final marker is
 * swapped in; a crash before the commit leaves the previous phase intact.
 */

/* Load (and seed if absent) the persisted phase.  Call after fs_init and
 * after the user database is loaded. */
void     initstate_init(void);

/* 1 when first-time setup has committed `done`. */
int      initstate_is_done(void);

/* 1 while setup is still pending (fresh install / interrupted setup). */
int      initstate_pending(void);

/* Commit `done`: persist the marker, then mark the built-in `system` account
 * hidden and persist the user database.  After this call system is excluded
 * from ordinary enumeration and login. */
void     initstate_commit_done(void);

/* v2.91: re-check the setup completion conditions after a password is set or
 * an account is created.  Commits `done` only when a non-system account
 * exists AND some account carries a password.  Safe to call repeatedly. */
void     initstate_maybe_complete(void);

/* Human-readable phase for serial logs / settings display. */
const char *initstate_phase(void);

#endif /* CATOS_INITSTATE_H */
