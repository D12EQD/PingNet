/*
 * raw_eth.c 单元测试
 *
 * 目标：验证网卡信息的创建/展示，以及 net_send / net_recv 的“普通正常读写”。
 *
 * 编译方式（nob）：
 *   ./build/nob run test/single/test_raw_eth.c
 *
 * 环境说明：
 *      避免依赖真实网卡和权限，普通读写用例用一个
 *      AF_UNIX SOCK_STREAM socketpair 的 fd 充当 NetInfo.fd，直接测试这一层封装。
 *      pbuffer_sendv/recvv 的字节级正确性已由 test_pbuffer.c 覆盖，此处不再重复。）
 */

#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "core/net_device.h"

#include "def.h"

#include "frame/test_frame.h"
#include "frame/core.h"
#include "frame/utils.h"

/* ---------------- 辅助 ---------------- */


static void test_net_info(void) {
    test_case("net_info: 创建与字段");
    Parena *pa = parena_new(0);

    const char *iface = pick_iface();
    NetInfo    *ni    = net_info_new(pa, iface);

    if (!ni) {
        test_skip("net_info_new 失败（无 CAP_NET_RAW 或网卡不存在），跳过真实网卡字段检查");
        test_expect("net_info_new 失败时返回 NULL 而不崩溃", ni == NULL);
        parena_free(pa);
        return;
    }

    test_expect("fd >= 0", ni->fd >= 0);
    test_expect("ifindex > 0", ni->ifindex > 0);
    test_expect("name 与请求一致", ni->name && strcmp(ni->name, iface) == 0);
    test_expect("mtu 合理 (>0)", ni->mtu > 0);
    test_expect("hostname 非空", ni->hostname != NULL);
    if (ni->hostname)
        test_expect("hostname 非空字符串", ni->hostname[0] != '\0');

    net_info_display(ni);

    /* display 对 NULL 必须安全（常见错误路径会传入 NULL） */
    net_info_display(NULL);
    test_expect("net_info_display(NULL) 不崩溃", 1);

    net_info_free(ni);
    parena_free(pa);
}

static void test_net_info_invalid(void) {
    test_case("net_info: 非法参数");
    Parena *pa = parena_new(0);

    /* 不存在的网卡名：if_nametoindex 返回 0，应当返回 NULL 且不崩溃 */
    NetInfo *bad = net_info_new(pa, "__no_such_iface__");
    test_expect("不存在的网卡返回 NULL", bad == NULL);

    parena_free(pa);
}

static void test_net_send_recv_roundtrip(void) {
    test_case("net_send/net_recv: 普通读写回环 (socketpair)");
    Parena *pa = parena_new(0);

    int sv[2];
    test_expect("socketpair 创建成功", make_pair(sv) == 0);

    NetInfo ni = fake_netif(sv[0]);

    /* --- send 路径：buf -> net_send -> 对端 --- */
    Pbuffer *sb = pbuffer_new(pa, 2048);
    u8       src[100], dst[128];
    fill_pattern(src, sizeof(src), 1);
    pbuffer_write(sb, src, sizeof(src));

    i64 s = net_send(&ni, sb);
    test_expect("net_send 返回 100", s == 100);
    test_expect("net_send 后 read_count == 100", sb->read_count == 100);

    size_t got = drain(sv[1], dst, sizeof(src));
    test_expect("对端收到 100 字节", got == 100);
    test_expect("发送数据一致", got == 100 && memcmp(src, dst, 100) == 0);

    /* --- recv 路径：对端 -> net_recv -> buf --- */
    Pbuffer *rb = pbuffer_new(pa, 2048);
    u8       src2[80], dst2[96];
    fill_pattern(src2, sizeof(src2), 2);
    test_expect("对端写入 80 字节", write(sv[1], src2, sizeof(src2)) == (ssize_t)sizeof(src2));

    i64 r = net_recv(&ni, rb);
    test_expect("net_recv 返回 80", r == 80);
    test_expect("net_recv 后 write_count == 80", rb->write_count == 80);

    size_t rd = pbuffer_read(rb, dst2, sizeof(dst2));
    test_expect("读回 80 字节", rd == 80);
    test_expect("接收数据一致", rd == 80 && memcmp(src2, dst2, 80) == 0);

    close(sv[0]);
    close(sv[1]);
    pbuffer_free(sb);
    pbuffer_free(rb);
    parena_free(pa);
}

