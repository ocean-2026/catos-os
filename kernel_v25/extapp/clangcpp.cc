/*
 * clangcpp.cc -- route-A probe: minimal C++ compiled with clang++/ld.lld
 * into a CatOS CE01 image.
 *
 * Language features exercised: namespace, struct-based class with ctor and
 * method, function template, template instantiation, const method.
 * Deliberately avoids: stdlib headers (no <string>/<vector>), exceptions,
 * RTTI, `new`/`delete`, vtables with dynamic allocation.
 *
 * The CE ABI slot is the same 4-byte .ce_api cell as the C probes.
 */
#include "ce_abi.h"

/* CE ABI slot: 4-byte .ce_api cell; kernel loader patches it before entry.
 * Matches the C++-linkage declaration in ce_abi.h (no extern "C" here). */
catos_api_t *__ce_api __attribute__((section(".ce_api"))) = (catos_api_t *)0;

namespace catosprobe {

struct Box {
    int v;
    explicit Box(int x) : v(x) {}
    int twice() const { return v * 2; }
};

template <typename T>
T add(T a, T b) { return a + b; }

const char *tag() { return "C++ namespace+class+template"; }

}  // namespace catosprobe

extern "C" __attribute__((section(".text.ce_entry")))
int ce_main(int argc, char **argv) {
    catos_api_t *api = CE_API();
    (void)argc; (void)argv;

    catosprobe::Box b(21);

    api->write("Hello from clang C++ probe!\n");
    api->write(catosprobe::tag());
    api->write("\n");

    api->write("box.twice()=");
    api->print_int(b.twice());
    api->write("\n");

    api->write("add<int>=");
    api->print_int(catosprobe::add(20, 22));
    api->write("\n");

    api->write("add<long>=");
    api->print_int((int)catosprobe::add(3L, 4L));
    api->write("\n");

    return 0;
}
