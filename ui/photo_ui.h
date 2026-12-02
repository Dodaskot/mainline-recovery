/* SPDX-License-Identifier: MIT — pictures: the viewer of Files and the player's Photos (2026-11-28, the owner:
 * «add viewing of photos in the player and in Files, of different formats»).
 *
 * A picture is never decoded in the interface, which runs as root: a child of its own reads the file, gives up
 * the network, every group and root (it becomes nobody, and may gain nothing back), may use 1.5 GiB and 20 s of
 * a core and write no file, and hands back the picture at most PHOTO_SIDE pixels on its longer side, turned as
 * its EXIF says. JPEG, PNG, GIF (its first picture), BMP, TGA, PSD and PNM are decoded there (stb_image 2.30,
 * public domain, from Arch's stb package: SOURCE_NOTES.md). WebP, HEIC, AVIF and TIFF go to the player's FFmpeg,
 * which decodes music and video already, once the player runs; the viewer says when it needs it.
 *
 * The viewer: the picture fits the screen; a double tap zooms in where it was tapped and back; a drag moves a
 * zoomed picture, and on a fitted one leads to the next or the previous; a tap shows or hides its bars (back,
 * name, count; turn, zoom, details, slideshow, to the player's photos). The view is rendered once and kept
 * until it changes, so a still picture costs a copy. */
#ifndef A22X_PHOTO_UI_H
#define A22X_PHOTO_UI_H
#include <grp.h>
#ifdef MAINLINE_SHELL
#include <linux/openat2.h>
#include <sys/syscall.h>
#endif

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wtype-limits"
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#if defined(__aarch64__)
#define STBI_NEON  /* its JPEG transform and colours in NEON (2026-11-28: a 12 Mpx photo took seconds) */
#endif
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#define STBI_ONLY_PSD
#define STBI_ONLY_PNM
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_MAX_DIMENSIONS 20000
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#pragma GCC diagnostic pop

#define PHOTO_SIDE 2560
#define PHOTO_MAX_BYTES (96u << 20)
#define PHOTO_MAX_PIXELS 80000000ll
#define PHOTO_MAGIC 0x31544850u        /* "PHT1" */
#define PHOTO_UNKNOWN 2                /* the decoder's exits: a format it does not read */
#define PHOTO_DAMAGED 3
#define PHOTO_TOO_LARGE 4
#define PHOTO_UNSAFE 5
#define PHOTO_BACK 0x161616u           /* under the transparent parts of a picture */
#define PHOTO_SLIDE_MS 4000u

static bool picture_file_name(const char*name){
    static const char*const ends[]={".jpg",".jpeg",".jpe",".jfif",".png",".gif",".bmp",".webp",".heic",".heif",".avif",
                                    ".tif",".tiff",".tga",".psd",".pnm",".ppm",".pgm",".pbm",".jxl"};
    for(size_t k=0;k<sizeof(ends)/sizeof(*ends);k++)if(file_name_ends(name,ends[k]))return true;
    return false;
}
/* Those the decoder of its own does not read: the player's FFmpeg does. */
static bool picture_needs_player(const char*name){
    static const char*const ends[]={".webp",".heic",".heif",".avif",".tif",".tiff",".jxl"};
    for(size_t k=0;k<sizeof(ends)/sizeof(*ends);k++)if(file_name_ends(name,ends[k]))return true;
    return false;
}

/* --- the decoder, in a child of its own ------------------------------------------------------------------------ */
/* The turn EXIF asks for (1..8; 1 when none), read from a JPEG's APP1 segment. */
static int photo_exif_orientation(const uint8_t*d,size_t n){
    if(n<4||d[0]!=0xff||d[1]!=0xd8)return 1;
    size_t p=2;
    while(p+4<=n){
        if(d[p]!=0xff)return 1;
        uint8_t marker=d[p+1];
        if(marker==0xd8||marker==0x01||(marker>=0xd0&&marker<=0xd7)){p+=2;continue;}
        if(marker==0xda||marker==0xd9)return 1;
        size_t length=((size_t)d[p+2]<<8)|d[p+3];
        if(length<2||p+2+length>n)return 1;
        if(marker==0xe1&&length>=16&&!memcmp(d+p+4,"Exif\0\0",6)){
            const uint8_t*t=d+p+10;size_t tl=length-8;
            bool le=t[0]=='I'&&t[1]=='I';if(!le&&!(t[0]=='M'&&t[1]=='M'))return 1;
            #define EX16(o) (le?(uint32_t)(t[o]|(t[(o)+1]<<8)):(uint32_t)((t[o]<<8)|t[(o)+1]))
            #define EX32(o) (le?(uint32_t)t[o]|((uint32_t)t[(o)+1]<<8)|((uint32_t)t[(o)+2]<<16)|((uint32_t)t[(o)+3]<<24):((uint32_t)t[o]<<24)|((uint32_t)t[(o)+1]<<16)|((uint32_t)t[(o)+2]<<8)|(uint32_t)t[(o)+3])
            if(EX16(2)!=42)return 1;
            uint32_t ifd=EX32(4);if(ifd+2>tl)return 1;
            uint32_t count=EX16(ifd);
            for(uint32_t k=0;k<count;k++){
                uint32_t e=ifd+2+k*12;if(e+12>tl)return 1;
                if(EX16(e)==0x0112){uint32_t v=EX16(e+8);return v>=1&&v<=8?(int)v:1;}
            }
            #undef EX16
            #undef EX32
            return 1;
        }
        p+=2+length;
    }
    return 1;
}
/* RGBA (W x H) as XRGB over PHOTO_BACK, scaled by area to fit PHOTO_SIDE. */
static uint32_t*photo_scale(const uint8_t*rgba,int w,int h,int*ow,int*oh){
    int side=w>h?w:h;double s=side>PHOTO_SIDE?(double)PHOTO_SIDE/(double)side:1.0;
    int W=(int)lround(w*s),H=(int)lround(h*s);if(W<1)W=1;if(H<1)H=1;
    uint32_t*out=malloc((size_t)W*(size_t)H*4u);if(!out)return NULL;
    const unsigned int br=PHOTO_BACK>>16&255u,bg=PHOTO_BACK>>8&255u,bb=PHOTO_BACK&255u;
    for(int y=0;y<H;y++){
        int y0=(int)((int64_t)y*h/H),y1=(int)((int64_t)(y+1)*h/H);if(y1<=y0)y1=y0+1;
        for(int x=0;x<W;x++){
            int x0=(int)((int64_t)x*w/W),x1=(int)((int64_t)(x+1)*w/W);if(x1<=x0)x1=x0+1;
            uint64_t r=0,g=0,b=0,n=0;
            for(int yy=y0;yy<y1;yy++){
                const uint8_t*p=rgba+((size_t)yy*(size_t)w+(size_t)x0)*4u;
                for(int xx=x0;xx<x1;xx++,p+=4){
                    unsigned int alpha=p[3];
                    r+=(p[0]*alpha+br*(255u-alpha))/255u;g+=(p[1]*alpha+bg*(255u-alpha))/255u;b+=(p[2]*alpha+bb*(255u-alpha))/255u;n++;
                }
            }
            out[(size_t)y*(size_t)W+(size_t)x]=(uint32_t)(r/n)<<16|(uint32_t)(g/n)<<8|(uint32_t)(b/n);
        }
    }
    *ow=W;*oh=H;return out;
}
/* PIXELS turned as EXIF orientation O asks (a new buffer when it changes; the old one freed). */
static uint32_t*photo_orient(uint32_t*px,int*w,int*h,int o){
    if(o<2||o>8)return px;
    int W=*w,H=*h;bool swap=o>=5;int nw=swap?H:W,nh=swap?W:H;
    uint32_t*out=malloc((size_t)nw*(size_t)nh*4u);if(!out)return px;
    for(int y=0;y<H;y++)for(int x=0;x<W;x++){
        int tx,ty;
        switch(o){
        case 2:tx=W-1-x;ty=y;break;
        case 3:tx=W-1-x;ty=H-1-y;break;
        case 4:tx=x;ty=H-1-y;break;
        case 5:tx=y;ty=x;break;
        case 6:tx=H-1-y;ty=x;break;
        case 7:tx=H-1-y;ty=W-1-x;break;
        default:tx=y;ty=W-1-x;break;  /* 8 */
        }
        out[(size_t)ty*(size_t)nw+(size_t)tx]=px[(size_t)y*(size_t)W+(size_t)x];
    }
    free(px);*w=nw;*h=nh;return out;
}
static bool photo_write_all(int fd,const void*data,size_t n){
    const uint8_t*p=data;
    while(n){ssize_t done=write(fd,p,n);if(done<0&&errno==EINTR)continue;if(done<=0)return false;p+=done;n-=(size_t)done;}
    return true;
}
/* The child gives up what it does not need before it reads a byte of the picture's data. */
static bool photo_sandbox(void){
    struct rlimit memory={1536ull<<20,1536ull<<20},cpu={20,20},files={0,0};
    if(setrlimit(RLIMIT_AS,&memory)||setrlimit(RLIMIT_CPU,&cpu)||setrlimit(RLIMIT_FSIZE,&files))return false;
    if(geteuid()==0){
        if(unshare(CLONE_NEWNET|CLONE_NEWIPC|CLONE_NEWUTS))return false;
        if(setgroups(0,NULL)||setresgid(65534,65534,65534)||setresuid(65534,65534,65534))return false;
        if(getuid()==0||geteuid()==0)return false;
    }
    return prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0)==0;
}
/* The picture goes into SHARED (CAP bytes, made by the interface before the fork) and only its 16-byte head through
   the pipe: a pipe of 64 KiB took one frame of the interface for every 64 KiB, seconds for a photo (2026-11-28). */