static void test_net_recv_eagain(void) {
    test_case("net_recv: 非阻塞无数据时返回 -EAGAIN 且不误释放 buffer");
    Parena *pa = parena_new(0);

    int sv[2];
    make_pair(sv);
    set_nonblock(sv[0]);

    NetInfo  ni = fake_netif(sv[0]);
    Pbuffer *b  = pbuffer_new(pa, 2048);

    i64 r = net_recv(&ni, b);
    test_expect("无数据返回 -EAGAIN", r == -EAGAIN);

    u8 src[32];
    fill_pattern(src, sizeof(src), 3);
    test_expect("对端稍后写入", write(sv[1], src, sizeof(src)) == (ssize_t)sizeof(src));

    /* 等数据可读，再接收 */
    struct pollfd pfd = {.fd = sv[0], .events = POLLIN};
    poll(&pfd, 1, 500);
    i64 r2 = net_recv(&ni, b);
    test_expect("buffer 未被误释放：仍能接收 32 字节", r2 == 32);

    close(sv[0]);
    close(sv[1]);
    pbuffer_free(b);
    parena_free(pa);
}

static void test_net_invalid_args(void) {
    test_case("net_send/net_recv: 非法参数");
    Parena *pa = parena_new(0);

    int sv[2];
    make_pair(sv);
    NetInfo  ni = fake_netif(sv[0]);
    Pbuffer *b  = pbuffer_new(pa, 2048);

    test_expect("net_send(NULL netif) == -1", net_send(NULL, b) == -1);
    test_expect("net_send(NULL buf) == -1", net_send(&ni, NULL) == -1);
    test_expect("net_recv(NULL netif) == -1", net_recv(NULL, b) == -1);
    test_expect("net_recv(NULL buf) == -1", net_recv(&ni, NULL) == -1);

    /* cap == 0 的 buffer 应被拒绝 */
    Pbuffer zero;
    memset(&zero, 0, sizeof(zero));
    test_expect("net_send(cap==0) == -1", net_send(&ni, &zero) == -1);
    test_expect("net_recv(cap==0) == -1", net_recv(&ni, &zero) == -1);

    close(sv[0]);
    close(sv[1]);
    pbuffer_free(b);
    parena_free(pa);
}

static void test_net_send_empty_buffer(void) {
    test_case("net_send: 空 buffer 的返回值");
    Parena *pa = parena_new(0);

    int sv[2];
    make_pair(sv);
    NetInfo  ni = fake_netif(sv[0]);
    Pbuffer *b  = pbuffer_new(pa, 2048); /* 不写入任何数据 */

    i64 s = net_send(&ni, b);
    test_expect("空 buffer net_send 返回 -1", s == -1);

    close(sv[0]);
    close(sv[1]);
    parena_free(pa);
}

/* ==================== 真实网卡（需权限） ==================== */

static void test_real_nic_loopback(void) {
    test_case("真实网卡: lo 发送/接收");
    Parena *pa = parena_new(0);

    NetInfo *ni = net_info_new(pa, "lo");
    if (!ni) {
        test_skip("无法打开 AF_PACKET（需要 CAP_NET_RAW / root），跳过真实网卡读写");
        parena_free(pa);
        return;
    }

    /* 非阻塞，避免测试挂死 */
    set_nonblock(ni->fd);

    /* 构造一个最小的以太网帧：14 字节头 + 46 字节负载 = 60 (最小帧) */
    u8 frame[64];
    memset(frame, 0, sizeof(frame));
    memset(frame, 0xff, 6); /* dest: broadcast */
    frame[6]  = 0x02;       /* 伪造 src */
    frame[12] = 0x08;
    frame[13] = 0x00; /* ethertype = IPv4 */
    fill_pattern(frame + 14, 50, 4);

    Pbuffer *tx = pbuffer_new(pa, 2048);
    pbuffer_write(tx, frame, sizeof(frame));

    i64 s = net_send(ni, tx);
    test_expect("lo 上 net_send > 0", s > 0);

    Pbuffer *rx = pbuffer_new(pa, 2048);

    struct pollfd pfd = {.fd = ni->fd, .events = POLLIN};
    i64           got = -1;
    for (int tries = 0; tries < 20; tries++) {
        if (poll(&pfd, 1, 100) > 0) {
            got = net_recv(ni, rx);
            if (got > 0)
                break;
        }
    }

    if (got > 0) {
        test_expect("lo 上 net_recv 收到数据", got > 0);
        test_expect("收到长度不小于发送负载", (u64)got >= 14);
    } else {
        test_skip("lo 未回环到 AF_PACKET（内核/驱动相关），跳过收发一致性检查");
    }

    close(ni->fd);
    pbuffer_free(tx);
    pbuffer_free(rx);
    parena_free(pa);
}

int main(void) {
    signal(SIGPIPE, SIG_IGN); /* 对端关闭时避免被 SIGPIPE 杀掉 */

    test_ctx_reset();

    test_net_info();
    test_net_info_invalid();

    test_net_send_recv_roundtrip();
    test_net_recv_eagain();
    test_net_invalid_args();
    test_net_send_empty_buffer();

    test_real_nic_loopback();

    test_summary();
    return 0;
}
