/* case: 438-global-struct-array-string.c
 * category: initializer
 * baseline: PASS
 * feature: 全局结构体数组逐元素花括号初始器，char* 成员接字符串字面量
 * exit: 10
 */
struct Entry { char *name; int num; };
struct Entry table[2] = { {"alpha", 3}, {"beta", 7} };
int ce_main(int argc, char **argv) {
    return table[0].num + table[1].num;
}
