#include "ce_abi.h"

/* ==========================================================================
 * 定性：**参考件（reference-only），不是发行版的 curl 实现**
 *
 * 真正的 `curl` 是内核 shell 内建命令（`src/posix.c` 命令表 + `CAP_NET`，
 * 走 `tls_https_get`/`net_http_*`），门禁与验收全部只认那一条路径：
 * HTTPS 证书链/根锚点/SAN/有效期、gzip/chunked、跨协议 3xx 都由内核栈负责。
 *
 * 本文件是 v2.7x 时期的 CE 侧最小 HTTP 客户端样例，保留用途只有两个：
 *   1) 演示 CE 应用如何用 `catos_api_t` 访问网络（教学样例）；
 *   2) 作为 CE 网卡/API 回归的手工探针。
 * 它**不承担门禁职责**，也没有 TLS；两者行为不一致时以内核 `curl` 为准。
 * 合并方向已定：不做双实现维护，只保留本定性说明（待办表 §8 P2 收口）。
 * ========================================================================== */

catos_api_t *__ce_api __attribute__((section(".ce_api"))) = (catos_api_t *)0;

/* curl.ce - tiny HTTP client using the CatOS network API (reference sample).
 *   run /bin/curl.ce http://10.0.2.2:8080/API.txt   (URL as argument)
 *   run /bin/curl.ce                                 (then type an URL)
 */
__attribute__((section(".text.ce_entry")))
int ce_main(int argc, char **argv) {
    catos_api_t *api = CE_API();
    char url[160];
    char buf[16384];   /* H3-3: was 1024 -- bodies beyond a single sector were truncated */

    api->set_fg(2);
    api->write("=== CatOS curl ===\n");
    api->set_fg(7);

    if (api->net_init() < 0) {
        api->write("network: no network card found (add -device pcnet)\n");
        return 0;
    }
    if (!api->net_up()) {
        api->write("network: adapter not ready\n");
        return 0;
    }
    api->write("net: up (10.0.2.15)\n");

    if (argc > 1 && argv[1] && argv[1][0]) {
        api->strcpy(url, argv[1]);          /* URL came from the command line */
    } else {
        api->write("URL> ");
        if (api->readline(url, sizeof(url)) <= 0) return 0;
    }

    api->write("fetching ...\n");
    int n = api->http_get(url, buf, sizeof(buf));
    if (n < 0) {
        api->write("curl: error ");
        api->print_int(n);
        api->write(" (1=NIC 2=host 3=connect 4=http 5=resp 6=send)\n");
        return 0;
    }
    api->write("--- response ---\n");
    api->write(buf);
    api->write("\n--- done: ");
    api->print_int(n);
    api->write(" bytes ---\n");
    return 0;
}
