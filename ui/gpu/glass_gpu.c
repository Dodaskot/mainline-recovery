/* The interface's GPU helper (2026-11-30; first a qualification prototype, 2026-11-29: see the history of this file).

   glass_gpu --probe                      what GPU there is, as JSON; exit 4 with «no GPU: ...» when there is none
   glass_gpu --serve SOCKET MEMORY [CARD] the interface's renderer: SOCKET a SOCK_SEQPACKET descriptor, MEMORY the shared
                                          memory (glass_gpu_proto.h), CARD the panel's DRM card (to show frames on it)

   The renderer itself is glass_gpu.h; this program is the process around it, apart from the interface so that the GPU's
   libraries (their own libc, their own faults) are never in the interface's address space. */
#define _GNU_SOURCE
#include <errno.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "glass_gpu.h"
#include "glass_gpu_present.h"

static uint64_t now_us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000000u+(uint64_t)t.tv_nsec/1000u;}
static int probe(void){
    static Gg g;uint64_t t0=now_us();
    if(!gg_start(&g,64,64)){fprintf(stderr,"no GPU: %s\n",g.error);return 4;}
    printf("{\"renderer\":\"%s\",\"version\":\"%s\",\"dmabuf_import\":%s,\"start_ms\":%.1f}\n",g.renderer,g.version,g.dmabuf?"true":"false",(double)(now_us()-t0)/1e3);
    gg_stop(&g);return 0;
}
static int serve(int sock,int mem,int card){
    static Gg g;struct stat st;
    if(fstat(mem,&st)<0||st.st_size<(off_t)GG_SHARED_HEAD){fprintf(stderr,"glass_gpu: bad shared memory\n");return 2;}
    GgShared*sh=mmap(NULL,(size_t)st.st_size,PROT_READ|PROT_WRITE,MAP_SHARED,mem,0);
    if(sh==MAP_FAILED||sh->magic!=GG_MAGIC||!sh->w||!sh->h||sh->w>8192u||sh->h>8192u||gg_shared_size(sh->w,sh->h)>(uint64_t)st.st_size){fprintf(stderr,"glass_gpu: shared memory is not the interface's\n");return 2;}
    size_t frame_bytes=(size_t)sh->w*sh->h*4u;
    uint32_t*frame=(uint32_t*)((uint8_t*)sh+GG_SHARED_HEAD),*under=(uint32_t*)((uint8_t*)frame+frame_bytes),*out=(uint32_t*)((uint8_t*)under+frame_bytes);
    GgReply hello;memset(&hello,0,sizeof(hello));hello.magic=GG_MAGIC;
    if(!gg_start(&g,(int)sh->w,(int)sh->h)){hello.status=-1;snprintf(hello.note,sizeof(hello.note),"%.90s",g.error);(void)send(sock,&hello,sizeof(hello),MSG_NOSIGNAL);return 4;}
    GgScan scan;bool shown=card>=0&&gg_scan_open(&g,&scan,card);
    snprintf(hello.note,sizeof(hello.note),"%.60s%s",g.renderer,card<0?"":(shown?"; panel":"; no panel"));
    if(card>=0&&!shown)fprintf(stderr,"glass_gpu: frames cannot be shown on the panel: %s\n",g.error);
    if(send(sock,&hello,sizeof(hello),MSG_NOSIGNAL)!=(ssize_t)sizeof(hello))return 3;
    for(;;){
        GgMsg m;ssize_t n=recv(sock,&m,sizeof(m),0);
        if(n==0)break;
        if(n<0){if(errno==EINTR)continue;break;}
        if(n!=(ssize_t)sizeof(m)||m.magic!=GG_MAGIC)break;
        if(m.flags&GG_QUIT)break;
        GgReply r;memset(&r,0,sizeof(r));r.magic=GG_MAGIC;r.serial=m.serial;
        uint64_t t0=now_us();
        if(m.flags&(GG_UPLOAD_FRAME|GG_UPLOAD_UNDER))gg_upload(&g,m.flags&GG_UPLOAD_FRAME?frame:NULL,m.flags&GG_UPLOAD_UNDER?under:NULL);
        if(m.flags&GG_NEW_PANES)gg_panes(&g,sh->panes,(int)(sh->pane_count>GG_PANES?GG_PANES:sh->pane_count));
        uint64_t t1=now_us();
        gg_draw(&g,&sh->look,m.azimuth,m.height,m.power);
        if(m.flags&GG_READ)gg_read(&g,out);
        else if(!(m.flags&GG_PRESENT)||!shown)gg_glFinish();
        uint64_t t2=now_us();
        if((m.flags&GG_PRESENT)&&shown){
            if(!gg_scan_show(&g,&scan)){r.status=-2;snprintf(r.note,sizeof(r.note),"%.90s",g.error);}
            struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);r.presented_ns=(uint64_t)ts.tv_sec*1000000000u+(uint64_t)ts.tv_nsec;
        }else if(m.flags&GG_PRESENT){r.status=-3;snprintf(r.note,sizeof(r.note),"no panel");}
        uint64_t t3=now_us();
        r.upload_us=(uint32_t)(t1-t0);r.draw_us=(uint32_t)(t2-t1);r.present_us=(uint32_t)(t3-t2);
        if(send(sock,&r,sizeof(r),MSG_NOSIGNAL)!=(ssize_t)sizeof(r))break;
    }
    gg_stop(&g);return 0;
}
int main(int argc,char**argv){
    if(argc==2&&!strcmp(argv[1],"--probe"))return probe();
    if(argc>=4&&!strcmp(argv[1],"--serve"))return serve(atoi(argv[2]),atoi(argv[3]),argc>4?atoi(argv[4]):-1);
    fprintf(stderr,"glass_gpu --probe | --serve SOCKET MEMORY [CARD]\n");return 2;
}
