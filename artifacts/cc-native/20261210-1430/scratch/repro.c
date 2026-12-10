typedef struct { int x; } dummy_t;
typedef struct { char name[32]; int fn; } mac_t;
static mac_t g_mac[8];
int ce_main(void) {
    int i;
    for (i = 0; i < 2; i++)
        if (g_mac[i].name[0]) return i;
    return 0;
}
