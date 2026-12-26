/* errno.h -- freestanding <errno.h> 最小映射（cc 子集 v2）。
 *
 * CE 任务无内核 errno 线程存储；`errno` 是本翻译单元内的静态整型占位。
 * 错误号取 Linux ABI 常见值；语义为“最近一次失败的桩调用”，不做
 * 线程隔离，也不覆盖内核全部错误码。
 *
 * 未提供：errno 的线程局部存储、strerror、全部系统错误码表。
 */
#ifndef CC_STD_ERRNO_H
#define CC_STD_ERRNO_H

enum {
    ENOENT  = 2,
    EACCES  = 13,
    ENOMEM  = 12,
    EIO     = 5,
    EINVAL  = 22,
    ERANGE  = 34
};

int errno;

#endif /* CC_STD_ERRNO_H */
