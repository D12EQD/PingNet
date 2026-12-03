#define _GNU_SOURCE
#include "core/eth.h"
#include "lib/logger.h"
#include "lib/parena.h"

#include <linux/if_ether.h>
#include <signal.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

// 测试依赖
#include "frame/core.h"
#include "frame/test_frame.h"
#include "frame/utils.h"

void test_basic_recv() {
    Parena  *pa    = parena_new(0);
    Pbuffer *buf   = pbuffer_new(pa, PCHAIN_BLOCK_SIZE);
    NetInfo *netif = net_info_new(pa, "wlp130s0");
    ASSERT(netif && buf && pa);

    // net_info_display(netif);

    int  count = 100;
    bool flag  = false;
    set_filter(LogDebug);
    while (count--) {
        if (eth_input(buf, netif) >= 0) {
            flag = true;
            break;
        }
        pbuffer_reset(buf);
    }
    clean_filter(LogDebug);

    test_expect("100 次内接受能够接收到自己想要的合法的以太网帧", flag);
}

static void test_eth_output_framing(void) {
    test_case("eth_output 构帧单元测试（socketpair）");

    Parena  *pa    = parena_new(0);
    NetInfo *netif = net_info_new(pa, "wlp130s0");
    ASSERT(netif);

    int sv[2];
    test_expect("socketpair 创建成功", make_pair(sv) == 0);

    // 借用 netif，替换 fd
    int saved_fd = netif->fd;
    netif->fd    = sv[0];

    u8 payload[100];
    fill_pattern(payload, sizeof(payload), 0x33);

    Pbuffer *buf = pbuffer_new(pa, PCHAIN_BLOCK_SIZE);
    EthAddr  dst = {0};
    memset(dst.addr, 0xAB, 6);

    i64 n = eth_build_head(buf, netif, &dst, ETH_P_IP);
    test_expect("写入 payload 成功",
                pbuffer_write(buf, payload, sizeof(payload)) == sizeof(payload));

    test_expect("eth_output 返回 >= 0", n >= 0);
    eth_output(buf, netif);

    u8  frame[256];
    i64 got = recv(sv[1], frame, sizeof(frame), 0);
    test_expect("socketpair 收到一帧", got > 0);

    if (got >= (i64)sizeof(EthHead)) {
        EthHead *h = (EthHead *)frame;
        test_expect("dest MAC 正确", memcmp(h->dest.addr, dst.addr, 6) == 0);

        MAC_DBG(h->dest.addr);
        MAC_DBG(dst.addr);

        test_expect("src MAC == netif 的 hwaddr", memcmp(h->src.addr, netif->hwaddr.addr, 6) == 0);
        test_expect("ethertype 正确", ntohs(h->type) == ETH_P_IP);
        test_expect("payload 完整", got >= (i64)(sizeof(EthHead) + sizeof(payload)));
    }

    /* 状态推进：成功发送后 read 指针应追上 write 指针 */
    test_expect("buf 已被消费完", buf->read_count == buf->write_count);

    netif->fd = saved_fd;
    close(sv[0]);
    close(sv[1]);
    pbuffer_free(buf);
    net_info_free(netif);
    parena_free(pa);
}

int main() {
    test_ctx_reset();

    test_basic_recv();
    test_eth_output_framing();

    test_summary();
}
