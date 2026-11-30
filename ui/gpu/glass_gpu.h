/* Glass on the GPU (2026-11-29/30, the owner: the maximum effects' glass traced per ray on the GPU, live in the
   interface, for the recovery shell now and a Linux shell of our own later). The renderer of ui/gpu/glass_gpu.c's
   qualification, as a module: the interface (recovery_ui.c) and the tool (glass_gpu.c) both draw with it.

   Layers. The CPU draws the page as it always has, into FRAME; where a pane of glass begins it copies what lies under
   the pane into UNDER (the same place) and marks the pane's pixels wholly clear in their spare top byte (CLEAR = 255);
   everything drawn afterwards (the pane's text, icons, chips: its front surface) blends that byte down with its own
   alpha (native_canvas.h, canvas_blend). So for every pixel of a pane

       FRAME = front * (1 - clear) + UNDER * clear          (front already multiplied by its alpha)

   and the GPU lays GLASS (made from UNDER by the shader) between them exactly:

       shown = FRAME + clear * (GLASS - UNDER)

   with no second drawing of the content and no guess at its alpha. The glass never bends the front surface.

   A frame on the GPU: the page copied; the root panes' glass (containers, cards, bars); the buttons' shadows,
   multiplied; the buttons' glass. Instanced quads: a pixel is worked on by its own pane alone. When only the light
   moves, the CPU draws nothing and nothing is uploaded: the passes run again with the new light.

   EGL and OpenGL ES are opened at run time (dlopen): without them gg_start fails and the interface keeps its CPU glass. */
#ifndef A22X_GLASS_GPU_H
#define A22X_GLASS_GPU_H
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/dma-buf.h>
#include <linux/udmabuf.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void*GgEGLDisplay;typedef void*GgEGLConfig;typedef void*GgEGLContext;typedef void*GgEGLSurface;typedef void*GgEGLImage;typedef int32_t GgEGLint;
typedef unsigned int GgGLuint;typedef int GgGLint;typedef int GgGLsizei;typedef unsigned int GgGLenum;typedef float GgGLfloat;
#define GG_EGL_PLATFORM_SURFACELESS_MESA 0x31DD
#define GG_EGL_NONE 0x3038
#define GG_EGL_RENDERABLE_TYPE 0x3040
#define GG_EGL_OPENGL_ES3_BIT 0x0040
#define GG_EGL_SURFACE_TYPE 0x3033
#define GG_EGL_PBUFFER_BIT 0x0001
#define GG_EGL_OPENGL_ES_API 0x30A0
#define GG_EGL_CONTEXT_MAJOR_VERSION 0x3098
#define GG_EGL_EXTENSIONS 0x3055
#define GG_EGL_LINUX_DMA_BUF_EXT 0x3270
#define GG_EGL_WIDTH 0x3057
#define GG_EGL_HEIGHT 0x3056
#define GG_EGL_LINUX_DRM_FOURCC_EXT 0x3271
#define GG_EGL_DMA_BUF_PLANE0_FD_EXT 0x3272
#define GG_EGL_DMA_BUF_PLANE0_OFFSET_EXT 0x3273
#define GG_EGL_DMA_BUF_PLANE0_PITCH_EXT 0x3274
#define GG_GL_TEXTURE_2D 0x0DE1
#define GG_GL_RGBA 0x1908
#define GG_GL_RGBA8 0x8058
#define GG_GL_UNSIGNED_BYTE 0x1401
#define GG_GL_FLOAT 0x1406
#define GG_GL_TEXTURE_MIN_FILTER 0x2801
#define GG_GL_TEXTURE_MAG_FILTER 0x2800
#define GG_GL_TEXTURE_WRAP_S 0x2802
#define GG_GL_TEXTURE_WRAP_T 0x2803
#define GG_GL_LINEAR 0x2601
#define GG_GL_NEAREST 0x2600
#define GG_GL_CLAMP_TO_EDGE 0x812F
#define GG_GL_FRAMEBUFFER 0x8D40
#define GG_GL_READ_FRAMEBUFFER 0x8CA8
#define GG_GL_DRAW_FRAMEBUFFER 0x8CA9
#define GG_GL_COLOR_ATTACHMENT0 0x8CE0
#define GG_GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GG_GL_COLOR_BUFFER_BIT 0x00004000
#define GG_GL_VERTEX_SHADER 0x8B31
#define GG_GL_FRAGMENT_SHADER 0x8B30
#define GG_GL_COMPILE_STATUS 0x8B81
#define GG_GL_LINK_STATUS 0x8B82
#define GG_GL_TRIANGLES 0x0004
#define GG_GL_RENDERER 0x1F01
#define GG_GL_VERSION 0x1F02
#define GG_GL_TEXTURE0 0x84C0
#define GG_GL_BLEND 0x0BE2
#define GG_GL_ZERO 0
#define GG_GL_SRC_COLOR 0x0300
#define GG_GL_ARRAY_BUFFER 0x8892
#define GG_GL_DYNAMIC_DRAW 0x88E8
#define GG_GL_UNPACK_ROW_LENGTH 0x0CF2
#define GG_GL_SCISSOR_TEST 0x0C11
#define GG_GL_DEPTH_TEST 0x0B71
#define GG_GL_DEPTH_BUFFER_BIT 0x00000100
#define GG_GL_RENDERBUFFER 0x8D41
#define GG_GL_DEPTH_COMPONENT16 0x81A5
#define GG_GL_DEPTH_ATTACHMENT 0x8D00
#define GG_GL_LESS 0x0201
#define GG_GL_ALWAYS 0x0207

#define GG_FN(ret,name,args) static ret(*gg_##name)args;
#define GG_EGL_FNS \
    GG_FN(GgEGLDisplay,eglGetPlatformDisplay,(unsigned int,void*,const intptr_t*)) GG_FN(unsigned int,eglInitialize,(GgEGLDisplay,GgEGLint*,GgEGLint*)) \
    GG_FN(unsigned int,eglBindAPI,(unsigned int)) GG_FN(unsigned int,eglChooseConfig,(GgEGLDisplay,const GgEGLint*,GgEGLConfig*,GgEGLint,GgEGLint*)) \
    GG_FN(GgEGLContext,eglCreateContext,(GgEGLDisplay,GgEGLConfig,GgEGLContext,const GgEGLint*)) GG_FN(unsigned int,eglMakeCurrent,(GgEGLDisplay,GgEGLSurface,GgEGLSurface,GgEGLContext)) \
    GG_FN(const char*,eglQueryString,(GgEGLDisplay,GgEGLint)) GG_FN(unsigned int,eglTerminate,(GgEGLDisplay)) GG_FN(GgEGLint,eglGetError,(void)) \
    GG_FN(GgEGLImage,eglCreateImage,(GgEGLDisplay,GgEGLContext,unsigned int,void*,const intptr_t*)) GG_FN(unsigned int,eglDestroyImage,(GgEGLDisplay,GgEGLImage)) \
    GG_FN(unsigned int,eglDestroyContext,(GgEGLDisplay,GgEGLContext)) GG_FN(void*,eglGetProcAddress,(const char*))
