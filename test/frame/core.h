#pragma once
#include <string.h>
#include "core/eth.h"

// core 模块测试依赖

static inline NetInfo fake_netif(int fd) {
    NetInfo ni;
    memset(&ni, 0, sizeof(ni));
    ni.fd = fd;
    return ni;
}
