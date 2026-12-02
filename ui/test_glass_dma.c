/* SPDX-License-Identifier: MIT
 * Real Unix SCM_RIGHTS ownership/truncation tests and injected DMA ioctl lifecycle failures. */
#define _GNU_SOURCE
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/dma-buf.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>
static int dma_ioctl(int fd,unsigned long request,void*arg);
#define GG_CPU_IOCTL(fd,request,arg) dma_ioctl((fd),(request),(arg))
#include "glass_dma_ui.h"
static unsigned checks,calls,retries;
static bool fail;
static struct {int fd;uint64_t flags;}operations[64];
#define CHECK(x) do{assert(x);checks++;}while(0)
static int dma_ioctl(int fd,unsigned long request,void*arg){
    assert(request==DMA_BUF_IOCTL_SYNC&&calls<64);operations[calls].fd=fd;operations[calls++].flags=((struct dma_buf_sync*)arg)->flags;
    if(retries){errno=retries--==2?EINTR:EAGAIN;return -1;}if(fail){errno=ENOTTY;return -1;}return 0;
}
static unsigned fd_count(void){
    DIR*d=opendir("/proc/self/fd");assert(d);unsigned n=0;struct dirent*e;while((e=readdir(d)))if(e->d_name[0]!='.')n++;closedir(d);return n;
}
static void leases(void){
    GgCpuAccess a;gg_cpu_init(&a);calls=0;
    CHECK(gg_cpu_begin(&a,0,true)&&gg_cpu_end(&a,0)&&calls==0);gg_cpu_close(&a);
    a.count=GG_SLOTS;for(unsigned i=0;i<GG_SLOTS;i++){a.fd[i]=memfd_create("dma-test",MFD_CLOEXEC);assert(a.fd[i]>=0);}
    CHECK(gg_cpu_begin(&a,1,true));CHECK(operations[0].flags==(DMA_BUF_SYNC_START|DMA_BUF_SYNC_WRITE));
    CHECK(gg_cpu_begin(&a,1,true)&&calls==1);CHECK(!gg_cpu_begin(&a,1,false)&&errno==EBUSY&&calls==1);
    CHECK(gg_cpu_end(&a,1));CHECK(operations[1].flags==(DMA_BUF_SYNC_END|DMA_BUF_SYNC_WRITE));CHECK(!a.access[1]);
    retries=2;CHECK(gg_cpu_begin(&a,2,false));CHECK(calls==5&&retries==0);CHECK(a.access[2]==DMA_BUF_SYNC_READ);
    CHECK(gg_cpu_begin(&a,0,true));CHECK(gg_cpu_end(&a,0));CHECK(a.access[2]==DMA_BUF_SYNC_READ);
    CHECK(gg_cpu_end(&a,2));CHECK(operations[calls-1].flags==(DMA_BUF_SYNC_END|DMA_BUF_SYNC_READ));
    CHECK(gg_cpu_begin(&a,4,true));CHECK(gg_cpu_begin(&a,3,false));
    int fds[GG_SLOTS];for(unsigned i=0;i<GG_SLOTS;i++)fds[i]=a.fd[i];unsigned before=calls;gg_cpu_close(&a);
    CHECK(calls==before+2&&!a.count);for(unsigned i=0;i<GG_SLOTS;i++)CHECK(fcntl(fds[i],F_GETFD)==-1&&errno==EBADF);
    a.count=1;a.fd[0]=memfd_create("dma-failure",MFD_CLOEXEC);fail=true;
    CHECK(!gg_cpu_begin(&a,0,true)&&!a.access[0]);fail=false;CHECK(gg_cpu_begin(&a,0,true));fail=true;
    CHECK(!gg_cpu_end(&a,0)&&a.access[0]==DMA_BUF_SYNC_WRITE);int owned=a.fd[0];gg_cpu_close(&a);
    CHECK(!a.count&&fcntl(owned,F_GETFD)==-1&&errno==EBADF);fail=false;
}
static void transport_case(uint32_t magic,int status,uint32_t serial,unsigned advertised,unsigned nfds,bool initial,bool oversize,bool expected){
    int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));int sent[GG_SLOTS+1];assert(nfds<=GG_SLOTS+1);
    for(unsigned i=0;i<nfds;i++){sent[i]=memfd_create("scm-rights-test",MFD_CLOEXEC);assert(sent[i]>=0);}
    union{GgReply reply;unsigned char bytes[sizeof(GgReply)+1];}payload={0};GgReply*r=&payload.reply;r->magic=magic;r->status=status;r->serial=serial;r->shared_fd_count=advertised;memset(r->note,'x',sizeof(r->note));
    struct iovec iov={payload.bytes,sizeof(GgReply)+(oversize?1u:0u)};union{struct cmsghdr align;unsigned char bytes[CMSG_SPACE(sizeof(sent))];}control={0};
    struct msghdr msg={.msg_iov=&iov,.msg_iovlen=1};if(nfds){msg.msg_control=control.bytes;msg.msg_controllen=CMSG_SPACE(nfds*sizeof(int));struct cmsghdr*c=CMSG_FIRSTHDR(&msg);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(nfds*sizeof(int));memcpy(CMSG_DATA(c),sent,nfds*sizeof(int));}
    CHECK(sendmsg(pair[1],&msg,MSG_NOSIGNAL)==(ssize_t)iov.iov_len);unsigned before=fd_count();GgCpuAccess a;gg_cpu_init(&a);GgReply got;
    CHECK(gg_cpu_reply(pair[0],&got,20,initial?&a:NULL)==expected);CHECK(!got.note[sizeof(got.note)-1]);
    if(expected&&initial){CHECK(a.count==nfds);CHECK(fd_count()==before+nfds);for(unsigned i=0;i<a.count;i++)CHECK((fcntl(a.fd[i],F_GETFD)&FD_CLOEXEC)!=0);}
    else CHECK(fd_count()==before);
    gg_cpu_close(&a);CHECK(fd_count()==before);for(unsigned i=0;i<nfds;i++)close(sent[i]);close(pair[0]);close(pair[1]);
}
int main(void){
    unsigned baseline=fd_count();leases();CHECK(fd_count()==baseline);
    transport_case(GG_MAGIC,0,0,GG_SLOTS,GG_SLOTS,true,false,true);
    transport_case(GG_MAGIC,0,0,0,0,true,false,true);
    transport_case(GG_MAGIC,0,0,GG_SLOTS,0,true,false,false);
    transport_case(GG_MAGIC,0,0,0,GG_SLOTS,true,false,false);
    transport_case(GG_MAGIC,0,0,GG_SLOTS+1,GG_SLOTS+1,true,false,false);
    transport_case(GG_MAGIC^1u,0,0,GG_SLOTS,GG_SLOTS,true,false,false);
    transport_case(GG_MAGIC,-3,0,GG_SLOTS,GG_SLOTS,true,false,false);
    transport_case(GG_MAGIC,0,1,GG_SLOTS,GG_SLOTS,true,false,false);
    transport_case(GG_MAGIC,0,0,GG_SLOTS,GG_SLOTS,true,true,false);
    transport_case(GG_MAGIC,0,71,0,0,false,false,true);
    transport_case(GG_MAGIC,-3,71,0,0,false,false,true); /* valid transport: the client handles the reported render error */
    transport_case(GG_MAGIC,0,71,GG_SLOTS,GG_SLOTS,false,false,false);
    transport_case(GG_MAGIC,0,71,0,1,false,false,false);
    CHECK(fd_count()==baseline);printf("{\"ok\":true,\"checks\":%u,\"fd_leaks\":0,\"dma_transient_and_permanent_failures\":true,\"SCM_RIGHTS_CLOEXEC_and_rejection\":true}\n",checks);return 0;
}
