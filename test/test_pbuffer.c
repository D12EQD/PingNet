#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>

#include "def.h"
#include "frame/test_frame.h"

#include "lib/logger.h"
#include "lib/pbuffer.h"
#include "lib/parena.h"

#define BLK PCHAIN_BLOCK_SIZE

static void fill_pattern(u8 *p, size_t n, u8 seed) {
    for (size_t i = 0; i < n; i++)
        p[i] = (u8)((seed + i * 7) & 0xff);
}

/* 网络相关用例使用 AF_UNIX SOCK_STREAM socketpair，避免依赖真实网卡 */
static int make_pair(int sv[2]) {
    return socketpair(AF_UNIX, SOCK_STREAM, 0, sv);
}

/* 从 fd 精确读取 n 字节并返回实际读到的字节数 */
static size_t drain(int fd, u8 *dst, size_t n) {
    size_t got = 0;
    while (got < n) {
        ssize_t r = read(fd, dst + got, n - got);
        if (r <= 0)
            break;
        got += (size_t)r;
    }
    return got;
}

/* ==================== 构造 / 基本读写 ==================== */

static void test_init_basic(void) {
    test_case("init: cap 与初始状态");
    Parena *pa = parena_new(0);

    Pbuffer *b = pbuffer_new(pa, 100);
    test_expect("pbuffer_new 非空", b != NULL);
    test_expect("cap == 100", b->cap == 100);
    test_expect("write_count == 0", b->write_count == 0);
    test_expect("read_count == 0", b->read_count == 0);
    test_expect("write_ptr 非空", b->write_ptr != NULL);
    test_expect("read_ptr == write_ptr", b->read_ptr == b->write_ptr);

    /* 空 buffer 读应当返回 0 */
    u8 tmp[16];
    test_expect("空 buffer read 返回 0", pbuffer_read(b, tmp, sizeof(tmp)) == 0);
    test_expect("空 buffer peek 返回 0", pbuffer_peek(b, tmp, sizeof(tmp)) == 0);

    /* 参数校验 */
    test_expect("init(NULL) == false", pbuffer_init(NULL, pa, 16) == false);
    test_expect("init(size=0) == false", ({ Pbuffer x; pbuffer_init(&x, pa, 0) == false; }));
    test_expect("new(NULL) == NULL", pbuffer_new(NULL, 16) == NULL);
    test_expect("write(NULL src) == 0", pbuffer_write(b, NULL, 16) == 0);
    test_expect("write(n=0) == 0", pbuffer_write(b, "x", 0) == 0);
    test_expect("read(NULL dst) == 0", pbuffer_read(b, NULL, 16) == 0);

    pbuffer_free(b);
    parena_free(pa);
}

static void test_write_read_small(void) {
    test_case("write/read: 小数据回环");
    Parena *pa = parena_new(0);

    Pbuffer *b = pbuffer_new(pa, 256);
    u8 src[100], dst[128];
    fill_pattern(src, sizeof(src), 1);

    size_t w = pbuffer_write(b, src, sizeof(src));
    test_expect("写入 100 字节", w == 100);
    test_expect("write_count == 100", b->write_count == 100);

    size_t r = pbuffer_read(b, dst, sizeof(src));
    test_expect("读出 100 字节", r == 100);
    test_expect("数据一致", memcmp(src, dst, sizeof(src)) == 0);
    test_expect("read_count == 100", b->read_count == 100);
    test_expect("读空后 read 返回 0", pbuffer_read(b, dst, sizeof(dst)) == 0);

    pbuffer_free(b);
    parena_free(pa);
}

static void test_read_more_than_avail(void) {
    test_case("read: 请求数超过可读字节时应截断");
    Parena *pa = parena_new(0);

    Pbuffer *b = pbuffer_new(pa, 256);
    u8 src[30], dst[100];
    fill_pattern(src, sizeof(src), 2);

    pbuffer_write(b, src, sizeof(src));
    size_t r = pbuffer_read(b, dst, sizeof(dst));
    test_expect("实际读出 30 字节", r == 30);
    test_expect("数据一致", memcmp(src, dst, 30) == 0);

    pbuffer_free(b);
    parena_free(pa);
}

static void test_peek(void) {
    test_case("peek: 不移动读指针");
    Parena *pa = parena_new(0);

    Pbuffer *b = pbuffer_new(pa, 256);
    u8 src[64], a[64], c[64];
    fill_pattern(src, sizeof(src), 3);

    pbuffer_write(b, src, sizeof(src));
    size_t p1 = pbuffer_peek(b, a, sizeof(a));
    test_expect("peek 读出 64 字节", p1 == 64);
    test_expect("peek 数据一致", memcmp(src, a, 64) == 0);
    test_expect("peek 后 read_count 不变", b->read_count == 0);

    size_t p2 = pbuffer_peek(b, c, sizeof(c));
    test_expect("再次 peek 仍一致", p2 == 64 && memcmp(src, c, 64) == 0);

    /* peek 后 read 仍能拿到完整数据 */
    size_t r = pbuffer_read(b, a, sizeof(a));
    test_expect("peek 后 read 数据一致", r == 64 && memcmp(src, a, 64) == 0);

    pbuffer_free(b);
    parena_free(pa);
}

