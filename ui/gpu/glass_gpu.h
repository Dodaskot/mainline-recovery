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
#define GG_GL_ONE 1
#define GG_GL_SRC_ALPHA 0x0302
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
    int variant;                  /* which variant of a shader is being compiled: GG_PLAIN, GG_ROOT_V (a root pane's rim), GG_INTERIOR (a pane's flat middle) */
    bool shared;int shared_fd[5];GgEGLImage shared_image[5];GgGLuint under2;int under_cur;   /* FRAME, UNDER and the OUTs are the interface's own memory, imported: no upload, no read back */
    GgGLuint out_tex[2],out_fbo[2];int out;                    /* the two OUTs as what is drawn into, and which this frame goes to */
    int stride;float flip;        /* a row of the shared frames, pixels; -1: drawn top down, straight into OUT */
    int w,h;
    GgGLuint frame,under,back,back_fbo,frame_fbo,scan_tex,scan_fbo,vao,vbo;GgEGLImage scan_image;
    GgGLuint prog_copy,prog_shadow,prog_glass,prog_root,prog_in;
    struct{GgGLint L,power,mode,env0,env1,mat0,mat1,matb,matc,matd,mate,matf,matg,eta,lite,hh,sun,nf;}u[4];   /* of prog_shadow, prog_glass, prog_root, prog_in */
    GgGLint u_shadow;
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

/* A pane's quads (instanced), by MODE: 1 its shadow (four strips round it, as far as the shadow reaches); 2 its rim
   (four corner squares and four strips along its edges, the rim's width: where the glass's whole shader is wanted);
   3 its flat middle (three rectangles: the rest of it). The pane's data go on flat, and what is the same all over its
   flat middle is worked out here, once a pane and not once a pixel: the glass there is UNDER * FLAT_A + FLAT_B (what
   its colour absorbs over its thickness, its own colour, the room mirrored by a level face); the wide highlight is
   added per pixel. The flat middle has a shader of its own with four values handed on in place of nine (INTERIOR,
   2026-11-30: on the Mali-G57 a pane's pixel cost five times a copied one before any of its sums, and most of a
   pane is its flat middle). LITE: the light's direction along the screen, how far a lift of one pixel throws a shadow,
   and the light's height. */
