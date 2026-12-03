#pragma once

#include "ds/buf.h"
#include "ds/raw_eth.h"
#include "net/ipv4.h"

#include <stdint.h>

#define TCP_FLAG_FIN  0x01
#define TCP_FLAG_SYN  0x02
#define TCP_FLAG_RST  0x04
#define TCP_FLAG_PSH  0x08
#define TCP_FLAG_ACK  0x10
#define TCP_FLAG_URG  0x20
#define TCP_FLAG_ECE  0x40
#define TCP_FLAG_CWR  0x80

struct tcp_hdr;

bool tcp_input(struct buffer *buf, struct netif_info *netif, ip4_addr_t sip, ip4_addr_t dip);