/* ==================== 扩容 / 跨块 ==================== */

static void test_extend(void) {
    test_case("extend: 显式扩容");
    Parena *pa = parena_new(0);

    Pbuffer *b = pbuffer_new(pa, 100);
    test_expect("初始 cap == 100", b->cap == 100);

    bool ok = pbuffer_extend(b, 4000);
    test_expect("extend 成功", ok == true);
    test_expect("cap 覆盖 4000 字节需求", b->cap >= 4000);

    pbuffer_free(b);
    parena_free(pa);
}

static void test_write_cross_block(void) {
    test_case("write/read: 跨越 block 边界 (4080)");
    Parena *pa = parena_new(0);

    Pbuffer *b = pbuffer_new(pa, 100); /* 故意小于一个块 */

    size_t n = BLK + 1000; /* 5000，跨两块 */
    u8 *src = malloc(n);
    u8 *dst = malloc(n);
    fill_pattern(src, n, 4);

    size_t w = pbuffer_write(b, src, n);
    test_expect("跨块写入 5000 字节", w == n);
    test_expect("cap 已扩容到 >= 5000", b->cap >= n);

    size_t r = pbuffer_read(b, dst, n);
    test_expect("跨块读出 5000 字节", r == n);
    test_expect("跨块数据一致", r == n && memcmp(src, dst, n) == 0);

    free(src);
    free(dst);
    pbuffer_free(b);
    parena_free(pa);
}

/* ==================== send / recv ==================== */

static void test_send_basic(void) {
    test_case("send: 单块发送");
    Parena *pa = parena_new(0);

    int sv[2];
    test_expect("socketpair 创建成功", make_pair(sv) == 0);

    Pbuffer *b = pbuffer_new(pa, 4096);
    u8 src[100], dst[128];
    fill_pattern(src, sizeof(src), 5);
    pbuffer_write(b, src, sizeof(src));

    i64 s = pbuffer_send(b, sv[0], 0);
    test_expect("send 返回 100", s == 100);
    test_expect("send 后 read_count == 100", b->read_count == 100);

    size_t got = drain(sv[1], dst, sizeof(src));
    test_expect("对端收到 100 字节", got == 100);
    test_expect("对端数据一致", got == 100 && memcmp(src, dst, 100) == 0);

    test_expect("再次 send 无数据返回 -1", pbuffer_send(b, sv[0], 0) == -1);

    close(sv[0]);
    close(sv[1]);
    pbuffer_free(b);
    parena_free(pa);
}

static void test_send_cross_block(void) {
    test_case("send: 跨块发送");
    Parena *pa = parena_new(0);

    int sv[2];
    make_pair(sv);

    Pbuffer *b = pbuffer_new(pa, BLK);
    size_t n = BLK + 100;
    u8 *src = malloc(n);
    u8 *dst = malloc(n);
    fill_pattern(src, n, 6);
    pbuffer_write(b, src, n);

    i64 s1 = pbuffer_send(b, sv[0], 0);
    test_expect("第一次 send 发完当前块(4080)", s1 == BLK);
    i64 s2 = pbuffer_send(b, sv[0], 0);
    test_expect("第二次 send 发剩余 100", s2 == 100);
    test_expect("read_count == 4180", b->read_count == n);

    size_t got = drain(sv[1], dst, n);
    test_expect("对端收齐 4180 字节", got == n);
    test_expect("跨块发送数据一致", got == n && memcmp(src, dst, n) == 0);

    free(src);
    free(dst);
    close(sv[0]);
    close(sv[1]);
    pbuffer_free(b);
    parena_free(pa);
}

static void test_recv_basic(void) {
    test_case("recv: 单块接收");
    Parena *pa = parena_new(0);

    int sv[2];
    make_pair(sv);

    Pbuffer *b = pbuffer_new(pa, 4096);
    u8 src[100], dst[128];

    fill_pattern(src, sizeof(src), 7);
    test_expect("对端写入 100 字节", write(sv[1], src, sizeof(src)) == (ssize_t)sizeof(src));

    i64 r = pbuffer_recv(b, sv[0], 0);
    test_expect("recv 返回 100", r == 100);
    test_expect("recv 后 write_count == 100", b->write_count == 100);

    size_t got = pbuffer_read(b, dst, sizeof(dst));
    test_expect("读回 100 字节", got == 100);
    test_expect("接收数据一致", got == 100 && memcmp(src, dst, 100) == 0);

    close(sv[0]);
    close(sv[1]);

    pbuffer_free(b);
    parena_free(pa);
}

/* ==================== readv / writev ==================== */

static void test_sendv_basic(void) {
    test_case("sendv: 单块发送");
    Parena *pa = parena_new(0);

    int sv[2];
    make_pair(sv);

    Pbuffer *b = pbuffer_new(pa, 4096);
    u8 src[100], dst[128];
    fill_pattern(src, sizeof(src), 8);
    pbuffer_write(b, src, sizeof(src));

    i64 s = (i64)pbuffer_sendv(b, sv[0]);

    test_expect("sendv 返回 100", s == 100);
    test_expect("sendv 后 read_count == 100", b->read_count == 100);

    size_t got = drain(sv[1], dst, sizeof(src));
    test_expect("对端收到 100 字节", got == 100);
    test_expect("sendv 数据一致", got == 100 && memcmp(src, dst, 100) == 0);

    close(sv[0]);
    close(sv[1]);

    pbuffer_free(b);
    parena_free(pa);
}

