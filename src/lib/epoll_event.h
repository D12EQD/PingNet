#pragma once
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdint.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/timerfd.h>
#include <sys/types.h>
#include <unistd.h>

#include "def.h"

typedef enum { 
    EVENT_TYPE_TIMER = 0,
    EVENT_TYPE_NET = 1
} EventType;

typedef struct {
    void (*on_read)(void *ctx);  // 可读回调
    void (*on_write)(void *ctx); // 可写回调
    void (*on_error)(void *ctx); // 错误回调
    uint8_t e_type;
    int     e_fd;
    int     error_reason;
} Event;

// 添加一个事件
#define event_loop_add(epfd, ctx, ev) event_loop_add_imple((epfd), (ctx), ev)

void event_bind(void *e, Event *base_e);
bool  event_loop_add_imple(int epfd, Event *ctx, struct epoll_event *ev);
int  event_loop_run(int epfd, int timeout_ms);
bool  event_loop_del(int epoll_fd, int _fd);
bool  event_loop_mod(int epoll_fd, int _fd, int flag, void *ptr);
