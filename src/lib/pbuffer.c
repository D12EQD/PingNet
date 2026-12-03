#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>

#include "logger.h"
#include "pbuffer.h"

extern int errno;

#define PBUFFER_IOV_MAX 64

static inline u8 *chain_block_data(void *node) { return (u8 *)node + sizeof(PchainHead); }

/* 从 src 读入数据，从 start 开始的 chain 逻辑区间 [off , off + n) */
static inline void chain_copy_out(PchainHead **start, u64 *off, void *dst, size_t n) {
    ASSERT(start && *start);
    while (n) {
        if (*off == PCHAIN_BLOCK_SIZE) {
            *start = (void *)((*start)->node.next);
            *off   = 0;
        }

        ASSERT(start && *start);

        u64 space = PCHAIN_BLOCK_SIZE - *off;
        u64 cost  = min(n, space);

        memcpy(dst, chain_block_data(*start) + *off, cost);
        n -= cost;
        dst += cost;
        *off += cost;
    }
}

/* 把 src 写入从 start 开始的 chain 的逻辑区间 [off, off+n) */
static inline void chain_copy_in(PchainHead **start, u64 *off, const void *src, size_t n) {
    ASSERT(start && *start);
    while (n) {
        if (*off == PCHAIN_BLOCK_SIZE) {
            *start = (void *)(*start)->node.next;
            *off   = 0;
        }

        ASSERT(start && *start); // out of range

        u64 space = PCHAIN_BLOCK_SIZE - *off;
        u64 cost  = min(n, space);

        memcpy(chain_block_data(*start) + *off, src, cost);

        src += cost;
        *off += cost;
        n -= cost;
    }
}

/*
 *  根据 PchainHead 的内容从 ptr, off 出发
 *  填充最多 max 个 iovec，总长不超过 limit 字节。
 *  total 返回 iov 消耗的的字节数。
 *  return:
 *      iov 填充数量
 */
static int chain_fill_iov(PchainHead *ptr, u64 off, u64 limit, struct iovec *iov, int max,
                          u64 *total) {
    int n      = 0;
    u64 remain = limit;
    *total     = 0;
    while (n < max && remain > 0) {
        if (off == PCHAIN_BLOCK_SIZE) {
            ptr = (PchainHead *)ptr->node.next;
            if (!ptr)
                break;
            off = 0;
        }
        u64 space = PCHAIN_BLOCK_SIZE - off;
        u64 chunk = (remain < space) ? remain : space;

        iov[n].iov_base = chain_block_data(ptr) + off;
        iov[n].iov_len  = chunk;
        n ++;

        off += chunk;
        remain -= chunk;
        *total += chunk;
    }
    return n;
}

/*
 *  推进 PchainHead 中的内容根据地址 ptr, off，向前推进 n 字节
 *  调用者保证 n 不超过 chain 的实际剩余空间
 */
static inline void chain_advance(PchainHead **ptr, u64 *off, u64 n) {
    while (n) {
        if (*off == PCHAIN_BLOCK_SIZE) {
            ASSERT((*ptr)->node.next);
            *ptr = (PchainHead *)(*ptr)->node.next;
            *off = 0;
        }
        u64 space = PCHAIN_BLOCK_SIZE - *off;
        u64 cost  = (n < space) ? n : space;
        *off += cost;
        n -= cost;
    }
}

/* ==================== 构造 / 销毁 ==================== */

// 对传入的 Pbuffer 指针进行处理，销毁请使用 pbuffer_deinit
bool pbuffer_init(Pbuffer *b, Parena *pa, size_t size) {
    if (unlikely(!b || !pa))
        return false;

    if (!size)
        return false;

    memset(b, 0, sizeof(*b));
    pchain_init(pa, &b->chain);

    if (!pchain_append(&b->chain, size)) {
        return false;
    }

    b->cap       = size;
    b->write_ptr = list_get_front(&b->chain.list);
    b->read_ptr  = b->write_ptr;

    ASSERT(b->write_ptr && b->read_ptr);
    return true;
}

Pbuffer *pbuffer_new(Parena *pa, size_t size) {
    if (!pa)
        return NULL;

    Pbuffer *b = parena_alloc_slot(pa, sizeof(Pbuffer));
    if (!b)
        return NULL;

    if (!pbuffer_init(b, pa, size)) {
        parena_recycle_slot(b);
        return NULL;
    }

    return b;
}