#define GG_GL_FNS \
    GG_FN(void,glGenTextures,(GgGLsizei,GgGLuint*)) GG_FN(void,glBindTexture,(GgGLenum,GgGLuint)) GG_FN(void,glTexImage2D,(GgGLenum,GgGLint,GgGLint,GgGLsizei,GgGLsizei,GgGLint,GgGLenum,GgGLenum,const void*)) \
    GG_FN(void,glTexSubImage2D,(GgGLenum,GgGLint,GgGLint,GgGLint,GgGLsizei,GgGLsizei,GgGLenum,GgGLenum,const void*)) GG_FN(void,glPixelStorei,(GgGLenum,GgGLint)) \
    GG_FN(void,glTexParameteri,(GgGLenum,GgGLenum,GgGLint)) GG_FN(void,glGenFramebuffers,(GgGLsizei,GgGLuint*)) GG_FN(void,glBindFramebuffer,(GgGLenum,GgGLuint)) \
    GG_FN(void,glFramebufferTexture2D,(GgGLenum,GgGLenum,GgGLenum,GgGLuint,GgGLint)) GG_FN(GgGLenum,glCheckFramebufferStatus,(GgGLenum)) \
    GG_FN(GgGLuint,glCreateShader,(GgGLenum)) GG_FN(void,glShaderSource,(GgGLuint,GgGLsizei,const char*const*,const GgGLint*)) GG_FN(void,glCompileShader,(GgGLuint)) \
    GG_FN(void,glGetShaderiv,(GgGLuint,GgGLenum,GgGLint*)) GG_FN(void,glGetShaderInfoLog,(GgGLuint,GgGLsizei,GgGLsizei*,char*)) GG_FN(GgGLuint,glCreateProgram,(void)) \
    GG_FN(void,glAttachShader,(GgGLuint,GgGLuint)) GG_FN(void,glBindAttribLocation,(GgGLuint,GgGLuint,const char*)) GG_FN(void,glLinkProgram,(GgGLuint)) GG_FN(void,glGetProgramiv,(GgGLuint,GgGLenum,GgGLint*)) \
    GG_FN(void,glGetProgramInfoLog,(GgGLuint,GgGLsizei,GgGLsizei*,char*)) GG_FN(void,glUseProgram,(GgGLuint)) GG_FN(GgGLint,glGetUniformLocation,(GgGLuint,const char*)) \
    GG_FN(void,glUniform1i,(GgGLint,GgGLint)) GG_FN(void,glUniform1f,(GgGLint,GgGLfloat)) GG_FN(void,glUniform2f,(GgGLint,GgGLfloat,GgGLfloat)) GG_FN(void,glUniform3f,(GgGLint,GgGLfloat,GgGLfloat,GgGLfloat)) \
    GG_FN(void,glUniform4f,(GgGLint,GgGLfloat,GgGLfloat,GgGLfloat,GgGLfloat)) \
    GG_FN(void,glViewport,(GgGLint,GgGLint,GgGLsizei,GgGLsizei)) GG_FN(void,glDrawArrays,(GgGLenum,GgGLint,GgGLsizei)) GG_FN(void,glFinish,(void)) GG_FN(void,glFlush,(void)) GG_FN(void,glActiveTexture,(GgGLenum)) \
    GG_FN(void,glReadPixels,(GgGLint,GgGLint,GgGLsizei,GgGLsizei,GgGLenum,GgGLenum,void*)) GG_FN(const unsigned char*,glGetString,(GgGLenum)) \
    GG_FN(void,glGenVertexArrays,(GgGLsizei,GgGLuint*)) GG_FN(void,glBindVertexArray,(GgGLuint)) \
    GG_FN(void,glDrawArraysInstanced,(GgGLenum,GgGLint,GgGLsizei,GgGLsizei)) GG_FN(void,glEnable,(GgGLenum)) GG_FN(void,glDisable,(GgGLenum)) GG_FN(void,glBlendFunc,(GgGLenum,GgGLenum)) \
    GG_FN(void,glBlitFramebuffer,(GgGLint,GgGLint,GgGLint,GgGLint,GgGLint,GgGLint,GgGLint,GgGLint,unsigned int,GgGLenum)) \
    GG_FN(void,glGenBuffers,(GgGLsizei,GgGLuint*)) GG_FN(void,glBindBuffer,(GgGLenum,GgGLuint)) GG_FN(void,glBufferData,(GgGLenum,intptr_t,const void*,GgGLenum)) \
    GG_FN(void,glVertexAttribPointer,(GgGLuint,GgGLint,GgGLenum,unsigned char,GgGLsizei,const void*)) GG_FN(void,glEnableVertexAttribArray,(GgGLuint)) \
    GG_FN(void,glVertexAttribDivisor,(GgGLuint,GgGLuint)) GG_FN(GgGLenum,glGetError,(void)) \
    GG_FN(void,glGenRenderbuffers,(GgGLsizei,GgGLuint*)) GG_FN(void,glBindRenderbuffer,(GgGLenum,GgGLuint)) GG_FN(void,glRenderbufferStorage,(GgGLenum,GgGLenum,GgGLsizei,GgGLsizei)) \
    GG_FN(void,glFramebufferRenderbuffer,(GgGLenum,GgGLenum,GgGLenum,GgGLuint)) GG_FN(void,glDepthFunc,(GgGLenum)) GG_FN(void,glDepthMask,(unsigned char)) \
    GG_FN(void,glClear,(unsigned int)) GG_FN(void,glClearDepthf,(GgGLfloat))
GG_EGL_FNS GG_GL_FNS
static void(*gg_glEGLImageTargetTexture2DOES)(GgGLenum,void*);
#undef GG_FN

