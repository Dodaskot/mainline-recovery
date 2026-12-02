/* SPDX-License-Identifier: MIT
 * UI-side ASP1 ownership state. This file performs no DRM ioctl and does not
 * infer display completion from helper DONE, ACCEPTED or a timeout.
 */
#ifndef A22X_GLASS_SCANOUT_UI_H
#define A22X_GLASS_SCANOUT_UI_H
#include <sys/stat.h>
#include "gpu/glass_scanout_proto.h"
enum {ASP_IDLE,ASP_WAIT_POOL,ASP_HAVE_POOL,ASP_WAIT_READY,ASP_ACTIVE,ASP_CLOSING,ASP_DONE,ASP_FAULT};
enum {ASP_FREE,ASP_RENDERING,ASP_QUEUED,ASP_FRONT,ASP_RETIRED};
typedef struct {
    unsigned int state;
    uint64_t lease,serial,cookie,gpu_done_ns;
} AspSlot;
typedef struct {
    int fd,pool_fd[ASP_TARGETS],front,retired;
    pid_t provider_pid;char provider_start[32];
    unsigned int phase,round_robin;
    int error;
    uint8_t boot_uuid[16];
    AspPacket metadata,replacing;
    AspSlot slots[ASP_TARGETS];
    uint64_t epoch,next_serial,last_peer_ns,last_ping_ns,ping_serial,pending_ping;
    bool restore_confirmed,ever_submitted;
} AspClient;
static inline void asp_init(AspClient*c,const uint8_t boot[16]){
    memset(c,0,sizeof(*c));c->fd=-1;c->front=c->retired=-1;
    for(unsigned int i=0;i<ASP_TARGETS;i++)c->pool_fd[i]=-1;
    if(boot)memcpy(c->boot_uuid,boot,16);
}
static inline bool asp_fault(AspClient*c,int error){
    c->error=error?error:EPROTO;c->phase=ASP_FAULT;return false;
}
static inline bool asp_copy_allowed(const AspClient*c){
    return c->phase==ASP_IDLE||(c->phase==ASP_DONE&&c->restore_confirmed);
}
/* Caller has drained/killed helper work first. Unconfirmed close never returns
 * write leases or authorizes a visible fbdev fallback. Kernel/provider refs
 * still own active storage; closing this connection requests autonomous restore. */
