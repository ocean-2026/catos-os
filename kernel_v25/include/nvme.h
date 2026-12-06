/* nvme.h - minimal read-only NVMe driver (feat/hw-1206) */
#ifndef NVME_H
#define NVME_H
#include <stdint.h>
int nvme_probe(void);                 /* scan + init + read LBA0, 1 = ready */
int nvme_ready(void);
int nvme_read_lba(uint64_t lba, void *buf);   /* one 512B block */
const char *nvme_model(void);
#endif
