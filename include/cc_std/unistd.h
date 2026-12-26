/* unistd.h -- freestanding <unistd.h> 最小映射（cc 子集 v2）。
 *
 * 桩层：read/write/close/lseek/getpid/sleep 全部返回 0/1，不接内核文件
 * 描述符表。真实 CE I/O 走 api->file_read / api->file_write。
 *
 * 未提供：fork/exec/pipe/dup/ioctl/sysconf/access/chdir/getcwd/
 * 用户/组 ID 系列、符号链接与设备节点接口。
 */
#ifndef CC_STD_UNISTD_H
#define CC_STD_UNISTD_H

typedef int pid_t;

static int read(int fd, void *buf, int n) {
    (void)fd; (void)buf; (void)n; return 0;
}
static int write(int fd, const void *buf, int n) {
    (void)fd; (void)buf; (void)n; return 0;
}
static int close(int fd) { (void)fd; return 0; }
static int lseek(int fd, int off, int whence) {
    (void)fd; (void)off; (void)whence; return 0;
}
static int getpid(void) { return 1; }
static unsigned int sleep(unsigned int s) { (void)s; return 0; }

#endif /* CC_STD_UNISTD_H */
