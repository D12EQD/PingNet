#pragma once

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include <arpa/inet.h>
#include <net/if.h>

#include "lib/pbuffer.h"

typedef u32 ip4_addr_t;

typedef struct {
    unsigned char addr[6];
} EthAddr;

// net information
typedef struct {
    i32         fd;       // RAW socket 文件描述符
    i32         ifindex;  // 网卡索引
    const char *name;     // 网卡名称缩写 (如 "en", "lo")
    char       *hostname; // 主机名 (可选)
    i32         flag;

    ip4_addr_t ip_addr; // IPv4 地址
    ip4_addr_t netmask; // 子网掩码
    ip4_addr_t gw;      // 默认网关
    EthAddr    hwaddr;  // MAC 地址
    u32        mtu;     // 最大传输单元 (如1500)
    u8         num;     // 网卡编号
    u8         link_up; // 1=链路已连接, 0=未连接

    Parena *pa; // 内存分配池
} NetInfo;

NetInfo *net_info_new(Parena *pa, const char *name);
i64      net_recv(NetInfo *netif, Pbuffer *buf);
i64      net_send(NetInfo *netif, Pbuffer *buf);
void     net_info_deinit(NetInfo *netif);
void     net_info_free(NetInfo *netif);
void     net_info_display(const NetInfo *netif);

#define MAC_DBG(ead)                                                                      \
    pr_cont_debug(#ead" = %02X:%02X:%02X:%02X:%02X:%02X\n", ead[0], ead[1], ead[2], ead[3],   \
                  ead[4], ead[5]);