static void photo_child(int source,int out,size_t size,uint8_t*shared,size_t cap){
    uint8_t*data=malloc(size?size:1);size_t have=0;
    if(!data)_exit(PHOTO_TOO_LARGE);
    while(have<size){ssize_t n=read(source,data+have,size-have);if(n<0&&errno==EINTR)continue;if(n<=0)break;have+=(size_t)n;}
    close(source);
    if(!photo_sandbox())_exit(PHOTO_UNSAFE);
    int w=0,h=0,c=0;
    if(!stbi_info_from_memory(data,(int)have,&w,&h,&c))_exit(PHOTO_UNKNOWN);
    if(w<=0||h<=0||(long long)w*h>PHOTO_MAX_PIXELS)_exit(PHOTO_TOO_LARGE);
    uint8_t*rgba=stbi_load_from_memory(data,(int)have,&w,&h,&c,4);
    if(!rgba)_exit(PHOTO_DAMAGED);
    int o=photo_exif_orientation(data,have);free(data);
    int W=0,H=0;uint32_t*px=photo_scale(rgba,w,h,&W,&H);stbi_image_free(rgba);
    if(!px)_exit(PHOTO_TOO_LARGE);
    px=photo_orient(px,&W,&H,o);
    size_t bytes=(size_t)W*(size_t)H*4u;
    if(16u+bytes>cap)_exit(PHOTO_TOO_LARGE);
    memcpy(shared+16,px,bytes);
    uint32_t head[4]={PHOTO_MAGIC,(uint32_t)W,(uint32_t)H,(uint32_t)o};
    _exit(photo_write_all(out,head,sizeof(head))?0:1);
}

/* --- the interface's side ------------------------------------------------------------------------------------ */
static const PhotoItem*photo_item(const App*a){return a->ph.count>0&&a->ph.at>=0&&a->ph.at<a->ph.count?&a->ph.items[a->ph.at]:NULL;}
static void photo_key(const PhotoItem*it,char*out,size_t n){snprintf(out,n,"%s:%s",it->volume,it->path);}
static void photo_stop_decoder(App*a){
    if(a->ph.pid>0){kill(a->ph.pid,SIGKILL);while(waitpid(a->ph.pid,NULL,0)<0&&errno==EINTR){}}
    if(a->ph.fd>=0)close(a->ph.fd);
    if(a->ph.shared){munmap(a->ph.shared,a->ph.shared_cap);a->ph.shared=NULL;a->ph.shared_cap=0;}
    a->ph.pid=0;a->ph.fd=-1;a->ph.have=a->ph.need=0;a->ph.loading[0]=0;
    a->ph.asked_player=a->ph.wait_player=false;
}
static void photo_view_reset(App*a){a->ph.zoom=1.f;a->ph.cx=a->ph.cy=-1.f;a->ph.view_key=0;a->ph.swipe_dx=0;}
static void photo_fail(App*a,const char*why){
    photo_stop_decoder(a);
#ifdef MAINLINE_SHELL
    if(desktop_mode&&photo_item(a))photo_key(photo_item(a),a->ph.loading,sizeof(a->ph.loading));
#endif
    copy(a->ph.error,sizeof(a->ph.error),why);a->dirty=true;
    fprintf(stderr,"[recovery-ui:photo] %s\n",why);}
