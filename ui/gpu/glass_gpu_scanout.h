/* SPDX-License-Identifier: MIT
 * GG11: render directly into display-owned DMA buffers. There is no DRM fd,
 * no CPU mapping of an external buffer, and no inference of a display release.
 * The UI is the lease holder. The helper accepts one draw per increasing lease;
 * its DONE only proves GPU completion, never that a frame reached the panel.
 */
#ifndef A22X_GLASS_GPU_SCANOUT_H
#define A22X_GLASS_GPU_SCANOUT_H
#include <poll.h>
#include "glass_scanout_proto.h"

typedef struct {
    uint64_t epoch,last_serial,last_lease[ASP_TARGETS];
    int fd[ASP_TARGETS];
    GgEGLImage image[ASP_TARGETS],body_image[ASP_TARGETS];
    GgGLuint texture[ASP_TARGETS],fbo[ASP_TARGETS],body_texture[ASP_TARGETS],body_fbo[ASP_TARGETS],edge_texture,edge_fbo;
    unsigned int width,height,viewport_y,canvas_height;
} GgExternal;
static void gg_external_init(GgExternal*x){
    memset(x,0,sizeof(*x));for(unsigned int i=0;i<ASP_TARGETS;i++)x->fd[i]=-1;
}
static void gg_external_close(Gg*g,GgExternal*x){
    if(g->context){
        gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,0);
        for(unsigned int i=0;i<ASP_TARGETS;i++){
            if(x->body_fbo[i])gg_glDeleteFramebuffers(1,&x->body_fbo[i]);
            if(x->body_texture[i])gg_glDeleteTextures(1,&x->body_texture[i]);
            if(x->body_image[i])gg_eglDestroyImage(g->display,x->body_image[i]);
            if(x->fbo[i])gg_glDeleteFramebuffers(1,&x->fbo[i]);
            if(x->texture[i])gg_glDeleteTextures(1,&x->texture[i]);
            if(x->image[i])gg_eglDestroyImage(g->display,x->image[i]);
        }
        if(x->edge_fbo)gg_glDeleteFramebuffers(1,&x->edge_fbo);
        if(x->edge_texture)gg_glDeleteTextures(1,&x->edge_texture);
    }
    for(unsigned int i=0;i<ASP_TARGETS;i++)if(x->fd[i]>=0)close(x->fd[i]);
    gg_external_init(x);
}
static bool gg_external_edges(Gg*g,GgExternal*x){
    x->edge_texture=gg_texture((int)x->width,2,NULL,GG_GL_NEAREST);
    gg_glGenFramebuffers(1,&x->edge_fbo);gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,x->edge_fbo);
    gg_glFramebufferTexture2D(GG_GL_FRAMEBUFFER,GG_GL_COLOR_ATTACHMENT0,GG_GL_TEXTURE_2D,x->edge_texture,0);
    if(!x->edge_texture||!x->edge_fbo||gg_glCheckFramebufferStatus(GG_GL_FRAMEBUFFER)!=GG_GL_FRAMEBUFFER_COMPLETE||gg_glGetError()){
        snprintf(g->error,sizeof(g->error),"GG11 edge framebuffer incomplete");return false;
    }
    return true;
}
/* A native body view starts at byte 4*pitch and has exactly the same 2400
 * raster rows/origin as GG10 COPY. A +4 viewport in a 2408 framebuffer caused
 * real 1-LSB interpolator rounding differences on Mali; materials stay intact.
 * The full view is used only for the eight padding rows, after body completion. */
