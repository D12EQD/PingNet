#include <string.h>
#include <linux/if_ether.h>
#include <stdio.h>

#include "arp.h"

#define ARP_TABLE_SIZE 16
#define ARP_TABLE_CTIME 6000 // 10 minutes

#define ARP_REQUEST	1	
#define ARP_REPLY	2	

#define ARP_HTYPE_ETHERNET 1  
#define ARP_HTYPE_IEEE802 6   

typedef struct{
    ip4_addr_t ipaddr;
    EthAddr edest_macddr;
    uint16_t ctime;
    bool valid;
} arp_table_entry;

static arp_table_entry arp_table[ARP_TABLE_SIZE] = {0};

void arp_event(void *){
    // 更新arp表格，标注废除
    for (int i = 0; i < ARP_TABLE_SIZE; i++) {
        if (arp_table[i].valid) {
            arp_table[i].ctime++;
            if (arp_table[i].ctime >= ARP_TABLE_CTIME) {
                arp_table[i].valid = false;
            }
        }
    }
}

/*
 *  使用参数返回 mac_ptr mac地址
 *  returns : 
 *      true and false 
 */
static inline bool arp_query(ip4_addr_t *ip_ptr, EthAddr **mac_ptr){
    for (int i = 0; i < ARP_TABLE_SIZE; i ++){
        if (arp_table[i].ipaddr == *ip_ptr){
            *mac_ptr = &arp_table[i].edest_macddr;
            arp_table[i].ctime = 0;
            return true;
        }
    }

    return false;
}

// 在 arp.c 中添加
static inline void arp_dump_table(void) {
    pr_cont_debug("========== ARP Table Dump ==========\n");
    pr_cont_debug("%-3s %-20s %-20s %-8s %-6s\n", 
          "Idx", "IP Address", "MAC Address", "CTime", "Valid");
    pr_cont_debug("----------------------------------------\n");

    int valid_count = 0;
    for (int i = 0; i < ARP_TABLE_SIZE; i++) {
        if (arp_table[i].valid) {
            valid_count++;

            // 格式化 IP 地址
            uint32_t ip = ntohl(arp_table[i].ipaddr);
            char ip_str[16];
            snprintf(ip_str, sizeof(ip_str), "%d.%d.%d.%d",
                     (ip >> 24) & 0xFF,
                     (ip >> 16) & 0xFF,
                     (ip >> 8) & 0xFF,
                     ip & 0xFF);

            // 格式化 MAC 地址
            char mac_str[18];
            snprintf(mac_str, sizeof(mac_str), "%02x:%02x:%02x:%02x:%02x:%02x",
                     arp_table[i].edest_macddr.addr[0],
                     arp_table[i].edest_macddr.addr[1],
                     arp_table[i].edest_macddr.addr[2],
                     arp_table[i].edest_macddr.addr[3],
                     arp_table[i].edest_macddr.addr[4],
                     arp_table[i].edest_macddr.addr[5]);

            pr_cont_debug("%-3d %-20s %-20s %-6d %-6s\n",
                  i, ip_str, mac_str, arp_table[i].ctime, "YES");
        }
    }

    pr_cont_debug("----------------------------------------\n");
    pr_cont_debug("Total: %d valid entries (out of %d)\n", 
          valid_count, ARP_TABLE_SIZE);
    pr_cont_debug("========================================\n");
}

