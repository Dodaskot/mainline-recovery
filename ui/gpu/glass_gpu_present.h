/* The helper's frames on the panel without a copy through the CPU (2026-11-30; glReadPixels of a frame cost 14 ms on the
   phone). The panel shows one framebuffer (the kernel's fbdev one; the display daemon keeps DRM master and never flips):
   its GEM handle is asked of the card (GETFB2, which root may), exported as a dma-buf (PRIME) and imported into EGL as
   the texture of a framebuffer object. A frame is drawn into the renderer's back buffer and, at vblank, blitted into
   that texture by the GPU: about 2 ms for the whole screen, ahead of the scanline as the CPU's copy was. */
#ifndef A22X_GLASS_GPU_PRESENT_H
#define A22X_GLASS_GPU_PRESENT_H
#include <errno.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include "glass_gpu.h"
#if defined(MAINLINE_SHELL) && defined(__has_include)
#if __has_include(<libdrm/drm.h>)
#include <libdrm/drm.h>
#include <libdrm/drm_mode.h>
#include <libdrm/drm_fourcc.h>
#else
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <drm/drm_fourcc.h>
#endif
#else
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <drm/drm_fourcc.h>
#endif

typedef struct{int card,dmabuf;uint32_t handle;GgEGLImage image;GgGLuint tex,fbo;int w,h,top;}GgScan;

static bool gg_scan_open(Gg*g,GgScan*s,int card){
    memset(s,0,sizeof(*s));s->card=card;s->dmabuf=-1;
    if(!g->dmabuf){snprintf(g->error,sizeof(g->error),"EGL cannot import a dma-buf");return false;}
    uint32_t crtcs[16];struct drm_mode_card_res res;memset(&res,0,sizeof(res));
    if(ioctl(card,DRM_IOCTL_MODE_GETRESOURCES,&res)<0||!res.count_crtcs){snprintf(g->error,sizeof(g->error),"no CRTC (%s)",strerror(errno));return false;}
    uint32_t count=res.count_crtcs>16u?16u:res.count_crtcs;memset(&res,0,sizeof(res));res.count_crtcs=count;res.crtc_id_ptr=(uint64_t)(uintptr_t)crtcs;
    if(ioctl(card,DRM_IOCTL_MODE_GETRESOURCES,&res)<0){snprintf(g->error,sizeof(g->error),"no CRTC list (%s)",strerror(errno));return false;}
    uint32_t fb=0;
    for(uint32_t i=0;i<count&&i<res.count_crtcs&&!fb;i++){struct drm_mode_crtc c;memset(&c,0,sizeof(c));c.crtc_id=crtcs[i];
        if(!ioctl(card,DRM_IOCTL_MODE_GETCRTC,&c)&&c.mode_valid&&c.fb_id)fb=c.fb_id;}
    if(!fb){snprintf(g->error,sizeof(g->error),"no framebuffer on a CRTC");return false;}
    struct drm_mode_fb_cmd2 f;memset(&f,0,sizeof(f));f.fb_id=fb;
    if(ioctl(card,DRM_IOCTL_MODE_GETFB2,&f)<0||!f.handles[0]){snprintf(g->error,sizeof(g->error),"the framebuffer's handle is not given (%s)",strerror(errno));return false;}
    s->handle=f.handles[0];s->w=(int)f.width;s->h=(int)f.height;
    if(f.pixel_format!=DRM_FORMAT_XRGB8888&&f.pixel_format!=DRM_FORMAT_ARGB8888){snprintf(g->error,sizeof(g->error),"framebuffer format %.4s",(const char*)&f.pixel_format);return false;}
    struct drm_prime_handle ph;memset(&ph,0,sizeof(ph));ph.handle=s->handle;ph.flags=DRM_CLOEXEC|DRM_RDWR;
    if(ioctl(card,DRM_IOCTL_PRIME_HANDLE_TO_FD,&ph)<0){snprintf(g->error,sizeof(g->error),"no dma-buf of the framebuffer (%s)",strerror(errno));return false;}
    s->dmabuf=ph.fd;
    intptr_t at[]={GG_EGL_WIDTH,s->w,GG_EGL_HEIGHT,s->h,GG_EGL_LINUX_DRM_FOURCC_EXT,(intptr_t)DRM_FORMAT_XRGB8888,
        GG_EGL_DMA_BUF_PLANE0_FD_EXT,s->dmabuf,GG_EGL_DMA_BUF_PLANE0_OFFSET_EXT,(intptr_t)f.offsets[0],GG_EGL_DMA_BUF_PLANE0_PITCH_EXT,(intptr_t)f.pitches[0],GG_EGL_NONE};
    s->image=gg_eglCreateImage(g->display,NULL,GG_EGL_LINUX_DMA_BUF_EXT,NULL,at);
    if(!s->image){snprintf(g->error,sizeof(g->error),"EGL does not take the framebuffer's dma-buf (0x%x)",(unsigned)gg_eglGetError());return false;}
    gg_glGenTextures(1,&s->tex);gg_glBindTexture(GG_GL_TEXTURE_2D,s->tex);gg_glEGLImageTargetTexture2DOES(GG_GL_TEXTURE_2D,s->image);
    gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_MIN_FILTER,GG_GL_NEAREST);gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_MAG_FILTER,GG_GL_NEAREST);
    gg_glGenFramebuffers(1,&s->fbo);gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,s->fbo);gg_glFramebufferTexture2D(GG_GL_FRAMEBUFFER,GG_GL_COLOR_ATTACHMENT0,GG_GL_TEXTURE_2D,s->tex,0);
    if(gg_glCheckFramebufferStatus(GG_GL_FRAMEBUFFER)!=GG_GL_FRAMEBUFFER_COMPLETE){snprintf(g->error,sizeof(g->error),"the framebuffer's texture cannot be drawn into");return false;}
    s->top=(s->h-g->h)/2;if(s->top<0)s->top=0;
    return true;
}
/* The back buffer onto the panel: begun at vblank, the page centred as the CPU's presenter centres it. */
static bool gg_scan_show(Gg*g,GgScan*s){
    gg_glFlush();
    union drm_wait_vblank wait;memset(&wait,0,sizeof(wait));wait.request.type=_DRM_VBLANK_RELATIVE;wait.request.sequence=1;
    (void)ioctl(s->card,DRM_IOCTL_WAIT_VBLANK,&wait);
    gg_glBindFramebuffer(GG_GL_READ_FRAMEBUFFER,g->back_fbo);gg_glBindFramebuffer(GG_GL_DRAW_FRAMEBUFFER,s->fbo);
    /* the panel's memory runs top down, GL's rows bottom up: the page's rows are turned over on the way */
    int h=g->h<s->h?g->h:s->h,w=g->w<s->w?g->w:s->w;
    gg_glBlitFramebuffer(0,0,w,h,0,s->top+h,w,s->top,GG_GL_COLOR_BUFFER_BIT,GG_GL_NEAREST);
    gg_glFinish();
    gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->back_fbo);
    return true;
}
#endif