static const char*GG_VS=
    "layout(location=0) in vec4 a_box;layout(location=1) in vec4 a_clip;layout(location=2) in vec4 a_prm;layout(location=3) in vec4 a_tint;layout(location=4) in vec4 a_glow;layout(location=5) in vec4 a_look;\n"
    "uniform vec2 res;uniform float mode,flip,power;uniform vec3 L,env0,env1;uniform vec4 mat0,mat1,matb,matc,lite;\n"
    "#ifdef INTERIOR\n"
    "out vec4 uvt;out vec4 e;flat out vec4 fa,fb;\n"
    "#else\n"
    "out vec2 uv;flat out vec4 box,prm,tint,glow,look;flat out vec3 flat_a,flat_b,sig;\n"
    "#endif\n"
    "void main(){int v=gl_VertexID%6,part=gl_VertexID/6;vec2 c=vec2(float(v==1||v==2||v==4),float(v>=2&&v!=3));\n"
    "  vec4 b=a_box;\n"
    "  if(mode==1.){\n"
    /* a shadow's strips reach as far as it does: the box moved away from the light by the lift's throw, and its blur
       round that (not the throw and the blur on every side: the shadows were a third of their fragments, 2026-11-30) */
    "    float up=a_glow.a*lite.z,reach=8.+up*.65+2.;vec2 throw_=-lite.xy*up;\n"
    "    b=a_box+vec4(min(throw_,vec2(0.))-reach,max(throw_,vec2(0.))+reach);\n"
    "    vec4 in_=a_box+vec4(a_prm.x,a_prm.x,-a_prm.x,-a_prm.x);\n"
    "    if(part==0)b.w=in_.y;else if(part==1)b.y=in_.w;else if(part==2){b.y=in_.y;b.w=in_.w;b.z=in_.x;}else{b.y=in_.y;b.w=in_.w;b.x=in_.z;}\n"
    "  }else if(mode>=2.){\n"
    /* I: the box less its corners' squares (a corner is as large as its radius, or the rim where that is wider);
       E: the box less its rim */
    "    float B=a_prm.y,cr=max(a_prm.x,B);vec4 o=a_box,i=a_box+vec4(cr,cr,-cr,-cr),e_=a_box+vec4(B,B,-B,-B);i.zw=max(i.zw,i.xy);\n"
    "    if(mode==2.){\n"
    "      if(part==0)b=vec4(o.x,o.y,i.x,i.y);else if(part==1)b=vec4(i.z,o.y,o.z,i.y);else if(part==2)b=vec4(o.x,i.w,i.x,o.w);else if(part==3)b=vec4(i.z,i.w,o.z,o.w);\n"
    "      else if(part==4)b=vec4(i.x,o.y,i.z,e_.y);else if(part==5)b=vec4(i.x,e_.w,i.z,o.w);else if(part==6)b=vec4(o.x,i.y,e_.x,i.w);else b=vec4(e_.z,i.y,o.z,i.w);\n"
    "    }else{\n"
    "      if(part==0)b=vec4(i.x,e_.y,i.z,e_.w);else if(part==1)b=vec4(e_.x,i.y,i.x,i.w);else b=vec4(i.z,i.y,e_.z,i.w);}\n"
    "    b=vec4(max(b.xy,a_box.xy),min(b.zw,a_box.zw));\n"
    "  }\n"
    "  b=vec4(max(b.xy,a_clip.xy),min(b.zw,a_clip.zw));b.zw=max(b.zw,b.xy);vec2 p=mix(b.xy,b.zw,c);\n"
    "  float T=a_prm.y*a_prm.z;vec3 sg=-log(clamp(a_tint.rgb,.02,1.))/max(T,1.)*a_tint.a;\n"
    "  float sky=.5+.5*L.z;vec3 trans=exp(-sg*T);\n"
    "  vec3 fa_=trans*(1.-a_look.x)*(1.-mat0.x);\n"
    "  vec3 fb_=(a_tint.rgb*a_look.x)*(1.-mat0.x)+mix(env0,env1,sky*sky)*mat0.x;\n"
    "#ifdef INTERIOR\n"
    /* T: across the pane toward the light (0 at its middle, 1 at its edge); E: how far inside the rim, from each side */
    "  vec2 pn=(p-(a_box.xy+a_box.zw)*.5)/((a_box.zw-a_box.xy)*.5);uvt=vec4(p/res,dot(pn,lite.xy),dot(pn,vec2(-lite.y,lite.x)));\n"
    "  e=vec4(p-a_box.xy-a_prm.y,a_box.zw-a_prm.y-p);\n"
    "  fa=vec4(fa_,a_look.y*mat1.z*power);fb=vec4(fb_,1./(matb.w*min(a_box.z-a_box.x,a_box.w-a_box.y)));\n"
    "#else\n"
    "  box=a_box;prm=a_prm;tint=a_tint;glow=a_glow;look=a_look;sig=sg;flat_a=fa_;flat_b=fb_;uv=p/res;\n"
    "#endif\n"
    "  gl_Position=vec4(p.x/res.x*2.-1.,(1.-p.y/res.y*2.)*flip,0.,1.);}\n";
/* A pane's flat middle: FRAME + clear * (UNDER * (FLAT_A - 1) + FLAT_B + the wide highlight), as the glass's whole
   shader has it there. */
static const char*GG_IN_FS=
    "precision highp float;precision mediump sampler2D;\n"
    "in vec4 uvt;in vec4 e;flat in mediump vec4 fa,fb;out mediump vec4 o;\n"
    "uniform sampler2D frame,under;uniform vec4 mat1,matb,matc;\n"
    "void main(){\n"
    "  mediump vec4 fr=PX(texture(frame,uvt.xy));mediump vec3 un=PX(texture(under,uvt.xy)).rgb;\n"
    "  mediump float t=uvt.z,wide=-mat1.w*smoothstep(.1,1.2,-t);\n"
    "  if(t>matb.x){float d=min(min(e.x,e.y),min(e.z,e.w));wide+=fa.a*smoothstep(matb.x,matb.x+matb.y,t)*exp(-max(d,0.)*fb.a);}\n"
    "  o=vec4(fr.rgb+fr.a*(un*(fa.rgb-1.)+fb.rgb+wide),1.);}\n";
