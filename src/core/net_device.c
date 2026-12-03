#define _GNU_SOURCE
#include <arpa/inet.h>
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
#include "lib/parena.h"
#include "lib/pbuffer.h"
#include "net_device.h"

#define MAC_FRAME_MIN_SIZE 64

/*
 *  args :
 *      name : wlp130s0 is default setting
 *      pa : Parena
 *  return:
 *      NetInfo * a pointer to NetInfo
 *      pa will allcote a memory in heap to put the NetInfo there.
 */
NetInfo *net_info_new(Parena *pa, const char *name) {
    int fd = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));

    if (fd < 0) {
        pr_cont_debug("NetInfo init meet socket error\n");
        return NULL;
    }

    int ifindex = if_nametoindex(name);
    if (ifindex == 0) {
        pr_cont_debug("NetInfo init meet if_nametoindex error\n");
        close(fd);
        return NULL;
    }

    /* 绑定网卡 */
    struct sockaddr_ll addr = {0};
    addr.sll_family         = AF_PACKET;
    addr.sll_ifindex        = ifindex;
    addr.sll_protocol       = htons(ETH_P_ALL);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        pr_cont_debug("NetInfo init meet bind error\n");
        close(fd);
        return NULL;
    }

    NetInfo *netif = (NetInfo *)parena_alloc_slot(pa, sizeof(NetInfo));
    if (!netif) {
        pr_cont_debug("NetInfo init meet malloc error\n");
        close(fd);
        return NULL;
    }

    memset(netif, 0, sizeof(NetInfo));

    // init netif
    netif->fd      = fd;
    netif->ifindex = ifindex; /* 网卡索引 */
    netif->name    = name;

    struct ifreq ifr = {0};
    strncpy(ifr.ifr_ifrn.ifrn_name, name, IFNAMSIZ - 1);

    // mac
    if (ioctl(fd, SIOCGIFHWADDR, &ifr) >= 0) {
        memcpy(netif->hwaddr.addr, ifr.ifr_hwaddr.sa_data, 6);
    }

    // ipv4
    if (ioctl(fd, SIOCGIFADDR, &ifr) >= 0) {
        netif->ip_addr = ((struct sockaddr_in *)&ifr.ifr_addr)->sin_addr.s_addr;
    }

    // 获取子网掩码
    if (ioctl(fd, SIOCGIFNETMASK, &ifr) >= 0) {
        netif->netmask = ((struct sockaddr_in *)&ifr.ifr_netmask)->sin_addr.s_addr;
    }

    // MTU
    if (ioctl(fd, SIOCGIFMTU, &ifr) >= 0) {
        netif->mtu = ifr.ifr_mtu;
    } else {
        netif->mtu = 1500; // 默认退化值
    }

    // hostname
    char hostbuf[256];
    if (gethostname(hostbuf, sizeof(hostbuf)) == 0) {
        size_t len      = strlen(hostbuf);
        netif->hostname = parena_alloc_slot(pa, len);
        strcpy(netif->hostname, hostbuf);
    }

    // Flag
    if (ioctl(fd, SIOCGIFFLAGS, &ifr) >= 0) {
        netif->link_up = (ifr.ifr_flags & IFF_UP) && (ifr.ifr_flags & IFF_RUNNING) ? 1 : 0;
    }

    // init other fields
    netif->pa = pa;

    return netif;
}

/*
 *  Receive raw ethernet packet into buffer.
 *  @returns : Returns actual bytes received, or -1 or other error in errno
 */
i64 net_recv(NetInfo *netif, Pbuffer *buf) {
    if (!netif || !buf || buf->cap == 0) {
        pr_cont_debug("buffer infomation error\n");
        return -1;
    }

    i64 ret = pbuffer_recvv(buf, netif->fd);

    if (ret == -1) {
        pbuffer_free(buf);
    }
    return ret;
}

/*
 * Send raw ethernet packet from buffer.
 * @returns : actual bytes sent, or -1 on error or other errno in errno
 */
i64 net_send(NetInfo *netif, Pbuffer *buf) {
    if (!netif || !buf || buf->cap == 0)
        return -1;
    i64 ret = pbuffer_sendv(buf, netif->fd);
    
    if (ret == -1){
        pbuffer_free(buf);
    }

    return ret;
}

/*
 *  NetInfo should from stack
 *  free the data in NetInfo
 */
void net_info_deinit(NetInfo *netif) {
    parena_recycle_slot(netif->hostname);

    if (netif->fd >= 0) {
        close(netif->fd);
    }
}

/*
 *  NetInfo memory should from the Parena
 *  free NetInfo
 */
void net_info_free(NetInfo *netif) {
    net_info_deinit(netif);
    parena_recycle_slot(netif);
}

/* show */
void net_info_display(const NetInfo *netif) {
    if (!netif) {
        pr_debug("Information of netif : (null)");
        return;
    }

    char ip_buf[INET_ADDRSTRLEN]   = "N/A";
    char mask_buf[INET_ADDRSTRLEN] = "N/A";
    char gw_buf[INET_ADDRSTRLEN]   = "N/A";

    // 1. 格式化 IP、子网掩码、网关
    inet_ntop(AF_INET, &netif->ip_addr, ip_buf, sizeof(ip_buf));
    inet_ntop(AF_INET, &netif->netmask, mask_buf, sizeof(mask_buf));
    inet_ntop(AF_INET, &netif->gw, gw_buf, sizeof(gw_buf));

    // 2. 格式化 MAC 地址 (XX:XX:XX:XX:XX:XX)
    pr_cont_debug("  [-] MAC      : %02X:%02X:%02X:%02X:%02X:%02X\n", netif->hwaddr.addr[0],
                  netif->hwaddr.addr[1], netif->hwaddr.addr[2], netif->hwaddr.addr[3],
                  netif->hwaddr.addr[4], netif->hwaddr.addr[5]);

    // 3. 统一通过 pr_cont_debug 宏输出完整信息
    pr_cont_debug("Information of netif :\n");
    pr_cont_debug("  [-] Name     : %s (Index: %d)\n", netif->name ? netif->name : "N/A",
                  netif->ifindex);
    pr_cont_debug("  [-] FD       : %d\n", netif->fd);
    pr_cont_debug("  [-] Hostname : %s\n", netif->hostname ? netif->hostname : "N/A");
    pr_cont_debug("  [-] IPv4     : %s\n", ip_buf);
    pr_cont_debug("  [-] Netmask  : %s\n", mask_buf);
    pr_cont_debug("  [-] Gateway  : %s\n", gw_buf);
    pr_cont_debug("  [-] MTU      : %u\n", netif->mtu);
    pr_cont_debug("  [-] Link     : %s\n", netif->link_up ? "UP" : "DOWN");
}
