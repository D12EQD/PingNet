#pragma once

#include "def.h"
#include "lib/pbuffer.h"
#include "net_device.h"

// 以太网头
typedef struct __attribute__((packed)) {
    EthAddr dest; // 6 目的MAC
    EthAddr src;  // 6 源MAC
    u16     type; // 2 协议类型
} EthHead;

extern EthAddr eth_broadcast;
extern EthAddr eth_zero;

i64 eth_input(Pbuffer *buf, NetInfo *netif);
i64 eth_output(Pbuffer *buf, NetInfo *netif);
i64 eth_build_head(Pbuffer *buf, NetInfo *netif, EthAddr *dest_mac, u16 ethertype);