static bool photo_open_file(App*a,const PhotoItem*it,int*fd,long long*bytes){
    const FileVolume*v=media_volume(a,it->volume);
    if(!v){copy(a->ph.error,sizeof(a->ph.error),tr("The card of this file is not mounted"));return false;}
    if(a->job.pid&&!ui_free(a)&&!storage_readable(a)){copy(a->ph.error,sizeof(a->ph.error),tr("The operation holds storage alone: open this picture when it ends."));return false;}
    char full[PATH_LEN*2];snprintf(full,sizeof(full),"%s%s",v->mountpoint,it->path);
#ifdef MAINLINE_SHELL
    if(desktop_mode){
        int root=open(v->mountpoint,O_PATH|O_CLOEXEC|O_DIRECTORY|O_NOFOLLOW);
        const struct open_how how={.flags=O_RDONLY|O_CLOEXEC|O_NONBLOCK,.resolve=RESOLVE_BENEATH|RESOLVE_NO_SYMLINKS};
        *fd=(root>=0&&it->path[0]=='/')?(int)syscall(SYS_openat2,root,it->path+1,&how,sizeof(how)):-1;
        if(root>=0)close(root);
        struct stat opened;
        if(*fd>=0&&(!it->inode||fstat(*fd,&opened)||opened.st_dev!=it->device_number||opened.st_ino!=it->inode)){
            close(*fd);*fd=-1;
        }
    }else
#endif
    *fd=open(full,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    struct stat st;
    if(*fd<0||fstat(*fd,&st)||!S_ISREG(st.st_mode)){if(*fd>=0)close(*fd);*fd=-1;copy(a->ph.error,sizeof(a->ph.error),tr("This file cannot be opened"));return false;}
    *bytes=(long long)st.st_size;return true;
}
/* The player's FFmpeg decodes a picture the decoder of its own does not read (WebP, HEIC, AVIF, TIFF): the file's
   descriptor goes with «picture SEQ W H»; the answer comes in a memory file of its own (photo_from_player). */
static void photo_ask_player(App*a){
    const PhotoItem*it=photo_item(a);if(!it)return;
#ifdef MAINLINE_SHELL
    if(desktop_mode){copy(a->ph.error,sizeof(a->ph.error),tr("This image format cannot be decoded"));a->dirty=true;return;}
#endif
    if(a->mu.player_fd<0){
        a->ph.wait_player=true;media_link(a,true);
        if(a->mu.known&&!a->mu.available)photo_fail(a,tr("WebP, HEIC and AVIF pictures open with the player's parts: connect to Wi-Fi"));
        return;
    }
    int fd;long long bytes;if(!photo_open_file(a,it,&fd,&bytes)){a->ph.loading[0]=0;a->dirty=true;return;}
    char line[64];snprintf(line,sizeof(line),"picture %u %d %d\n",++a->ph.asked_seq,PHOTO_SIDE,PHOTO_SIDE);
    char cmsg[CMSG_SPACE(sizeof(int))];memset(cmsg,0,sizeof(cmsg));struct iovec io={line,strlen(line)};
    struct msghdr msg={.msg_iov=&io,.msg_iovlen=1,.msg_control=cmsg,.msg_controllen=sizeof(cmsg)};
    struct cmsghdr*c=CMSG_FIRSTHDR(&msg);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof(int));memcpy(CMSG_DATA(c),&fd,sizeof(int));
    if(sendmsg(a->mu.player_fd,&msg,MSG_NOSIGNAL)<0){close(a->mu.player_fd);a->mu.player_fd=-1;a->ph.wait_player=true;}
    else{a->ph.asked_player=true;a->ph.wait_player=false;a->ph.bytes=bytes;a->ph.error[0]=0;fprintf(stderr,"[recovery-ui:photo] asked the player (%u)\n",a->ph.asked_seq);}
    close(fd);
}
/* The picture of the current item: decoded when it is not the one shown. */
static void photo_load(App*a){
    const PhotoItem*it=photo_item(a);if(!it)return;
    char key[sizeof(a->ph.shown)];photo_key(it,key,sizeof(key));
#ifdef MAINLINE_SHELL
    if(desktop_mode && !strcmp(key,a->ph.loading) && a->ph.error[0])return;
#endif
    if(!strcmp(key,a->ph.shown)&&a->ph.pixels)return;
    if(!strcmp(key,a->ph.loading)&&(a->ph.pid>0||a->ph.asked_player||a->ph.wait_player))return;
    photo_stop_decoder(a);a->ph.error[0]=0;copy(a->ph.loading,sizeof(a->ph.loading),key);a->dirty=true;a->ph.started=milliseconds();
    if(a->preview&&!a->device){
        /* A preview draws a sample picture: its sky and its hills. */
        free(a->ph.pixels);a->ph.w=1600;a->ph.h=1200;a->ph.pixels=malloc((size_t)a->ph.w*(size_t)a->ph.h*4u);
        if(a->ph.pixels)for(int y=0;y<a->ph.h;y++)for(int x=0;x<a->ph.w;x++){
            float hill=900.f-120.f*sinf((float)x*.006f)-60.f*sinf((float)x*.017f+1.f);
            unsigned int sky=(unsigned int)(y*120/a->ph.h);
            uint32_t c=(float)y>hill?(0x2f7d4au+((unsigned int)(y-(int)hill)/6u<<8)):((0x5aa0e6u&0xffff00u)|(unsigned int)(230-sky/2));
            float dx=(float)x-1180.f,dy=(float)y-300.f;if(dx*dx+dy*dy<110.f*110.f)c=0xffd25au;
            a->ph.pixels[(size_t)y*(size_t)a->ph.w+(size_t)x]=c;
        }
        copy(a->ph.shown,sizeof(a->ph.shown),key);a->ph.loading[0]=0;a->ph.bytes=3456789;photo_view_reset(a);return;
    }
    if(picture_needs_player(it->name)){photo_ask_player(a);return;}
    int fd;long long bytes;if(!photo_open_file(a,it,&fd,&bytes)){return;}
    if(bytes>(long long)PHOTO_MAX_BYTES){close(fd);photo_fail(a,tr("The picture is too large to show"));return;}
    size_t cap=16u+(size_t)PHOTO_SIDE*(size_t)PHOTO_SIDE*4u;
    uint8_t*shared=mmap(NULL,cap,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);
    if(shared==MAP_FAILED){close(fd);photo_fail(a,tr("The picture is too large to show"));return;}
    int pipefd[2];if(pipe2(pipefd,O_CLOEXEC)){munmap(shared,cap);close(fd);photo_fail(a,tr("This file cannot be opened"));return;}
    fcntl(fd,F_SETFL,fcntl(fd,F_GETFL)&~O_NONBLOCK);
    pid_t pid=fork();
    if(pid==0){
        /* Only the file and the pipe: the interface's other files stay out of reach. */
        int src=fcntl(fd,F_DUPFD,8),out=fcntl(pipefd[1],F_DUPFD,8);
        if(src<0||out<0)_exit(PHOTO_UNSAFE);
        if(dup2(src,3)<0||dup2(out,4)<0)_exit(PHOTO_UNSAFE);
        (void)close_range(5,~0u,0);
        photo_child(3,4,(size_t)bytes,shared,cap);
    }
    close(fd);close(pipefd[1]);
    if(pid<0){close(pipefd[0]);munmap(shared,cap);photo_fail(a,tr("This file cannot be opened"));return;}
    a->ph.shared=shared;a->ph.shared_cap=cap;
    fcntl(pipefd[0],F_SETFL,fcntl(pipefd[0],F_GETFL)|O_NONBLOCK);
    a->ph.pid=pid;a->ph.fd=pipefd[0];a->ph.have=0;a->ph.need=sizeof(a->ph.head);a->ph.bytes=bytes;
}
/* What the decoder sent so far; the picture when it is whole. */
static void photo_pump(App*a){
    /* a picture for the player: asked once it is there; while the service says it cannot start (no internet for its parts)
       the viewer says so, and still asks if it comes later (2026-11-28, on the phone: the ring turned for ever) */
    if(a->ph.wait_player){
        if(a->mu.player_fd>=0)photo_ask_player(a);
        else if(a->mu.known&&!a->mu.available&&!a->ph.error[0]){copy(a->ph.error,sizeof(a->ph.error),tr("WebP, HEIC and AVIF pictures open with the player's parts: connect to Wi-Fi"));a->dirty=true;}
    }
    if(a->ph.slideshow&&(a->screen==PHOTO_VIEW||(a->screen==PLAYER&&a->mu.tab==2))&&a->ph.count>1&&a->now>=a->ph.next_at&&!a->ph.pid){
        a->ph.next_at=a->now+PHOTO_SLIDE_MS;a->ph.at=(a->ph.at+1)%a->ph.count;if(a->ph.from_queue)a->ph.queue_at=a->ph.at;photo_load(a);
    }
    if(a->ph.pid<=0||a->ph.fd<0)return;
    a->dirty=true;  /* the ring turns while it decodes */
    for(;;){
        size_t want=a->ph.need-a->ph.have;
        ssize_t n=want?read(a->ph.fd,(uint8_t*)a->ph.head+a->ph.have,want):0;
        if(n<0&&(errno==EAGAIN||errno==EINTR))return;
        if(n>0){
            a->ph.have+=(size_t)n;
            if(a->ph.have<a->ph.need)continue;
            /* the head is whole: the picture lies in the shared memory, the decoder ends */
            uint32_t w=a->ph.head[1],h=a->ph.head[2];
            int status=0;while(waitpid(a->ph.pid,&status,0)<0&&errno==EINTR){}
            a->ph.pid=0;
            if(a->ph.head[0]!=PHOTO_MAGIC||!w||!h||w>PHOTO_SIDE||h>PHOTO_SIDE||!WIFEXITED(status)||WEXITSTATUS(status)){photo_fail(a,tr("This picture is damaged"));return;}
            uint32_t*px=malloc((size_t)w*(size_t)h*4u);
            if(!px){photo_fail(a,tr("The picture is too large to show"));return;}
            memcpy(px,a->ph.shared+16,(size_t)w*(size_t)h*4u);
            close(a->ph.fd);a->ph.fd=-1;munmap(a->ph.shared,a->ph.shared_cap);a->ph.shared=NULL;a->ph.shared_cap=0;
            free(a->ph.pixels);a->ph.pixels=px;
            a->ph.w=(int)w;a->ph.h=(int)h;
            copy(a->ph.shown,sizeof(a->ph.shown),a->ph.loading);a->ph.loading[0]=0;a->ph.rot=0;photo_view_reset(a);
            fprintf(stderr,"[recovery-ui:photo] shown %dx%d orientation=%u in %llu ms\n",a->ph.w,a->ph.h,a->ph.head[3],(unsigned long long)(milliseconds()-a->ph.started));
            a->dirty=true;return;
        }
        /* the decoder ended before its picture: why, by its exit */
        int status=0;while(waitpid(a->ph.pid,&status,0)<0&&errno==EINTR){}
        a->ph.pid=0;int code=WIFEXITED(status)?WEXITSTATUS(status):-1;
        if(code==PHOTO_UNKNOWN){photo_stop_decoder(a);char key[sizeof(a->ph.loading)];const PhotoItem*it=photo_item(a);
            if(it){photo_key(it,key,sizeof(key));copy(a->ph.loading,sizeof(a->ph.loading),key);}photo_ask_player(a);return;}
        photo_fail(a,code==PHOTO_TOO_LARGE?tr("The picture is too large to show"):code==PHOTO_UNSAFE?tr("The picture could not be opened safely"):tr("This picture is damaged"));
        return;
    }
}
/* The player's answer, «SEQ W H TURN» with the picture in the memory file that came with it, or «SEQ WHY». */
static void photo_from_player(App*a,const char*args,bool failed){
    int fd=a->ph.picture_fd;a->ph.picture_fd=-1;
    unsigned int seq=0;int w=0,h=0,turn=0;
    bool parsed=failed?sscanf(args,"%u",&seq)==1:sscanf(args,"%u %d %d %d",&seq,&w,&h,&turn)==4;
    if(!a->ph.asked_player||!parsed||seq!=a->ph.asked_seq){if(fd>=0)close(fd);return;}  /* an answer no longer awaited */
    a->ph.asked_player=false;
    if(failed){if(fd>=0)close(fd);photo_fail(a,tr("This picture cannot be shown"));return;}
    size_t bytes=16u+(size_t)(w>0?w:0)*(size_t)(h>0?h:0)*4u;struct stat st;
    if(fd<0||w<=0||h<=0||w>PHOTO_SIDE||h>PHOTO_SIDE||fstat(fd,&st)||(size_t)st.st_size<bytes){if(fd>=0)close(fd);photo_fail(a,tr("This picture cannot be shown"));return;}
    const uint32_t*map=mmap(NULL,bytes,PROT_READ,MAP_SHARED,fd,0);close(fd);
    if(map==MAP_FAILED){photo_fail(a,tr("This picture cannot be shown"));return;}
    uint32_t*px=map[0]==PHOTO_MAGIC&&map[1]==(uint32_t)w&&map[2]==(uint32_t)h&&map[3]==(uint32_t)w*4u?malloc((size_t)w*(size_t)h*4u):NULL;
    if(px)for(size_t k=0;k<(size_t)w*(size_t)h;k++)px[k]=map[4+k]&0xffffffu;
    munmap((void*)map,bytes);
    if(!px){photo_fail(a,tr("This picture cannot be shown"));return;}
    free(a->ph.pixels);a->ph.pixels=px;a->ph.w=w;a->ph.h=h;
    copy(a->ph.shown,sizeof(a->ph.shown),a->ph.loading);a->ph.loading[0]=0;photo_view_reset(a);a->ph.rot=((turn/90)%4+4)%4;a->dirty=true;
    fprintf(stderr,"[recovery-ui:photo] shown by the player %dx%d turn=%d in %llu ms\n",w,h,turn,(unsigned long long)(milliseconds()-a->ph.started));
}

