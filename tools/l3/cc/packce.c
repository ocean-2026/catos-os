/*
 * packce.c -- cc-subset CE01 packager (M4-4 self-host variant of
 * tools/l3/packce.c).  Compiled by cc.ce into /bin/packce.ce and run inside
 * CatOS (or the host ce_sim.py harness).
 *
 * usage: packce.ce IN.BIN OUT.CE <bss> <api_offset>
 *
 * Identical limits to the kernel loader (include/ce.h): image <= 0x50000,
 * bss <= 0x40000, image+bss <= 0x80000, api+4 <= image.
 *
 * Subset notes: no stdio/stdlib/string; file I/O and heap go through the
 * vsyscall table; strings are the only libc helpers we need (own parser).
 */
typedef unsigned int uint32_t;
typedef unsigned char uint8_t;
typedef void catos_api_t;
catos_api_t *__ce_api = 0;

enum {
    HDR = 20,
    MAX_IMAGE = 0x50000,
    MAX_BSS = 0x40000,
    MAX_TOTAL = 0x80000,
    CHUNK = 16384
};

static uint32_t parse_u(char *s) {
    uint32_t v = 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
        while (*s) {
            uint32_t d;
            if (*s >= '0' && *s <= '9') d = (uint32_t)(*s - '0');
            else if (*s >= 'a' && *s <= 'f') d = (uint32_t)(*s - 'a' + 10);
            else if (*s >= 'A' && *s <= 'F') d = (uint32_t)(*s - 'A' + 10);
            else break;
            v = v * 16 + d;
            s++;
        }
    } else {
        while (*s >= '0' && *s <= '9') {
            v = v * 10 + (uint32_t)(*s - '0');
            s++;
        }
    }
    return v;
}

int ce_main(int argc, char **argv) {
    catos_api_t *api = __ce_api;
    uint32_t bss, api_off, size, off, i;
    uint8_t *buf;
    uint8_t hdr[HDR];
    uint32_t words[4];

    if (argc < 5) {
        api->write("packce: usage: packce IN.BIN OUT.CE bss api_off\n");
        return 1;
    }
    char *in = argv[1];
    char *out = argv[2];
    bss = parse_u(argv[3]);
    api_off = parse_u(argv[4]);

    int sz = api->fsize(in);
    if (sz < 0) { api->write("packce: input missing\n"); return 1; }
    size = (uint32_t)sz;
    if (size > MAX_IMAGE) { api->write("packce: image too big\n"); return 1; }
    if (bss > MAX_BSS) { api->write("packce: bss too big\n"); return 1; }
    if (size + bss > MAX_TOTAL) { api->write("packce: image+bss too big\n"); return 1; }
    if (api_off + 4 > size) { api->write("packce: api_offset out of range\n"); return 1; }

    buf = (uint8_t *)api->alloc(size);
    if (!buf) { api->write("packce: oom\n"); return 1; }

    int n = 0;
    while ((uint32_t)n < size) {
        int want = (int)(size - (uint32_t)n);
        if (want > CHUNK) want = CHUNK;
        int got = api->file_read(in, (char *)(buf + n), want, n);
        if (got < 0) { api->write("packce: read error\n"); return 1; }
        n += got;
        if (got == 0) break;
    }

    hdr[0] = 'C'; hdr[1] = 'E'; hdr[2] = '0'; hdr[3] = '1';
    words[0] = 0; words[1] = bss; words[2] = api_off; words[3] = size;
    for (i = 0; i < 4; i++) {
        hdr[4 + i * 4]     = (uint8_t)(words[i] & 0xff);
        hdr[4 + i * 4 + 1] = (uint8_t)((words[i] >> 8) & 0xff);
        hdr[4 + i * 4 + 2] = (uint8_t)((words[i] >> 16) & 0xff);
        hdr[4 + i * 4 + 3] = (uint8_t)((words[i] >> 24) & 0xff);
    }

    api->file_write(out, (char *)hdr, HDR, 0);
    off = 0;
    while (off < size) {
        int w = (int)(size - off);
        if (w > CHUNK) w = CHUNK;
        api->file_write(out, (char *)(buf + off), w, 1);
        off += (uint32_t)w;
    }

    api->write("packce: OK image=");
    api->print_int((int)size);
    api->write(" bss=0x"); api->print_hex(bss);
    api->write(" api=0x"); api->print_hex(api_off);
    api->putc(10);
    return 0;
}