static void test_sendv_cross_block(void) {
    test_case("sendv: 跨块发送 (验证 iov 数量)");
    Parena *pa = parena_new(0);

    int sv[2];
    make_pair(sv);

    /* init 4180 -> 恰好两个链块，block1->next == NULL */
    size_t n = BLK + 100;
    Pbuffer *b = pbuffer_new(pa, n);
    u8 *src = malloc(n);
    fill_pattern(src, n, 12);
    pbuffer_write(b, src, n);

    i64 s = (i64)pbuffer_sendv(b, sv[0]);
    test_expect("sendv 一次应尝试发送全部 4180 字节", s == (i64)n);
    test_expect("sendv 后 read_count == 4180", b->read_count == n);
    test_expect("sendv 后 read_off 落在第二个块内", b->read_off == 100);

    /* 只排空实际可能发送的量，避免阻塞 */
    u8 *dst = malloc(n);
    size_t got = drain(sv[1], dst, n > BLK ? BLK : n);
    test_expect("对端至少收到第一个块", got >= BLK);

    free(src);
    free(dst);
    close(sv[0]);
    close(sv[1]);
    pbuffer_free(b);
    parena_free(pa);
}

static void test_recvv_basic(void) {
    test_case("recvv: 单块接收");
    Parena *pa = parena_new(0);

    int sv[2];
    make_pair(sv);

    Pbuffer *b = pbuffer_new(pa, 4096);
    u8 src[100], dst[128];
    fill_pattern(src, sizeof(src), 9);
    test_expect("对端写入 100 字节", write(sv[1], src, sizeof(src)) == (ssize_t)sizeof(src));

    i64 r = (i64)pbuffer_recvv(b, sv[0]);
    test_expect("recvv 返回 100", r == 100);
    test_expect("recvv 后 write_count == 100", b->write_count == 100);

    size_t got = pbuffer_read(b, dst, sizeof(dst));
    test_expect("读回 100 字节", got == 100);
    test_expect("recvv 数据一致", got == 100 && memcmp(src, dst, 100) == 0);

    close(sv[0]);
    close(sv[1]);
    pbuffer_free(b);
    parena_free(pa);
}

/* ==================== reflash / reset ==================== */

static void test_reflash(void) {
    test_case("reflash: 清空内容但保留内存");
    Parena *pa = parena_new(0);

    Pbuffer *b = pbuffer_new(pa, 512);
    u8 src[100];
    fill_pattern(src, sizeof(src), 10);
    pbuffer_write(b, src, sizeof(src));

    u64 cap_before = b->cap;
    pbuffer_reflash(b);

    test_expect("reflash 后 write_count == 0", b->write_count == 0);
    test_expect("reflash 后 read_count == 0", b->read_count == 0);
    test_expect("reflash 后 cap 不变", b->cap == cap_before);
    test_expect("reflash 后可重新写入", pbuffer_write(b, src, 50) == 50);

    u8 dst[64];
    test_expect("reflash 后数据正确", pbuffer_read(b, dst, 50) == 50 &&
                                         memcmp(src, dst, 50) == 0);

    pbuffer_free(b);
    parena_free(pa);
}

static void test_reset(void) {
    test_case("reset: 重置内部状态");
    Parena *pa = parena_new(0);

    Pbuffer *b = pbuffer_new(pa, 512);
    u8 src[100];
    fill_pattern(src, sizeof(src), 11);
    pbuffer_write(b, src, sizeof(src));

    pbuffer_reset(b);

    test_expect("reset 后 write_count == 0", b->write_count == 0);
    test_expect("reset 后 read_count == 0", b->read_count == 0);
    test_expect("reset 后 write_off == 0", b->write_off == 0);
    test_expect("reset 后 read_off == 0", b->read_off == 0);

    /* 语义疑问：reset 后应保留一个 BLOCK 的可用容量，cap 理应为 BLK */
    test_expect("reset 后 cap == PCHAIN_BLOCK_SIZE", b->cap == BLK);

    u8 dst[64];
    size_t w = pbuffer_write(b, src, 50);
    size_t r = pbuffer_read(b, dst, 50);
    test_expect("reset 后仍可正常读写", w == 50 && r == 50 && memcmp(src, dst, 50) == 0);

    pbuffer_free(b);
    parena_free(pa);
}

int main(void) {
    test_init_basic();
    test_write_read_small();
    test_read_more_than_avail();
    test_peek();
    test_extend();
    test_write_cross_block();

    test_send_basic();
    test_send_cross_block();
    test_recv_basic();

    test_sendv_basic();
    test_sendv_cross_block();
    test_recvv_basic();

    test_reflash();
    test_reset();

    test_summary();
    return testctx.fail == 0 ? 0 : 1;
}