/* The viewer is left: its decoder stopped (the player's photos keep theirs), its view forgotten. */
static void photo_close(App*a){
    a->ph.slideshow=a->ph.from_queue&&a->ph.slideshow;if(!a->ph.from_queue)photo_stop_decoder(a);
    a->ph.zoom=1.f;a->ph.cx=a->ph.cy=-1.f;a->ph.info=false;free(a->ph.view);a->ph.view=NULL;
}
/* --- the view ---------------------------------------------------------------------------------------------- */
static void photo_turned(const App*a,int*w,int*h){bool s=a->ph.rot&1;*w=s?a->ph.h:a->ph.w;*h=s?a->ph.w:a->ph.h;}
/* The scale of the fitted picture in AREA (native pixels). */
static float photo_fit_scale(const App*a,int aw,int ah){int w,h;photo_turned(a,&w,&h);float s1=(float)aw/(float)w,s2=(float)ah/(float)h;return s1<s2?s1:s2;}
static void photo_clamp(App*a,int aw,int ah){
    int w,h;photo_turned(a,&w,&h);float s=photo_fit_scale(a,aw,ah)*a->ph.zoom;
    if(a->ph.cx<0||a->ph.cy<0){a->ph.cx=(float)w/2.f;a->ph.cy=(float)h/2.f;}
    float hw=(float)aw/2.f/s,hh=(float)ah/2.f/s;
    if(hw*2.f>=(float)w)a->ph.cx=(float)w/2.f;else{if(a->ph.cx<hw)a->ph.cx=hw;if(a->ph.cx>(float)w-hw)a->ph.cx=(float)w-hw;}
    if(hh*2.f>=(float)h)a->ph.cy=(float)h/2.f;else{if(a->ph.cy<hh)a->ph.cy=hh;if(a->ph.cy>(float)h-hh)a->ph.cy=(float)h-hh;}
}
/* The source pixel of the turned picture's point (X, Y). */
static uint32_t photo_at(const App*a,int x,int y){
    int W=a->ph.w,H=a->ph.h,sx,sy;
    switch(a->ph.rot&3){case 1:sx=y;sy=H-1-x;break;case 2:sx=W-1-x;sy=H-1-y;break;case 3:sx=W-1-y;sy=x;break;default:sx=x;sy=y;break;}
    if(sx<0)sx=0;
    if(sy<0)sy=0;
    if(sx>=W)sx=W-1;
    if(sy>=H)sy=H-1;
    return a->ph.pixels[(size_t)sy*(size_t)W+(size_t)sx];
}
static uint32_t photo_mix(uint32_t p,uint32_t q,unsigned int t){
    unsigned int s=256u-t;
    return (((p>>16&255u)*s+(q>>16&255u)*t)>>8)<<16|(((p>>8&255u)*s+(q>>8&255u)*t)>>8)<<8|(((p&255u)*s+(q&255u)*t)>>8);
}
/* The picture into the native rectangle (X0, Y0, AW x AH) at the view, its background BACK; FAST: nearest pixels
   (while a finger moves it). The result is kept and drawn again as long as the view does not change. */