#include "glass_gpu_proto.h"

typedef struct{
    void*egl_lib,*gl_lib;GgEGLDisplay display;GgEGLContext context;bool started,dmabuf;
    bool root_variant;            /* while the root panes' variant of the glass shader is compiled */
    bool shared;int shared_fd[4];GgEGLImage shared_image[4];   /* FRAME, UNDER and the OUTs are the interface's own memory, imported: no upload, no read back */
    GgGLuint out_tex[2],out_fbo[2];int out;                    /* the two OUTs as what is drawn into, and which this frame goes to */
    int stride;float flip;        /* a row of the shared frames, pixels; -1: drawn top down, straight into OUT */
    int w,h;
    GgGLuint frame,under,back,back_fbo,frame_fbo,scan_tex,scan_fbo,vao,vbo;GgEGLImage scan_image;
    GgGLuint prog_copy,prog_shadow,prog_glass,prog_root;
    GgGLint u_light[3],u_power[3],u_spread[3];
    GgGLint u_env0[3],u_env1[3],u_mat0[3],u_mat1[3],u_mat2[3],u_mat3[3],u_eta[2],u_shadow;
    char renderer[96],version[64],error[160];
    int roots,buttons;            /* the vertex buffer holds the roots, then the buttons */
}Gg;

/* The panes' vertex attributes: box, clip, prm, tint, glow, and (body, band, rim, hot). */
#define GG_ATTRS 6u
static const size_t gg_attr_offset[GG_ATTRS]={0,16,32,48,64,80};
static bool gg_load(Gg*g){
    g->egl_lib=dlopen("libEGL.so.1",RTLD_NOW|RTLD_LOCAL);g->gl_lib=dlopen("libGLESv2.so.2",RTLD_NOW|RTLD_LOCAL);
    if(!g->egl_lib||!g->gl_lib){snprintf(g->error,sizeof(g->error),"no EGL/GLES library: %s",dlerror());return false;}
#define GG_FN(ret,name,args) if(!(gg_##name=(ret(*)args)dlsym(g->egl_lib,#name))){snprintf(g->error,sizeof(g->error),"%s missing",#name);return false;}
    GG_EGL_FNS
#undef GG_FN
#define GG_FN(ret,name,args) if(!(gg_##name=(ret(*)args)dlsym(g->gl_lib,#name))){snprintf(g->error,sizeof(g->error),"%s missing",#name);return false;}
    GG_GL_FNS
#undef GG_FN
    gg_glEGLImageTargetTexture2DOES=(void(*)(GgGLenum,void*))gg_eglGetProcAddress("glEGLImageTargetTexture2DOES");
    return true;
}

/* One quad a pane (instanced); for a shadow (SPREAD 1) four strips round it, as far as the shadow reaches. The pane's data
   go on flat, and what is the same all over its flat middle is worked out here, once a pane and not once a pixel: the
   glass there is UNDER * FLAT_A + FLAT_B (what its colour absorbs over its thickness, its own colour, the room
   mirrored by a level face); the wide highlight is added per pixel. */
static const char*GG_VS="#version 300 es\n"
    "layout(location=0) in vec4 a_box;layout(location=1) in vec4 a_clip;layout(location=2) in vec4 a_prm;layout(location=3) in vec4 a_tint;layout(location=4) in vec4 a_glow;layout(location=5) in vec4 a_look;\n"
    "uniform vec2 res;uniform float spread,flip,power;uniform vec3 L,env0,env1;uniform vec4 mat0,mat1,matb,matc;\n"
    "out vec2 uv;flat out vec4 box,prm,tint,glow,look;flat out vec3 flat_a,flat_b,sig;\n"
    "void main(){int v=gl_VertexID%6,part=gl_VertexID/6;vec2 c=vec2(float(v==1||v==2||v==4),float(v>=2&&v!=3));\n"
    "  float el=asin(clamp(L.z,.05,1.)),up=a_glow.a*cos(el)/max(sin(el),.25),reach=spread*(up+8.+up*.65+2.);\n"
    "  vec4 b=a_box+vec4(-reach,-reach,reach,reach);\n"
    "  if(spread>0.){vec4 in_=a_box+vec4(a_prm.x,a_prm.x,-a_prm.x,-a_prm.x);\n"
    "    if(part==0)b.w=in_.y;else if(part==1)b.y=in_.w;else if(part==2){b.y=in_.y;b.w=in_.w;b.z=in_.x;}else{b.y=in_.y;b.w=in_.w;b.x=in_.z;}}\n"
    "  b=vec4(max(b.xy,a_clip.xy),min(b.zw,a_clip.zw));b.zw=max(b.zw,b.xy);vec2 p=mix(b.xy,b.zw,c);\n"
    "  box=a_box;prm=a_prm;tint=a_tint;glow=a_glow;look=a_look;\n"
    "  float T=a_prm.y*a_prm.z;sig=-log(clamp(a_tint.rgb,.02,1.))/max(T,1.)*a_tint.a;\n"
    "  float sky=.5+.5*L.z;vec3 trans=exp(-sig*T);\n"
    "  flat_a=trans*(1.-a_look.x)*(1.-mat0.x);\n"
    "  flat_b=(a_tint.rgb*a_look.x)*(1.-mat0.x)+mix(env0,env1,sky*sky)*mat0.x;\n"
    "  uv=p/res;gl_Position=vec4(p.x/res.x*2.-1.,(1.-p.y/res.y*2.)*flip,0.,1.);}\n";
/* The page as the CPU drew it (its bytes are B G R x). */
static const char*GG_COPY_VS="#version 300 es\n"
    "uniform float flip;out vec2 uv;void main(){vec2 p=vec2(float((gl_VertexID<<1)&2),float(gl_VertexID&2));uv=vec2(p.x,1.-p.y);gl_Position=vec4(p.x*2.-1.,(p.y*2.-1.)*flip,0.,1.);}\n";
static const char*GG_COPY_FS=
    "precision mediump float;in vec2 uv;out vec4 o;uniform sampler2D frame;void main(){o=vec4(PX(texture(frame,uv)).rgb,1.);}\n";
