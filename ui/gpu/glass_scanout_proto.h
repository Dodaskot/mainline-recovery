/* SPDX-License-Identifier: MIT
 * ASP1 display-owned scanout pool and separately versioned GG11 helper mode.
 * Linux little endian only. GG10 types and shared layout are unchanged.
 */
#ifndef A22X_GLASS_SCANOUT_PROTO_H
#define A22X_GLASS_SCANOUT_PROTO_H
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "glass_gpu_proto.h"
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "ASP1/GG11 currently require a little-endian target"
#endif
#define ASP_MAGIC 0x31505341u
#define ASP_NO_SLOT UINT32_MAX
#define ASP_XR24 0x34325258u
#define ASP_TARGETS 3u
enum {ASP_HELLO=1,ASP_POOL,ASP_SUBMIT,ASP_FLIPPED,ASP_RELEASE,ASP_QUIESCE,
      ASP_RESTORED,ASP_REVOKED,ASP_ERROR,ASP_READY,ASP_ACCEPTED,ASP_PING,ASP_PONG};
enum {ASP_LINEAR=1,ASP_CLAMP=2,ASP_MONOTONIC=4,ASP_TS_VALID=8};
typedef struct {
    uint32_t magic,op,status,slot;
    uint64_t epoch,lease,serial,cookie,kernel_ns,observed_ns,sequence,allocation_bytes;
    uint32_t width,height,pitch,fourcc,crtc_id,flags,viewport_y,canvas_height;
    uint8_t boot_uuid[16];
} AspPacket;
_Static_assert(sizeof(AspPacket)==128,"ASP1 wire is <4I8Q8I16s>");
_Static_assert(offsetof(AspPacket,epoch)==16&&offsetof(AspPacket,allocation_bytes)==72&&
               offsetof(AspPacket,width)==80&&offsetof(AspPacket,boot_uuid)==112,"ASP1 offsets");
static inline AspPacket asp_packet(unsigned int op,const uint8_t boot[16]){
    AspPacket p;memset(&p,0,sizeof(p));p.magic=ASP_MAGIC;p.op=op;p.slot=ASP_NO_SLOT;
    memcpy(p.boot_uuid,boot,16);return p;
}
/* GG11 uses a distinct process entry point; it never sends GG10 frame messages.
 * The nested metrics preserve the meaning of existing GG10 telemetry fields.
 * Each bind or frame request is 64 bytes. Each reply is 200 bytes.
 */
#define GG11_MAGIC 0x47473131u
enum {GG11_HELLO=1,GG11_BIND,GG11_DRAW,GG11_UNBIND,GG11_QUIT};
enum {GG11_COPY=0,GG11_EXTERNAL=1};
#define GG11_NO_TARGET UINT32_MAX
typedef struct {
    uint32_t magic,op,flags,target_kind;
    uint64_t epoch,lease,serial;
    uint32_t target_index,ui_serial;
    float azimuth,height,power;
    uint32_t reserved;
} Gg11Msg;
typedef struct {
    uint32_t magic,op,count,flags;
    uint64_t epoch,allocation_bytes;
    uint32_t width,height,pitch,fourcc,viewport_y,canvas_height,reserved[2];
} Gg11Bind;
typedef struct {
    uint32_t magic,op;
    uint64_t epoch,lease,serial,done_ns;
    uint32_t target_kind,target_index;
    GgReply metrics;
} Gg11Reply;
_Static_assert(sizeof(GgMsg)==24&&sizeof(GgReply)==152,"GG10 ABI unchanged");
_Static_assert(sizeof(Gg11Msg)==64&&sizeof(Gg11Bind)==64&&sizeof(Gg11Reply)==200,"GG11 wire sizes");
_Static_assert(offsetof(Gg11Msg,epoch)==16&&offsetof(Gg11Reply,metrics)==48,"GG11 offsets");
_Static_assert(sizeof(float)==4,"GG11 float32 light fields");
#define GG_WIRE_RIGHTS_MAX 32u
typedef struct {int fd[GG_WIRE_RIGHTS_MAX];unsigned int count;}GgWireRights;
static inline void gg_wire_rights_init(GgWireRights*r){
    r->count=0;for(unsigned int i=0;i<GG_WIRE_RIGHTS_MAX;i++)r->fd[i]=-1;
}
static inline void gg_wire_rights_close(GgWireRights*r){
    for(unsigned int i=0;i<r->count;i++)if(r->fd[i]>=0){close(r->fd[i]);r->fd[i]=-1;}
    r->count=0;
}
static inline uint64_t gg_wire_ns(void){
    struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t))return 0;
    return (uint64_t)t.tv_sec*1000000000u+(uint64_t)t.tv_nsec;
}
/* 1 packet, 0 would block, -1 invalid/error/EOF. Every unexpected descriptor is
 * closed here or by the caller, including the delivered portion of CTRUNC.
 * No MSG_PEEK and no retry after a successful packet send. */