static void photo_draw(App*a,int x0,int y0,int aw,int ah,uint32_t back,int shift,bool fast){
    if(!a->ph.pixels||aw<=0||ah<=0)return;
    photo_clamp(a,aw,ah);
    int w,h;photo_turned(a,&w,&h);float s=photo_fit_scale(a,aw,ah)*a->ph.zoom;
    uint64_t key=((uint64_t)(uint32_t)lroundf(a->ph.cx*8.f)<<40)^((uint64_t)(uint32_t)lroundf(a->ph.cy*8.f)<<20)^(uint64_t)(uint32_t)lroundf(a->ph.zoom*1000.f)
                ^((uint64_t)a->ph.rot<<62)^((uint64_t)(uint32_t)aw<<32)^((uint64_t)(uint32_t)ah<<12)^((uint64_t)fast<<61)^(uint64_t)(uintptr_t)a->ph.pixels^((uint64_t)back<<8);
    if(!a->ph.view||a->ph.view_w!=aw||a->ph.view_h!=ah){free(a->ph.view);a->ph.view=malloc((size_t)aw*(size_t)ah*4u);a->ph.view_w=aw;a->ph.view_h=ah;a->ph.view_key=0;if(!a->ph.view)return;}
    if(a->ph.view_key!=key){
        float inv=1.f/s,ox=a->ph.cx-(float)aw/2.f*inv,oy=a->ph.cy-(float)ah/2.f*inv;
        for(int y=0;y<ah;y++){
            uint32_t*row=a->ph.view+(size_t)y*(size_t)aw;float fy=oy+((float)y+.5f)*inv-.5f;
            for(int x=0;x<aw;x++){
                float fx=ox+((float)x+.5f)*inv-.5f;
                if(fx<-.5f||fy<-.5f||fx>(float)w-.5f||fy>(float)h-.5f){row[x]=back;continue;}
                if(fast||s>=2.f){row[x]=photo_at(a,(int)lroundf(fx),(int)lroundf(fy));continue;}
                int ix=(int)floorf(fx),iy=(int)floorf(fy);unsigned int tx=(unsigned int)((fx-(float)ix)*256.f),ty=(unsigned int)((fy-(float)iy)*256.f);
                uint32_t top=photo_mix(photo_at(a,ix,iy),photo_at(a,ix+1,iy),tx),bottom=photo_mix(photo_at(a,ix,iy+1),photo_at(a,ix+1,iy+1),tx);
                row[x]=photo_mix(top,bottom,ty);
            }
        }
        a->ph.view_key=key;
    }
    Bounds b=canvas_bounds(a);
    for(int y=0;y<ah;y++){
        int py=y0+y;if(py<b.y0||py>=b.y1)continue;
        int from=x0+shift,to=x0+shift+aw,skip=0;if(from<b.x0){skip=b.x0-from;from=b.x0;}if(to>b.x1)to=b.x1;
        if(to>from)memcpy(&a->pixels[(size_t)py*NW+(size_t)from],a->ph.view+(size_t)y*(size_t)aw+(size_t)skip,(size_t)(to-from)*4u);
    }
}
/* A turning ring while a picture is decoded. */
static void photo_ring(App*a,int cx,int cy,uint32_t color){
    float t=(float)(a->now%1200u)/1200.f*6.2831853f;
    for(int k=0;k<10;k++){float ang=t+(float)k*.36f;unsigned int alpha=(unsigned int)(40+k*21);
        veil(a,(Rect){cx+(int)lroundf(cosf(ang)*34.f)-6,cy+(int)lroundf(sinf(ang)*34.f)-6,12,12},6,color,alpha);}
}

/* --- opening ----------------------------------------------------------------------------------------------- */
/* The pictures of the folder Files shows (those it has read: up to its batch), the tapped one first shown. */
static void photo_open_folder(App*a,int tapped){
    const FileVolume*v=current_volume(a);if(!v)return;
    a->ph.count=0;a->ph.at=0;a->ph.from_queue=false;
    for(int n=0;n<a->file_count&&a->ph.count<PHOTO_ITEMS;n++){
        const FileEntry*e=&a->files[n];if(!file_is_regular(e)||!picture_file_name(e->name))continue;
#ifdef MAINLINE_SHELL
        if(desktop_mode&&picture_needs_player(e->name))continue;
#endif
        if(n==tapped)a->ph.at=a->ph.count;
        PhotoItem*it=&a->ph.items[a->ph.count++];it->inode=e->inode;it->device_number=e->device_number;media_copy(it->name,sizeof(it->name),e->name);media_copy(it->volume,sizeof(it->volume),v->id);media_copy(it->path,sizeof(it->path),e->path);
    }
    if(!a->ph.count)return;
    a->ph.loading[0]=0;
    if(a->screen!=PHOTO_VIEW)a->ph.back=a->screen;
    a->ph.bars=true;a->ph.info=false;a->ph.slideshow=false;photo_view_reset(a);a->ph.shown[0]=0;photo_load(a);screen(a,PHOTO_VIEW);
}
/* The player's photos, at AT. */
static void photo_use_queue(App*a){
    if(a->ph.from_queue&&a->ph.count==a->ph.queue_count)return;
    memcpy(a->ph.items,a->ph.queue,sizeof(PhotoItem)*(size_t)a->ph.queue_count);a->ph.count=a->ph.queue_count;
    a->ph.at=a->ph.queue_at<a->ph.count?a->ph.queue_at:0;a->ph.from_queue=true;
}
static void photo_enqueue(App*a,const char*volume,const char*path,const char*name){
    for(int n=0;n<a->ph.queue_count;n++)if(!strcmp(a->ph.queue[n].path,path)&&!strcmp(a->ph.queue[n].volume,volume)){toast(a,tr("Already among the player's photos"));return;}
    if(a->ph.queue_count>=PHOTO_ITEMS){memmove(&a->ph.queue[0],&a->ph.queue[1],sizeof(PhotoItem)*(PHOTO_ITEMS-1));a->ph.queue_count--;if(a->ph.queue_at>0)a->ph.queue_at--;}
    PhotoItem*it=&a->ph.queue[a->ph.queue_count++];memset(it,0,sizeof(*it));
    media_copy(it->name,sizeof(it->name),name);media_copy(it->volume,sizeof(it->volume),volume);media_copy(it->path,sizeof(it->path),path);
    if(a->ph.from_queue){a->ph.items[a->ph.count<PHOTO_ITEMS?a->ph.count:PHOTO_ITEMS-1]=*it;a->ph.count=a->ph.queue_count;}
    toast(a,tr("Added to the player's photos"));a->toast_icon=ICON_IMAGE;
}
static void photo_go(App*a,int delta){
    if(a->ph.count<2)return;
    a->ph.at=(a->ph.at+delta+a->ph.count)%a->ph.count;if(a->ph.from_queue)a->ph.queue_at=a->ph.at;
    a->ph.info=false;photo_load(a);a->ph.next_at=a->now+PHOTO_SLIDE_MS;a->dirty=true;
}

