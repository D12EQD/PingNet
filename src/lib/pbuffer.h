#pragma once
#include "parena.h"

// 默认写入超过限制可以扩容
typedef struct Pbuffer_s {
    Pchain      chain;
    u64         cap;         // 总容量
    PchainHead *write_ptr;   // 写指针，指向可写地址的链表节点
    PchainHead *read_ptr;    // 读指针，指向可读地址的链表节点
    u64         write_count; // 已写入字节数
    u64         read_count;  // 已消费字节数
    u64         write_off;   // 读偏移，通常指向下一个需要读写的内部偏移地址
    u64         read_off;    // 写偏移，同上类似
} Pbuffer;

Pbuffer *pbuffer_new(Parena *pa, size_t size);
bool     pbuffer_init(Pbuffer *b, Parena *pa, size_t size);
bool     pbuffer_extend(Pbuffer *b, size_t extra);
size_t   pbuffer_write(Pbuffer *b, const void *src, size_t n);
size_t   pbuffer_read(Pbuffer *b, void *dst, size_t n);
size_t   pbuffer_peek(Pbuffer *b, void *dst, size_t n);
i64      pbuffer_send(Pbuffer *b, int fd, int flags);
i64      pbuffer_recv(Pbuffer *b, int fd, int flags);
void     pbuffer_reset(Pbuffer *b);
void     pbuffer_deinit(Pbuffer *b);
void     pbuffer_free(Pbuffer *b);
void     pbuffer_reflash(Pbuffer *b);
i64      pbuffer_recvv(Pbuffer *b, int fd);
i64      pbuffer_sendv(Pbuffer *b, int fd);

#define pbuffer_readable(b) ((b)->write_count - (b)->read_count)
#define pbuffer_writeable(b) ((b)->cap - (b)->write_count)

// 使用宏进行更加轻松的读写，向外表现出字节流的特征

#define pbuffer_forread_begin(buf, ptr) for()