/* ==================== 扩容 ==================== */

/* 需要 extra 字节数量的内存 */
bool pbuffer_extend(Pbuffer *b, size_t extra) {
    if (unlikely(!b))
        return false;
    if (b->cap >= b->write_count + extra)
        return true;

    u64 need = b->write_count + extra;
    u64 add  = need - b->cap;
    if (!pchain_append(&b->chain, (size_t)add))
        return false;

    b->cap += add;
    return true;
}

/* ==================== 写 / 读 ==================== */

/* 类似 memcpy，Pbuffer 会自动扩容 */
size_t pbuffer_write(Pbuffer *b, const void *src, size_t n) {
    if (unlikely(!b || !src || !n))
        return 0;

    if (b->write_count + n > b->cap) {
        pbuffer_extend(b, n);
        if (b->write_count + n > b->cap) {
            if (b->write_count >= b->cap)
                return 0;
            n = (size_t)(b->cap - b->write_count); /* 截断 */
        }
    }

    chain_copy_in(&b->write_ptr, &b->write_off, src, n);
    b->write_count += n;
    return n;
}

/* 类似 memcpy */
size_t pbuffer_read(Pbuffer *b, void *dst, size_t n) {
    if (unlikely(!b || !dst || !n))
        return 0;

    u64 avail = b->write_count - b->read_count;
    if (n > avail)
        n = (size_t)avail;
    if (!n)
        return 0;

    chain_copy_out(&b->read_ptr, &b->read_off, dst, n);
    b->read_count += n;
    return n;
}

/* 查看字节并且拷贝，不移动读指针 */
size_t pbuffer_peek(Pbuffer *b, void *dst, size_t n) {
    if (unlikely(!b || !dst || !n))
        return 0;

    u64 avail = b->write_count - b->read_count;
    if (n > avail)
        n = (size_t)avail;
    if (!n)
        return 0;

    // 用局部副本调 chain_copy_out
    PchainHead *ptr = b->read_ptr;
    u64         off = b->read_off;

    chain_copy_out(&ptr, &off, dst, n);
    return n;
}

/* buffer 刷新，所有内容清空，保留内存 */
void pbuffer_reflash(Pbuffer *b) {
    b->read_off = b->write_off = 0;
    b->read_count = b->write_count = 0;

    b->read_ptr  = list_get_front(&b->chain.list);
    b->write_ptr = b->read_ptr;
    // keep b->cap
}

/* buffer 重置，清空所有内存，并且只保留一个Block */
void pbuffer_reset(Pbuffer *b) {
    if (!b)
        return;

    Parena *pa = b->chain.parena;
    pchain_recycle(&b->chain);
    pchain_init(pa, &b->chain);

    pchain_append(&b->chain, PCHAIN_BLOCK_SIZE); // 默认分配一个 BLOCK
    b->cap         = PCHAIN_BLOCK_SIZE;

    b->write_count = b->read_count = 0;
    b->write_off   = b->read_off = 0;
    b->write_ptr   = list_get_front(&b->chain.list);
    b->read_ptr    = b->write_ptr;
}

/*
 * 回收Buffer，该Buffer应该为用户自己分配的结构体，
 * 其读写内存还是从Parena得到的
 */
void pbuffer_deinit(Pbuffer *b) {
    if (!b)
        return;

    if (b->chain.parena)
        pchain_recycle(&b->chain);

    b->write_ptr = NULL;
    b->read_ptr  = NULL;
}

/* 回收buffer，该 buffer 结构体应该从 Parena 中分配得到的内存 */
void pbuffer_free(Pbuffer *b) {
    if (!b)
        return;

    Parena *pa = b->chain.parena;
    pbuffer_deinit(b);
    if (pa)
        parena_recycle_slot(b);
}