/* Musl's CMSG_NXTHDR macro compares signed pointer deltas with size_t. Keep
 * advancement explicit and bounded instead, including malformed cmsg lengths. */
static inline struct cmsghdr*gg_wire_next(const struct msghdr*m,const struct cmsghdr*c){
    const unsigned char*base=m->msg_control,*here=(const unsigned char*)c;
    if(here<base||(size_t)(here-base)>m->msg_controllen)return NULL;
    size_t left=m->msg_controllen-(size_t)(here-base),step=CMSG_ALIGN(c->cmsg_len);
    if(c->cmsg_len<CMSG_LEN(0)||step<c->cmsg_len||step>left||left-step<sizeof(struct cmsghdr))return NULL;
    return (struct cmsghdr*)(void*)(here+step);
}
static inline int gg_wire_receive(int sock,void*data,size_t size,GgWireRights*rights){
    gg_wire_rights_init(rights);
    union {struct cmsghdr align;unsigned char bytes[CMSG_SPACE(sizeof(int)*GG_WIRE_RIGHTS_MAX)];}control;
    memset(&control,0,sizeof(control));memset(data,0,size);
    struct iovec iov={data,size};struct msghdr m={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control.bytes,.msg_controllen=sizeof(control.bytes)};
    ssize_t got;
    do{got=recvmsg(sock,&m,MSG_CMSG_CLOEXEC|MSG_DONTWAIT);}while(got<0&&errno==EINTR);
    if(got<0&&(errno==EAGAIN||errno==EWOULDBLOCK))return 0;
    if(got<0)return -1;
    bool ok=got==(ssize_t)size&&!(m.msg_flags&(MSG_TRUNC|MSG_CTRUNC));unsigned int blocks=0;
    for(struct cmsghdr*c=CMSG_FIRSTHDR(&m);c;c=gg_wire_next(&m,c)){
        if(c->cmsg_len<CMSG_LEN(0)||c->cmsg_len>(size_t)((unsigned char*)m.msg_control+m.msg_controllen-(unsigned char*)c)){
            ok=false;break;
        }
        if(c->cmsg_level!=SOL_SOCKET||c->cmsg_type!=SCM_RIGHTS){ok=false;continue;}
        blocks++;size_t count=(c->cmsg_len-CMSG_LEN(0))/sizeof(int);
        if((c->cmsg_len-CMSG_LEN(0))%sizeof(int))ok=false;
        for(size_t i=0;i<count;i++){int fd;memcpy(&fd,(unsigned char*)CMSG_DATA(c)+i*sizeof(fd),sizeof(fd));
            if(rights->count<GG_WIRE_RIGHTS_MAX){rights->fd[rights->count++]=fd;int flags=fcntl(fd,F_GETFD);if(flags<0||!(flags&FD_CLOEXEC))ok=false;}
            else{close(fd);ok=false;}
        }
    }
    if(blocks>1)ok=false;
    if(!ok){gg_wire_rights_close(rights);errno=got==0?ECONNRESET:EPROTO;return -1;}
    return 1;
}
static inline bool gg_wire_send(int sock,const void*data,size_t size,const int*fds,unsigned int count){
    if(count>GG_WIRE_RIGHTS_MAX){errno=EINVAL;return false;}
    union{struct cmsghdr align;unsigned char bytes[CMSG_SPACE(sizeof(int)*GG_WIRE_RIGHTS_MAX)];}control;
    struct iovec iov={(void*)data,size};struct msghdr m={.msg_iov=&iov,.msg_iovlen=1};
    if(count){
        memset(&control,0,sizeof(control));m.msg_control=control.bytes;m.msg_controllen=CMSG_SPACE(sizeof(int)*count);
        struct cmsghdr*c=CMSG_FIRSTHDR(&m);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;
        c->cmsg_len=CMSG_LEN(sizeof(int)*count);memcpy(CMSG_DATA(c),fds,sizeof(int)*count);
    }
    ssize_t n;do{n=sendmsg(sock,&m,MSG_NOSIGNAL|MSG_DONTWAIT);}while(n<0&&errno==EINTR);
    return n==(ssize_t)size;
}
#endif
