/* SPDX-License-Identifier: MIT
 * CPU access to the five shared GPU buffers. The process that actually reads/writes a mapping owns its DMA lease.
 * No shared descriptors means the helper uses ordinary texture uploads/readback; these calls then do nothing. */
#ifndef A22X_GLASS_DMA_UI_H
#define A22X_GLASS_DMA_UI_H
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <linux/dma-buf.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "gpu/glass_gpu_proto.h"
#ifndef GG_CPU_IOCTL
#define GG_CPU_IOCTL(fd,request,arg) ioctl((fd),(request),(arg))
#endif

typedef struct {
    unsigned int count;
    int fd[GG_SLOTS];
    unsigned char access[GG_SLOTS]; /* zero, DMA_BUF_SYNC_READ or DMA_BUF_SYNC_WRITE */
    uint64_t sync_wall_ns,sync_cpu_ns,sync_calls;
} GgCpuAccess;
static inline uint64_t gg_cpu_clock(clockid_t clock){
    struct timespec t;if(clock_gettime(clock,&t))return 0;
    return (uint64_t)t.tv_sec*1000000000u+(uint64_t)t.tv_nsec;
}
static inline void gg_cpu_init(GgCpuAccess*a){
    memset(a,0,sizeof(*a));for(unsigned int i=0;i<GG_SLOTS;i++)a->fd[i]=-1;
}
static inline bool gg_cpu_sync(GgCpuAccess*a,unsigned int slot,uint64_t flags){
    struct dma_buf_sync sync={.flags=flags};
    uint64_t wall=gg_cpu_clock(CLOCK_MONOTONIC),cpu=gg_cpu_clock(CLOCK_THREAD_CPUTIME_ID);int rc;
    do{rc=GG_CPU_IOCTL(a->fd[slot],DMA_BUF_IOCTL_SYNC,&sync);}while(rc<0&&(errno==EINTR||errno==EAGAIN));
    int error=rc<0?errno:0;uint64_t wall_end=gg_cpu_clock(CLOCK_MONOTONIC),cpu_end=gg_cpu_clock(CLOCK_THREAD_CPUTIME_ID);
    a->sync_calls++;if(wall_end>=wall)a->sync_wall_ns+=wall_end-wall;if(cpu_end>=cpu)a->sync_cpu_ns+=cpu_end-cpu;
    if(rc<0){fprintf(stderr,"[recovery-ui:gpu] DMA sync failed slot=%u flags=%" PRIu64 " errno=%d (%s)\n",slot,flags,error,strerror(error));errno=error;return false;}
    return true;
}
static inline bool gg_cpu_begin(GgCpuAccess*a,unsigned int slot,bool write){
    if(!a->count)return true;
    if(slot>=a->count||slot>=GG_SLOTS||a->fd[slot]<0){errno=EINVAL;return false;}
    unsigned char access=write?DMA_BUF_SYNC_WRITE:DMA_BUF_SYNC_READ;
    if(a->access[slot]==access)return true; /* an unfinished full render still owns its inactive UNDER */
    if(a->access[slot]){errno=EBUSY;return false;}
    if(!gg_cpu_sync(a,slot,DMA_BUF_SYNC_START|access))return false;
    a->access[slot]=access;return true;
}
static inline bool gg_cpu_end(GgCpuAccess*a,unsigned int slot){
    if(!a->count)return true;
    if(slot>=a->count||slot>=GG_SLOTS||a->fd[slot]<0){errno=EINVAL;return false;}
    if(!a->access[slot])return true;
    if(!gg_cpu_sync(a,slot,DMA_BUF_SYNC_END|a->access[slot]))return false;
    a->access[slot]=0;return true;
}
/* The caller must first finish all presenter reads and stop the GPU helper. Even an END failure must not leak an fd. */
static inline void gg_cpu_close(GgCpuAccess*a){
    for(unsigned int i=0;i<a->count&&i<GG_SLOTS;i++){(void)gg_cpu_end(a,i);if(a->fd[i]>=0)close(a->fd[i]);}
    gg_cpu_init(a);
}
/* INITIAL is non-NULL only for the hello. Reject and close all unexpected rights, including a truncated set. */
static inline bool gg_cpu_reply(int sock,GgReply*r,int timeout_ms,GgCpuAccess*initial){
    uint64_t deadline=gg_cpu_clock(CLOCK_MONOTONIC)+(uint64_t)(timeout_ms>0?timeout_ms:0)*1000000u;
    for(;;){
        uint64_t now=gg_cpu_clock(CLOCK_MONOTONIC);int remaining=now>=deadline?0:(int)((deadline-now+999999u)/1000000u);
        struct pollfd pf={sock,POLLIN,0};int ready=poll(&pf,1,remaining);
        if(ready<0&&errno==EINTR)continue;
        if(ready<=0)return false;
        union{struct cmsghdr align;unsigned char bytes[CMSG_SPACE(sizeof(int)*GG_SLOTS)];}control;
        memset(&control,0,sizeof(control));memset(r,0,sizeof(*r));struct iovec iov={r,sizeof(*r)};
        struct msghdr message={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control.bytes,.msg_controllen=sizeof(control.bytes)};
        ssize_t bytes=recvmsg(sock,&message,MSG_CMSG_CLOEXEC);
        if(bytes<0&&(errno==EINTR||errno==EAGAIN))continue;
        int received[GG_SLOTS];unsigned int count=0,rights=0;bool valid=bytes==(ssize_t)sizeof(*r)&&r->magic==GG_MAGIC&&!(message.msg_flags&(MSG_TRUNC|MSG_CTRUNC));
        r->note[sizeof(r->note)-1]=0;
        for(struct cmsghdr*c=CMSG_FIRSTHDR(&message);c;c=CMSG_NXTHDR(&message,c)){
            if(c->cmsg_level!=SOL_SOCKET||c->cmsg_type!=SCM_RIGHTS||c->cmsg_len<CMSG_LEN(0)){valid=false;continue;}
            size_t payload=c->cmsg_len-CMSG_LEN(0);if(payload%sizeof(int))valid=false;rights++;
            for(size_t i=0;i<payload/sizeof(int);i++){int fd;memcpy(&fd,(unsigned char*)CMSG_DATA(c)+i*sizeof(fd),sizeof(fd));
                if(count<GG_SLOTS)received[count++]=fd;else{close(fd);valid=false;}}
        }
        if(initial){valid=valid&&!r->status&&!r->serial&&!initial->count&&
            (r->shared_fd_count==0||r->shared_fd_count==GG_SLOTS)&&count==r->shared_fd_count&&rights==(count?1u:0u);}
        else valid=valid&&!r->shared_fd_count&&!count&&!rights;
        if(!valid){for(unsigned int i=0;i<count;i++)close(received[i]);return false;}
        if(initial){gg_cpu_init(initial);initial->count=count;for(unsigned int i=0;i<count;i++)initial->fd[i]=received[i];}
        return true;
    }
}
#endif
