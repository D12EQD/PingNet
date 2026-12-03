#define _GNU_SOURCE
#include <string.h>
#include <sys/epoll.h>
#include <sys/timerfd.h>

#include "epoll_event.h"
#include "logger.h"

static struct epoll_event events[1024];

/* 
 *  添加事件 
 *  args : 
 *      epfd : epoll file descriptor
 *      ctx : a pointer that it's header must be a struct Event. 
 *            It is the data of the event that the caller can do anything here
 *      ev : The new epoll event that your want to add
 *  returns: 
 *      bool true of false
 */
bool event_loop_add_imple(int epfd, Event *ctx, struct epoll_event *ev) {
    ASSERT(ctx != NULL);
    ASSERT(ev != NULL);

    switch (ctx->e_type) {

    }

    return false;
}

/*
 * args : 
 *      timeout_ms: 
 *      Note  that  the timeout interval will be rounded up to the system clock granularity, and kernel
 *      scheduling delays mean that the blocking interval may overrun by a small amount.  Specifying a
 *      timeout of -1 causes epoll_wait() to block indefinitely,  while specifying a timeout equal to zero
 *      causes epoll_wait() to return immediately, even if no events are available.
 *      epoll_fd:
 *  return:
 *      -1 means error
*/
int event_loop_run(int epoll_fd, int timeout_ms) {
    int nfds = epoll_wait(epoll_fd, events, sizeof(events) / sizeof(events[0]), timeout_ms);
    if (nfds == -1)
        return -1;

    pr_cont_debug("event loop get %d events, now go in loop\n", nfds);

    for (int i = 0; i < nfds; i++) {
        Event *ev = (Event *)events[i].data.ptr;
        if (!ev)
            continue;

        pr_cont_debug("event dispatch\n");

        if (events[i].events & (EPOLLERR | EPOLLHUP | EPOLLRDHUP)) {
            if (ev->on_error)
                ev->on_error(ev);
        } else {
            if (events[i].events & EPOLLIN) {
                if (ev->on_read)
                    ev->on_read(ev);
            }
            if (events[i].events & EPOLLOUT) {
                if (ev->on_write)
                    ev->on_write(ev);
            }
        }

        pr_cont_debug("event %d finish\n", i);
    }

    return nfds;
}

/* delete a epoll event */
bool event_loop_del(int epoll_fd, int fd) {
    pr_cont_debug("del a event\n");
    return epoll_ctl(epoll_fd, EPOLL_CTL_DEL, fd, NULL) >= 0;
}

/* modify a event 
 * args ; 
 *      flag : new event flag such as : EPOLLIN | EPOLLHUP
 *      ptr :  should be a struct that points struct Event
 */
bool event_loop_mod(int epoll_fd, int fd, int flag, void *ptr) {
    struct epoll_event ev;
    ev.events   = flag;
    ev.data.ptr = ptr;
    pr_cont_debug("mod a event (data): fd=%d, events=0x%x, ptr=%p\n", fd, flag, ptr);

    return epoll_ctl(epoll_fd, EPOLL_CTL_MOD, fd, &ev) >= 0;
}