/* A button's shadow on the page, cast away from the light; multiplied in. */
static const char*GG_SHADOW_FS="#version 300 es\n"
    "precision highp float;\n"
    "in vec2 uv;flat in vec4 box,prm,tint,glow,look;out vec4 o;\n"
    "uniform vec2 res;uniform vec3 L;uniform float shadow;\n"
    "float sdb(vec2 p,vec4 b,float r){vec2 c=(b.xy+b.zw)*.5,h=(b.zw-b.xy)*.5-r,q=abs(p-c)-h;return length(max(q,0.))+min(max(q.x,q.y),0.)-r;}\n"
    "void main(){vec2 p=uv*res;float self=sdb(p,box,prm.x);if(self<0.){o=vec4(1.);return;}\n"
    "  vec2 lxy=normalize(L.xy);float el=asin(clamp(L.z,.05,1.)),up=glow.a*cos(el)/max(sin(el),.25),blur=8.+up*.65;\n"
    "  float s=(1.-smoothstep(-blur,blur,sdb(p+lxy*up,box,prm.x)))*smoothstep(0.,2.,self);\n"
    "  o=vec4(1.-s*shadow*mix(vec3(1.),1.-tint.rgb*.6,.6),1.);}\n";
/* A pane's glass: UNDER bent per colour through a slab with a rounded rim (Snell, Cauchy), Beer-Lambert in the glass's
   colour and the glass's own colour, Fresnel with the room mirrored, the light's glint, the caustic on the far rim, the
   edge's line, the wide highlight toward the light; then the pane's front surface back over it:
   FRAME + clear * (GLASS - UNDER). The flat middle, most of a pane, takes the vertex shader's two constants. What the
   rim adds to the flat's light is less the flat's own share of it, so no line shows where the rim meets the flat. */
static const char*GG_GLASS_FS=
    "precision highp float;precision mediump sampler2D;\n"
    "in vec2 uv;flat in vec4 box,prm;flat in mediump vec4 tint,glow,look;flat in mediump vec3 flat_a,flat_b;flat in vec3 sig;out mediump vec4 o;\n"
    "uniform sampler2D frame,under;uniform vec2 res;uniform vec3 L;uniform float power;\n"   /* the vertex shader's too: the same precision */
    "uniform vec3 env0,env1,eta;uniform vec4 mat0,mat1,matb,matc;\n"   /* mat0: fresnel0 glint sheen caustic; mat1: rim edge_dark band shade; matb: band_at band_soft inner band_near; matc: wall */
    "float sdb(vec2 p,vec4 b,float r,out vec2 g){vec2 c=(b.xy+b.zw)*.5,h=(b.zw-b.xy)*.5-r,q=abs(p-c)-h;"
    "  vec2 s=sign(p-c);vec2 m=max(q,0.);float out_=length(m);float in_=min(max(q.x,q.y),0.);"
    "  if(out_>0.)g=s*m/out_;else g=(q.x>q.y)?vec2(s.x,0.):vec2(0.,s.y);return out_+in_-r;}\n"
    "void main(){\n"
    "  vec2 p=uv*res,g;float d=-sdb(p,box,prm.x,g);\n"
    "  mediump vec4 fr=PX(texture(frame,uv));\n"
    "#ifdef ROOT\n"
    "  if(d<0.){o=vec4(fr.rgb,1.);return;}\n"
    "#else\n"
    "  if(d<0.){discard;}\n"
    "#endif\n"
    "  mediump vec3 un=PX(texture(under,uv)).rgb;\n"
    "  float B=prm.y;vec2 lxy=normalize(L.xy);\n"
    /* the wide highlight: across the pane toward the light (t 0 at its middle, 1 at its edge), and the far half a little darker */
    "  mediump float t=dot((p-(box.xy+box.zw)*.5)/((box.zw-box.xy)*.5),lxy);\n"
    /* it hugs the lit rim: strongest where the top face begins, fading inward over a share of the pane's smaller side */
    "  mediump float wide=-mat1.w*smoothstep(.1,1.2,-t);\n"
    "  if(t>matb.x){mediump float side=min(box.z-box.x,box.w-box.y);wide+=look.y*mat1.z*smoothstep(matb.x,matb.x+matb.y,t)*exp(-max(d-B,0.)/(matb.w*side))*power;}\n"
    "  if(d>=B){o=vec4(fr.rgb+fr.a*(un*(flat_a-1.)+flat_b+wide),1.);return;}\n"
    "  float T=B*prm.z;float el=asin(clamp(L.z,.05,1.));\n"
    "  vec3 Hh=normalize(vec3(lxy*cos(el),sin(el))+vec3(0.,0.,1.));\n"
    /* the rim: a quarter superellipse (k 2.5) from the edge to the flat */
    "  float q=1.-d/B,qk=q*q*sqrt(q),base=max(1.-qk,1e-4),root=pow(base,.4),hh=T*root;\n"
    "  float slope=min(T/B*q*sqrt(q)*root/base,6.);\n"
    "  vec3 N=normalize(vec3(g*slope,1.)),V=vec3(0.,0.,-1.);\n"
    "  vec3 Rr=refract(V,N,eta.r),Rg=refract(V,N,eta.g),Rb=refract(V,N,eta.b);vec2 inv=1./res;mediump vec3 col;\n"
    "  col.r=PX(texture(under,uv+Rr.xy*(hh/max(-Rr.z,.05))*inv)).r;\n"
    "  float path=hh/max(-Rg.z,.05);col.g=texture(under,uv+Rg.xy*path*inv).g;\n"
    "  col.b=PX(texture(under,uv+Rb.xy*(hh/max(-Rb.z,.05))*inv)).b;\n"
    "  mediump float m1=1.-N.z,m2=m1*m1,F=mat0.x+(1.-mat0.x)*m2*m2*m1;\n"
    "  vec3 Rf=reflect(V,N);mediump float sky=.5+.5*dot(normalize(Rf+vec3(0.,0.,.2)),normalize(vec3(lxy,L.z)));\n"
    "  float nh=max(dot(N,Hh),0.),n0=Hh.z;\n"
    "  mediump float far=max(dot(-g,lxy),0.),bd=(d/B-.35)/.22,fq=far*far,caus=fq*fq*exp(-bd*bd)*2.7;\n"
    "  mediump vec3 cc=mix(glow.rgb,vec3(1.,.95,.86),clamp(caus-.6,0.,1.));\n"
    "  mediump float lit=max(dot(g,lxy),0.);\n"
    "  mediump vec3 edge=mix(glow.rgb,vec3(1.),.35+.65*lit)*(smoothstep(2.2,0.,d)*(.35+.65*lit)*power*mat1.x*look.z);\n"
    /* a thick slab's second contour, where its top face begins (white toward the light, the glass's colour away from
       it), and its side wall a little lighter than its face */
    "  mediump float ic=(d-(B-3.))/1.5,inner=exp(-ic*ic)*matb.z*look.z*power,wall=matc.x*(1.-smoothstep(B*.6,B,d));\n"
    "  mediump vec3 extra=cc*(caus*power*mat0.w*look.w)+edge+mix(glow.rgb,vec3(1.),.25+.75*lit)*(inner*(.05+.95*lit*lit+.22*far))+vec3(wall)-vec3(smoothstep(2.4,.8,d)*mat1.y);\n"
    "  float n2=nh*nh,n4=n2*n2,n8=n4*n4,n16=n8*n8,n32=n16*n16,n64=n32*n32,n128=n64*n64;\n"
    "  float f2=n0*n0,f4=f2*f2,f8=f4*f4,f16=f8*f8,f32=f16*f16,f64=f32*f32,f128=f64*f64;\n"
    "  col*=exp(-sig*path);\n"
    "  col=mix(col,tint.rgb,look.x);\n"
    "  col=mix(col,mix(env0,env1,sky*sky),F)+max(n128*n32-f128*f32,0.)*mat0.y*power+max(n16*n8-f16*f8,0.)*mat0.z*power+extra+wide;\n"
    "  col=clamp(col,0.,1.);\n"
    "  o=vec4(fr.rgb+fr.a*(col-un),1.);}\n";
