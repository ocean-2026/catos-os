/* case: 445-double-pointer-chain.c
 * category: struct-member
 * baseline: PASS
 * feature: Node ** 经数组下标 + 多级 -> 穿透到结构体成员（深指针链）
 * exit: 18
 */
struct Node { int value; struct Node *next; };
struct Node n1, n2;
int ce_main(int argc, char **argv) {
    struct Node *arr[2];
    struct Node **p = arr;
    n1.value = 5; n2.value = 9; n1.next = &n2; n2.next = 0;
    arr[0] = &n1; arr[1] = &n2;
    return p[0]->next->value + p[1]->value;
}
