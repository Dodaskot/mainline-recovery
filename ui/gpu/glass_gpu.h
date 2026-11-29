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
    GG_FN(void,glVertexAttribDivisor,(GgGLuint,GgGLuint)) GG_FN(GgGLenum,glGetError,(void))
GG_EGL_FNS GG_GL_FNS
static void(*gg_glEGLImageTargetTexture2DOES)(GgGLenum,void*);
#undef GG_FN

#include "glass_gpu_proto.h"

typedef struct{
    void*egl_lib,*gl_lib;GgEGLDisplay display;GgEGLContext context;bool started,dmabuf;
    int w,h;
    GgGLuint frame,under,back,back_fbo,frame_fbo,scan_tex,scan_fbo,vao,vbo;GgEGLImage scan_image;
    GgGLuint prog_copy,prog_shadow,prog_glass;
    GgGLint u_light[2],u_power[2],u_res[3],u_spread[2];
    GgGLint u_env0,u_env1,u_mat0,u_mat1,u_eta,u_shadow;
    char renderer[96],version[64],error[160];
    int roots,buttons;            /* the vertex buffer holds the roots, then the buttons */
}Gg;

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

/* One quad a pane (instanced), its box widened by SPREAD (a shadow's reach); the pane's data go on flat. */
static const char*GG_VS="#version 300 es\n"
    "layout(location=0) in vec4 a_box;layout(location=1) in vec4 a_clip;layout(location=2) in vec4 a_prm;layout(location=3) in vec4 a_tint;layout(location=4) in vec4 a_glow;\n"
    "uniform vec2 res;uniform float spread;\n"
    "out vec2 uv;flat out vec4 box,clip,prm,tint,glow;\n"
    "void main(){vec2 c=vec2(float(gl_VertexID==1||gl_VertexID==2||gl_VertexID==4),float(gl_VertexID>=2&&gl_VertexID!=3));\n"
    "  vec4 b=a_box+vec4(-spread,-spread,spread,spread);b=vec4(max(b.xy,a_clip.xy),min(b.zw,a_clip.zw));vec2 p=mix(b.xy,b.zw,c);\n"
    "  box=a_box;clip=a_clip;prm=a_prm;tint=a_tint;glow=a_glow;uv=p/res;gl_Position=vec4(p.x/res.x*2.-1.,1.-p.y/res.y*2.,0.,1.);}\n";
/* The page as the CPU drew it (its bytes are B G R x). */
static const char*GG_COPY_VS="#version 300 es\n"
    "out vec2 uv;void main(){vec2 p=vec2(float((gl_VertexID<<1)&2),float(gl_VertexID&2));uv=vec2(p.x,1.-p.y);gl_Position=vec4(p*2.-1.,0.,1.);}\n";
static const char*GG_COPY_FS="#version 300 es\n"
    "precision mediump float;in vec2 uv;out vec4 o;uniform sampler2D frame;void main(){o=vec4(texture(frame,uv).bgr,1.);}\n";
/* A button's shadow on the page, cast away from the light; multiplied in. */
static const char*GG_SHADOW_FS="#version 300 es\n"
    "precision highp float;\n"
    "in vec2 uv;flat in vec4 box,clip,prm,tint,glow;out vec4 o;\n"
    "uniform vec2 res;uniform vec3 L;uniform float shadow;\n"
    "float sdb(vec2 p,vec4 b,float r){vec2 c=(b.xy+b.zw)*.5,h=(b.zw-b.xy)*.5-r,q=abs(p-c)-h;return length(max(q,0.))+min(max(q.x,q.y),0.)-r;}\n"
    "void main(){vec2 p=uv*res;float self=sdb(p,box,prm.x);if(self<0.){o=vec4(1.);return;}\n"
    "  vec2 lxy=normalize(L.xy);float el=asin(clamp(L.z,.05,1.)),up=glow.a*cos(el)/max(sin(el),.25),blur=8.+up*.65;\n"
    "  float s=(1.-smoothstep(-blur,blur,sdb(p+lxy*up,box,prm.x)))*smoothstep(0.,2.,self);\n"
    "  o=vec4(1.-s*shadow*mix(vec3(1.),1.-tint.rgb*.6,.6),1.);}\n";