/* --- the viewer ---------------------------------------------------------------------------------------------- */
#define PHOTO_BAR_H 132
static void render_photo_view(App*a){
    canvas_rect(a->pixels,canvas_bounds(a),0,0,NW,NH,0x000000u,255);
    photo_load(a);
    const PhotoItem*it=photo_item(a);
    bool shown=it&&a->ph.pixels&&a->ph.shown[0]&&!a->ph.loading[0];
    if(a->ph.pixels&&a->ph.shown[0]){
        photo_draw(a,0,0,NW,NH,0x000000u,a->ph.swipe_dx*3/2,a->ph.dragging||a->ph.swiping);
        /* the picture before, while the next one comes or cannot: dimmed, so it is not taken for the one named */
        if(!shown)veil(a,(Rect){0,0,CW,CH},0,0x000000u,205);
    }
    if(a->ph.loading[0]&&!a->ph.error[0])photo_ring(a,CW/2,CH/2,0xffffffu);
    if(a->ph.error[0]){Rect r={60,CH/2-90,600,180};rounded(a,r,30,PANEL);icon(a,ICON_IMAGE,r.x+28,r.y+28,48,ORANGE);
        wrapped(a,r.x+96,r.y+30,r.w-120,0,TEXT,a->ph.error,4);}
    /* the picture's own touches (photo_pointer) take what no button of the bars takes: registered last, as the first
       button under a finger is the one pressed */
    if(!a->ph.bars){register_button(a,(Rect){0,0,CW,CH},A_PH_TAP,true,0);return;}
    /* the bars: glass over the picture; Windows 7's look: Photo Viewer's light bars, its round blue Back and
       Slideshow (2026-11-29, the owner's mock-ups: no Print, no Send) */
    bool seven=w7_on();
    Rect top={16,40,CW-32,104};if(seven)w7_photo_strip(a,top);else rounded(a,top,52,PANEL);
    if(seven){bool down=pressed(a,A_PH_BACK);aero_sphere(a,top.x+52,top.y+52,30,ICON_BACK,34,down?0x7cc0ffu:0x4f9ee8u,down?0x1258b8u:0x0e4a9cu,0x8fd0ffu,down?120u:0u);}
    else{vector_circle(a,top.x+52,top.y+52,34,68,pressed(a,A_PH_BACK)?LINE:PANEL2);icon(a,ICON_BACK,top.x+34,top.y+34,36,TEXT);}
    register_button(a,(Rect){top.x,top.y,104,top.h},A_PH_BACK,true,0);
    if(it){raw_text(true);ellipsis(a,top.x+108,top.y+18,top.w-260,1,TEXT,it->name);raw_text(false);}
    {char count[32];snprintf(count,sizeof(count),"%d / %d",a->ph.count?a->ph.at+1:0,a->ph.count);raw_text(true);
     int w=text_width(count,0);text(a,top.x+top.w-36-w,top.y+38,0,MUTED,count);raw_text(false);}
    if(shown){char size[48];snprintf(size,sizeof(size),"%d × %d",a->ph.rot&1?a->ph.h:a->ph.w,a->ph.rot&1?a->ph.w:a->ph.h);raw_text(true);text(a,top.x+108,top.y+62,0,MUTED,size);raw_text(false);}
    Rect bottom={16,CH-PHOTO_BAR_H-44,CW-32,PHOTO_BAR_H};if(seven)w7_photo_strip(a,bottom);else rounded(a,bottom,52,PANEL);
    static const int acts[5]={A_PH_PREV,A_PH_ROTATE,A_PH_SLIDE,A_PH_ZOOM,A_PH_NEXT};
    int glyphs[5]={ICON_PREV,ICON_ROTATE,a->ph.slideshow?ICON_PAUSE:ICON_PLAY,ICON_ZOOM,ICON_NEXT};
    bool show_queue=!a->ph.from_queue;
#ifdef MAINLINE_SHELL
    if(desktop_mode)show_queue=false;
#endif
    int slots=show_queue?6:5,slot_w=bottom.w/slots;
    for(int k=0;k<5;k++){
        Rect r={bottom.x+k*slot_w,bottom.y,slot_w,bottom.h};int cx=r.x+r.w/2,cy=r.y+r.h/2;
        bool enabled=acts[k]==A_PH_PREV||acts[k]==A_PH_NEXT||acts[k]==A_PH_SLIDE?a->ph.count>1:shown;
        bool on=(acts[k]==A_PH_SLIDE&&a->ph.slideshow)||(acts[k]==A_PH_ZOOM&&a->ph.zoom>1.01f);
        if(seven&&acts[k]==A_PH_SLIDE){bool down=pressed(a,A_PH_SLIDE);
            aero_sphere(a,cx,cy,50,glyphs[k],46,!enabled?0xdfe3e8u:(down?0x7cc0ffu:0x4f9ee8u),!enabled?0x9aa5b3u:(down?0x1258b8u:0x0e4a9cu),0x8fd0ffu,enabled?(down?140u:70u):0u);}
        else if(seven){if(on||(enabled&&pressed(a,acts[k])))w7_button_face(a,(Rect){cx-42,cy-34,84,68},on,pressed(a,acts[k]),true);
            icon(a,glyphs[k],cx-20,cy-20,40,!enabled?0x9aa3adu:0x1e395bu);}
        else{if(on)rounded(a,(Rect){cx-38,cy-38,76,76},38,ORANGE);else if(enabled&&pressed(a,acts[k]))veil(a,(Rect){cx-38,cy-38,76,76},38,TEXT,40);
            icon(a,glyphs[k],cx-20,cy-20,40,!enabled?MUTED:on?ON_ORANGE:TEXT);}
        register_button(a,r,acts[k],enabled,0);
    }
    if(show_queue){Rect r={bottom.x+5*slot_w,bottom.y,slot_w,bottom.h};int cx=r.x+r.w/2,cy=r.y+r.h/2;
        if(pressed(a,A_PH_QUEUE)){if(seven)w7_button_face(a,(Rect){cx-42,cy-34,84,68},false,true,true);else veil(a,(Rect){cx-38,cy-38,76,76},38,TEXT,40);}
        icon(a,ICON_QUEUE,cx-20,cy-20,40,it?(seven?0x1e395bu:TEXT):MUTED);register_button(a,r,A_PH_QUEUE,it!=NULL,0);}
    /* the details: a tap on the size */
    register_button(a,(Rect){top.x+100,top.y,top.w-240,top.h},A_PH_INFO,shown,0);
    /* chosen from Theme, Background from a photo: the offer stands over the bar */
    if(a->bg_pick&&!a->ph.info){Rect r={CW/2-230,CH-PHOTO_BAR_H-44-112,460,88};
        button(a,r,a->job.pid&&a->job.kind==J_THEME_EDIT?"Setting the background...":"Set as background",A_PH_BACKGROUND,shown&&!a->job.pid,true,0);}
    if(a->ph.info&&shown&&it){
        Rect card={16,CH-PHOTO_BAR_H-44-336,CW-32,320};if(seven)w7_group(a,card);else rounded(a,card,36,PANEL);
        char size[96],bytes[32];human_bytes((uint64_t)a->ph.bytes,bytes,sizeof(bytes));snprintf(size,sizeof(size),"%s  ·  %s",bytes,it->volume);
        raw_text(true);text(a,card.x+28,card.y+24,1,TEXT,it->name);text(a,card.x+28,card.y+80,0,MUTED,size);ellipsis(a,card.x+28,card.y+124,card.w-56,0,MUTED,it->path);raw_text(false);
        text(a,card.x+28,card.y+168,0,ORANGE,a->ph.rot?"Turned":"As taken");
        button(a,(Rect){card.x+20,card.y+216,card.w-40,84},a->job.pid&&a->job.kind==J_THEME_EDIT?"Setting the background...":"Set as background",A_PH_BACKGROUND,!a->job.pid,false,0);
    }
    register_button(a,(Rect){0,0,CW,CH},A_PH_TAP,true,0);
}
/* --- the picture as a theme's background (2026-11-28, the owner: «add one's own background by choosing a photo») ---
   The picture shown, turned as it is shown, cut to the screen's shape (its middle kept) and brought to the size of a
   theme's picture by averaging. A veil of the theme's ground over it keeps the page's text readable: light over all
   of it, deeper over the top, where the status row and the titles lie. */
static uint8_t*photo_backdrop(const App*a,uint32_t veil){
    int w,h;photo_turned(a,&w,&h);
    if(!a->ph.pixels||w<1||h<1)return NULL;
    const int W=(int)THEME_IMAGE_W,H=(int)THEME_IMAGE_H;
    uint8_t*out=malloc((size_t)W*(size_t)H*3u);if(!out)return NULL;
    float s=fmaxf((float)W/(float)w,(float)H/(float)h),ox=((float)w-(float)W/s)*.5f,oy=((float)h-(float)H/s)*.5f;
    int vr=(int)(veil>>16&255u),vg=(int)(veil>>8&255u),vb=(int)(veil&255u);
    for(int Y=0;Y<H;Y++){
        int y0=(int)(oy+(float)Y/s),y1=(int)ceilf(oy+(float)(Y+1)/s);
        if(y0<0)y0=0;
        if(y1>h)y1=h;
        if(y1<=y0)y1=y0+1;
        int ystep=(y1-y0+3)/4;if(ystep<1)ystep=1;
        float t=(float)Y/(float)H;int keep=256-(int)(70.f+(t<.2f?(1.f-t/.2f)*80.f:0.f));
        for(int X=0;X<W;X++){
            int x0=(int)(ox+(float)X/s),x1=(int)ceilf(ox+(float)(X+1)/s);
            if(x0<0)x0=0;
            if(x1>w)x1=w;
            if(x1<=x0)x1=x0+1;
            int xstep=(x1-x0+3)/4;if(xstep<1)xstep=1;
            unsigned int r=0,g=0,b=0,n=0;
            for(int y=y0;y<y1&&y<h;y+=ystep)for(int x=x0;x<x1&&x<w;x+=xstep){uint32_t c=photo_at(a,x,y);r+=c>>16&255u;g+=c>>8&255u;b+=c&255u;n++;}
            if(!n)n=1;
            uint8_t*o=out+((size_t)Y*(size_t)W+(size_t)X)*3u;
            o[0]=(uint8_t)(((int)(r/n)*keep+vr*(256-keep))>>8);o[1]=(uint8_t)(((int)(g/n)*keep+vg*(256-keep))>>8);o[2]=(uint8_t)(((int)(b/n)*keep+vb*(256-keep))>>8);
        }
    }
    return out;
}
/* The picture shown becomes the background: of the current theme when it is one's own (made or imported), else of a
   copy of it named after it. Saved as the theme editor saves (themes.py save-editor); the theme is chosen when it is. */
