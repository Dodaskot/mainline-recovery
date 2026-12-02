/* SPDX-License-Identifier: MIT
 * Real SOCK_SEQPACKET/SCM_RIGHTS plus a fake scanout owner retaining generation
 * patterns. No phone, DRM ioctl or display mutation. */
#define _GNU_SOURCE
#include <assert.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include "glass_scanout_ui.h"
static unsigned int checks,bad_pools,bad_events;
static const uint8_t boot[16]={0x01,0x23,0x45,0x67,0x89,0xab,0xcd,0xef,0x10,0x32,0x54,0x76,0x98,0xba,0xdc,0xfe};
static const uint64_t allocation=10481664;
static void require(bool yes,const char*why){
    if(!yes){fprintf(stderr,"SCANOUT-FAIL %s\n",why);exit(41);}checks++;
}
static unsigned int fd_count(void){
    DIR*d=opendir("/proc/self/fd");assert(d);unsigned int n=0;struct dirent*e;
    while((e=readdir(d)))if(e->d_name[0]!='.')n++;
    closedir(d);return n;
}
typedef struct{AspClient c;int server,fd[ASP_TARGETS];uint32_t*memory[ASP_TARGETS];AspPacket pool;}Fixture;
static AspPacket get_request(Fixture*f){
    AspPacket p;GgWireRights r;require(gg_wire_receive(f->server,&p,sizeof(p),&r)==1,"request packet");
    require(r.count==0,"UI sends no display rights");gg_wire_rights_close(&r);return p;
}
static void send_packet(Fixture*f,const AspPacket*p){
    require(gg_wire_send(f->server,p,sizeof(*p),NULL,0),"server packet send");
}
static void deliver(Fixture*f,const AspPacket*p){
    send_packet(f,p);AspPacket got;require(asp_receive(&f->c,&got,2000000000ull)==1,"event accepted");
}
static void fixture_open(Fixture*f,bool ready){
    memset(f,0,sizeof(*f));asp_init(&f->c,boot);f->server=-1;
    for(unsigned int i=0;i<ASP_TARGETS;i++)f->fd[i]=-1;
    int pair[2];require(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0,pair),"socketpair");
    f->c.fd=pair[0];f->server=pair[1];require(asp_hello(&f->c),"HELLO send");
    AspPacket p=get_request(f);require(p.op==ASP_HELLO&&p.epoch==0&&p.width==1080&&p.height==2408&&p.viewport_y==4&&p.canvas_height==2400,"HELLO canvas");
    f->pool=asp_packet(ASP_POOL,boot);f->pool.epoch=0x123456789abcdef0ull;f->pool.slot=3;f->pool.lease=1;
    f->pool.allocation_bytes=allocation;f->pool.width=1080;f->pool.height=2408;f->pool.pitch=4352;
    f->pool.fourcc=ASP_XR24;f->pool.crtc_id=42;f->pool.flags=ASP_LINEAR|ASP_CLAMP|ASP_MONOTONIC;
    f->pool.viewport_y=4;f->pool.canvas_height=2400;
    for(unsigned int i=0;i<ASP_TARGETS;i++){
        f->fd[i]=memfd_create("fake-display-owned-target",MFD_CLOEXEC);require(f->fd[i]>=0&&!ftruncate(f->fd[i],(off_t)allocation),"target allocation");
        f->memory[i]=mmap(NULL,(size_t)allocation,PROT_READ|PROT_WRITE,MAP_SHARED,f->fd[i],0);require(f->memory[i]!=MAP_FAILED,"target mapping");
    }
    if(!ready)return;
    require(gg_wire_send(f->server,&f->pool,sizeof(f->pool),f->fd,ASP_TARGETS),"POOL rights send");
    AspPacket got;require(asp_receive(&f->c,&got,1000000000ull)==1&&f->c.phase==ASP_HAVE_POOL,"POOL admission");
    for(unsigned int i=0;i<ASP_TARGETS;i++)require(f->c.pool_fd[i]>=0&&(fcntl(f->c.pool_fd[i],F_GETFD)&FD_CLOEXEC),"pool CLOEXEC");
    require(asp_ready(&f->c),"READY send");p=get_request(f);
    AspPacket expected=asp_packet(ASP_READY,boot);expected.epoch=f->pool.epoch;asp_layout_copy(&expected,&f->pool);
    require(asp_equal(&p,&expected),"READY exact metadata/no lease");
    deliver(f,&expected);require(f->c.phase==ASP_ACTIVE&&!asp_copy_allowed(&f->c),"ACTIVE excludes CPU visibility claim");
}
static void fixture_close(Fixture*f){
    asp_destroy(&f->c);if(f->server>=0)close(f->server);
    for(unsigned int i=0;i<ASP_TARGETS;i++){if(f->memory[i]&&f->memory[i]!=MAP_FAILED)munmap(f->memory[i],(size_t)allocation);if(f->fd[i]>=0)close(f->fd[i]);}
}
static bool raw_rights_send(int sock,const void*data,size_t size,const int*fds,unsigned int count){
    unsigned char control[CMSG_SPACE(sizeof(int)*40)]={0};
    struct iovec io={(void*)data,size};struct msghdr m={.msg_iov=&io,.msg_iovlen=1};
    if(count){m.msg_control=control;m.msg_controllen=CMSG_SPACE(sizeof(int)*count);struct cmsghdr*c=CMSG_FIRSTHDR(&m);
        c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof(int)*count);memcpy(CMSG_DATA(c),fds,sizeof(int)*count);}
    return sendmsg(sock,&m,MSG_NOSIGNAL)==(ssize_t)size;
}
static void malformed_pools(void){
    for(int kind=0;kind<25;kind++){
        unsigned int original=fd_count();Fixture f;fixture_open(&f,false);
        AspPacket p=f.pool;unsigned char bytes[sizeof(p)+1];int rights[40];for(int i=0;i<40;i++)rights[i]=f.fd[i%3];unsigned int n=3;size_t size=sizeof(p);
        switch(kind){
        case 0:size--;break;case 1:size++;break;case 2:p.boot_uuid[0]^=1;break;case 3:p.flags|=32;break;
        case 4:p.epoch=0;break;case 5:p.slot=2;break;case 6:p.lease=2;break;case 7:p.width=1088;break;
        case 8:p.height=2400;break;case 9:p.viewport_y=0;break;case 10:p.canvas_height=2408;break;
        case 11:p.pitch=4320;break;case 12:p.pitch=4288;break;case 13:p.allocation_bytes=0;break;
        case 14:p.allocation_bytes=32u*1024u*1024u;break;case 15:p.allocation_bytes+=4096;break;
        case 16:n=0;break;case 17:n=2;break;case 18:n=4;break;case 19:rights[1]=rights[0];break;
        case 20:p.op=ASP_READY;break;case 21:n=33;break;case 22:p.status=EINVAL;break;case 23:p.serial=1;break;
        case 24:{int yes=1;require(!setsockopt(f.c.fd,SOL_SOCKET,SO_PASSCRED,&yes,sizeof(yes)),"credential negative setup");break;}
        }
        memcpy(bytes,&p,sizeof(p));bytes[sizeof(p)]=0;
        unsigned int before=fd_count();require(raw_rights_send(f.server,bytes,size,rights,n),"malformed send");
        AspPacket got;require(asp_receive(&f.c,&got,2000000000ull)==-1&&f.c.phase==ASP_FAULT,"malformed pool rejected");
        require(fd_count()==before,"all rejected/truncated rights closed");
        for(unsigned int i=0;i<ASP_TARGETS;i++)require(f.c.pool_fd[i]==-1,"no partial pool adoption");
        fixture_close(&f);require(fd_count()==original,"malformed fixture has no fd leak");bad_pools++;
    }
}
static unsigned int render_pattern(Fixture*f,uint32_t value,uint64_t*lease,uint64_t*serial){
    unsigned int slot=99;require(asp_claim(&f->c,&slot,lease,serial),"FREE render claim");
    for(unsigned int i=0;i<64;i++)f->memory[slot][i]=value;
    return slot;
}
static void retained_pattern(Fixture*f,unsigned int slot,uint32_t value){
    for(unsigned int i=0;i<64;i++)if(f->memory[slot][i]!=value){
        fprintf(stderr,"SCANOUT-FAIL pinned generation overwritten before matching flip/release slot=%u index=%u expected=%u actual=%u\n",slot,i,value,f->memory[slot][i]);exit(43);
    }
    checks++;
}
static AspPacket accepted(Fixture*f,unsigned int slot,uint64_t cookie){
    AspPacket p=asp_packet(ASP_ACCEPTED,boot);p.epoch=f->c.epoch;p.slot=slot;p.lease=f->c.slots[slot].lease;p.serial=f->c.slots[slot].serial;p.cookie=cookie;return p;
}
static AspPacket flipped(Fixture*f,unsigned int slot,uint64_t cookie,uint64_t sequence){
    AspPacket p=accepted(f,slot,cookie);p.op=ASP_FLIPPED;p.sequence=sequence;p.kernel_ns=2000000000ull+sequence*10000000ull;p.observed_ns=p.kernel_ns+1000000;
    p.crtc_id=42;p.flags=ASP_MONOTONIC|ASP_TS_VALID;return p;
}
static void submit(Fixture*f,unsigned int slot,uint64_t lease,uint64_t serial,uint64_t cookie){
    require(asp_submit(&f->c,slot,lease,serial,1999999999ull),"completed helper submit");
    AspPacket p=get_request(f);require(p.op==ASP_SUBMIT&&p.slot==slot&&p.lease==lease&&p.serial==serial&&p.observed_ns==1999999999ull,"frozen GPU metadata");
    p=accepted(f,slot,cookie);deliver(f,&p);
}
static void bad_event(Fixture*f,AspPacket p){
    AspClient trial=f->c;GgWireRights rights;gg_wire_rights_init(&rights);
    require(!asp_apply(&trial,&p,&rights,2000000000ull)&&trial.phase==ASP_FAULT&&!asp_copy_allowed(&trial),"bad event quarantined/no CPU permission");bad_events++;
}
static void ownership(void){
    unsigned int original=fd_count();Fixture f;fixture_open(&f,true);
    uint64_t l0,s0,l1,s1,l2,s2,l3,s3;
    unsigned int i0=render_pattern(&f,101,&l0,&s0);submit(&f,i0,l0,s0,1001);
    /* Scheduling order must never mask a bad ownership decision. Prefer the
       pinned index again; the ledger must force the renderer onto another one. */
    f.c.round_robin=i0;unsigned int i1=render_pattern(&f,202,&l1,&s1);
    retained_pattern(&f,i0,101);require(i1!=i0,"ACCEPTED did not free a target");
    require(!asp_can_claim(&f.c),"one helper render in flight");submit(&f,i1,l1,s1,1002);
    require(!asp_can_claim(&f.c),"one pending plus one READY bounds the queue despite a third FREE slot");
    AspPacket p=flipped(&f,i0,1001,20);deliver(&f,&p);retained_pattern(&f,i0,101);
    require(f.c.front==(int)i0&&f.c.slots[i0].state==ASP_FRONT,"first actual flip owns FRONT");
    unsigned int i2=render_pattern(&f,303,&l2,&s2);retained_pattern(&f,i0,101);submit(&f,i2,l2,s2,1003);
    require(!asp_can_claim(&f.c),"no overwrite with FRONT plus two accepted frames");
    p=flipped(&f,i1,1002,21);
    for(int kind=0;kind<9;kind++){
        AspPacket bad=p;
        switch(kind){case 0:bad.epoch++;break;case 1:bad.lease++;break;case 2:bad.serial++;break;case 3:bad.cookie++;break;
        case 4:bad.slot=i0;break;case 5:bad.crtc_id++;break;case 6:bad.width=1080;break;case 7:bad.flags^=ASP_MONOTONIC;break;case 8:bad.flags^=ASP_TS_VALID;break;}
        bad_event(&f,bad);
    }
    deliver(&f,&p);require(f.c.slots[i0].state==ASP_RETIRED&&!asp_can_claim(&f.c),"retired front waits for explicit matching RELEASE");
    AspPacket release=p;release.op=ASP_RELEASE;release.slot=i0;release.lease=l0+1;release.serial=s0;
    for(int kind=0;kind<5;kind++){
        AspPacket bad=release;switch(kind){case 0:bad.lease--;break;case 1:bad.serial++;break;case 2:bad.cookie++;break;case 3:bad.observed_ns++;break;case 4:bad.slot=i2;break;}bad_event(&f,bad);
    }
    deliver(&f,&release);bad_event(&f,release);
    require(f.c.slots[i0].state==ASP_FREE&&f.c.slots[i0].lease==2,"only replacing flip RELEASE advances lease");
    f.c.round_robin=i0;unsigned int i3=render_pattern(&f,404,&l3,&s3);
    require(i3==i0&&l3==2&&s3>s2,"reuse after valid token only");retained_pattern(&f,i1,202);
    /* GPU work is already complete in this fake renderer. Do not submit it
       after quiesce; queued events may still precede the restore receipt. */
    require(asp_quiesce(&f.c),"QUIESCE send");p=get_request(&f);require(p.op==ASP_QUIESCE&&!asp_can_claim(&f.c),"quiesce prevents new writes");
    p=flipped(&f,i2,1003,22);deliver(&f,&p);
    release=p;release.op=ASP_RELEASE;release.slot=i1;release.lease=l1+1;release.serial=s1;deliver(&f,&release);
    require(f.c.phase==ASP_CLOSING&&!asp_can_claim(&f.c)&&!asp_copy_allowed(&f.c),"late releases do not reopen a closing epoch");
    AspPacket restored=asp_packet(ASP_RESTORED,boot);restored.epoch=f.c.epoch;restored.cookie=2001;restored.kernel_ns=2300000000ull;
    restored.observed_ns=2301000000ull;restored.sequence=23;restored.crtc_id=42;restored.flags=ASP_MONOTONIC|ASP_TS_VALID;
    send_packet(&f,&restored);close(f.server);f.server=-1;
    AspPacket got;require(asp_receive(&f.c,&got,2301000000ull)==1&&asp_copy_allowed(&f.c),"RESTORED before HUP authorizes fallback");
    require(asp_receive(&f.c,&got,2301000001ull)==0&&asp_copy_allowed(&f.c),"following EOF does not erase restore proof");
    asp_close(&f.c);for(unsigned int i=0;i<ASP_TARGETS;i++)require(f.c.pool_fd[i]==-1,"confirmed close releases UI references");
    fixture_close(&f);require(fd_count()==original,"ownership lifecycle fd balance");
}
static void failure_liveness(void){
    unsigned int original=fd_count();Fixture f;fixture_open(&f,true);
    close(f.server);f.server=-1;AspPacket got;
    require(asp_receive(&f.c,&got,2000000001ull)==-1&&!asp_copy_allowed(&f.c),"EOF is not restore");
    asp_close(&f.c);for(unsigned int i=0;i<ASP_TARGETS;i++)require(f.c.pool_fd[i]>=0&&fcntl(f.c.pool_fd[i],F_GETFD)>=0,"unconfirmed pool retained as bounded quarantine");
    fixture_close(&f);require(fd_count()==original,"process teardown closes quarantine refs");
    fixture_open(&f,true);
    require(asp_heartbeat(&f.c,3000000000ull),"static frame ping");AspPacket p=get_request(&f);
    require(p.op==ASP_PING&&p.serial>0&&p.epoch==f.c.epoch,"PING scope");
    require(asp_heartbeat(&f.c,4000000000ull),"no duplicate unanswered ping");
    GgWireRights rights;require(gg_wire_receive(f.server,&p,sizeof(p),&rights)==0,"single pending heartbeat");
    p=asp_packet(ASP_PONG,boot);p.epoch=f.c.epoch;p.serial=f.c.pending_ping;deliver(&f,&p);
    require(!f.c.pending_ping,"PONG matched");
    require(!asp_heartbeat(&f.c,18000000001ull)&&f.c.phase==ASP_FAULT&&!asp_copy_allowed(&f.c),"timeout grants neither leases nor visibility");
    fixture_close(&f);require(fd_count()==original,"liveness lifecycle fd balance");
}
static void abi(const char*path){
    FILE*f=fopen(path,"rb");assert(f);unsigned char expected[128];require(fread(expected,1,sizeof(expected),f)==128&&fgetc(f)==EOF,"Python ASP1 fixture length");fclose(f);
    AspPacket p=asp_packet(ASP_POOL,boot);p.status=0x10203040;p.slot=3;
    uint64_t values[]={0x0102030405060708ull,0x1112131415161718ull,0x2122232425262728ull,0x3132333435363738ull,
      0x4142434445464748ull,0x5152535455565758ull,0x6162636465666768ull,0x7172737475767778ull};
    p.epoch=values[0];p.lease=values[1];p.serial=values[2];p.cookie=values[3];p.kernel_ns=values[4];p.observed_ns=values[5];p.sequence=values[6];p.allocation_bytes=values[7];
    p.width=1080;p.height=2408;p.pitch=4352;p.fourcc=ASP_XR24;p.crtc_id=42;p.flags=7;p.viewport_y=4;p.canvas_height=2400;
    require(!memcmp(&p,expected,128),"C ASP1 bytes equal Python <4I8Q8I16s>");
}
int main(int argc,char**argv){
    require(argc==2,"ABI fixture argument");abi(argv[1]);malformed_pools();ownership();failure_liveness();
    printf("{\"passed\":true,\"checks\":%u,\"malformed_pool_cases\":%u,\"invalid_event_cases\":%u,\"real_scm_rights\":true,\"phone_io\":false}\n",checks,bad_pools,bad_events);
    return 0;
}