/* The page as the CPU drew it (its bytes are B G R x). */
static const char*GG_COPY_VS="#version 300 es\n"
    "uniform float flip;out vec2 uv;void main(){vec2 p=vec2(float((gl_VertexID<<1)&2),float(gl_VertexID&2));uv=vec2(p.x,1.-p.y);gl_Position=vec4(p.x*2.-1.,(p.y*2.-1.)*flip,0.,1.);}\n";
static const char*GG_COPY_FS=
    "precision mediump float;in vec2 uv;out vec4 o;uniform sampler2D frame;void main(){o=vec4(PX(texture(frame,uv)).rgb,1.);}\n";
/* A button's shadow on the page (2026-11-30, the owner: «the shadows must be real, and the light in the far corner must
   break through onto the page under the button, as on the white ground»): the cast shadow, sharp where the button
   touches the page and softer the farther from it (a penumbra); the contact's dark line all round, more away from the
   light; and inside the shadow, by the far edge, the pool of light that glass lets through and gathers, in the glass's
   colour. Laid as  page * (1 - dark) + pool. */
static const char*GG_SHADOW_FS=
    "precision highp float;\n"
    "in vec2 uv;flat in vec4 box,prm,tint,glow,look;out vec4 o;\n"
    "uniform vec2 res;uniform vec4 lite,matf;uniform float shadow,power;\n"
    "float sdb(vec2 p,vec4 b,float r){vec2 c=(b.xy+b.zw)*.5,h=(b.zw-b.xy)*.5-r,q=abs(p-c)-h;return length(max(q,0.))+min(max(q.x,q.y),0.)-r;}\n"
    "void main(){vec2 p=uv*res;float self=sdb(p,box,prm.x);if(self<0.){o=vec4(0.,0.,0.,1.);return;}\n"
    "  vec2 lxy=lite.xy;float up=glow.a*lite.z,sd=sdb(p+lxy*up,box,prm.x);\n"
    "  float blur=3.+self*.6+up*.2,s=1.-smoothstep(-blur,blur,sd);\n"
    "  float away=.5+.5*dot(normalize(p-(box.xy+box.zw)*.5),-lxy);\n"
    "  float ao=exp(-self/(2.5+up*.1))*(.3+.7*away);\n"
    /* the light let through: a glow on the page along the far edges, close to the glass and in its colour, most by the
       far corner (MATF: its strength, how far from the edge it is brightest and how wide, both of the shadow's throw) */
    "  float pw=(self-up*matf.y)/(up*matf.z+2.),a2=away*away,pool=exp(-pw*pw)*a2*a2*smoothstep(-blur,blur*.5,-sd+up*.2);\n"
    "  float dark=shadow*max(s*(1.-.7*pool),ao*.85*(1.-pool))*smoothstep(0.,1.5,self);\n"
    "  o=vec4(mix(vec3(1.),glow.rgb,.8)*(pool*matf.x*power*min(up,40.)/24.),1.-dark);}\n";
/* A pane's glass: UNDER bent per colour through a slab with a rounded rim (Snell, Cauchy), Beer-Lambert in the glass's
   colour and the glass's own colour, Fresnel with the room mirrored, the light's glint, the caustic on the far rim, the
   edge's line, the wide highlight toward the light; then the pane's front surface back over it:
   FRAME + clear * (GLASS - UNDER). The flat middle, most of a pane, takes the vertex shader's two constants. What the
   rim adds to the flat's light is less the flat's own share of it, so no line shows where the rim meets the flat. */
