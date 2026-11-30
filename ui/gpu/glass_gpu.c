/* The interface's GPU helper (2026-11-30; first a qualification prototype, 2026-11-29: see the history of this file).

   glass_gpu --probe                      what GPU there is, as JSON; exit 4 with «no GPU: ...» when there is none
   glass_gpu --check [/dev/dri/cardN]     what this GPU imports (shared frames, the panel's framebuffer); draws nothing there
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
    size_t slot=(size_t)gg_frame_slot(sh->w,sh->h);
    uint32_t*frame=(uint32_t*)((uint8_t*)sh+GG_SHARED_HEAD),*under=(uint32_t*)((uint8_t*)frame+slot),*outs[2]={(uint32_t*)((uint8_t*)under+slot),(uint32_t*)((uint8_t*)under+2u*slot)},*under2=(uint32_t*)((uint8_t*)under+3u*slot);
    GgReply hello;memset(&hello,0,sizeof(hello));hello.magic=GG_MAGIC;
    if(!gg_start_shared(&g,(int)sh->w,(int)sh->h,(int)gg_stride(sh->w),mem,GG_SHARED_HEAD,slot)){hello.status=-1;snprintf(hello.note,sizeof(hello.note),"%.90s",g.error);(void)send(sock,&hello,sizeof(hello),MSG_NOSIGNAL);return 4;}
    GgScan scan;bool shown=card>=0&&gg_scan_open(&g,&scan,card);
    snprintf(hello.note,sizeof(hello.note),"%.52s%s%s",g.renderer,g.shared?"; shared":"; uploads",card<0?"":(shown?"; panel":"; no panel"));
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
        if(m.flags&GG_UPLOAD_UNDER)g.under_cur=m.flags&GG_UNDER_SECOND?1:0;
        if(m.flags&(GG_UPLOAD_FRAME|GG_UPLOAD_UNDER))gg_upload(&g,m.flags&GG_UPLOAD_FRAME?frame:NULL,m.flags&GG_UPLOAD_UNDER?(g.under_cur?under2:under):NULL);
        if(m.flags&GG_NEW_PANES)gg_panes(&g,sh->panes,(int)(sh->pane_count>GG_PANES?GG_PANES:sh->pane_count));
        uint64_t t1=now_us();
        g.out=m.flags&GG_OUT_SECOND?1:0;
        gg_draw(&g,&sh->look,m.azimuth,m.height,m.power);
        gg_glFinish();uint64_t tf=now_us();
        if(m.flags&GG_OUT)gg_out(&g,outs[g.out]);
        uint64_t t2=now_us();
        {static unsigned int n,fin,syn;n++;fin+=(unsigned int)(tf-t1);syn+=(unsigned int)(t2-tf);
         if(n==120){fprintf(stderr,"glass_gpu: 120 frames: draw to finish %u us, hand-over %u us (means), skip=%d\n",fin/n,syn/n,gg_skip);n=fin=syn=0;
             FILE*f=fopen("/run/a22x-recovery/glass-skip","r");gg_skip=0;if(f){if(fscanf(f,"%d",&gg_skip)!=1)gg_skip=0;fclose(f);}}}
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
/* What this GPU takes: a udmabuf of a memfd as a texture at a few row strides, and the panel's framebuffer as a target.
   Nothing is drawn on the panel. */
static int check(const char*card_path){
    static Gg g;if(!gg_start(&g,64,64)){fprintf(stderr,"no GPU: %s\n",g.error);return 4;}
    int w=1080,h=2400;
    for(int pitch_px=1080;pitch_px<=1152;pitch_px+=8){
        if(pitch_px!=1080&&pitch_px!=1088&&pitch_px!=1152)continue;
        for(int f=0;f<2;f++){
            uint32_t fourcc=f?0x34325258u:0x34325241u;size_t size=(((size_t)pitch_px*4u*(size_t)h)+65535u)&~(size_t)65535u;
            int mem=memfd_create("gg-check",MFD_ALLOW_SEALING);if(mem<0||ftruncate(mem,(off_t)size)<0){printf("memfd: %s\n",strerror(errno));return 3;}
            fcntl(mem,F_ADD_SEALS,F_SEAL_SHRINK);
            int ud=open("/dev/udmabuf",O_RDWR|O_CLOEXEC);struct udmabuf_create c;memset(&c,0,sizeof(c));c.memfd=(uint32_t)mem;c.flags=UDMABUF_FLAGS_CLOEXEC;c.size=size;
            int buf=ud<0?-1:ioctl(ud,UDMABUF_CREATE,&c);
            if(buf<0){printf("{\"pitch_px\":%d,\"fourcc\":\"%.4s\",\"udmabuf\":\"%s\"}\n",pitch_px,(const char*)&fourcc,strerror(errno));if(ud>=0)close(ud);close(mem);continue;}
            intptr_t at[]={GG_EGL_WIDTH,w,GG_EGL_HEIGHT,h,GG_EGL_LINUX_DRM_FOURCC_EXT,(intptr_t)fourcc,GG_EGL_DMA_BUF_PLANE0_FD_EXT,buf,
                GG_EGL_DMA_BUF_PLANE0_OFFSET_EXT,0,GG_EGL_DMA_BUF_PLANE0_PITCH_EXT,(intptr_t)pitch_px*4,GG_EGL_NONE};
            GgEGLImage im=gg_eglCreateImage(g.display,NULL,GG_EGL_LINUX_DMA_BUF_EXT,NULL,at);unsigned int err=im?0u:(unsigned int)gg_eglGetError();
            bool tex_ok=false;
            if(im){GgGLuint tx;gg_glGenTextures(1,&tx);gg_glBindTexture(GG_GL_TEXTURE_2D,tx);gg_glEGLImageTargetTexture2DOES(GG_GL_TEXTURE_2D,im);tex_ok=!gg_glGetError();gg_eglDestroyImage(g.display,im);}
            printf("{\"pitch_px\":%d,\"fourcc\":\"%.4s\",\"image\":%s,\"egl_error\":\"0x%x\",\"texture\":%s}\n",pitch_px,(const char*)&fourcc,im?"true":"false",err,tex_ok?"true":"false");
            close(buf);close(ud);close(mem);
        }
    }
    if(card_path){int card=open(card_path,O_RDWR|O_CLOEXEC);GgScan s;
        if(card<0)printf("{\"panel\":\"%s\"}\n",strerror(errno));
        else{bool ok=gg_scan_open(&g,&s,card);printf("{\"panel\":%s,\"size\":\"%dx%d\",\"note\":\"%s\"}\n",ok?"true":"false",s.w,s.h,ok?"":g.error);}}
    gg_stop(&g);return 0;
}
int main(int argc,char**argv){
    if(argc==2&&!strcmp(argv[1],"--probe"))return probe();
    if(argc>=2&&!strcmp(argv[1],"--check"))return check(argc>2?argv[2]:NULL);
    if(argc>=4&&!strcmp(argv[1],"--serve"))return serve(atoi(argv[2]),atoi(argv[3]),argc>4?atoi(argv[4]):-1);
    fprintf(stderr,"glass_gpu --probe | --check [CARD_PATH] | --serve SOCKET MEMORY [CARD]\n");return 2;
}
