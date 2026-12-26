/*
 * clangc.c -- route-A probe: C application compiled with the clang/ld.lld
 * cross toolchain (replacing gcc/ld PE flow) into a CatOS CE01 image.
 *
 * ABI mirrors minimal_ce.c / hello.c: the single .ce_api slot is defined
 * here; the kernel loader fills it before jumping to ce_main().
 */
#include "ce_abi.h"

catos_api_t *__ce_api __attribute__((section(".ce_api")));

__attribute__((section(".text.ce_entry")))
int ce_main(int argc, char **argv) {
    catos_api_t *api = CE_API();
    char t[24];
    (void)argc; (void)argv;

    api->write("Hello from clang-cross CE!\n");
    api->write("route A: clang 14 + ld.lld, i386 freestanding\n");

    api->time_str(t);
    api->write("Time: ");
    api->write(t);
    api->write("\n");

    {
        char *p = (char *)api->alloc(64);
        if (p) {
            int i;
            for (i = 0; i < 10; i++) p[i] = (char)('a' + i);
            p[10] = 0;
            api->write("alloc test: ");
            api->write(p);
            api->write("\n");
            api->free(p);
        } else {
            api->write("alloc test: out of memory\n");
        }
    }
    return 0;
}