static const char*GG_GLASS_FS=
    "precision highp float;precision mediump sampler2D;\n"
    "in vec2 uv;flat in vec4 box,prm;flat in mediump vec4 tint,glow,look;flat in mediump vec3 flat_a,flat_b;flat in vec3 sig;out mediump vec4 o;\n"
    "uniform sampler2D frame,under;uniform vec2 res;uniform float power;\n"   /* the vertex shader's too: the same precision */
    "uniform vec3 env0,env1,eta,hh3,sun;uniform vec4 mat0,mat1,matb,matc,matd,mate,matg,lite;uniform vec2 nf;\n"   /* lite: the light along the screen, a lift's throw, its height; hh3: the half vector of the light and the eye; sun: the light's direction for the mirrored room; nf: the flat face's two glints (what a rim's are less); mat0: fresnel0 glint sheen caustic; mat1: rim edge_dark band shade; matb: band_at band_soft inner band_near; matc: wall */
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
    "  float B=prm.y;vec2 lxy=lite.xy;\n"
    /* the wide highlight: across the pane toward the light (t 0 at its middle, 1 at its edge), and the far half a little darker */
    "  mediump float t=dot((p-(box.xy+box.zw)*.5)/((box.zw-box.xy)*.5),lxy);\n"
    /* it hugs the lit rim: strongest where the top face begins, fading inward over a share of the pane's smaller side */
    "  mediump float wide=-mat1.w*smoothstep(.1,1.2,-t);\n"
    "  if(t>matb.x){mediump float side=min(box.z-box.x,box.w-box.y);wide+=look.y*mat1.z*smoothstep(matb.x,matb.x+matb.y,t)*exp(-max(d-B,0.)/(matb.w*side))*power;}\n"
    /* the face's own shape: a rounded box whose corners are as round as the rim is wide, its depth D and outward
       direction G; the outline's own (d, g, corners of the pane's radius) turn abruptly deeper in than that radius, along
       the corners' diagonals and the edges of their squares, and a drop wider than the radius showed those seams
       (2026-11-30, the owner: «a sharp turn; it must be a drop, the turn not seen») */
    "  vec2 G;float D=max(-sdb(p,box,max(prm.x,B),G),0.);\n"
    "  if(D>=B){o=vec4(fr.rgb+fr.a*(un*(flat_a-1.)+flat_b+wide),1.);return;}\n"
    "  float T=B*prm.z;\n"
    /* the rim: a quarter superellipse (k 2.5) from the edge to the flat */
    "  float q=1.-D/B,qk=q*q*sqrt(q),base=max(1.-qk,1e-4),root=pow(base,.4),hh=T*root;\n"
    "  float slope=min(T/B*q*sqrt(q)*root/base,6.);\n"
    /* the normal, and a ray straight down the screen bent into the glass (Snell, a colour at a time): with the eye's
       ray (0, 0, -1) the refracted one is (A * N.xy, A * N.z - eta), A = eta * N.z - sqrt(1 - eta^2 (1 - N.z^2)) */
    "  float cz=inversesqrt(1.+slope*slope);vec3 N=vec3(G*(slope*cz),cz);\n"
    "  vec3 ra=eta*cz-sqrt(1.-eta*eta*(1.-cz*cz)),len=hh/max(eta-ra*cz,.05),off=ra*len;vec2 inv=N.xy/res;mediump vec3 col;\n"
    "  col.r=PX(texture(under,uv+off.r*inv)).r;\n"
    "  float path=len.g;col.g=texture(under,uv+off.g*inv).g;\n"
    "  col.b=PX(texture(under,uv+off.b*inv)).b;\n"
    "  mediump float m1=1.-N.z,m2=m1*m1,F=mat0.x+(1.-mat0.x)*m2*m2*m1*matd.x;\n"
    "  vec3 Rf=vec3(N.xy*(2.*cz),2.*cz*cz-.8);mediump float sky=.5+.5*dot(normalize(Rf),sun);\n"
    "  float nh=max(dot(N,hh3),0.);\n"
    /* the light itself mirrored by the curved face: a window's worth of it (wide, soft-edged), seen where the face is
       turned halfway to the light. On a drop's shoulder that is a patch that bends round with the face (2026-11-30,
       the owner: «the highlight must bend too») */
    /* the key light as a wide source (a window, a softbox): mirrored where the face is tilted toward it by half its
       angle from the eye (LITE.W, from the CPU), in a band across the rim as wide as MATC.Z (radians of tilt), along
       every part of the rim that faces it, falling off as its turn from the light to the power MATC.W. On a drop it is
       an arc round the corner toward the light and along the sides beside it, as the references' buttons have it; a
       cone round one direction made a dot in the corner (2026-11-30) */
    "  mediump float tilt=acos(clamp(cz,-1.,1.)),tq=(tilt-lite.w)/max(matc.z,.01),facing=max(dot(G,lxy),0.);\n"
    "  mediump float area=matc.y*exp(-tq*tq)*pow(facing,max(matc.w,.05))*power*look.y;\n"
    "  mediump float far=max(dot(-G,lxy),0.),bd=(D/B-matd.y)/matd.z,fq=far*far,caus=fq*fq*exp(-bd*bd)*2.7;\n"
    "  mediump vec3 cc=mix(glow.rgb,mix(vec3(1.,.95,.86),vec3(1.,.80,.52),mate.y),clamp(caus-.6,0.,1.));\n"
    "  mediump float lit=max(dot(g,lxy),0.);\n"
    /* the edge's line: bright toward the light and, where the light leaves the glass, on the far side (MATD.W of it) */
    "  mediump float el_=max(lit,fq*matd.w),l2=lit*lit;\n"
    /* and wider on the corner that faces the light (MATE.X pixels more there): the arc of light the references'
       buttons carry on that corner */
    "  mediump vec3 edge=mix(glow.rgb,vec3(1.),.2+.8*lit)*(smoothstep(mate.z+mate.x*l2*l2,0.,d)*(.35+.65*el_)*power*mat1.x*look.z);\n"
    /* a thick slab's second contour, where its top face begins (white toward the light, the glass's colour away from
       it), and its side wall a little lighter than its face */
    "  mediump float ic=(d-(matg.x>0.?matg.x:B-3.))/matg.y,inner=exp(-ic*ic)*matb.z*look.z*power,wall=matc.x*(1.-smoothstep(B*.6,B,D));\n"
    "  mediump vec3 extra=cc*(caus*power*mat0.w*look.w)+edge+mix(glow.rgb,vec3(1.),.25+.75*lit)*(inner*(.05+.95*lit*lit+.22*far))+vec3(wall)-vec3(smoothstep(2.4,.8,d)*mat1.y);\n"
    "  float n2=nh*nh,n4=n2*n2,n8=n4*n4,n16=n8*n8,n32=n16*n16,n64=n32*n32,n128=n64*n64;\n"

    "  col*=exp(-sig*path);\n"
    "  col=mix(col,tint.rgb,look.x);\n"
    "  col=mix(col,mix(env0,env1,sky*sky),F)+max(n128*n32-nf.x,0.)*mat0.y*power+max(n16*n8-nf.y,0.)*mat0.z*power+extra+wide+mix(glow.rgb,vec3(1.),.85)*area;\n"
    "  col=clamp(col,0.,1.);\n"
    "  o=vec4(fr.rgb+fr.a*(col-un),1.);}\n";
