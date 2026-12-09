typedef struct { int k; } B;
typedef struct { B *b; int n; } A;
static A ga;
static A *fa(void) { return &ga; }
int ce_main(int argc, char **argv) { return fa()->b->k + fa()->n; }
