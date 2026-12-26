/* signal.h -- freestanding <signal.h> 最小映射（cc 子集 v2）。
 *
 * 信号编号走枚举（短名，落在 cc 枚举名 23 字符截断限制内）；raise() 是桩。
 * signal() 处理器注册需要函数指针形参类型，cc 当前语言面尚未支持函数指针
 * 形参声明（另一条线在修 cc.c），故本头不声明 signal()/sighandler_t。
 *
 * 未提供：signal()/sigaction()/sigmask/setjmp 系列、信号处理器链。
 */
#ifndef CC_STD_SIGNAL_H
#define CC_STD_SIGNAL_H

enum {
    SIGINT  = 2,
    SIGABRT = 6,
    SIGKILL = 9,
    SIGTERM = 15
};

static int raise(int sig) { (void)sig; return 0; }

#endif /* CC_STD_SIGNAL_H */
