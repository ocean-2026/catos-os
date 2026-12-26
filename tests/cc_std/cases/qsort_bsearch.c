/* case: qsort_bsearch.c
 * category: cc_std
 * feature: qsort/bsearch 与独立手算序列对拍；比较器经 void* 传入
 * exit: 42
 */
#include <stdlib.h>

static int cmp_int(void *a, void *b) {
    return *(int *)a - *(int *)b;
}

int ce_main(int argc, char **argv) {
    int arr[6];
    int key;
    int *found;

    arr[0] = 5; arr[1] = 2; arr[2] = 8;
    arr[3] = 1; arr[4] = 9; arr[5] = 3;
    qsort(arr, 6, 4, cmp_int);

    /* reference: sorted [1,2,3,5,8,9] */
    if (arr[0] != 1 || arr[1] != 2 || arr[2] != 3) return 21;
    if (arr[3] != 5 || arr[4] != 8 || arr[5] != 9) return 21;

    key = 8;
    found = (int *)bsearch(&key, arr, 6, 4, cmp_int);
    if (found == 0 || *found != 8) return 22;

    key = 7;
    if (bsearch(&key, arr, 6, 4, cmp_int) != 0) return 23;

    return 42;
}
