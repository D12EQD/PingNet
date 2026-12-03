#include "net/udp.h"

#include "other/debug.h"
#include "other/def.h"

#define DEBUG_UDP(...) DEBUG(DEBUG_FLAG_UDP, ##__VA_ARGS__)
#define UDP_FAKE_HEAD_SIZE 12

uint8_t pseudo[UDP_FAKE_HEAD_SIZE];

struct udp_hdr{
    port_t s_port;
    port_t d_port;
    uint16_t len;
    uint16_t checksum;  
};

static inline void udp_print(struct buffer * buf){
    struct udp_hdr *hdr = (struct udp_hdr *)buf->data;
    
    DEBUG_UDP("TCP Header:\n");
    DEBUG_UDP("  Source Port: %u\n", NET_TO_HOST_SHORT(hdr->s_port));
    DEBUG_UDP("  Dest Port: %u\n", NET_TO_HOST_SHORT(hdr->d_port));
    DEBUG_UDP("  Checksum: 0x%04x\n", NET_TO_HOST_SHORT(hdr->checksum));
    DEBUG_UDP("  Data len: %u\n", NET_TO_HOST_SHORT(hdr->len));
}

static inline uint32_t calc_sum(const uint8_t *data, uint16_t len) {
    // 辅助函数：计算单段数据的反码和
    uint32_t sum = 0;
    while (len > 1) {
        sum += (data[0] << 8) | data[1];
        data += 2;
        len -= 2;
        if (sum & 0x10000)
            sum = (sum & 0xFFFF) + 1;
    }
    if (len) { // 奇数长度，补一个零字节
        sum += data[0] << 8;
        if (sum & 0x10000)
            sum = (sum & 0xFFFF) + 1;
    }
    while (sum >> 16)
        sum = (sum & 0xFFFF) + (sum >> 16);
    return sum;
}

static inline uint16_t udp_checksum(struct buffer *buf, ip4_addr_t sip, ip4_addr_t dip, uint16_t len){
    // 注意sip dip 是网络字节序的
    if (!buf || !buf->data || buf->tot_len < sizeof(struct udp_hdr)) {
        return 0xFFFF;  // 无效参数返回非零，导致校验失败
    }

    struct udp_hdr *uh = (struct udp_hdr *)buf->data;

    // 备份并清零校验和字段
    uint16_t orig_cksum = uh->checksum;
    uh->checksum = 0;

    // fake 头部
    memcpy(pseudo, &sip, 4);
    memcpy(pseudo + 4, &dip, 4);
    pseudo[8] = 0; pseudo[9] = 17; // UDP 协议号
    uint16_t net_len = HOST_TO_NET_SHORT(len); // len 为主机序，转为网络序
    memcpy(pseudo + 10, &net_len, 2);
    uint32_t sum = calc_sum(pseudo, 12);

    struct buffer *cur = buf;
    while (cur) {
        sum += calc_sum((uint8_t *)cur->data, cur->len);
        // 折叠进位
        while (sum >> 16)
            sum = (sum & 0xFFFF) + (sum >> 16);
        cur = cur->next;
    }

    uh->checksum = orig_cksum;

    return (uint16_t)(~sum);
}

static inline bool udp_validate(struct buffer * buf, ip4_addr_t sip, ip4_addr_t dip){
    if (!buf || !(buf->data)){
        DEBUG_UDP("buf is null\n");
        return false;
    }

    if (buf->tot_len < sizeof(struct udp_hdr)){
        DEBUG_UDP("buf is smaller than udp_hdr\n");
        return false;
    }

    struct udp_hdr *uh = (struct udp_hdr *)buf->data;

    if (NET_TO_HOST_SHORT(uh->len) != buf->tot_len){
        DEBUG_UDP("udp head length error\n");
        return false;
    }

    if (!udp_checksum(buf, sip, dip, buf->tot_len)){
        DEBUG_UDP("udp checksum error\n");
        return false;
    }

    return true;
}

bool udp_input(struct buffer *buf, struct netif_info *netif, ip4_addr_t sip, ip4_addr_t dip){
    DEBUG(DEBUG_FLAG_UDP, "udp get a address %p\n", buf);

    if (!udp_validate(buf, sip, dip)){
        DEBUG(DEBUG_FLAG_UDP, "udp header error\n");
        return false;
    }else{
        DEBUG(DEBUG_FLAG_UDP, "udp header correct\n");
    }

    udp_print(buf);
    return true;
}