static bool photo_set_background(App*a){
    const PhotoItem*it=photo_item(a);
    if(!it||!a->ph.pixels||!a->ph.shown[0]||a->ph.loading[0]||a->job.pid||a->preview)return false;
    if(!editor_begin(a))return false;
    ThemeFileHeader*d=&a->editor;
    uint8_t*picture=photo_backdrop(a,ui_theme->bg);
    if(!picture)return false;
    free(a->editor_pixels);a->editor_pixels=picture;d->image_w=THEME_IMAGE_W;d->image_h=THEME_IMAGE_H;
    d->flags&=~THEME_BLUR_MASK;  /* the photo as it is */
    if(!d->code[0]){
        char name[sizeof(d->name)];snprintf(name,sizeof(name),"%s · %s",ui_theme->name,tr("Photo"));copy(d->name,sizeof(d->name),name);
        copy(d->note,sizeof(d->note),tr("Your photo as the background"));
    }
    /* a theme of solid panels gets glass, so the photo shows through them */
    if(d->surface_alpha>=250u)d->surface_alpha=200u;
    if(d->edge_alpha>=250u)d->edge_alpha=150u;
    a->theme_return=HOME;a->theme_photo=true;a->editor_confirm_contrast=true;
    if(!private_workdir(a->workdir)||!editor_write(a)||!start_theme_job(a,J_THEME_EDIT)){
        if(a->editor_file[0]){unlink(a->editor_file);a->editor_file[0]=0;}
        a->theme_photo=false;return false;
    }
    fprintf(stderr,"[recovery-ui:photo] background from %dx%d theme=%s\n",a->ph.w,a->ph.h,d->code[0]?d->code:"-");
    return true;
}
/* Fingers on the viewer: a tap shows or hides the bars, a double tap zooms, a drag moves or turns the page. */
static bool photo_pointer(App*a,bool down,int x,int y,uint64_t now){
    if(a->screen!=PHOTO_VIEW)return false;
    if(down&&!a->pointer_down){
        /* the bars' own buttons first */
        if(a->ph.bars&&(y<150||y>CH-PHOTO_BAR_H-60))return false;
        /* the offer of a background and the details' card take their own touches */
        if(a->ph.bars&&(a->bg_pick||a->ph.info)&&y>CH-PHOTO_BAR_H-44-340)return false;
        a->pointer_down=true;a->pressed_action=A_PH_TAP;a->pressed_at=now;
        a->ph.drag_x=x;a->ph.drag_y=y;a->ph.drag_cx=a->ph.cx;a->ph.drag_cy=a->ph.cy;a->ph.dragging=a->ph.swiping=false;a->ph.down_at=now;return true;
    }
    if(!a->pointer_down||a->pressed_action!=A_PH_TAP)return false;
    int dx=x-a->ph.drag_x,dy=y-a->ph.drag_y;
    if(down){
        if(!a->ph.dragging&&!a->ph.swiping&&(dx*dx+dy*dy)>18*18){if(a->ph.zoom>1.01f)a->ph.dragging=true;else a->ph.swiping=true;}
        if(a->ph.dragging){int w,h;photo_turned(a,&w,&h);(void)w;(void)h;float s=photo_fit_scale(a,NW,NH)*a->ph.zoom;
            a->ph.cx=a->ph.drag_cx-(float)nx(dx)/s;a->ph.cy=a->ph.drag_cy-(float)nx(dy)/s;a->dirty=true;}
        if(a->ph.swiping){a->ph.swipe_dx=dx;a->dirty=true;}
        return true;
    }
    a->pointer_down=false;a->pressed_action=0;
    if(a->ph.swiping){a->ph.swiping=false;int moved=a->ph.swipe_dx;a->ph.swipe_dx=0;a->ph.slideshow=false;
        if(moved<-110)photo_go(a,1);else if(moved>110)photo_go(a,-1);a->dirty=true;return true;}
    if(a->ph.dragging){a->ph.dragging=false;a->dirty=true;return true;}
    /* a tap: two of them close together zoom in where they were, or back */
    if(now-a->ph.last_tap<320){
        a->ph.last_tap=0;
        if(a->ph.zoom>1.01f){a->ph.zoom=1.f;}
        else if(a->ph.pixels){float s=photo_fit_scale(a,NW,NH);int w,h;photo_turned(a,&w,&h);
            a->ph.cx=a->ph.cx+(float)(nx(x)-NW/2)/s;a->ph.cy=a->ph.cy+(float)(nx(y)-NH/2)/s;a->ph.zoom=2.5f;}
        a->ph.view_key=0;a->dirty=true;return true;
    }
    a->ph.last_tap=now;a->ph.bars=!a->ph.bars;a->ph.info=false;a->dirty=true;return true;
}
static bool photo_action(App*a,int id){
    if(id==A_PH_TAP)return true;
    if(id==A_BACK&&a->screen==PHOTO_VIEW){id=A_PH_BACK;}
    if(id==A_PH_BACK){photo_close(a);screen(a,(enum Screen)a->ph.back);return true;}
    if(id==A_PH_BACKGROUND){if(!photo_set_background(a))toast(a,"The background could not be set");a->dirty=true;return true;}
    if(id==A_PH_PREV){photo_go(a,-1);return true;}
    if(id==A_PH_NEXT){photo_go(a,1);return true;}
    if(id==A_PH_ROTATE){a->ph.rot=(a->ph.rot+1)&3;a->ph.zoom=1.f;a->ph.cx=a->ph.cy=-1.f;a->dirty=true;return true;}
    if(id==A_PH_ZOOM){if(a->ph.zoom>1.01f)a->ph.zoom=1.f;else a->ph.zoom=2.5f;a->dirty=true;return true;}
    if(id==A_PH_INFO){a->ph.info=!a->ph.info;a->dirty=true;return true;}
    if(id==A_PH_SLIDE){a->ph.slideshow=!a->ph.slideshow;a->ph.next_at=a->now+PHOTO_SLIDE_MS;a->dirty=true;return true;}
    if(id==A_PH_QUEUE&&a->screen==FILE_INFO){const FileVolume*v=current_volume(a);if(v&&v->mounted)photo_enqueue(a,v->id,a->fs_selected.path,a->fs_selected.name);return true;}
    if(id==A_PH_VIEW&&a->screen==FILE_INFO){
        int index=-1;for(int n=0;n<a->file_count;n++)if(!strcmp(a->files[n].path,a->fs_selected.path))index=n;
        if(index>=0)photo_open_folder(a,index);
        else{const FileVolume*v=current_volume(a);if(!v)return true;a->ph.count=1;a->ph.at=0;a->ph.from_queue=false;PhotoItem*it=&a->ph.items[0];it->inode=a->fs_selected.inode;it->device_number=a->fs_selected.device_number;
            media_copy(it->name,sizeof(it->name),a->fs_selected.name);media_copy(it->volume,sizeof(it->volume),v->id);media_copy(it->path,sizeof(it->path),a->fs_selected.path);
            a->ph.back=a->screen;a->ph.bars=true;a->ph.info=a->ph.slideshow=false;photo_view_reset(a);a->ph.shown[0]=0;photo_load(a);screen(a,PHOTO_VIEW);}
        return true;
    }
    if(id==A_PH_QUEUE){const PhotoItem*it=photo_item(a);if(it)photo_enqueue(a,it->volume,it->path,it->name);return true;}
    if(id==A_PH_TAB){a->mu.tab=2;a->page_scroll=0;photo_use_queue(a);photo_load(a);a->dirty=true;return true;}
    if(id==A_PH_FULL){if(a->ph.queue_count){photo_use_queue(a);a->ph.back=PLAYER;a->ph.bars=true;photo_load(a);screen(a,PHOTO_VIEW);}return true;}
    if(id>=A_PH_ITEM&&id<A_PH_ITEM+PHOTO_ITEMS){int n=id-A_PH_ITEM;if(n<a->ph.queue_count){a->ph.queue_at=n;a->ph.from_queue=false;photo_use_queue(a);a->ph.at=n;photo_load(a);a->dirty=true;}return true;}
    if(id>=A_PH_REMOVE&&id<A_PH_REMOVE+PHOTO_ITEMS){
        int n=id-A_PH_REMOVE;if(n>=a->ph.queue_count)return true;
        memmove(&a->ph.queue[n],&a->ph.queue[n+1],sizeof(PhotoItem)*(size_t)(a->ph.queue_count-n-1));a->ph.queue_count--;
        if(a->ph.queue_at>n||(a->ph.queue_at>=a->ph.queue_count&&a->ph.queue_at>0))a->ph.queue_at--;
        a->ph.from_queue=false;if(a->mu.tab==2){photo_use_queue(a);if(!a->ph.count){a->ph.shown[0]=0;free(a->ph.pixels);a->ph.pixels=NULL;}else photo_load(a);}
        a->dirty=true;return true;
    }
    return false;
}
/* --- the player's photos ------------------------------------------------------------------------------------ */
/* The third tab of the player (2026-11-28, the owner): the photos added from Files, the chosen one large (a tap opens
   it on the whole screen), a slideshow, and their list. */