/* A pane's glass: UNDER bent per colour through a slab with a rounded rim (Snell, Cauchy), Beer-Lambert in the glass's
   colour, Fresnel with the room mirrored, the light's glint, the caustic on the far rim, the edge's line; then the
   pane's front surface back over it: FRAME + clear * (GLASS - UNDER). */
static const char*GG_GLASS_FS="#version 300 es\n"
    "precision highp float;\n"
    "in vec2 uv;flat in vec4 box,clip,prm,tint,glow;out vec4 o;\n"
    "uniform sampler2D frame,under;uniform vec2 res;uniform vec3 L;uniform float power;\n"
    "uniform vec3 env0,env1,eta;uniform vec4 mat0,mat1;\n"   /* mat0: fresnel0 glint sheen caustic; mat1: rim edge_dark body - */
    "float sdb(vec2 p,vec4 b,float r,out vec2 g){vec2 c=(b.xy+b.zw)*.5,h=(b.zw-b.xy)*.5-r,q=abs(p-c)-h;"
    "  vec2 s=sign(p-c);vec2 m=max(q,0.);float out_=length(m);float in_=min(max(q.x,q.y),0.);"
    "  if(out_>0.)g=s*m/out_;else g=(q.x>q.y)?vec2(s.x,0.):vec2(0.,s.y);return out_+in_-r;}\n"
    "void main(){\n"
    "  vec2 p=uv*res,g;float d=-sdb(p,box,prm.x,g);\n"
    "  if(d<0.){discard;}\n"
    "  vec4 fr=texture(frame,uv);vec3 un=texture(under,uv).bgr;\n"
    "  vec2 lxy=normalize(L.xy);float el=asin(clamp(L.z,.05,1.));\n"
    "  float B=prm.y,T=B*prm.z;\n"
    "  vec3 Hh=normalize(vec3(lxy*cos(el),sin(el))+vec3(0.,0.,1.));\n"
    "  vec3 col;float path=T,F=mat0.x,nh=Hh.z,sky=.5+.5*L.z;vec3 extra=vec3(0.);\n"
    "  if(d>=B){col=un;}\n"
    "  else{\n"
    /* the rim: a quarter superellipse (k 2.5) from the edge to the flat */
    "    float q=1.-d/B,qk=q*q*sqrt(q),base=max(1.-qk,1e-4),root=pow(base,.4),hh=T*root;\n"
    "    float slope=min(T/B*q*sqrt(q)*root/base,6.);\n"
    "    vec3 N=normalize(vec3(g*slope,1.)),V=vec3(0.,0.,-1.);\n"
    "    vec3 Rr=refract(V,N,eta.r),Rg=refract(V,N,eta.g),Rb=refract(V,N,eta.b);vec2 inv=1./res;\n"
    "    col.r=texture(under,uv+Rr.xy*(hh/max(-Rr.z,.05))*inv).b;\n"
    "    float tg=hh/max(-Rg.z,.05);col.g=texture(under,uv+Rg.xy*tg*inv).g;path=tg;\n"
    "    col.b=texture(under,uv+Rb.xy*(hh/max(-Rb.z,.05))*inv).r;\n"
    "    F=mat0.x+(1.-mat0.x)*pow(1.-N.z,5.);\n"
    "    vec3 Rf=reflect(V,N);sky=.5+.5*dot(normalize(Rf+vec3(0.,0.,.2)),normalize(vec3(lxy,L.z)));\n"
    "    nh=max(dot(N,Hh),0.);\n"
    "    float far=max(dot(-g,lxy),0.),bd=(d/B-.35)/.22,caus=far*far*exp(-bd*bd)*1.6;\n"
    "    vec3 cc=mix(glow.rgb,vec3(1.,.95,.86),clamp(caus-.6,0.,1.));\n"
    "    extra=cc*caus*power*mat0.w+vec3(smoothstep(1.6,0.,d)*(.5+max(dot(g,lxy),0.))*power*mat1.x);\n"
    "    extra-=vec3(smoothstep(2.4,.8,d)*mat1.y);\n"
    "  }\n"
    "  float n2=nh*nh,n4=n2*n2,n8=n4*n4,n16=n8*n8,n32=n16*n16,n64=n32*n32,n128=n64*n64;\n"
    "  vec3 sig=-log(clamp(tint.rgb,.02,1.))/max(T,1.);col*=exp(-sig*path*tint.a);\n"
    "  col=mix(col,tint.rgb,mat1.z);\n"
    "  col=mix(col,mix(env0,env1,sky*sky),F)+(n128*n32*mat0.y+n16*n8*mat0.z)*power+extra;\n"
    "  col=clamp(col,0.,1.);\n"
    "  o=vec4(fr.bgr+fr.a*(col-un),1.);}\n";