/* The frames' texels: uploaded, their bytes B G R x are read as r g b a and turned here; imported as dma-bufs they come
   in their own order. */
static const char*gg_px_define(const Gg*g){
    if(g->root_variant)return g->shared?"#version 300 es\n#define PX(t) (t)\n#define ROOT 1\n":"#version 300 es\n#define PX(t) (t).bgra\n#define ROOT 1\n";
    return g->shared?"#version 300 es\n#define PX(t) (t)\n":"#version 300 es\n#define PX(t) (t).bgra\n";}
static GgGLuint gg_shader(Gg*g,GgGLenum type,const char*body){
    const char*src[2]={body,body};int parts=1;
    if(strncmp(body,"#version",8)){src[0]=gg_px_define(g);src[1]=body;parts=2;}
    GgGLuint s=gg_glCreateShader(type);gg_glShaderSource(s,parts,src,NULL);gg_glCompileShader(s);GgGLint ok=0;gg_glGetShaderiv(s,GG_GL_COMPILE_STATUS,&ok);
    if(!ok){char log[1024];gg_glGetShaderInfoLog(s,sizeof(log),NULL,log);snprintf(g->error,sizeof(g->error),"shader: %.140s",log);fprintf(stderr,"glass_gpu: %s shader: %s\n",type==GG_GL_VERTEX_SHADER?"vertex":"fragment",log);return 0;}
    return s;
}
static GgGLuint gg_program(Gg*g,const char*vs,const char*fs){
    GgGLuint v=gg_shader(g,GG_GL_VERTEX_SHADER,vs),f=gg_shader(g,GG_GL_FRAGMENT_SHADER,fs);if(!v||!f)return 0;
    GgGLuint p=gg_glCreateProgram();gg_glAttachShader(p,v);gg_glAttachShader(p,f);gg_glLinkProgram(p);GgGLint ok=0;gg_glGetProgramiv(p,GG_GL_LINK_STATUS,&ok);
    if(!ok){char log[1024];gg_glGetProgramInfoLog(p,sizeof(log),NULL,log);snprintf(g->error,sizeof(g->error),"link: %.140s",log);return 0;}
    return p;
}
static GgGLuint gg_texture(int w,int h,const void*pixels,GgGLenum filter){
    GgGLuint t;gg_glGenTextures(1,&t);gg_glBindTexture(GG_GL_TEXTURE_2D,t);gg_glTexImage2D(GG_GL_TEXTURE_2D,0,GG_GL_RGBA8,w,h,0,GG_GL_RGBA,GG_GL_UNSIGNED_BYTE,pixels);
    gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_MIN_FILTER,(GgGLint)filter);gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_MAG_FILTER,(GgGLint)filter);
    gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_WRAP_S,GG_GL_CLAMP_TO_EDGE);gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_WRAP_T,GG_GL_CLAMP_TO_EDGE);
    return t;
}
static void gg_stop(Gg*g){
    if(g->display){if(g->context){gg_eglMakeCurrent(g->display,NULL,NULL,NULL);gg_eglDestroyContext(g->display,g->context);}gg_eglTerminate(g->display);}
    g->display=NULL;g->context=NULL;g->started=false;
}
/* A context with no window system (through the GPU's render node), the textures of a W x H page, the programs. */
static bool gg_share(Gg*g,int memfd,uint64_t first,uint64_t slot);
static void gg_shared_sync(Gg*g,int which,bool cpu_wrote);
/* MEMFD (or -1): the interface's shared memory, whose FRAME and UNDER slots (SLOT bytes each, the first at FIRST) are
   imported as the textures when the kernel and EGL allow it. */