static void render_player_photos(App*a,int y){
    if(a->ph.queue_count){photo_use_queue(a);photo_load(a);}
    const PhotoItem*it=a->ph.queue_count?photo_item(a):NULL;
    /* the picture as tall as leaves two of the list in sight; the player stands still, the list scrolls (player_ui.h) */
    int keep=a->ph.queue_count<2?a->ph.queue_count:2,art=player_art(a,y,260,100,a->ph.queue_count?keep*112-12:150,520,240);
    Rect card={28,y,664,260+art};rounded(a,card,32,PANEL);
    Rect area={52,y+24,616,art};rounded(a,area,24,0x000000u);
    if(it&&a->ph.pixels&&a->ph.shown[0]&&!a->ph.loading[0]){
        /* the page stands still: the picture inside its own place */
        {a->clip_active=true;a->clip=area;float zoom=a->ph.zoom;a->ph.zoom=1.f;photo_draw(a,nx(area.x),nx(area.y),nx(area.w),nx(area.h),0x000000u,0,false);a->ph.zoom=zoom;a->clip_active=false;}
        surface(a,(Rect){area.x+area.w-84,area.y+area.h-84,68,68},34,PANEL,A_PH_FULL);icon(a,ICON_EXPAND,area.x+area.w-70,area.y+area.h-70,40,TEXT);
    }else if(it&&!a->ph.error[0])photo_ring(a,area.x+area.w/2,area.y+area.h/2,0xffffffu);
    else{icon(a,ICON_IMAGE,area.x+area.w/2-48,area.y+area.h/2-70,96,0x8c8c96u);
        if(a->ph.error[0]&&it)wrapped(a,area.x+40,area.y+area.h/2+44,area.w-80,0,0xd0d0d8u,a->ph.error,3);}
    register_button(a,area,A_PH_FULL,it!=NULL,0);
    int cy=area.y+area.h+24;
    raw_text(true);ellipsis(a,52,cy,616,1,TEXT,it?it->name:tr("No photos yet"));raw_text(false);
    {char sub[96];if(it&&a->ph.pixels&&a->ph.shown[0]){int w,h;photo_turned(a,&w,&h);snprintf(sub,sizeof(sub),"%d / %d  ·  %d × %d",a->ph.at+1,a->ph.count,w,h);}
     else if(it)snprintf(sub,sizeof(sub),"%d / %d",a->ph.at+1,a->ph.count);else copy(sub,sizeof(sub),tr("Add pictures from Files"));
     raw_text(true);ellipsis(a,52,cy+48,616,0,MUTED,sub);raw_text(false);}
    cy+=100;
    /* back, the slideshow, on */
    int c=CW/2;bool many=a->ph.queue_count>1;
    surface(a,(Rect){c-170,cy,96,96},30,PANEL2,A_PH_PREV);icon(a,ICON_PREV,c-142,cy+28,40,many?TEXT:MUTED);register_button(a,(Rect){c-176,cy-6,108,108},A_PH_PREV,many,0);
    gradient(a,(Rect){c-52,cy-6,104,104},52,ORANGE,ORANGE);if(pressed(a,A_PH_SLIDE))veil(a,(Rect){c-52,cy-6,104,104},52,0xffffffu,30);
    icon(a,a->ph.slideshow?ICON_PAUSE:ICON_PLAY,c-26,cy+20,52,ON_ORANGE);register_button(a,(Rect){c-56,cy-10,112,112},A_PH_SLIDE,many,0);
    surface(a,(Rect){c+74,cy,96,96},30,PANEL2,A_PH_NEXT);icon(a,ICON_NEXT,c+102,cy+28,40,many?TEXT:MUTED);register_button(a,(Rect){c+68,cy-6,108,108},A_PH_NEXT,many,0);
    y=card.y+card.h+20;
    {char head[64];snprintf(head,sizeof(head),T("Photos (%d)"),a->ph.queue_count);raw_text(true);text(a,44,y+24,1,TEXT,head);raw_text(false);
     surface(a,(Rect){430,y+8,262,72},24,PANEL,A_PL_ADD);icon(a,A_FILES,448,y+24,38,ORANGE);ellipsis(a,496,y+26,186,0,TEXT,"Add files");register_button(a,(Rect){430,y+8,262,72},A_PL_ADD,true,0);}
    y+=100;
    player_list_begin(a,y);int list_top=y;y-=(int)a->page_scroll;
    for(int n=0;n<a->ph.queue_count;n++){
        glass_inlay=glass_theme_profile()!=0;
        Rect r={28,y,664,100};bool now=n==a->ph.queue_at;surface(a,r,24,chosen_fill(now,PANEL),A_PH_ITEM+n);
        icon(a,ICON_IMAGE,52,y+28,44,on_chosen(now,now?ORANGE:MUTED));
        glass_close_inlay(a,r,(Rect){52,y+28,44,44});
        raw_text(true);ellipsis(a,116,y+16,470,0,on_chosen(now,TEXT),a->ph.queue[n].name);ellipsis(a,116,y+56,470,0,on_chosen_sub(now,MUTED),a->ph.queue[n].volume);raw_text(false);
        if(chosen_lit(now)){Rect x={600,y+18,72,64};veil(a,x,20,0xffffffu,pressed(a,A_PH_REMOVE+n)?90:46);icon(a,ICON_CLOSE,618,y+32,36,ON_ORANGE);}
        else{surface(a,(Rect){600,y+18,72,64},20,PANEL2,A_PH_REMOVE+n);icon(a,ICON_CLOSE,618,y+32,36,MUTED);}
        register_button(a,(Rect){28,y,560,100},A_PH_ITEM+n,true,0);register_button(a,(Rect){592,y,100,100},A_PH_REMOVE+n,true,0);
        y+=112;
    }
    if(!a->ph.queue_count){wrapped(a,52,y+10,616,0,MUTED,"Pictures you add from Files show here: open a picture and choose Add to the player. JPEG, PNG, GIF, BMP, WebP, HEIC, AVIF and TIFF.",4);y+=150;}
    player_list_end(a,y+(int)a->page_scroll-list_top+(a->ph.queue_count?-12+8:0));
    if(a->mu.output_sheet)render_player_outputs(a);
}
#endif
