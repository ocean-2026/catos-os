/* fcntl.h -- freestanding <fcntl.h> 最小映射（cc 子集 v2）。
 *
 * open() 标志位取 Linux ABI 数值（十进制书写规避 cc 八进制字面量限制）。
 * 用枚举而非对象宏：cc 预处理宏表有 48 项上限，尽量把常量留给枚举表。
 * fcntl()/open() 系统调用桩不在本头——CE 目标经 api->file_read /
 * api->file_write 访问文件。
 */
#ifndef CC_STD_FCNTL_H
#define CC_STD_FCNTL_H

enum {
    O_RDONLY  = 0,
    O_WRONLY  = 1,
    O_RDWR    = 2,
    O_CREAT   = 64,
    O_TRUNC   = 128,
    O_APPEND  = 256
};

#endif /* CC_STD_FCNTL_H */