/* The frames' texels: uploaded, their bytes B G R x are read as r g b a and turned here; imported as dma-bufs they come
   in their own order. */
enum{GG_PLAIN,GG_ROOT_V,GG_INTERIOR};
static const char*gg_px_define(const Gg*g){
    if(g->variant==GG_ROOT_V)return g->shared?"#version 300 es\n#define PX(t) (t)\n#define ROOT 1\n":"#version 300 es\n#define PX(t) (t).bgra\n#define ROOT 1\n";
    if(g->variant==GG_INTERIOR)return g->shared?"#version 300 es\n#define PX(t) (t)\n#define INTERIOR 1\n":"#version 300 es\n#define PX(t) (t).bgra\n#define INTERIOR 1\n";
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
    memset(g,0,sizeof(*g));g->w=w;g->h=h;g->stride=stride;g->flip=1.f;for(int k=0;k<5;k++)g->shared_fd[k]=-1;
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
        for(int k=0;k<5;k++){gg_eglDestroyImage(g->display,g->shared_image[k]);close(g->shared_fd[k]);g->shared_image[k]=NULL;g->shared_fd[k]=-1;}
        g->shared=false;g->flip=1.f;g->frame=gg_texture(w,h,NULL,GG_GL_NEAREST);g->under=gg_texture(w,h,NULL,GG_GL_LINEAR);g->back=gg_texture(w,h,NULL,GG_GL_NEAREST);
        gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->back_fbo);gg_glFramebufferTexture2D(GG_GL_FRAMEBUFFER,GG_GL_COLOR_ATTACHMENT0,GG_GL_TEXTURE_2D,g->back,0);
        if(gg_glCheckFramebufferStatus(GG_GL_FRAMEBUFFER)!=GG_GL_FRAMEBUFFER_COMPLETE){snprintf(g->error,sizeof(g->error),"framebuffer incomplete");gg_stop(g);return false;}
    }
    g->prog_copy=gg_program(g,GG_COPY_VS,GG_COPY_FS);g->variant=GG_PLAIN;g->prog_shadow=gg_program(g,GG_VS,GG_SHADOW_FS);g->prog_glass=gg_program(g,GG_VS,GG_GLASS_FS);
    g->variant=GG_ROOT_V;g->prog_root=gg_program(g,GG_VS,GG_GLASS_FS);g->variant=GG_INTERIOR;g->prog_in=gg_program(g,GG_VS,GG_IN_FS);g->variant=GG_PLAIN;
    if(!g->prog_copy||!g->prog_shadow||!g->prog_glass||!g->prog_root||!g->prog_in){gg_stop(g);return false;}
    gg_glGenVertexArrays(1,&g->vao);gg_glBindVertexArray(g->vao);gg_glGenBuffers(1,&g->vbo);gg_glBindBuffer(GG_GL_ARRAY_BUFFER,g->vbo);
    for(GgGLuint k=0;k<GG_ATTRS;k++){gg_glEnableVertexAttribArray(k);gg_glVertexAttribPointer(k,4,GG_GL_FLOAT,0,(GgGLsizei)sizeof(GgPane),(const void*)(uintptr_t)gg_attr_offset[k]);gg_glVertexAttribDivisor(k,1);}
    gg_glUseProgram(g->prog_copy);gg_glUniform1i(gg_glGetUniformLocation(g->prog_copy,"frame"),0);gg_glUniform1f(gg_glGetUniformLocation(g->prog_copy,"flip"),g->flip);
    GgGLuint ps[4]={g->prog_shadow,g->prog_glass,g->prog_root,g->prog_in};
    for(int k=0;k<4;k++){gg_glUseProgram(ps[k]);gg_glUniform2f(gg_glGetUniformLocation(ps[k],"res"),(float)w,(float)h);gg_glUniform1f(gg_glGetUniformLocation(ps[k],"flip"),g->flip);
#define GG_U(name) g->u[k].name=gg_glGetUniformLocation(ps[k],#name)
        GG_U(L);GG_U(power);GG_U(mode);GG_U(env0);GG_U(env1);GG_U(mat0);GG_U(mat1);GG_U(matb);GG_U(matc);GG_U(matd);GG_U(mate);GG_U(matf);GG_U(matg);GG_U(eta);GG_U(lite);GG_U(sun);GG_U(nf);g->u[k].hh=gg_glGetUniformLocation(ps[k],"hh3");
#undef GG_U
        if(k){gg_glUniform1i(gg_glGetUniformLocation(ps[k],"frame"),0);gg_glUniform1i(gg_glGetUniformLocation(ps[k],"under"),1);}}
    g->u_shadow=gg_glGetUniformLocation(g->prog_shadow,"shadow");
    gg_glViewport(0,0,w,h);g->started=true;return true;
}
static bool gg_start(Gg*g,int w,int h){return gg_start_shared(g,w,h,w,-1,0,0);}
/* The page and what lies under its panes, as the CPU drew them (W x H pixels of B G R clear, rows top down): uploaded,
   or, shared, only made the GPU's to read (the CPU's caches written out). */