static bool gg_start_shared(Gg*g,int w,int h,int stride,int memfd,uint64_t first,uint64_t slot){
    memset(g,0,sizeof(*g));g->w=w;g->h=h;g->stride=stride;g->flip=1.f;g->shared_fd[0]=g->shared_fd[1]=g->shared_fd[2]=g->shared_fd[3]=-1;
    if(!gg_load(g))return false;
    g->display=gg_eglGetPlatformDisplay(GG_EGL_PLATFORM_SURFACELESS_MESA,NULL,NULL);GgEGLint maj,min;
    if(!g->display||!gg_eglInitialize(g->display,&maj,&min)){snprintf(g->error,sizeof(g->error),"no EGL display (0x%x)",(unsigned)gg_eglGetError());g->display=NULL;return false;}
    gg_eglBindAPI(GG_EGL_OPENGL_ES_API);
    GgEGLint want[]={GG_EGL_RENDERABLE_TYPE,GG_EGL_OPENGL_ES3_BIT,GG_EGL_SURFACE_TYPE,GG_EGL_PBUFFER_BIT,GG_EGL_NONE},count=0;GgEGLConfig cfg=NULL;
    if(!gg_eglChooseConfig(g->display,want,&cfg,1,&count)||!count){GgEGLint any[]={GG_EGL_RENDERABLE_TYPE,GG_EGL_OPENGL_ES3_BIT,GG_EGL_NONE};gg_eglChooseConfig(g->display,any,&cfg,1,&count);}
    GgEGLint ctxa[]={GG_EGL_CONTEXT_MAJOR_VERSION,3,GG_EGL_NONE};g->context=gg_eglCreateContext(g->display,count?cfg:NULL,NULL,ctxa);
    if(!g->context||!gg_eglMakeCurrent(g->display,NULL,NULL,g->context)){snprintf(g->error,sizeof(g->error),"no GLES 3 context (0x%x)",(unsigned)gg_eglGetError());gg_stop(g);return false;}
    const char*ext=gg_eglQueryString(g->display,GG_EGL_EXTENSIONS);g->dmabuf=ext&&strstr(ext,"EGL_EXT_image_dma_buf_import")&&gg_glEGLImageTargetTexture2DOES;
    snprintf(g->renderer,sizeof(g->renderer),"%s",(const char*)gg_glGetString(GG_GL_RENDERER));snprintf(g->version,sizeof(g->version),"%s",(const char*)gg_glGetString(GG_GL_VERSION));
    g->shared=memfd>=0&&g->dmabuf&&gg_share(g,memfd,first,slot);
    if(!g->shared){g->frame=gg_texture(w,h,NULL,GG_GL_NEAREST);g->under=gg_texture(w,h,NULL,GG_GL_LINEAR);g->back=gg_texture(w,h,NULL,GG_GL_NEAREST);}
    bool complete=true;
    if(g->shared)for(int k=0;k<2;k++){gg_glGenFramebuffers(1,&g->out_fbo[k]);gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->out_fbo[k]);gg_glFramebufferTexture2D(GG_GL_FRAMEBUFFER,GG_GL_COLOR_ATTACHMENT0,GG_GL_TEXTURE_2D,g->out_tex[k],0);
        if(gg_glCheckFramebufferStatus(GG_GL_FRAMEBUFFER)!=GG_GL_FRAMEBUFFER_COMPLETE)complete=false;}
    gg_glGenFramebuffers(1,&g->back_fbo);gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->back_fbo);
    if(!g->shared){gg_glFramebufferTexture2D(GG_GL_FRAMEBUFFER,GG_GL_COLOR_ATTACHMENT0,GG_GL_TEXTURE_2D,g->back,0);complete=gg_glCheckFramebufferStatus(GG_GL_FRAMEBUFFER)==GG_GL_FRAMEBUFFER_COMPLETE;}
    if(!complete){
        if(!g->shared){snprintf(g->error,sizeof(g->error),"framebuffer incomplete");gg_stop(g);return false;}
        /* an OUT cannot be drawn into after all: plain textures, uploads and a read back */
        fprintf(stderr,"glass_gpu: the shared OUT frames are no render targets: frames are uploaded and read back\n");
        for(int k=0;k<4;k++){gg_eglDestroyImage(g->display,g->shared_image[k]);close(g->shared_fd[k]);g->shared_image[k]=NULL;g->shared_fd[k]=-1;}
        g->shared=false;g->flip=1.f;g->frame=gg_texture(w,h,NULL,GG_GL_NEAREST);g->under=gg_texture(w,h,NULL,GG_GL_LINEAR);g->back=gg_texture(w,h,NULL,GG_GL_NEAREST);
        gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->back_fbo);gg_glFramebufferTexture2D(GG_GL_FRAMEBUFFER,GG_GL_COLOR_ATTACHMENT0,GG_GL_TEXTURE_2D,g->back,0);
        if(gg_glCheckFramebufferStatus(GG_GL_FRAMEBUFFER)!=GG_GL_FRAMEBUFFER_COMPLETE){snprintf(g->error,sizeof(g->error),"framebuffer incomplete");gg_stop(g);return false;}
    }
    g->prog_copy=gg_program(g,GG_COPY_VS,GG_COPY_FS);g->prog_shadow=gg_program(g,GG_VS,GG_SHADOW_FS);g->root_variant=false;g->prog_glass=gg_program(g,GG_VS,GG_GLASS_FS);
    g->root_variant=true;g->prog_root=gg_program(g,GG_VS,GG_GLASS_FS);g->root_variant=false;
    if(!g->prog_copy||!g->prog_shadow||!g->prog_glass||!g->prog_root){gg_stop(g);return false;}
    gg_glGenVertexArrays(1,&g->vao);gg_glBindVertexArray(g->vao);gg_glGenBuffers(1,&g->vbo);gg_glBindBuffer(GG_GL_ARRAY_BUFFER,g->vbo);
    for(GgGLuint k=0;k<GG_ATTRS;k++){gg_glEnableVertexAttribArray(k);gg_glVertexAttribPointer(k,4,GG_GL_FLOAT,0,(GgGLsizei)sizeof(GgPane),(const void*)(uintptr_t)gg_attr_offset[k]);gg_glVertexAttribDivisor(k,1);}
    gg_glUseProgram(g->prog_copy);gg_glUniform1i(gg_glGetUniformLocation(g->prog_copy,"frame"),0);gg_glUniform1f(gg_glGetUniformLocation(g->prog_copy,"flip"),g->flip);
    GgGLuint ps[3]={g->prog_shadow,g->prog_glass,g->prog_root};
    for(int k=0;k<3;k++){gg_glUseProgram(ps[k]);gg_glUniform2f(gg_glGetUniformLocation(ps[k],"res"),(float)w,(float)h);gg_glUniform1f(gg_glGetUniformLocation(ps[k],"flip"),g->flip);
        g->u_light[k]=gg_glGetUniformLocation(ps[k],"L");g->u_power[k]=gg_glGetUniformLocation(ps[k],"power");g->u_spread[k]=gg_glGetUniformLocation(ps[k],"spread");
        g->u_env0[k]=gg_glGetUniformLocation(ps[k],"env0");g->u_env1[k]=gg_glGetUniformLocation(ps[k],"env1");g->u_mat0[k]=gg_glGetUniformLocation(ps[k],"mat0");g->u_mat1[k]=gg_glGetUniformLocation(ps[k],"mat1");g->u_mat2[k]=gg_glGetUniformLocation(ps[k],"matb");g->u_mat3[k]=gg_glGetUniformLocation(ps[k],"matc");
        if(k){gg_glUniform1i(gg_glGetUniformLocation(ps[k],"frame"),0);gg_glUniform1i(gg_glGetUniformLocation(ps[k],"under"),1);g->u_eta[k-1]=gg_glGetUniformLocation(ps[k],"eta");}}
    g->u_shadow=gg_glGetUniformLocation(g->prog_shadow,"shadow");
    gg_glViewport(0,0,w,h);g->started=true;return true;
}
static bool gg_start(Gg*g,int w,int h){return gg_start_shared(g,w,h,w,-1,0,0);}
/* The page and what lies under its panes, as the CPU drew them (W x H pixels of B G R clear, rows top down): uploaded,
   or, shared, only made the GPU's to read (the CPU's caches written out). */