static bool gg_external_view(Gg*g,int fd,unsigned int width,unsigned int height,unsigned int pitch,unsigned int offset,
                             GgEGLImage*image,GgGLuint*texture,GgGLuint*fbo){
    const intptr_t attrs[]={GG_EGL_WIDTH,(intptr_t)width,GG_EGL_HEIGHT,(intptr_t)height,
        GG_EGL_LINUX_DRM_FOURCC_EXT,ASP_XR24,GG_EGL_DMA_BUF_PLANE0_FD_EXT,fd,
        GG_EGL_DMA_BUF_PLANE0_OFFSET_EXT,(intptr_t)offset,GG_EGL_DMA_BUF_PLANE0_PITCH_EXT,(intptr_t)pitch,GG_EGL_NONE};
    *image=gg_eglCreateImage(g->display,NULL,GG_EGL_LINUX_DMA_BUF_EXT,NULL,attrs);
    if(!*image){snprintf(g->error,sizeof(g->error),"GG11 view offset %u EGL 0x%x",offset,(unsigned int)gg_eglGetError());return false;}
    gg_glGenTextures(1,texture);gg_glBindTexture(GG_GL_TEXTURE_2D,*texture);
    gg_glEGLImageTargetTexture2DOES(GG_GL_TEXTURE_2D,*image);
    gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_MIN_FILTER,GG_GL_NEAREST);
    gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_MAG_FILTER,GG_GL_NEAREST);
    gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_WRAP_S,GG_GL_CLAMP_TO_EDGE);
    gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_WRAP_T,GG_GL_CLAMP_TO_EDGE);
    gg_glGenFramebuffers(1,fbo);gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,*fbo);
    gg_glFramebufferTexture2D(GG_GL_FRAMEBUFFER,GG_GL_COLOR_ATTACHMENT0,GG_GL_TEXTURE_2D,*texture,0);
    if(!*texture||!*fbo||gg_glCheckFramebufferStatus(GG_GL_FRAMEBUFFER)!=GG_GL_FRAMEBUFFER_COMPLETE||gg_glGetError()){
        snprintf(g->error,sizeof(g->error),"GG11 view offset %u framebuffer incomplete",offset);return false;}
    return true;
}
static bool gg_external_bind(Gg*g,GgExternal*x,const Gg11Bind*b,GgWireRights*rights){
    if(x->epoch||!g->shared||!g->dmabuf||g->w!=1080||g->h!=2400){
        snprintf(g->error,sizeof(g->error),"GG11 requires shared 1080x2400 input and no existing binding");return false;
    }
    if(b->magic!=GG11_MAGIC||b->op!=GG11_BIND||b->count!=ASP_TARGETS||!b->epoch||b->reserved[0]||b->reserved[1]||
       (b->flags!=(ASP_LINEAR|ASP_CLAMP)&&b->flags!=(ASP_LINEAR|ASP_CLAMP|ASP_MONOTONIC))||
       b->width!=1080||b->height!=2408||b->viewport_y!=4||b->canvas_height!=2400||b->fourcc!=ASP_XR24||
       b->pitch<4320u||b->pitch%64u||b->allocation_bytes<(uint64_t)b->pitch*b->height||
       b->allocation_bytes>16u*1024u*1024u||rights->count!=ASP_TARGETS){
        snprintf(g->error,sizeof(g->error),"GG11 invalid external layout");return false;
    }
    struct stat st[ASP_TARGETS];
    for(unsigned int i=0;i<ASP_TARGETS;i++){
        if(fstat(rights->fd[i],&st[i])||st[i].st_size<0||(uint64_t)st[i].st_size!=b->allocation_bytes){
            snprintf(g->error,sizeof(g->error),"GG11 external descriptor size mismatch");return false;}
        for(unsigned int j=0;j<i;j++)if(st[i].st_dev==st[j].st_dev&&st[i].st_ino==st[j].st_ino){
            snprintf(g->error,sizeof(g->error),"GG11 aliased external descriptors");return false;}
    }
    x->width=b->width;x->height=b->height;x->viewport_y=b->viewport_y;x->canvas_height=b->canvas_height;
    while(gg_glGetError()){}
    for(unsigned int i=0;i<ASP_TARGETS;i++){
        x->fd[i]=rights->fd[i];rights->fd[i]=-1;
        if(!gg_external_view(g,x->fd[i],b->width,b->height,b->pitch,0,&x->image[i],&x->texture[i],&x->fbo[i])||
           !gg_external_view(g,x->fd[i],b->width,b->canvas_height,b->pitch,b->viewport_y*b->pitch,
                             &x->body_image[i],&x->body_texture[i],&x->body_fbo[i]))goto fail;
    }
    if(!gg_external_edges(g,x))goto fail;
    x->epoch=b->epoch;return true;
fail:
    gg_external_close(g,x);return false;
}
/* Read only two completed rows into separate tiny storage before writing the
 * eight outside rows. No same-image feedback and no full-frame copy/readback. */
