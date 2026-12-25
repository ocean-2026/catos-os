/* rep8: 16B 结构体用返回结构体的调用初始化
 * 期望: q.x+q.y+q.z+q.w == 2+4+6+8 == 20
 */
struct p16 { int x; int y; int z; int w; };
struct p16 mk(void) { struct p16 r; r.x = 2; r.y = 4; r.z = 6; r.w = 8; return r; }
int ce_main(int argc, char **argv) {
    struct p16 q = mk();
    return q.x + q.y + q.z + q.w;
}