static GgGLuint gg_shader(Gg*g,GgGLenum type,const char*src){
    GgGLuint s=gg_glCreateShader(type);gg_glShaderSource(s,1,&src,NULL);gg_glCompileShader(s);GgGLint ok=0;gg_glGetShaderiv(s,GG_GL_COMPILE_STATUS,&ok);
    if(!ok){char log[1024];gg_glGetShaderInfoLog(s,sizeof(log),NULL,log);snprintf(g->error,sizeof(g->error),"shader: %.140s",log);return 0;}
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
static bool gg_start(Gg*g,int w,int h){
    memset(g,0,sizeof(*g));g->w=w;g->h=h;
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
    g->frame=gg_texture(w,h,NULL,GG_GL_NEAREST);g->under=gg_texture(w,h,NULL,GG_GL_LINEAR);g->back=gg_texture(w,h,NULL,GG_GL_NEAREST);
    gg_glGenFramebuffers(1,&g->back_fbo);gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->back_fbo);gg_glFramebufferTexture2D(GG_GL_FRAMEBUFFER,GG_GL_COLOR_ATTACHMENT0,GG_GL_TEXTURE_2D,g->back,0);
    if(gg_glCheckFramebufferStatus(GG_GL_FRAMEBUFFER)!=GG_GL_FRAMEBUFFER_COMPLETE){snprintf(g->error,sizeof(g->error),"framebuffer incomplete");gg_stop(g);return false;}
    g->prog_copy=gg_program(g,GG_COPY_VS,GG_COPY_FS);g->prog_shadow=gg_program(g,GG_VS,GG_SHADOW_FS);g->prog_glass=gg_program(g,GG_VS,GG_GLASS_FS);
    if(!g->prog_copy||!g->prog_shadow||!g->prog_glass){gg_stop(g);return false;}
    gg_glGenVertexArrays(1,&g->vao);gg_glBindVertexArray(g->vao);gg_glGenBuffers(1,&g->vbo);gg_glBindBuffer(GG_GL_ARRAY_BUFFER,g->vbo);
    for(GgGLuint k=0;k<5;k++){gg_glEnableVertexAttribArray(k);gg_glVertexAttribPointer(k,4,GG_GL_FLOAT,0,(GgGLsizei)sizeof(GgPane),(const void*)(uintptr_t)(k*16u));gg_glVertexAttribDivisor(k,1);}
    gg_glUseProgram(g->prog_copy);gg_glUniform1i(gg_glGetUniformLocation(g->prog_copy,"frame"),0);
    GgGLuint ps[2]={g->prog_shadow,g->prog_glass};
    for(int k=0;k<2;k++){gg_glUseProgram(ps[k]);gg_glUniform2f(gg_glGetUniformLocation(ps[k],"res"),(float)w,(float)h);
        g->u_light[k]=gg_glGetUniformLocation(ps[k],"L");g->u_power[k]=gg_glGetUniformLocation(ps[k],"power");g->u_spread[k]=gg_glGetUniformLocation(ps[k],"spread");}
    g->u_shadow=gg_glGetUniformLocation(g->prog_shadow,"shadow");
    gg_glUseProgram(g->prog_glass);gg_glUniform1i(gg_glGetUniformLocation(g->prog_glass,"frame"),0);gg_glUniform1i(gg_glGetUniformLocation(g->prog_glass,"under"),1);
    g->u_env0=gg_glGetUniformLocation(g->prog_glass,"env0");g->u_env1=gg_glGetUniformLocation(g->prog_glass,"env1");g->u_mat0=gg_glGetUniformLocation(g->prog_glass,"mat0");
    g->u_mat1=gg_glGetUniformLocation(g->prog_glass,"mat1");g->u_eta=gg_glGetUniformLocation(g->prog_glass,"eta");
    gg_glViewport(0,0,w,h);g->started=true;return true;
}
/* The page and what lies under its panes, as the CPU drew them (W x H pixels of B G R clear, rows top down). */
static void gg_upload(Gg*g,const uint32_t*frame,const uint32_t*under){
    gg_glActiveTexture(GG_GL_TEXTURE0);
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
static void gg_draw(Gg*g,const GgLook*look,float azimuth,float height,float power){
    float az=azimuth*3.14159265f/180.f,el=height*3.14159265f/180.f,lx=sinf(az)*cosf(el),ly=-cosf(az)*cosf(el),lz=sinf(el);
    gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->back_fbo);gg_glViewport(0,0,g->w,g->h);gg_glDisable(GG_GL_BLEND);
    gg_glActiveTexture(GG_GL_TEXTURE0+1);gg_glBindTexture(GG_GL_TEXTURE_2D,g->under);gg_glActiveTexture(GG_GL_TEXTURE0);gg_glBindTexture(GG_GL_TEXTURE_2D,g->frame);
    gg_glUseProgram(g->prog_copy);gg_glDrawArrays(GG_GL_TRIANGLES,0,3);
    gg_glBindVertexArray(g->vao);gg_glBindBuffer(GG_GL_ARRAY_BUFFER,g->vbo);
    float abbe=90.f-70.f*look->dispersion,nd=1.52f,dn=(nd-1.f)/abbe,Bc=dn/(1.f/(.4861f*.4861f)-1.f/(.6563f*.6563f)),Ac=nd-Bc/(.5876f*.5876f);
    gg_glUseProgram(g->prog_glass);gg_glUniform3f(g->u_light[1],lx,ly,lz);gg_glUniform1f(g->u_power[1],power);gg_glUniform1f(g->u_spread[1],0.f);
    gg_glUniform3f(g->u_env0,look->env_dark[0],look->env_dark[1],look->env_dark[2]);gg_glUniform3f(g->u_env1,look->env_light[0],look->env_light[1],look->env_light[2]);
    gg_glUniform4f(g->u_mat0,look->fresnel0,look->glint,look->sheen,look->caustic);gg_glUniform4f(g->u_mat1,look->rim,look->edge_dark,look->body,0.f);
    gg_glUniform3f(g->u_eta,1.f/(Ac+Bc/(.610f*.610f)),1.f/(Ac+Bc/(.550f*.550f)),1.f/(Ac+Bc/(.465f*.465f)));
    if(g->roots)gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,6,g->roots);
    if(g->buttons){
        /* the buttons' data begin after the roots': the attributes' offsets moved to them */
        for(GgGLuint k=0;k<5;k++)gg_glVertexAttribPointer(k,4,GG_GL_FLOAT,0,(GgGLsizei)sizeof(GgPane),(const void*)(uintptr_t)((size_t)g->roots*sizeof(GgPane)+k*16u));
        gg_glUseProgram(g->prog_shadow);gg_glUniform3f(g->u_light[0],lx,ly,lz);gg_glUniform1f(g->u_spread[0],72.f);gg_glUniform1f(g->u_shadow,look->shadow);
        gg_glEnable(GG_GL_BLEND);gg_glBlendFunc(GG_GL_ZERO,GG_GL_SRC_COLOR);gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,6,g->buttons);gg_glDisable(GG_GL_BLEND);
        gg_glUseProgram(g->prog_glass);gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,6,g->buttons);
        for(GgGLuint k=0;k<5;k++)gg_glVertexAttribPointer(k,4,GG_GL_FLOAT,0,(GgGLsizei)sizeof(GgPane),(const void*)(uintptr_t)(k*16u));
    }
}
/* The back buffer read into OUT (W x H pixels 0x00RRGGBB, rows top down): for a screenshot or a test, never for a
   frame of the interface (on the phone it costs 14 ms). */
static void gg_read(Gg*g,uint32_t*out){
    uint8_t*raw=malloc((size_t)g->w*(size_t)g->h*4u);if(!raw)return;
    gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->back_fbo);gg_glReadPixels(0,0,g->w,g->h,GG_GL_RGBA,GG_GL_UNSIGNED_BYTE,raw);
    for(int y=0;y<g->h;y++){const uint8_t*row=raw+(size_t)(g->h-1-y)*(size_t)g->w*4u;uint32_t*to=out+(size_t)y*(size_t)g->w;
        for(int x=0;x<g->w;x++)to[x]=(uint32_t)row[x*4]<<16|(uint32_t)row[x*4+1]<<8|(uint32_t)row[x*4+2];}
    free(raw);
}
#endif
