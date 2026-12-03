#pragma once

#include "def.h"
#include "eth.h"
#include "lib/logger.h"
#include "net_device.h"

typedef struct __attribute__((packed)) {
    u16        htype;    // 硬件类型
    u16        ptype;    // 上层类型协议
    u8         mac_len;  // mac 地址长度
    u8         ip_len;   // ip 地址长度
    u16        opcode;   // 操作类型
    EthAddr    src_mac;  // 发送方 MAC
    ip4_addr_t src_ip;   // 发送方 IP
    EthAddr    dest_mac; // 目标 MAC
    ip4_addr_t dest_ip;  // 目标 IP
} ArpHead;

bool arp_request(NetInfo *netif, ip4_addr_t *dest_ip);
bool arp_input(Pbuffer *buf, NetInfo *netif);
bool arp_output(Pbuffer *buf, NetInfo *netif);