static void gg_upload(Gg*g,const uint32_t*frame,const uint32_t*under){
    if(g->shared){if(frame)gg_shared_sync(g,0,true);if(under)gg_shared_sync(g,g->under_cur?4:1,true);return;}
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
    gg_glActiveTexture(GG_GL_TEXTURE0+1);gg_glBindTexture(GG_GL_TEXTURE_2D,g->shared&&g->under_cur?g->under2:g->under);gg_glActiveTexture(GG_GL_TEXTURE0);gg_glBindTexture(GG_GL_TEXTURE_2D,g->frame);
    gg_glBindVertexArray(g->vao);gg_glBindBuffer(GG_GL_ARRAY_BUFFER,g->vbo);
    float abbe=90.f-70.f*look->dispersion,nd=1.52f,dn=(nd-1.f)/abbe,Bc=dn/(1.f/(.4861f*.4861f)-1.f/(.6563f*.6563f)),Ac=nd-Bc/(.5876f*.5876f);
    /* what of the light is the same for every pixel of a frame, worked out here and not in the shaders (2026-11-30: an
       arcsine, a sine, a cosine and three square roots a rim's pixel): its direction along the screen, a lift's throw,
       the half vector of the light and the eye and the flat face's share of the two glints */
    float ll=sqrtf(lx*lx+ly*ly),ux=ll>1e-6f?lx/ll:0.f,uy=ll>1e-6f?ly/ll:-1.f,sz=lz<.05f?.05f:(lz>1.f?1.f:lz),elc=asinf(sz),ce=cosf(elc),se=sinf(elc);
    float hx=ux*ce,hy=uy*ce,hz=se+1.f,hl=sqrtf(hx*hx+hy*hy+hz*hz);hx/=hl;hy/=hl;hz/=hl;
    float sl=sqrtf(ux*ux+uy*uy+lz*lz),f2=hz*hz,f4=f2*f2,f8=f4*f4,f16=f8*f8,f32=f16*f16,f64=f32*f32,f128=f64*f64;
    GgGLuint ps[4]={g->prog_shadow,g->prog_glass,g->prog_root,g->prog_in};
    for(int k=0;k<4;k++){gg_glUseProgram(ps[k]);gg_glUniform3f(g->u[k].L,lx,ly,lz);gg_glUniform1f(g->u[k].power,power);gg_glUniform1f(g->u[k].mode,k==0?1.f:(k==3?3.f:2.f));
        gg_glUniform4f(g->u[k].lite,ux,uy,ce/(se>.25f?se:.25f),acosf(hz));gg_glUniform3f(g->u[k].hh,hx,hy,hz);gg_glUniform3f(g->u[k].sun,ux/sl,uy/sl,lz/sl);gg_glUniform2f(g->u[k].nf,f128*f32,f16*f8);
        gg_glUniform3f(g->u[k].env0,look->env_dark[0],look->env_dark[1],look->env_dark[2]);gg_glUniform3f(g->u[k].env1,look->env_light[0],look->env_light[1],look->env_light[2]);
        gg_glUniform4f(g->u[k].mat0,look->fresnel0,look->glint,look->sheen,look->caustic);gg_glUniform4f(g->u[k].mat1,look->rim,look->edge_dark,look->band,look->shade);
        gg_glUniform4f(g->u[k].matb,look->band_at,look->band_soft,look->inner,look->band_near);gg_glUniform4f(g->u[k].matc,look->wall,look->gloss,look->gloss_at,look->gloss_curve);gg_glUniform4f(g->u[k].matd,look->fres,look->caustic_at,look->caustic_wide,look->edge_far);gg_glUniform4f(g->u[k].mate,look->edge_lit,look->hot_warm,look->edge_wide,0.f);gg_glUniform4f(g->u[k].matf,look->spill,look->spill_at,look->spill_wide,0.f);gg_glUniform4f(g->u[k].matg,look->inner_at,look->inner_wide,0.f,0.f);
        gg_glUniform3f(g->u[k].eta,1.f/(Ac+Bc/(.610f*.610f)),1.f/(Ac+Bc/(.550f*.550f)),1.f/(Ac+Bc/(.465f*.465f)));}
    /* the page, then the roots' glass over it: a root's shader throws no fragment away (outside its rounded corners it
       writes the page again), so the GPU may drop the copy's fragments it covers (a depth buffer to keep the copy from
       under the roots cost more than it saved on the Mali-G57: 16.6 ms a frame for 12.8) */
    if(!(gg_skip&1)){gg_glUseProgram(g->prog_copy);gg_glDrawArrays(GG_GL_TRIANGLES,0,3);}
    if(g->roots&&!(gg_skip&2)){gg_glUseProgram(g->prog_root);gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,48,g->roots);
        gg_glUseProgram(g->prog_in);gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,18,g->roots);}
    if(g->buttons){
        /* the buttons' data begin after the roots': the attributes' offsets moved to them */
        for(GgGLuint k=0;k<GG_ATTRS;k++)gg_glVertexAttribPointer(k,4,GG_GL_FLOAT,0,(GgGLsizei)sizeof(GgPane),(const void*)(uintptr_t)((size_t)g->roots*sizeof(GgPane)+gg_attr_offset[k]));
        gg_glUseProgram(g->prog_shadow);gg_glUniform1f(g->u_shadow,look->shadow);
        if(!(gg_skip&4)){gg_glEnable(GG_GL_BLEND);gg_glBlendFunc(GG_GL_ONE,GG_GL_SRC_ALPHA);gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,24,g->buttons);gg_glDisable(GG_GL_BLEND);}
        if(!(gg_skip&8)){gg_glUseProgram(g->prog_glass);gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,48,g->buttons);
            gg_glUseProgram(g->prog_in);gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,18,g->buttons);}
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
    GgGLuint tex[5]={0,0,0,0,0};bool ok=true;
    for(int k=0;k<5&&ok;k++){   /* FRAME, UNDER 0, OUT 0, OUT 1, UNDER 1 */
        struct udmabuf_create c;memset(&c,0,sizeof(c));c.memfd=(uint32_t)memfd;c.flags=UDMABUF_FLAGS_CLOEXEC;c.offset=first+(uint64_t)k*slot;c.size=slot;
        g->shared_fd[k]=ioctl(ud,UDMABUF_CREATE,&c);
        if(g->shared_fd[k]<0){why=strerror(errno);ok=false;break;}
        /* B G R x in memory: ARGB8888 as DRM names it for the frames (the top byte the front surface's clearness), XRGB8888 for OUT */
        intptr_t at[]={GG_EGL_WIDTH,g->w,GG_EGL_HEIGHT,g->h,GG_EGL_LINUX_DRM_FOURCC_EXT,(intptr_t)(k<2||k==4?0x34325241:0x34325258),
            GG_EGL_DMA_BUF_PLANE0_FD_EXT,g->shared_fd[k],GG_EGL_DMA_BUF_PLANE0_OFFSET_EXT,0,GG_EGL_DMA_BUF_PLANE0_PITCH_EXT,(intptr_t)g->stride*4,GG_EGL_NONE};
        g->shared_image[k]=gg_eglCreateImage(g->display,NULL,GG_EGL_LINUX_DMA_BUF_EXT,NULL,at);
        if(!g->shared_image[k]){why="EGL does not take it";ok=false;break;}
        gg_glGenTextures(1,&tex[k]);gg_glBindTexture(GG_GL_TEXTURE_2D,tex[k]);gg_glEGLImageTargetTexture2DOES(GG_GL_TEXTURE_2D,g->shared_image[k]);
        if(gg_glGetError()){why="no texture of it";ok=false;break;}
        GgGLint filter=k==1||k==4?GG_GL_LINEAR:GG_GL_NEAREST;
        gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_MIN_FILTER,filter);gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_MAG_FILTER,filter);
        gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_WRAP_S,GG_GL_CLAMP_TO_EDGE);gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_WRAP_T,GG_GL_CLAMP_TO_EDGE);
    }
    close(ud);
    if(!ok){for(int k=0;k<5;k++){if(g->shared_image[k])gg_eglDestroyImage(g->display,g->shared_image[k]);if(g->shared_fd[k]>=0)close(g->shared_fd[k]);g->shared_image[k]=NULL;g->shared_fd[k]=-1;}
        while(gg_glGetError()){}
        fprintf(stderr,"glass_gpu: the shared frames are not imported (%s, EGL 0x%x): they are uploaded\n",why,(unsigned)gg_eglGetError());
        return false;}
    /* OUT's memory runs top down and GL's rows bottom up: frames are drawn turned over, so memory has them upright */
    g->frame=tex[0];g->under=tex[1];g->out_tex[0]=tex[2];g->out_tex[1]=tex[3];g->under2=tex[4];g->flip=-1.f;return true;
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
