/* devreg.h - unified driver registry (probe -> init -> ops).
 * feat/hw-1206 item 2: one table that enumerates every kernel driver with
 * a state accessor, so `devlist` can answer "what is bound, and by which
 * driver" without each caller re-scanning PCI.  The legacy per-driver call
 * sites (kernel.c) stay valid: the registry wraps the same functions.
 */
#ifndef DEVREG_H
#define DEVREG_H

#include <stdint.h>

typedef struct dev_drv {
    const char *name;      /* driver name, e.g. "nvme"                 */
    const char *kind;      /* block | net | input                      */
    int       (*init)(void);   /* probe+init; 1/0 like the legacy entry */
    int       (*state)(void);  /* 1 = bound and usable right now        */
    const char *ops;       /* short op summary shown by devlist        */
    int bound;             /* filled by devreg_probe_all()             */
    int tried;             /* init already attempted this boot         */
} dev_drv_t;

void        devreg_probe_all(void);   /* idempotent, only unbound tried  */
int         devreg_count(void);
dev_drv_t  *devreg_at(int i);
int         devreg_bound_count(void);
void        devreg_dump(void);        /* devlist output: COM1 + VGA      */
int         devreg_render(char *buf, int max);  /* same text, no output  */

#endif
