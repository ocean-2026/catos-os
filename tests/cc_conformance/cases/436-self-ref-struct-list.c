/* case: 436-self-ref-struct-list.c
 * category: struct-member
 * baseline: PASS
 * feature: 自引用结构体指针成员（struct Node *next）取址与 -> 成员链穿透
 * exit: 3
 */
struct Node { int value; struct Node *next; };
struct Node n1, n2, n3;
int ce_main(int argc, char **argv) {
    n1.value = 1; n1.next = &n2;
    n2.value = 2; n2.next = &n3;
    n3.value = 3; n3.next = 0;
    return n1.next->next->value;
}