// 返回值类似 pbuffer_recv
i64 pbuffer_send(Pbuffer *b, int fd, int flags) {
    u64 avail = b->write_count - b->read_count;
    if (!avail)
        return -1;

    // 跨 block 边界
    if (b->read_off == PCHAIN_BLOCK_SIZE) {
        auto next = (PchainHead *)b->read_ptr->node.next;
        if (!next)
            return -1;
        b->read_ptr = next;
        b->read_off = 0;
    }

    // 一次 send，最多发到当前 block 尾
    u64 space = PCHAIN_BLOCK_SIZE - b->read_off;
    u64 chunk = (avail < space) ? avail : space;

    i64 s;

    while (1) {
        s = send(fd, chain_block_data(b->read_ptr) + b->read_off, chunk, flags);
        if (s >= 0 || errno != EINTR)
            break;
    }

    if unlikely (s < 0) {
        if (errno == EAGAIN) {
            return -EAGAIN;
        } else {
            return -1;
        }
    }

    b->read_off += s;
    b->read_count += s;
    return s;
}

/*
 *  args :
 *      flags recv系统调用的参数
 *  returns:
 *      >= 0 接受的数据字节数量
 *      -1 接受失败或者没有发起接受调用
 *      -x errno
 */
i64 pbuffer_recv(Pbuffer *b, int fd, int flags) {
    if (b->write_count == b->cap) {
        if (!pbuffer_extend(b, PCHAIN_BLOCK_SIZE))
            return -1;
    }

    u64 space = b->cap - b->write_count;

    if (b->write_off == PCHAIN_BLOCK_SIZE) {
        PchainHead *next = (PchainHead *)b->write_ptr->node.next;
        if (!next)
            return -1;
        b->write_ptr = next;
        b->write_off = 0;
    }

    u64 block_space = PCHAIN_BLOCK_SIZE - b->write_off;
    u64 chunk       = (space < block_space) ? space : block_space;

    i64 r;

    while (1) {
        r = recv(fd, chain_block_data(b->write_ptr) + b->write_off, chunk, flags);
        if (!(r < 0 && errno == EINTR))
            break;
    }

    if unlikely (r < 0) {
        if (errno == EAGAIN)
            return -EAGAIN;
        else
            return -1;
    }

    b->write_off += r;
    b->write_count += r;
    return r;
}

/*
 *  使用 iovec 进行数据发送，会尝试将所有可以使用的Buffer内存填满
 *  args :
 *      fd 一般为套接字文件描述符
 *  returns:
 *      >= 0 接受的数据字节数量
 *      -1 接受失败或者没有发起接受调用
 *      -x errno
 */
i64 pbuffer_recvv(Pbuffer *b, int fd) {
    if (b->write_count == b->cap) {
        if (!pbuffer_extend(b, PCHAIN_BLOCK_SIZE))
            return -ENOMEM;
    }

    u64 avail = b->cap - b->write_count;

    struct iovec iov[PBUFFER_IOV_MAX];
    u64          total = 0;

    int iovcnt = chain_fill_iov(b->write_ptr, b->write_off, avail, iov, PBUFFER_IOV_MAX, &total);
    if (iovcnt == 0)
        return -1;

    i64 r;
    do {
        r = readv(fd, iov, iovcnt);
    } while (r < 0 && errno == EINTR);

    if (r < 0) {
        if (errno == EAGAIN)
            return -EAGAIN;
        return -1;
    }
    if (r == 0)
        return 0; /* 对端关闭 */

    chain_advance(&b->write_ptr, &b->write_off, (u64)r);
    b->write_count += (u64)r;
    return r;
}

/*
 *  会尝试发送所有从读指针开始的字节数量
 *  返回值同 pbuffer_recvv
 */
i64 pbuffer_sendv(Pbuffer *b, int fd) {
    u64 avail = b->write_count - b->read_count;
    if (!avail)
        return -1;

    struct iovec iov[PBUFFER_IOV_MAX];
    u64          total = 0;
    int iovcnt = chain_fill_iov(b->read_ptr, b->read_off, avail, iov, PBUFFER_IOV_MAX, &total);
    if (iovcnt == 0)
        return -1;

    i64 s;
    do {
        s = writev(fd, iov, iovcnt);
    } while (s < 0 && errno == EINTR);

    if (s < 0) {
        if (errno == EAGAIN)
            return -EAGAIN;
        return -1;
    }
    if (s == 0)
        return 0;

    chain_advance(&b->read_ptr, &b->read_off, (u64)s);
    b->read_count += (u64)s;
    return s;
}
