/* case: 437-global-struct-string-init.c
 * category: initializer
 * baseline: PASS
 * feature: 全局结构体花括号初始器中的 char* 成员接字符串字面量（重定位）
 * exit: 3
 */
struct Entry { char *name; int num; };
struct Entry table = { "alpha", 3 };
int ce_main(int argc, char **argv) {
    return table.num + table.name[0] - 'a';
}
