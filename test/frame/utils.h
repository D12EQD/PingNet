#pragma once
#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "def.h"

/* 填写相同格式 */
static inline void fill_pattern(u8 *p, size_t n, u8 seed) {
    for (size_t i = 0; i < n; i++)
        p[i] = (u8)((seed + i * 5) & 0xff);
}

/* 创建一对套接字文件描述符 */
static inline int make_pair(int sv[2]) { return socketpair(AF_UNIX, SOCK_STREAM, 0, sv); }

/* 设置非阻塞 */
static inline void set_nonblock(int fd) {
    int fl = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}

/* 选网卡 可选环境依赖 */
static inline const char *pick_iface(void) {
    const char *env = getenv("TCPTOY_IFACE");
    if (env && *env)
        return env;
    if (if_nametoindex("lo"))
        return "lo";
    if (if_nametoindex("wlp130s0"))
        return "wlp130s0";
    return "lo";
}

/* 读出文件描述符所有字节数量 */
static inline size_t drain(int fd, u8 *dst, size_t n) {
    size_t got = 0;
    while (got < n) {
        ssize_t r = read(fd, dst + got, n - got);
        if (r <= 0)
            break;
        got += (size_t)r;
    }
    return got;
}