static inline void asp_close(AspClient*c){
    if(c->fd>=0){close(c->fd);c->fd=-1;}
    if(c->phase==ASP_IDLE||(c->phase==ASP_DONE&&c->restore_confirmed)){
        for(unsigned int i=0;i<ASP_TARGETS;i++)if(c->pool_fd[i]>=0){close(c->pool_fd[i]);c->pool_fd[i]=-1;}
    }else c->phase=ASP_FAULT; /* Keep one bounded quarantine; do not restart admission on it. */
}
/* Process teardown only, after helper stop. This drops references, never leases. */
static inline void asp_destroy(AspClient*c){
    asp_close(c);
    for(unsigned int i=0;i<ASP_TARGETS;i++)if(c->pool_fd[i]>=0){close(c->pool_fd[i]);c->pool_fd[i]=-1;}
}
static inline void asp_layout_copy(AspPacket*to,const AspPacket*from){
    to->allocation_bytes=from->allocation_bytes;to->width=from->width;to->height=from->height;
    to->pitch=from->pitch;to->fourcc=from->fourcc;to->crtc_id=from->crtc_id;to->flags=from->flags;
    to->viewport_y=from->viewport_y;to->canvas_height=from->canvas_height;
}
static inline bool asp_equal(const AspPacket*a,const AspPacket*b){return !memcmp(a,b,sizeof(*a));}
static inline bool asp_pool_layout(const AspPacket*p){
    return p->width==1080&&p->height==2408&&p->viewport_y==4&&p->canvas_height==2400&&p->fourcc==ASP_XR24&&
        p->pitch>=1080u*4u&&p->pitch%64u==0&&p->crtc_id&&
        p->allocation_bytes>=(uint64_t)p->pitch*p->height&&p->allocation_bytes<=16u*1024u*1024u&&
        (p->flags== (ASP_LINEAR|ASP_CLAMP)||p->flags==(ASP_LINEAR|ASP_CLAMP|ASP_MONOTONIC));
}
static inline bool asp_event_valid(const AspClient*c,const AspPacket*p){
    unsigned int clock=c->metadata.flags&ASP_MONOTONIC;
    return p->crtc_id==c->metadata.crtc_id&&p->observed_ns>0&&p->cookie>0&&
        (p->flags==clock||p->flags==(clock|ASP_TS_VALID))&&((p->flags&ASP_TS_VALID)!=0)==(p->kernel_ns>0);
}
static inline void asp_event_copy(AspPacket*to,const AspPacket*from){
    to->cookie=from->cookie;to->kernel_ns=from->kernel_ns;to->observed_ns=from->observed_ns;
    to->sequence=from->sequence;to->crtc_id=from->crtc_id;to->flags=from->flags;
}
static inline bool asp_apply(AspClient*c,const AspPacket*p,GgWireRights*rights,uint64_t now_ns){
    bool ok=false;
    if(p->magic!=ASP_MAGIC||memcmp(p->boot_uuid,c->boot_uuid,16)||p->op<ASP_HELLO||p->op>ASP_PONG||
       p->flags&~(ASP_LINEAR|ASP_CLAMP|ASP_MONOTONIC|ASP_TS_VALID))goto finish;
    AspPacket expected=asp_packet(p->op,c->boot_uuid);
    if(p->op==ASP_ERROR){
        expected.status=p->status;expected.epoch=p->epoch;
        if(!p->status||(p->epoch&&p->epoch!=c->epoch)||rights->count||!asp_equal(p,&expected))goto finish;
        gg_wire_rights_close(rights);return asp_fault(c,(int)p->status);
    }
    if(p->status)goto finish;
    if(p->op==ASP_POOL){
        expected.epoch=p->epoch;expected.slot=ASP_TARGETS;expected.lease=1;asp_layout_copy(&expected,p);
        if(c->phase!=ASP_WAIT_POOL||!p->epoch||!asp_pool_layout(p)||rights->count!=ASP_TARGETS||!asp_equal(p,&expected))goto finish;
        struct stat st[ASP_TARGETS];
        for(unsigned int i=0;i<ASP_TARGETS;i++){
            if(fstat(rights->fd[i],&st[i])||st[i].st_size<0||(uint64_t)st[i].st_size!=p->allocation_bytes)goto finish;
            for(unsigned int j=0;j<i;j++)if(st[i].st_dev==st[j].st_dev&&st[i].st_ino==st[j].st_ino)goto finish;
        }
        c->epoch=p->epoch;c->metadata=*p;c->phase=ASP_HAVE_POOL;c->last_peer_ns=now_ns;
        for(unsigned int i=0;i<ASP_TARGETS;i++){
            c->pool_fd[i]=rights->fd[i];rights->fd[i]=-1;c->slots[i]=(AspSlot){.state=ASP_FREE,.lease=1};
        }
        ok=true;goto finish;
    }
    if(rights->count||!c->epoch||p->epoch!=c->epoch)goto finish;
    expected.epoch=c->epoch;
    if(p->op==ASP_READY){
        asp_layout_copy(&expected,&c->metadata);
        if(c->phase!=ASP_WAIT_READY||!asp_equal(p,&expected))goto finish;
        c->phase=ASP_ACTIVE;ok=true;
    }else if(p->op==ASP_ACCEPTED){
        if((c->phase!=ASP_ACTIVE&&c->phase!=ASP_CLOSING)||p->slot>=ASP_TARGETS||!p->cookie)goto finish;
        AspSlot*s=&c->slots[p->slot];
        expected.slot=p->slot;expected.lease=s->lease;expected.serial=s->serial;expected.cookie=p->cookie;
        if(s->state!=ASP_QUEUED||s->cookie||!asp_equal(p,&expected))goto finish;
        for(unsigned int i=0;i<ASP_TARGETS;i++)if(c->slots[i].cookie==p->cookie)goto finish;
        s->cookie=p->cookie;ok=true;
    }else if(p->op==ASP_FLIPPED){
        if((c->phase!=ASP_ACTIVE&&c->phase!=ASP_CLOSING)||p->slot>=ASP_TARGETS||c->retired>=0||!asp_event_valid(c,p))goto finish;
        AspSlot*s=&c->slots[p->slot];
        expected.slot=p->slot;expected.lease=s->lease;expected.serial=s->serial;asp_event_copy(&expected,p);
        if(s->state!=ASP_QUEUED||!s->cookie||p->cookie!=s->cookie||!asp_equal(p,&expected))goto finish;
        if(c->front>=0){
            if(c->slots[c->front].state!=ASP_FRONT)goto finish;
            c->retired=c->front;c->slots[c->front].state=ASP_RETIRED;c->replacing=*p;
        }
        s->state=ASP_FRONT;c->front=(int)p->slot;ok=true;
    }else if(p->op==ASP_RELEASE){
        if((c->phase!=ASP_ACTIVE&&c->phase!=ASP_CLOSING)||p->slot>=ASP_TARGETS||c->retired!=(int)p->slot||!asp_event_valid(c,p))goto finish;
        AspSlot*s=&c->slots[p->slot];if(s->lease==UINT64_MAX)goto finish;
        expected.slot=p->slot;expected.lease=s->lease+1;expected.serial=s->serial;asp_event_copy(&expected,&c->replacing);
        if(s->state!=ASP_RETIRED||!asp_equal(p,&expected))goto finish;
        s->lease=p->lease;s->state=ASP_FREE;s->cookie=s->gpu_done_ns=0;c->retired=-1;ok=true;
    }else if(p->op==ASP_REVOKED){
        if(c->phase==ASP_DONE||!asp_equal(p,&expected))goto finish;
        c->phase=ASP_CLOSING;ok=true;
    }else if(p->op==ASP_RESTORED){
        asp_event_copy(&expected,p);
        if(c->phase==ASP_DONE||!asp_event_valid(c,p)||!asp_equal(p,&expected))goto finish;
        c->restore_confirmed=true;c->phase=ASP_DONE;ok=true;
    }else if(p->op==ASP_PONG){
        expected.serial=p->serial;
        if(!c->pending_ping||p->serial!=c->pending_ping||!asp_equal(p,&expected))goto finish;
        c->pending_ping=0;ok=true;
    }
finish:
    gg_wire_rights_close(rights);
    if(!ok)return asp_fault(c,EPROTO);
    c->last_peer_ns=now_ns;return true;
}
/* 1 valid packet, 0 would block/normal EOF after RESTORED, -1 fault. */
static inline int asp_receive(AspClient*c,AspPacket*p,uint64_t now_ns){
    GgWireRights rights;int n=gg_wire_receive(c->fd,p,sizeof(*p),&rights);
    if(n<0){if(c->phase==ASP_DONE&&c->restore_confirmed)return 0;asp_fault(c,errno);return -1;}
    if(!n)return 0;
    return asp_apply(c,p,&rights,now_ns)?1:-1;
}
static inline bool asp_hello(AspClient*c){
    if(c->phase!=ASP_IDLE||c->fd<0)return false;
    AspPacket p=asp_packet(ASP_HELLO,c->boot_uuid);p.width=1080;p.height=2408;p.viewport_y=4;p.canvas_height=2400;p.fourcc=ASP_XR24;p.flags=ASP_LINEAR|ASP_CLAMP;
    if(!gg_wire_send(c->fd,&p,sizeof(p),NULL,0))return asp_fault(c,errno);
    c->phase=ASP_WAIT_POOL;return true;
}
static inline bool asp_ready(AspClient*c){
    if(c->phase!=ASP_HAVE_POOL)return false;
    AspPacket p=asp_packet(ASP_READY,c->boot_uuid);p.epoch=c->epoch;asp_layout_copy(&p,&c->metadata);
    if(!gg_wire_send(c->fd,&p,sizeof(p),NULL,0))return asp_fault(c,errno);
    c->phase=ASP_WAIT_READY;return true;
}
static inline bool asp_can_claim(const AspClient*c){
    if(c->phase!=ASP_ACTIVE)return false;
    unsigned int queued=0;bool free_slot=false;
    for(unsigned int i=0;i<ASP_TARGETS;i++){
        if(c->slots[i].state==ASP_RENDERING)return false;
        queued+=c->slots[i].state==ASP_QUEUED;free_slot|=c->slots[i].state==ASP_FREE;
    }
    return free_slot&&queued<2;
}
static inline bool asp_claim(AspClient*c,unsigned int*index,uint64_t*lease,uint64_t*serial){
    if(!asp_can_claim(c)){errno=EAGAIN;return false;}
    if(c->next_serial==UINT64_MAX)return asp_fault(c,EOVERFLOW);
    for(unsigned int n=0;n<ASP_TARGETS;n++){
        unsigned int i=(c->round_robin+n)%ASP_TARGETS;
        if(c->slots[i].state!=ASP_FREE)continue;
        AspSlot*s=&c->slots[i];s->state=ASP_RENDERING;s->serial=++c->next_serial;s->cookie=s->gpu_done_ns=0;
        c->round_robin=(i+1)%ASP_TARGETS;*index=i;*lease=s->lease;*serial=s->serial;return true;
    }
    return false;
}
static inline bool asp_submit(AspClient*c,unsigned int index,uint64_t lease,uint64_t serial,uint64_t gpu_done_ns){
    if(c->phase!=ASP_ACTIVE||index>=ASP_TARGETS||!gpu_done_ns)return false;
    AspSlot*s=&c->slots[index];if(s->state!=ASP_RENDERING||s->lease!=lease||s->serial!=serial)return asp_fault(c,EPROTO);
    AspPacket p=asp_packet(ASP_SUBMIT,c->boot_uuid);p.epoch=c->epoch;p.slot=index;p.lease=lease;p.serial=serial;p.observed_ns=gpu_done_ns;
    s->state=ASP_QUEUED;s->gpu_done_ns=gpu_done_ns;
    if(!gg_wire_send(c->fd,&p,sizeof(p),NULL,0))return asp_fault(c,errno);
    c->ever_submitted=true;return true;
}
static inline bool asp_quiesce(AspClient*c){
    if(c->phase==ASP_DONE)return c->restore_confirmed;
    if(!c->epoch||c->fd<0)return false;
    AspPacket p=asp_packet(ASP_QUIESCE,c->boot_uuid);p.epoch=c->epoch;c->phase=ASP_CLOSING;
    if(!gg_wire_send(c->fd,&p,sizeof(p),NULL,0))return asp_fault(c,errno);
    return true;
}
static inline bool asp_heartbeat(AspClient*c,uint64_t now_ns){
    if(c->phase!=ASP_ACTIVE)return true;
    if(now_ns>=c->last_peer_ns&&now_ns-c->last_peer_ns>=15000000000ull)return asp_fault(c,ETIMEDOUT);
    if(c->pending_ping||now_ns<c->last_ping_ns||now_ns-c->last_ping_ns<1000000000ull)return true;
    if(c->ping_serial==UINT64_MAX)return asp_fault(c,EOVERFLOW);
    AspPacket p=asp_packet(ASP_PING,c->boot_uuid);p.epoch=c->epoch;p.serial=++c->ping_serial;
    if(!gg_wire_send(c->fd,&p,sizeof(p),NULL,0))return asp_fault(c,errno);
    c->pending_ping=p.serial;c->last_ping_ns=now_ns;return true;
}
#endif