static bool gg_external_clamp(Gg*g,const GgExternal*x,unsigned int index){
    int w=(int)x->width,y=(int)x->viewport_y,h=(int)x->canvas_height;
    gg_glDisable(GG_GL_SCISSOR_TEST);
    gg_glBindFramebuffer(GG_GL_READ_FRAMEBUFFER,x->body_fbo[index]);
    gg_glBindFramebuffer(GG_GL_DRAW_FRAMEBUFFER,x->edge_fbo);
    gg_glBlitFramebuffer(0,0,w,1,0,0,w,1,GG_GL_COLOR_BUFFER_BIT,GG_GL_NEAREST);
    gg_glBlitFramebuffer(0,h-1,w,h,0,1,w,2,GG_GL_COLOR_BUFFER_BIT,GG_GL_NEAREST);
    /* Finish every body-view access before writing through its full-view alias. */
    gg_glFinish();
    gg_glBindFramebuffer(GG_GL_READ_FRAMEBUFFER,x->edge_fbo);
    gg_glBindFramebuffer(GG_GL_DRAW_FRAMEBUFFER,x->fbo[index]);
    gg_glBlitFramebuffer(0,0,w,1,0,0,w,y,GG_GL_COLOR_BUFFER_BIT,GG_GL_NEAREST);
    gg_glBlitFramebuffer(0,1,w,2,0,y+h,w,(int)x->height,GG_GL_COLOR_BUFFER_BIT,GG_GL_NEAREST);
    GgGLenum err=gg_glGetError();
    if(err){snprintf(g->error,sizeof(g->error),"GG11 edge clamp GL 0x%x",err);return false;}
    return true;
}
static bool gg11_control_valid(const Gg11Msg*m,unsigned int op,uint64_t epoch){
    Gg11Msg expected;memset(&expected,0,sizeof(expected));expected.magic=GG11_MAGIC;expected.op=op;
    expected.epoch=epoch;expected.target_index=GG11_NO_TARGET;return !memcmp(m,&expected,sizeof(expected));
}
static Gg11Reply gg11_reply(unsigned int op){
    Gg11Reply r;memset(&r,0,sizeof(r));r.magic=GG11_MAGIC;r.op=op;r.target_index=GG11_NO_TARGET;r.metrics.magic=GG_MAGIC;return r;
}
/* Returns 1 for a full packet, 0 EOF/fault. recvmsg closes malformed rights. */
static bool gg11_receive(int sock,void*data,GgWireRights*rights){
    for(;;){
        int n=gg_wire_receive(sock,data,sizeof(Gg11Msg),rights);if(n)return n>0;
        struct pollfd p={.fd=sock,.events=POLLIN};int ready;
        do{ready=poll(&p,1,-1);}while(ready<0&&errno==EINTR);
        if(ready<=0)return false;
    }
}
static int serve_scanout(int sock,int mem){
    static Gg g;GgExternal ext;gg_external_init(&ext);struct stat st;int result=0;
    if(fstat(mem,&st)||st.st_size<(off_t)GG_SHARED_HEAD||st.st_size>512ll*1024*1024)return 2;
    GgShared*sh=mmap(NULL,(size_t)st.st_size,PROT_READ|PROT_WRITE,MAP_SHARED,mem,0);
    if(sh==MAP_FAILED)return 2;
    if(sh->magic!=GG_MAGIC||!sh->w||!sh->h||sh->w>8192u||sh->h>8192u||gg_shared_size(sh->w,sh->h)>(uint64_t)st.st_size){munmap(sh,(size_t)st.st_size);return 2;}
    const uint32_t width=sh->w,height=sh->h;const size_t slot=(size_t)gg_frame_slot(width,height);
    uint32_t*frame=(uint32_t*)((uint8_t*)sh+GG_SHARED_HEAD),*under=(uint32_t*)((uint8_t*)frame+slot);
    uint32_t*outs[2]={(uint32_t*)((uint8_t*)under+slot),(uint32_t*)((uint8_t*)under+2u*slot)},*under2=(uint32_t*)((uint8_t*)under+3u*slot);
    GgReply hello;memset(&hello,0,sizeof(hello));hello.magic=GG_MAGIC;
    if(!gg_start_shared(&g,(int)width,(int)height,(int)gg_stride(width),mem,GG_SHARED_HEAD,slot)){
        hello.status=-1;snprintf(hello.note,sizeof(hello.note),"%.90s",g.error);(void)send(sock,&hello,sizeof(hello),MSG_NOSIGNAL);result=4;goto finish;}
    snprintf(hello.note,sizeof(hello.note),"%.52s%s; GG11",g.renderer,g.shared?"; shared":"; uploads");
    if(!send_hello(sock,&hello,&g)){result=3;goto finish;}
    for(;;){
        union {Gg11Msg draw;Gg11Bind bind;} packet;GgWireRights rights;
        if(!gg11_receive(sock,&packet,&rights))break;
        Gg11Msg*m=&packet.draw;Gg11Reply r=gg11_reply(m->op);bool quit=false;
        if(m->magic!=GG11_MAGIC){r.metrics.status=-EPROTO;}
        else if(m->op==GG11_BIND){
            r.epoch=packet.bind.epoch;r.target_kind=GG11_EXTERNAL;
            if(!gg_external_bind(&g,&ext,&packet.bind,&rights))r.metrics.status=-EINVAL;
        }else if(m->op==GG11_DRAW){
            r.epoch=m->epoch;r.lease=m->lease;r.serial=m->serial;r.target_kind=m->target_kind;r.target_index=m->target_index;r.metrics.serial=m->ui_serial;
            unsigned int allowed=GG_UPLOAD_FRAME|GG_UPLOAD_UNDER|GG_NEW_PANES|GG_UNDER_SECOND|GG_MEASURE|GG_READABLE|GG_DYNAMIC_LIGHT|GG_INTERACTIVE;
            bool external=m->target_kind==GG11_EXTERNAL;
            if(!external)allowed|=GG_OUT|GG_OUT_SECOND;
            bool valid=!rights.count&&!m->reserved&&!(m->flags&~allowed)&&m->ui_serial&&isfinite(m->azimuth)&&isfinite(m->height)&&isfinite(m->power)&&
                sh->magic==GG_MAGIC&&sh->w==width&&sh->h==height&&sh->pane_count<=GG_PANES;
            if(external)valid=valid&&ext.epoch&&m->epoch==ext.epoch&&m->target_index<ASP_TARGETS&&m->lease&&m->serial>ext.last_serial&&
                ext.last_lease[m->target_index]!=UINT64_MAX&&m->lease==ext.last_lease[m->target_index]+1;
            else valid=valid&&m->target_kind==GG11_COPY&&!m->epoch&&!m->lease&&!m->serial&&(m->flags&GG_OUT)&&m->target_index==((m->flags&GG_OUT_SECOND)?1u:0u);
            if(!valid)r.metrics.status=-EPROTO;
            else{
                uint64_t t0=now_us(),cpu0=thread_cpu_us();
                gg_view_pose(&g,sh,m->ui_serial);
                if(m->flags&GG_UPLOAD_UNDER)g.under_cur=m->flags&GG_UNDER_SECOND?1:0;
                if(m->flags&(GG_UPLOAD_FRAME|GG_UPLOAD_UNDER))gg_upload(&g,m->flags&GG_UPLOAD_FRAME?frame:NULL,m->flags&GG_UPLOAD_UNDER?(g.under_cur?under2:under):NULL,(m->flags&GG_NEW_PANES)&&!(m->flags&GG_READABLE)?(uint32_t*)((uint8_t*)sh+GG_SHARED_HEAD+GG_ROOM_SLOT*slot):NULL);
                g.lighting.moving=(m->flags&GG_INTERACTIVE)!=0;
                if(m->flags&(GG_NEW_PANES|GG_UPLOAD_UNDER)){g.lighting.native_valid=false;g.lighting.detail_valid=false;}
                if(m->flags&GG_NEW_PANES){
                    g.readable=(m->flags&GG_READABLE)!=0;
                    g.lighting.guide_valid=false;g.lighting.enabled=(m->flags&GG_DYNAMIC_LIGHT)!=0;
                }
                if(m->flags&GG_NEW_PANES)gg_panes(&g,sh->panes,(int)sh->pane_count);
                uint64_t t1=now_us();bool measured=(m->flags&GG_MEASURE)&&g.timer_ready;if(measured)gg_timer_begin(&g);
                if(external){
                    ext.last_lease[m->target_index]=m->lease;ext.last_serial=m->serial;
                    gg_draw_target(&g,&sh->look,m->azimuth,m->height,m->power,ext.body_fbo[m->target_index],0);
                    if(!gg_external_clamp(&g,&ext,m->target_index))r.metrics.status=-EIO;
                }else{g.out=(int)m->target_index;gg_draw(&g,&sh->look,m->azimuth,m->height,m->power);}
                if(measured)gg_timer_end();
                gg_glFinish();uint64_t tf=now_us();
                if(measured){r.metrics.gpu_timer_valid=gg_timer_result(&g,&r.metrics.gpu_ns);gg_timer_observe_frame(&g,r.metrics.gpu_ns,tf-t1,gg_skip==0);}
                if(!external&&!g.shared)gg_out(&g,outs[g.out]);
                GgGLenum err=gg_glGetError();if(err){r.metrics.status=-EIO;snprintf(g.error,sizeof(g.error),"GG11 draw GL 0x%x",err);}
                r.done_ns=gg_wire_ns();r.metrics.upload_us=(uint32_t)(t1-t0);r.metrics.draw_us=(uint32_t)(now_us()-t1);
                r.metrics.helper_cpu_us=(uint32_t)(thread_cpu_us()-cpu0);
            }
        }else if(m->op==GG11_UNBIND){
            r.epoch=m->epoch;
            if(rights.count||!ext.epoch||!gg11_control_valid(m,GG11_UNBIND,ext.epoch))r.metrics.status=-EPROTO;
            else{gg_glFinish();gg_external_close(&g,&ext);}
        }else if(m->op==GG11_QUIT){
            if(rights.count||!gg11_control_valid(m,GG11_QUIT,ext.epoch))r.metrics.status=-EPROTO;else quit=true;
        }else r.metrics.status=-EPROTO;
        gg_wire_rights_close(&rights);
        if(r.metrics.status){snprintf(r.metrics.note,sizeof(r.metrics.note),"%.90s",g.error[0]?g.error:"GG11 invalid packet");result=5;}
        if(!gg_wire_send(sock,&r,sizeof(r),NULL,0)){result=3;break;}
        if(quit||r.metrics.status)break;
    }
finish:
    if(g.context)gg_glFinish();
    gg_external_close(&g,&ext);gg_stop(&g);munmap(sh,(size_t)st.st_size);return result;
}
#endif
