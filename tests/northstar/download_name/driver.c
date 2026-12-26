/* driver.c -- semantic self-test for the lifted download_name module.
 * exit 42 when all assertions hold; 91..96 identify the failing check.
 * Our own test code; no upstream test content copied.
 */
#include <string.h>

int ce_main(int argc, char **argv)
{
    char *r;

    (void)argc;
    (void)argv;

    /* 1: a plain name passes through unchanged. */
    r = ns_download_file_name("report.pdf");
    if (!r || strcmp(r, "report.pdf") != 0) return 91;
    g_free(r);

    /* 2: path separators / reserved characters become '_', none survive. */
    r = ns_download_file_name("a/b?c.txt");
    if (!r || strstr(r, "/") != 0 || strstr(r, "?") != 0) return 92;
    g_free(r);

    /* 3: a Windows device stem (CON) is prefixed with '_'. */
    r = ns_download_file_name("CON.txt");
    if (!r || strcmp(r, "_CON.txt") != 0) return 93;
    g_free(r);

    /* 4: trailing dots and spaces are stripped. */
    r = ns_download_file_name("evil.exe. ");
    if (!r || strcmp(r, "evil.exe") != 0) return 94;
    g_free(r);

    /* 5: a hidden name (leading dot) is refused -> NULL. */
    r = ns_download_file_name(".hidden");
    if (r != 0) return 95;

    return 42;
}
