/**
 * @file
 * @brief [TODO:description]
 */

#include <arpa/inet.h>
#include <errno.h>
#include <linux/if_packet.h>
#include <net/ethernet.h>
#include <net/if.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include "lib/logger.h"
#include "lib/pbuffer.h"

#include "eth.h"
EthAddr eth_broadcast = {{0xff, 0xff, 0xff, 0xff, 0xff, 0xff}};
EthAddr eth_zero      = {{0, 0, 0, 0, 0, 0}};

/*
 * NOTE: 该模块不会管理buf的内存,
 * 也不会管理netif的内存，对于大多数情况，该条件总是成立，只是调用读写接口进行字节处理
 * 从该层开始屏蔽所有pbuffer返回的错误errno，一般只用-1 -2区分它们
 */

/**
 * @return : >= 0 success, -1 error, -2 try again before
 */
i64 eth_input(Pbuffer *buf, NetInfo *netif) {
    // 6 + 6 + 2 = head size
    if (buf->cap < sizeof(EthHead)) {
        pr_cont_debug("Uncompatible mac frame lengths\n");
        goto failed;
    }

    i64 ret = net_recv(netif, buf);
    if (ret < 0) {
        pr_cont_debug("netif_recv failed\n");
        if (ret != -EAGAIN)
            goto failed;
        return -2;
    }

    EthHead ethhdr = {0};

    if (pbuffer_read(buf, &ethhdr, sizeof(EthHead)) != sizeof(EthHead)) {
        goto failed;
    }

    // 判断是否是需要接受的mac帧
    if (memcmp(ethhdr.dest.addr, netif->hwaddr.addr, 6) != 0 && // 是否为本机地址
        memcmp(ethhdr.dest.addr, eth_broadcast.addr, 6) != 0    // 是否为广播地址
    ) {
        pr_cont_debug("Frame not for us, dest MAC: %02x:%02x:%02x:%02x:%02x:%02x\n",
                      ethhdr.dest.addr[0], ethhdr.dest.addr[1], ethhdr.dest.addr[2],
                      ethhdr.dest.addr[3], ethhdr.dest.addr[4], ethhdr.dest.addr[5]);
        goto failed;
    }

    u16 type = htons(ethhdr.type);

    switch (type) {
    case ETH_P_IP:
        pr_cont_debug("mac -> ipv4\n");
        break;
        // return ipv4_input(buf, netif);
    case ETH_P_ARP:
        pr_cont_debug("mac -> arp\n");
        break;
        // return arp_input(buf, netif);
    default:
        pr_cont_debug("Unknow type %hd\n", type);
        goto failed;
        break;
    }

    return 0;
failed:
    return -1;
}

i64 eth_output(Pbuffer *buf, NetInfo* netif){
    i64 ret = net_send(netif, buf);

    if (ret < 0) {
        if (ret == -EAGAIN) {
            return -2;
        } else {
            pr_cont_debug("send error\n");
            return -1;
        }
    }
    return 0;
}

/*
 * return >= 0 success, -1 error, -2 try again before
 */
i64 eth_build_head(Pbuffer *buf, NetInfo *netif, EthAddr *dest_mac, u16 ethertype) {
    // 6 6 2 N 4
    int type = htons(ethertype);

    if (!pbuffer_write(buf, (void *)dest_mac->addr, 6)) {
        return -2;
    }

    if (!pbuffer_write(buf, netif->hwaddr.addr, 6)) {
        return -2;
    }

    if (!pbuffer_write(buf, &type, sizeof(type))) {
        return -2;
    }

    return 0;
}