static void gg_upload(Gg*g,const uint32_t*frame,const uint32_t*under){
    if(g->shared){if(frame)gg_shared_sync(g,0,true);if(under)gg_shared_sync(g,1,true);return;}
    gg_glActiveTexture(GG_GL_TEXTURE0);gg_glPixelStorei(GG_GL_UNPACK_ROW_LENGTH,g->stride);
    if(frame){gg_glBindTexture(GG_GL_TEXTURE_2D,g->frame);gg_glTexSubImage2D(GG_GL_TEXTURE_2D,0,0,0,g->w,g->h,GG_GL_RGBA,GG_GL_UNSIGNED_BYTE,frame);}
    if(under){gg_glBindTexture(GG_GL_TEXTURE_2D,g->under);gg_glTexSubImage2D(GG_GL_TEXTURE_2D,0,0,0,g->w,g->h,GG_GL_RGBA,GG_GL_UNSIGNED_BYTE,under);}
}
/* The panes of the page, in the order the page drew them: the roots first in the buffer, then the buttons. */
static void gg_panes(Gg*g,const GgPane*panes,int count){
    static GgPane sorted[GG_PANES];int n=0;g->roots=g->buttons=0;
    for(int i=0;i<count&&n<GG_PANES;i++)if(panes[i].kind<.5f){sorted[n++]=panes[i];g->roots++;}
    for(int i=0;i<count&&n<GG_PANES;i++)if(panes[i].kind>=.5f){sorted[n++]=panes[i];g->buttons++;}
    gg_glBindBuffer(GG_GL_ARRAY_BUFFER,g->vbo);gg_glBufferData(GG_GL_ARRAY_BUFFER,(intptr_t)((size_t)n*sizeof(GgPane)),sorted,GG_GL_DYNAMIC_DRAW);
}
/* The frame into the back buffer: the page, the roots' glass, the buttons' shadows and glass, lit from the light at
   AZIMUTH (degrees, 0 up the screen, clockwise) and HEIGHT (degrees over the screen), POWER strong. */
static int gg_skip;  /* a measurement's switch: passes left out (1 the page, 2 the roots, 4 the shadows, 8 the buttons) */
static void gg_draw(Gg*g,const GgLook*look,float azimuth,float height,float power){
    float az=azimuth*3.14159265f/180.f,el=height*3.14159265f/180.f,lx=sinf(az)*cosf(el),ly=-cosf(az)*cosf(el),lz=sinf(el);
    gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->shared?g->out_fbo[g->out]:g->back_fbo);gg_glViewport(0,0,g->w,g->h);gg_glDisable(GG_GL_BLEND);
    gg_glActiveTexture(GG_GL_TEXTURE0+1);gg_glBindTexture(GG_GL_TEXTURE_2D,g->under);gg_glActiveTexture(GG_GL_TEXTURE0);gg_glBindTexture(GG_GL_TEXTURE_2D,g->frame);
    gg_glBindVertexArray(g->vao);gg_glBindBuffer(GG_GL_ARRAY_BUFFER,g->vbo);
    float abbe=90.f-70.f*look->dispersion,nd=1.52f,dn=(nd-1.f)/abbe,Bc=dn/(1.f/(.4861f*.4861f)-1.f/(.6563f*.6563f)),Ac=nd-Bc/(.5876f*.5876f);
    GgGLuint ps[3]={g->prog_shadow,g->prog_glass,g->prog_root};
    for(int k=0;k<3;k++){gg_glUseProgram(ps[k]);gg_glUniform3f(g->u_light[k],lx,ly,lz);gg_glUniform1f(g->u_power[k],power);gg_glUniform1f(g->u_spread[k],k?0.f:1.f);
        gg_glUniform3f(g->u_env0[k],look->env_dark[0],look->env_dark[1],look->env_dark[2]);gg_glUniform3f(g->u_env1[k],look->env_light[0],look->env_light[1],look->env_light[2]);
        gg_glUniform4f(g->u_mat0[k],look->fresnel0,look->glint,look->sheen,look->caustic);gg_glUniform4f(g->u_mat1[k],look->rim,look->edge_dark,look->band,look->shade);
        gg_glUniform4f(g->u_mat2[k],look->band_at,look->band_soft,look->inner,look->band_near);gg_glUniform4f(g->u_mat3[k],look->wall,0.f,0.f,0.f);
        if(k)gg_glUniform3f(g->u_eta[k-1],1.f/(Ac+Bc/(.610f*.610f)),1.f/(Ac+Bc/(.550f*.550f)),1.f/(Ac+Bc/(.465f*.465f)));}
    /* the page, then the roots' glass over it: a root's shader throws no fragment away (outside its rounded corners it
       writes the page again), so the GPU may drop the copy's fragments it covers (a depth buffer to keep the copy from
       under the roots cost more than it saved on the Mali-G57: 16.6 ms a frame for 12.8) */
    if(!(gg_skip&1)){gg_glUseProgram(g->prog_copy);gg_glDrawArrays(GG_GL_TRIANGLES,0,3);}
    if(g->roots&&!(gg_skip&2)){gg_glUseProgram(g->prog_root);gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,6,g->roots);}
    if(g->buttons){
        /* the buttons' data begin after the roots': the attributes' offsets moved to them */
        for(GgGLuint k=0;k<GG_ATTRS;k++)gg_glVertexAttribPointer(k,4,GG_GL_FLOAT,0,(GgGLsizei)sizeof(GgPane),(const void*)(uintptr_t)((size_t)g->roots*sizeof(GgPane)+gg_attr_offset[k]));
        gg_glUseProgram(g->prog_shadow);gg_glUniform1f(g->u_shadow,look->shadow);
        if(!(gg_skip&4)){gg_glEnable(GG_GL_BLEND);gg_glBlendFunc(GG_GL_ZERO,GG_GL_SRC_COLOR);gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,24,g->buttons);gg_glDisable(GG_GL_BLEND);}
        if(!(gg_skip&8)){gg_glUseProgram(g->prog_glass);gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,6,g->buttons);}
        for(GgGLuint k=0;k<GG_ATTRS;k++)gg_glVertexAttribPointer(k,4,GG_GL_FLOAT,0,(GgGLsizei)sizeof(GgPane),(const void*)(uintptr_t)gg_attr_offset[k]);
    }
}
/* The interface's FRAME, UNDER and OUT as the GPU's own with no copy: each slot of the memfd made a dma-buf (udmabuf: the
   very pages the CPU draws into and reads) and imported into EGL, FRAME and UNDER as textures, OUT as what frames are
   drawn into. Their rows are STRIDE pixels long: this GPU imports only rows of a multiple of 64 bytes (2026-11-30:
   «WSI pitch not properly aligned» for 1080 pixels). False (no udmabuf, an EGL that will not take it): uploads and a
   read back. */