static inline bool arp_update(ip4_addr_t *ip, EthAddr *mac) {
    pr_cont_debug("update\n");

    if (*ip == 0){
        pr_cont_debug("invaild ip 0.0.0.0\n");
        return false;
    }

    arp_dump_table();

    for (int i = 0; i < ARP_TABLE_SIZE; i++) {
        if (arp_table[i].valid && arp_table[i].ipaddr == *ip) {
            arp_table[i].edest_macddr = *mac;
            arp_table[i].ctime = 0;
            return true;
        }
    }

    for (int i = 0; i < ARP_TABLE_SIZE; i++) {
        if (!arp_table[i].valid) {
            arp_table[i].ipaddr = *ip;
            arp_table[i].edest_macddr = *mac;
            arp_table[i].ctime = 0;
            arp_table[i].valid = true;
            return true;
        }
    }

    int oldest = 0;
    for (int i = 1; i < ARP_TABLE_SIZE; i++) {
        if (arp_table[i].ctime > arp_table[oldest].ctime) {
            oldest = i;
        }
    }

    arp_table[oldest].ipaddr = *ip;
    arp_table[oldest].edest_macddr = *mac;
    arp_table[oldest].ctime = 0;
    arp_table[oldest].valid = true;
    return true;
}


/*
 *  use before eth_input
 */
bool arp_input(Pbuffer *buf, NetInfo *netif) {
    if (pbuffer_readable(buf) < sizeof(ArpHead)) {
        return false;
    }

    ArpHead arp;
    pbuffer_read(buf, &arp, sizeof(arp));

    // 校验
    if (ntohs(arp.htype) != ARP_HTYPE_ETHERNET ||
        ntohs(arp.ptype) != ETH_P_IP ||
        arp.mac_len != 6 || arp.ip_len != 4) {
        return false;
    }

    // ARP 请求
    uint32_t src_ip = arp.src_ip;
    if (ntohs(arp.opcode) == ARP_REQUEST) {
        arp_update(&src_ip, &arp.src_mac);

        // 如果是询问本机
        if (arp.dest_ip == netif->ip_addr) {
            // 发送 ARP 回复
            Pbuffer *reply = pbuffer_new(netif->pa, sizeof(ArpHead) + sizeof(EthHead));

            if (!reply){
                pr_cont_debug("reply buffer create error\n");
                return false;
            }

            ArpHead rarp;

            // ARP update
            rarp.htype = htons(ARP_HTYPE_ETHERNET);
            rarp.ptype = htons(ETH_P_IP);
            rarp.mac_len = 6;
            rarp.ip_len = 4;
            rarp.opcode = htons(ARP_REPLY);

            memcpy(&rarp.src_mac, netif->hwaddr.addr, 6);
            rarp.src_ip = netif->ip_addr;

            memcpy(&rarp.dest_mac, &arp.src_mac, 6);
            rarp.dest_ip = arp.src_ip;

            if (pbuffer_write(buf, &rarp, sizeof(rarp)) < 0){
                return false;
            }

            // eth send 
            // TODO : 
            if (eth_build_head(reply, netif, &(rarp.dest_mac), ETH_P_ARP) < 0){
                pr_cont_debug("eth output error\n");
                return false;
            }

            pbuffer_free(reply);
        }

        return true;
    }

    // ARP 回复
    if (ntohs(arp.opcode) == ARP_REPLY) {
        arp_update(&src_ip, &arp.src_mac);
        return true;
    }

    return false;
}

bool arp_request(NetInfo *netif, ip4_addr_t *dest_ip) {
    Pbuffer *buf = pbuffer_new(netif->pa, 42);
    ArpHead arp;

    if (!buf){
        pr_cont_debug("buffer create error\n");
        return false;
    }

    // ARP 请求
    arp.htype = htons(ARP_HTYPE_ETHERNET);
    arp.ptype = htons(ETH_P_IP);
    arp.mac_len = 6;
    arp.ip_len = 4;
    arp.opcode = htons(ARP_REQUEST);

    memcpy(&arp.src_mac, netif->hwaddr.addr, 6);
    arp.src_ip = netif->ip_addr;

    memset(&arp.dest_mac, 0, 6);
    arp.dest_ip = *dest_ip;

    if (!eth_build_head(buf, netif, &eth_broadcast ,ETH_P_ARP)){
        pr_cont_debug("eth output error\n");
        return false;
    }

    return true;
}
