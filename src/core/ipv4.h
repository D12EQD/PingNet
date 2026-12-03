#pragma once

#include "def.h"
#include "net_device.h"

typedef struct {
    u8  ver_headlen;          // 版本(4位) + 首部长度(4位)
    u8  tos;              // 区分服务/服务类型
    u16 total_len;        // 总长度（字节）
    
    u16 id;               // 标识
    u16 flag_off;         // 标志(3位) + 片偏移(13位)
    
    u8  ttl;              // 生存时间
    u8  protocol;         // 上层协议
    u16 checksum;         // 首部校验和
    
    u32 src_addr;         // 源IP地址
    u32 dst_addr;         // 目的IP地址
} Ipv4Head __attribute__((packed));

bool ipv4_input(Pbuffer *buf, NetInfo *netif);

bool ipv4_output(Pbuffer *buf, NetInfo *netif, 
                 ip4_addr_t dest, ip4_addr_t src, u8 ttl, u8 protocol);

bool ipv4_output_if(Pbuffer *buf, NetInfo *netif, 
                    ip4_addr_t dest, ip4_addr_t src, u8 ttl, u8 protocol);

ip4_addr_t ipv4_route(ip4_addr_t dest, NetInfo *netif);

bool ipv4_forward(Pbuffer *buf, NetInfo *netif);

int ipv4_reassemble(Pbuffer **buf_ptr);

bool ipv4_validate(Pbuffer* buf);

void ipv4_reassemble_init();

void ipv4_reassemble_free();
