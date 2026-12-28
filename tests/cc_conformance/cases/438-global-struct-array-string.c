/* case: 438-global-struct-array-string.c
 * category: initializer
 * baseline: PASS
 * feature: 全局结构体数组逐元素花括号初始器，char* 成员接字符串字面量（回读串首/次字符锁重定位槽位）
 * exit: 13
 */
struct Entry { char *name; int num; };
struct Entry table[2] = { {"alpha", 3}, {"beta", 7} };
int ce_main(int argc, char **argv) {
    return table[0].num + table[1].num
           + table[0].name[0] - 'a' + table[1].name[1] - 'b';
}
