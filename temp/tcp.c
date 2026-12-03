#include "net/tcp.h"
#include "other/debug.h"
#include "other/def.h"
#include <stddef.h>

#define DEBUG_TCP(...) DEBUG(DEBUG_FLAG_TCP, ##__VA_ARGS__)
#define TCP_FAKE_HEAD_SIZE 12

struct tcp_hdr {
    uint16_t s_port;
    uint16_t d_port;
    uint32_t seq_num;
    uint32_t ack_num;
    
    uint8_t reserved : 4;
    uint8_t offset   : 4;
    
    uint8_t flags;
    uint16_t window;
    uint16_t checksum;
    uint16_t urgent_ptr;
} __attribute__((packed));

// TCP伪头部（12字节）
struct tcp_pseudo_hdr {
    uint32_t s_ip;
    uint32_t d_ip;
    uint8_t zero;
    uint8_t protocol;
    uint16_t tcp_len;
} __attribute__((packed));

// TCP标志位
#define TCP_FLAG_FIN 0x01
#define TCP_FLAG_SYN 0x02
#define TCP_FLAG_RST 0x04
#define TCP_FLAG_PSH 0x08
#define TCP_FLAG_ACK 0x10
#define TCP_FLAG_URG 0x20
#define TCP_FLAG_ECE 0x40
#define TCP_FLAG_CWR 0x80

// 打印TCP头部信息
static inline void tcp_print(struct buffer *buf) {
    if (!buf || !buf->data) {
        DEBUG_TCP("buffer is null\n");
        return;
    }
    if (buf->tot_len < sizeof(struct tcp_hdr)) {
        DEBUG_TCP("buffer too small\n");
        return;
    }
    struct tcp_hdr *th = (struct tcp_hdr *)buf->data;
    DEBUG_TCP("TCP Header:\n");
    DEBUG_TCP("  Source Port: %u\n", NET_TO_HOST_SHORT(th->s_port));
    DEBUG_TCP("  Dest Port: %u\n", NET_TO_HOST_SHORT(th->d_port));
    DEBUG_TCP("  Sequence Number: %u\n", NET_TO_HOST_INT(th->seq_num));
    DEBUG_TCP("  Acknowledgment Number: %u\n", NET_TO_HOST_INT(th->ack_num));
    DEBUG_TCP("  Data Offset: %u (header length: %u bytes)\n", 
              th->offset, th->offset * 4);
    DEBUG_TCP("  Flags: 0x%02x [", th->flags);
    if (th->flags & TCP_FLAG_FIN) DEBUG_TCP("FIN ");
    if (th->flags & TCP_FLAG_SYN) DEBUG_TCP("SYN ");
    if (th->flags & TCP_FLAG_RST) DEBUG_TCP("RST ");
    if (th->flags & TCP_FLAG_PSH) DEBUG_TCP("PSH ");
    if (th->flags & TCP_FLAG_ACK) DEBUG_TCP("ACK ");
    if (th->flags & TCP_FLAG_URG) DEBUG_TCP("URG ");
    DEBUG_TCP("]\n");
    DEBUG_TCP("  Window: %u\n", NET_TO_HOST_SHORT(th->window));
    DEBUG_TCP("  Checksum: 0x%04x\n", NET_TO_HOST_SHORT(th->checksum));
    DEBUG_TCP("  Urgent Pointer: %u\n", NET_TO_HOST_SHORT(th->urgent_ptr));
}

static struct tcp_pseudo_hdr pseudo;

// 计算TCP校验和（遍历链表）
static inline uint16_t tcp_checksum(struct buffer *buf, uint32_t sip, uint32_t dip) {
    uint32_t sum = 0;
    struct buffer *cur;
    uint8_t *data8;
    size_t remaining;
    size_t i;

    // 构造伪头部（按网络字节序存放）
    pseudo.s_ip = sip;
    pseudo.d_ip = dip;
    pseudo.zero = 0;
    pseudo.protocol = IP_PROTO_TCP;
    pseudo.tcp_len = HOST_TO_NET_SHORT((uint16_t)buf->tot_len);

    // 累加伪头部（将每个16位值转为主机序再累加）
    uint16_t *pseudo16 = (uint16_t *)&pseudo;
    for (i = 0; i < sizeof(pseudo) / 2; i++) {
        sum += NET_TO_HOST_SHORT(pseudo16[i]);
    }

    // 遍历数据链表
    cur = buf;
    // 第一个节点可能包含TCP头部，需要将校验和字段置0
    if (cur) {
        if (cur->len >= sizeof(struct tcp_hdr)) {
            struct tcp_hdr *th = (struct tcp_hdr *)cur->data;
            uint16_t old_cksum = th->checksum;
            th->checksum = 0;  // 临时置0

            // 累加该节点所有数据
            data8 = (uint8_t *)cur->data;
            remaining = cur->len;
            while (remaining >= 2) {
                sum += NET_TO_HOST_SHORT(*(uint16_t *)data8);
                data8 += 2;
                remaining -= 2;
            }
            if (remaining) {
                sum += ((uint16_t)(*data8)) << 8;
            }

            th->checksum = old_cksum; // 恢复
        } else {
            // 数据长度不足以容纳TCP头，异常
            return 0;
        }
        cur = cur->next;
    }

    // 处理后续节点
    while (cur) {
        data8 = (uint8_t *)cur->data;
        remaining = cur->len;
        while (remaining >= 2) {
            sum += NET_TO_HOST_SHORT(*(uint16_t *)data8);
            data8 += 2;
            remaining -= 2;
        }
        if (remaining) {
            sum += ((uint16_t)(*data8)) << 8;
        }
        cur = cur->next;
    }

    // 处理进位
    while (sum >> 16) {
        sum = (sum & 0xFFFF) + (sum >> 16);
    }

    return ~(uint16_t)sum;
}

// 验证TCP包
bool tcp_validate(struct buffer *buf, uint32_t sip, uint32_t dip) {
    if (!buf || !buf->data) {
        DEBUG_TCP("buf is null\n");
        return false;
    }
    if (buf->tot_len < sizeof(struct tcp_hdr)) {
        DEBUG_TCP("buf is smaller than tcp_hdr\n");
        return false;
    }
    struct tcp_hdr *th = (struct tcp_hdr *)buf->data;
    // 检查数据偏移（5~15，对应20~60字节）
    if (th->offset < 5 || th->offset > 15) {
        DEBUG_TCP("invalid data offset: %u\n", th->offset);
        return false;
    }
    // 校验校验和
    uint16_t calc = tcp_checksum(buf, sip, dip);
    if (calc != 0) {
        DEBUG_TCP("checksum error: calculated 0x%04x, expected 0x%04x\n",
                  calc, NET_TO_HOST_SHORT(th->checksum));
        return false;
    }
    return true;
}

// TCP输入处理
bool tcp_input(struct buffer *buf, struct netif_info *netif, uint32_t sip, uint32_t dip) {
    DEBUG(DEBUG_FLAG_TCP, "tcp get a address %p\n", buf);
    if (!tcp_validate(buf, sip, dip)) {
        DEBUG(DEBUG_FLAG_TCP, "tcp header error\n");
        return false;
    } else {
        DEBUG(DEBUG_FLAG_TCP, "tcp header correct\n");
    }
    tcp_print(buf);
    return true;
}