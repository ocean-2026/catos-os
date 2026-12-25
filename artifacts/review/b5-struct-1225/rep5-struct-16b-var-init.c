/* rep5: 16B 结构体用同类型变量初始化（4 dword 块拷贝）
 * 期望: a.x+a.y+a.z+a.w == 1+2+3+4 == 10
 */
struct p16 { int x; int y; int z; int w; };
int ce_main(int argc, char **argv) {
    struct p16 b; b.x = 1; b.y = 2; b.z = 3; b.w = 4;
    struct p16 a = b;
    return a.x + a.y + a.z + a.w;
}