static bool gg_share(Gg*g,int memfd,uint64_t first,uint64_t slot){
    int ud=open("/dev/udmabuf",O_RDWR|O_CLOEXEC);if(ud<0){fprintf(stderr,"glass_gpu: no udmabuf (%s): frames are uploaded\n",strerror(errno));return false;}
    const char*why="";
    GgGLuint tex[4]={0,0,0,0};bool ok=true;
    for(int k=0;k<4&&ok;k++){
        struct udmabuf_create c;memset(&c,0,sizeof(c));c.memfd=(uint32_t)memfd;c.flags=UDMABUF_FLAGS_CLOEXEC;c.offset=first+(uint64_t)k*slot;c.size=slot;
        g->shared_fd[k]=ioctl(ud,UDMABUF_CREATE,&c);
        if(g->shared_fd[k]<0){why=strerror(errno);ok=false;break;}
        /* B G R x in memory: ARGB8888 as DRM names it for the frames (the top byte the front surface's clearness), XRGB8888 for OUT */
        intptr_t at[]={GG_EGL_WIDTH,g->w,GG_EGL_HEIGHT,g->h,GG_EGL_LINUX_DRM_FOURCC_EXT,(intptr_t)(k<2?0x34325241:0x34325258),
            GG_EGL_DMA_BUF_PLANE0_FD_EXT,g->shared_fd[k],GG_EGL_DMA_BUF_PLANE0_OFFSET_EXT,0,GG_EGL_DMA_BUF_PLANE0_PITCH_EXT,(intptr_t)g->stride*4,GG_EGL_NONE};
        g->shared_image[k]=gg_eglCreateImage(g->display,NULL,GG_EGL_LINUX_DMA_BUF_EXT,NULL,at);
        if(!g->shared_image[k]){why="EGL does not take it";ok=false;break;}
        gg_glGenTextures(1,&tex[k]);gg_glBindTexture(GG_GL_TEXTURE_2D,tex[k]);gg_glEGLImageTargetTexture2DOES(GG_GL_TEXTURE_2D,g->shared_image[k]);
        if(gg_glGetError()){why="no texture of it";ok=false;break;}
        GgGLint filter=k==1?GG_GL_LINEAR:GG_GL_NEAREST;
        gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_MIN_FILTER,filter);gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_MAG_FILTER,filter);
        gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_WRAP_S,GG_GL_CLAMP_TO_EDGE);gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_WRAP_T,GG_GL_CLAMP_TO_EDGE);
    }
    close(ud);
    if(!ok){for(int k=0;k<4;k++){if(g->shared_image[k])gg_eglDestroyImage(g->display,g->shared_image[k]);if(g->shared_fd[k]>=0)close(g->shared_fd[k]);g->shared_image[k]=NULL;g->shared_fd[k]=-1;}
        while(gg_glGetError()){}
        fprintf(stderr,"glass_gpu: the shared frames are not imported (%s, EGL 0x%x): they are uploaded\n",why,(unsigned)gg_eglGetError());
        return false;}
    /* OUT's memory runs top down and GL's rows bottom up: frames are drawn turned over, so memory has them upright */
    g->frame=tex[0];g->under=tex[1];g->out_tex[0]=tex[2];g->out_tex[1]=tex[3];g->flip=-1.f;return true;
}
/* A shared frame handed over: what the CPU wrote made the GPU's to read (its caches written out), or what the GPU drew
   made the CPU's to read (CPU_WROTE false). */
static void gg_shared_sync(Gg*g,int which,bool cpu_wrote){
    if(g->shared_fd[which]<0)return;
    /* a CPU write is over: its caches written out for the GPU. A CPU read is to begin: its stale caches dropped; that
       read's end would only write clean caches out again (1.3 ms of a frame on the phone), and is left out. */
    struct dma_buf_sync s={(cpu_wrote?DMA_BUF_SYNC_END|DMA_BUF_SYNC_WRITE:DMA_BUF_SYNC_START|DMA_BUF_SYNC_READ)};(void)ioctl(g->shared_fd[which],DMA_BUF_IOCTL_SYNC,&s);
}
/* The frame drawn, in OUT (rows of STRIDE pixels 0x..RRGGBB, top down) for the interface to show or keep: shared, it is
   there once the GPU has finished; else it is read back (14 ms on the phone: only where nothing can be shared). */
static void gg_out(Gg*g,uint32_t*out){
    if(g->shared){gg_glFinish();gg_shared_sync(g,2+g->out,false);return;}
    uint8_t*raw=malloc((size_t)g->w*(size_t)g->h*4u);if(!raw)return;
    gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->back_fbo);gg_glReadPixels(0,0,g->w,g->h,GG_GL_RGBA,GG_GL_UNSIGNED_BYTE,raw);
    for(int y=0;y<g->h;y++){const uint8_t*row=raw+(size_t)(g->h-1-y)*(size_t)g->w*4u;uint32_t*to=out+(size_t)y*(size_t)g->stride;
        for(int x=0;x<g->w;x++)to[x]=(uint32_t)row[x*4]<<16|(uint32_t)row[x*4+1]<<8|(uint32_t)row[x*4+2];}
    free(raw);
}
#endif
