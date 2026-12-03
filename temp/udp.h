#pragma once

#include "ds/buf.h"
#include "ds/raw_eth.h"
#include "net/ipv4.h"

struct udp_hdr;
typedef uint16_t port_t;

bool udp_input(struct buffer *buf, struct netif_info *netif, ip4_addr_t sip, ip4_addr_t dip);
