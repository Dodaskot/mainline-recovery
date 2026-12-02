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
    GG_FN(void,glGenSamplers,(GgGLsizei,GgGLuint*)) GG_FN(void,glSamplerParameteri,(GgGLuint,GgGLenum,GgGLint)) GG_FN(void,glBindSampler,(GgGLuint,GgGLuint)) \
    GG_FN(void,glTexParameteri,(GgGLenum,GgGLenum,GgGLint)) GG_FN(void,glGenFramebuffers,(GgGLsizei,GgGLuint*)) GG_FN(void,glBindFramebuffer,(GgGLenum,GgGLuint)) \
    GG_FN(void,glFramebufferTexture2D,(GgGLenum,GgGLenum,GgGLenum,GgGLuint,GgGLint)) GG_FN(GgGLenum,glCheckFramebufferStatus,(GgGLenum)) \
    GG_FN(GgGLuint,glCreateShader,(GgGLenum)) GG_FN(void,glShaderSource,(GgGLuint,GgGLsizei,const char*const*,const GgGLint*)) GG_FN(void,glCompileShader,(GgGLuint)) \
    GG_FN(void,glGetShaderiv,(GgGLuint,GgGLenum,GgGLint*)) GG_FN(void,glGetShaderInfoLog,(GgGLuint,GgGLsizei,GgGLsizei*,char*)) GG_FN(GgGLuint,glCreateProgram,(void)) \
    GG_FN(void,glDeleteProgram,(GgGLuint)) GG_FN(void,glAttachShader,(GgGLuint,GgGLuint)) GG_FN(void,glBindAttribLocation,(GgGLuint,GgGLuint,const char*)) GG_FN(void,glLinkProgram,(GgGLuint)) GG_FN(void,glGetProgramiv,(GgGLuint,GgGLenum,GgGLint*)) \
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
    GG_FN(void,glClear,(unsigned int)) GG_FN(void,glClearDepthf,(GgGLfloat)) \
    GG_FN(void,glDeleteTextures,(GgGLsizei,const GgGLuint*)) GG_FN(void,glDeleteFramebuffers,(GgGLsizei,const GgGLuint*))
GG_EGL_FNS GG_GL_FNS
static void(*gg_glEGLImageTargetTexture2DOES)(GgGLenum,void*);
/* Optional hardware timing. An unavailable/disjoint timer is never reported as a zero-cost GPU frame. */
static void(*gg_glGenQueriesEXT)(GgGLsizei,GgGLuint*);
static void(*gg_glDeleteQueriesEXT)(GgGLsizei,const GgGLuint*);
static void(*gg_glBeginQueryEXT)(GgGLenum,GgGLuint);
static void(*gg_glEndQueryEXT)(GgGLenum);
static void(*gg_glGetQueryObjectui64vEXT)(GgGLuint,GgGLenum,uint64_t*);
static void(*gg_glGetIntegervOptional)(GgGLenum,GgGLint*);
#undef GG_FN

#include "glass_gpu_proto.h"
#include "glass_print_light.h"
#include "glass_receiver_field.h"

typedef struct{float w,h,r,b;int x,y,cw,ch;}GgGeometryEntry;
#define GG_GEOMETRY_W 1024
#define GG_GEOMETRY_H 2048
#define GG_GEOMETRY_ENTRIES 192
typedef struct{
    void*egl_lib,*gl_lib;GgEGLDisplay display;GgEGLContext context;bool started,dmabuf;
    int variant;                  /* which variant of a shader is being compiled: GG_PLAIN, GG_ROOT_V (a root pane's rim), GG_INTERIOR (a pane's flat middle) */
    bool shared;int shared_fd[GG_SLOTS];GgEGLImage shared_image[GG_SLOTS];GgGLuint under2,room;int under_cur;   /* FRAME, UNDER and the OUTs are the interface's own memory, imported: no upload, no read back */
    GgGLuint out_tex[2],out_fbo[2];int out;                    /* the two OUTs as what is drawn into, and which this frame goes to */
    float view_shift[2],eye_delta[3];
    int stride;float flip;        /* a row of the shared frames, pixels; -1: drawn top down, straight into OUT */
    int w,h;bool timer_ready;unsigned int timer_zero_results;GgGLuint timer_query;GgGLint timer_disjoint;GgGLenum timer_error,timer_setup_prior_error;
    GgGLuint print_light;
    float print_azimuth,print_elevation;
    bool print_current;
    GgGLuint transfer,lower_light,lower_fbo,prog_lower,room_panels,surround_sampler,frame,under,back,back_fbo,frame_fbo,scan_tex,scan_fbo,vao,vbo;GgEGLImage scan_image;
    struct {
        GgGLuint color[3],fbo[3],program,native_program,detail_depth,detail_program;
        float native_pose[6];bool native_valid;
        int w,h;bool enabled,attempted,moving,guide_valid,detail_valid,detail;
    } lighting;
    bool readable;int readable_count,readable_light;GgGLuint prog_readable,prog_copy,prog_shadow,prog_glass,prog_root,prog_in,prog_inlay,prog_inlay_flat,prog_root_cached;bool root_cache_attempted,lower_attempted,geometry_all;
    GgGLuint geometry;bool geometry_enabled;int geometry_count,geometry_x,geometry_y,geometry_row;
    GgGeometryEntry geometry_entry[GG_GEOMETRY_ENTRIES];
    struct{GgGLint printPower,L,power,mode,env0,env1,mat0,mat1,matb,matc,matd,mate,matf,matg,eta,lite,hh,sun,nf,roomView,crownBeam,viewShift,entrySlope,eyeDelta,flatView,flatSlope,roomFront,roomTangent,roomUp,crownNormal,crownAxisU,crownAxisV;}u[8];   /* of prog_shadow, prog_glass, prog_root, prog_in */
    GgGLint transfer_weights[3][4],transfer_on,u_shadow,lower_active;
    char renderer[96],version[64],error[160];
    bool inlaid[GG_PANES];
    int roots,buttons;            /* the vertex buffer holds the roots, then the buttons */
    int root_batch_end[GG_PANES];
}Gg;

/* The panes' vertex attributes: box, clip, prm, tint, glow, and (body, band, rim, hot). */
#define GG_ATTRS 7u
static const size_t gg_attr_offset[GG_ATTRS]={0,16,32,48,64,80,96};
static bool gg_load(Gg*g){
#ifdef __ANDROID__
    g->egl_lib=dlopen("libEGL.so",RTLD_NOW|RTLD_LOCAL);g->gl_lib=dlopen("libGLESv3.so",RTLD_NOW|RTLD_LOCAL);
#else
    g->egl_lib=dlopen("libEGL.so.1",RTLD_NOW|RTLD_LOCAL);g->gl_lib=dlopen("libGLESv2.so.2",RTLD_NOW|RTLD_LOCAL);
#endif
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
/* Finite penumbra support, measured from the rounded silhouette in native pixels. */
#define GG_SHADOW_REACH "float shadowReach(float lift){return clamp(16.+1.2*lift,20.,52.); }\n"
static const char*GG_VS=
    "flat out highp int lowerCell;flat out vec2 fluxShape;uniform vec3 eyeDelta;\n"
    "layout(location=0) in vec4 a_box;layout(location=1) in vec4 a_clip;layout(location=2) in vec4 a_prm;layout(location=3) in vec4 a_tint;layout(location=4) in vec4 a_glow;layout(location=5) in vec4 a_look;layout(location=6) in vec4 a_geo;\n"
    "uniform vec2 res;uniform float mode,flip,power;uniform vec3 L,env0,env1,flatView;uniform vec4 mat0,mat1,matb,matc,lite;\n"
    "#ifdef INTERIOR\n"
    "out vec4 uvt;out vec4 e;flat out vec4 fa,fb,inkOptics,box,sceneClip;flat out vec2 opticalProfile;\n"
    "#else\n"
    "out vec2 uv;flat out vec4 box,prm,tint,glow,look,geo;flat out vec4 sampleBox,sceneClip;flat out vec3 flat_a,flat_b,sig;\n"
    "#endif\n"
    GG_SHADOW_REACH
    "void main(){int v=gl_VertexID%6,part=gl_VertexID/6;vec2 c=vec2(float(v==1||v==2||v==4),float(v>=2&&v!=3));\n"
    "fluxShape=vec2(0.);\n"
    "if(a_prm.w>1.5){\n"
    " float slab=max(.001,1.22*a_prm.y*a_prm.z); vec2 aspect=(a_box.zw-a_box.xy)/slab; float best=1.e10;\n"
    " {vec2 v=aspect/vec2(5.21712271,3.59736620)-1.;float delta=dot(v,v);if(delta<best){best=delta;fluxShape.x=0.;}}\n"
    " {vec2 v=aspect/vec2(11.31630055,6.07727252)-1.;float delta=dot(v,v);if(delta<best){best=delta;fluxShape.x=1.;}}\n"
    " {vec2 v=aspect/vec2(12.85943245,4.65691381)-1.;float delta=dot(v,v);if(delta<best){best=delta;fluxShape.x=2.;}}\n"
    " {vec2 v=aspect/vec2(6.14712623,4.65691381)-1.;float delta=dot(v,v);if(delta<best){best=delta;fluxShape.x=3.;}}\n"
    " fluxShape.y=1.-smoothstep(.025,.20,best);\n"
    "}\n"
    "  lowerCell=gl_InstanceID;vec4 b=a_box;\n"
    "  if(mode==1.){\n"
    /* The receiver fades to the blend identity at this signed distance.
       Its entire rounded support fits in this rectangle at every light pose. */
    "    float reach=shadowReach(a_glow.a);b=a_box+vec4(-reach,-reach,reach,reach);\n"
    "    vec4 in_=a_box+vec4(a_prm.x,a_prm.x,-a_prm.x,-a_prm.x);\n"
    "    if(part==0)b.w=in_.y;else if(part==1)b.y=in_.w;else if(part==2){b.y=in_.y;b.w=in_.w;b.z=in_.x;}else{b.y=in_.y;b.w=in_.w;b.x=in_.z;}\n"
    "  }else if(mode>=2.){\n"
    /* I: the box less its corners' squares (a corner is as large as its radius, or the rim where that is wider);
       E: the box less its rim */
    "    float B=a_prm.y,H=min(a_box.z-a_box.x,a_box.w-a_box.y)*.5,shrink=clamp(max(min(.5,a_prm.x/(1.15*B)),1.-(H-a_prm.x)/B),0.,1.);\n"
    "    float cr=a_prm.x+(1.-shrink)*B+1.;B+=1.;vec4 o=a_box,i=a_box+vec4(cr,cr,-cr,-cr),e_=a_box+vec4(B,B,-B,-B);i.zw=max(i.zw,i.xy);\n"
    "    if(mode==2.){\n"
    "      if(part==0)b=vec4(o.x,o.y,i.x,i.y);else if(part==1)b=vec4(i.z,o.y,o.z,i.y);else if(part==2)b=vec4(o.x,i.w,i.x,o.w);else if(part==3)b=vec4(i.z,i.w,o.z,o.w);\n"
    "      else if(part==4)b=vec4(i.x,o.y,i.z,e_.y);else if(part==5)b=vec4(i.x,e_.w,i.z,o.w);else if(part==6)b=vec4(o.x,i.y,e_.x,i.w);else b=vec4(e_.z,i.y,o.z,i.w);\n"
    "    }else{\n"
    "      if(part==0)b=vec4(i.x,e_.y,i.z,e_.w);else if(part==1)b=vec4(e_.x,i.y,i.x,i.w);else b=vec4(i.z,i.y,e_.z,i.w);}\n"
    "    b=vec4(max(b.xy,a_box.xy),min(b.zw,a_box.zw));\n"
    "  }\n"
    "  b=vec4(max(b.xy,a_clip.xy),min(b.zw,a_clip.zw));b.zw=max(b.zw,b.xy);vec2 p=mix(b.xy,b.zw,c);\n"
    "  float T=a_prm.y*a_prm.z*(a_prm.w>1.5?1.22:1.);vec3 sg=-log(clamp(a_tint.rgb,.02,1.))/max(T,1.)*a_tint.a;\n"
    "  float sky=.5+.5*L.z,faceF=mat0.x,travel=T;if(a_prm.w>1.5){sky=flatView.x;faceF=flatView.y;travel*=flatView.z;}vec3 trans=exp(-sg*travel);\n"
    "  vec3 fa_=trans*(1.-a_look.x)*(1.-faceF);\n"
    "  vec3 fb_=(a_tint.rgb*a_look.x)*(1.-faceF)+mix(env0,env1,sky*sky)*faceF;\n"
    "#ifdef INTERIOR\n"
    /* T: across the pane toward the light (0 at its middle, 1 at its edge); E: how far inside the rim, from each side */
    "  vec2 pn=(p-(a_box.xy+a_box.zw)*.5)/((a_box.zw-a_box.xy)*.5);uvt=vec4(p/res,dot(pn,lite.xy),dot(pn,vec2(-lite.y,lite.x)));\n"
    "  e=vec4(p-a_box.xy-a_prm.y,a_box.zw-a_prm.y-p);\n"
    "  box=a_box;sceneClip=vec4(max(a_clip.xy,vec2(0.))+.5,min(a_clip.zw,res)-.5);\n"
    "  opticalProfile=vec2(T,a_prm.x);inkOptics=vec4(mix(env0,env1,sky*sky)*faceF, a_prm.w>1.5?.80:0.);\n"
    "  fa=vec4(fa_,a_look.y*mat1.z*power);fb=vec4(fb_,1./(matb.w*min(a_box.z-a_box.x,a_box.w-a_box.y)));\n"
    "#else\n"
    "  box=a_box;sceneClip=vec4(max(a_clip.xy,vec2(0.))+.5,min(a_clip.zw,res)-.5);sampleBox=vec4(max(a_box.xy,a_clip.xy)+.5,min(a_box.zw,a_clip.zw)-.5);prm=a_prm;tint=a_tint;glow=a_glow;look=a_look;geo=a_geo;sig=sg;flat_a=fa_;flat_b=fb_;uv=p/res;\n"
    "#endif\n"
    "  gl_Position=vec4(p.x/res.x*2.-1.,(1.-p.y/res.y*2.)*flip,0.,1.);}\n";
/* Both paths use the same projected environment on the face. The surrounding
   page is reflected about the exit side, so its order reverses with depth.
   Grazing light brings more of the environment across the glass. */
/* Light enters the polished side of the rounded slab. Trace each wavelength
   back to that finite entrance, with Snell's law for its normal and tangential
   components. A lightly scattering layer reveals the path inside the slab.
   Average successive returns as the angular footprint broadens with travel.
   The receiver samples the same bundle at the far bevel. */
#define GG_SIDE_TRANSMISSION \
    " vec3 secondarySource(vec3 light){\n" \
    "     float h=length(light.xy);vec2 radial=light.xy/max(h,.0001),tangent=vec2(-radial.y,radial.x);\n" \
    "     float ec=.70710678*(h+light.z),es=.70710678*(light.z-h);\n" \
    "     return vec3((ec*.11394741-es*.70710678)*radial-.69786531*tangent,es*.11394741+ec*.70710678);\n" \
    " }\n" \
    " vec3 sideTransmission(vec2 p,vec4 pane,vec2 profile,vec3 light,vec3 etaWave){\n" \
    "     float horizontal=length(light.xy);\n" \
    "     if(horizontal<.025||profile.x<=0.)return vec3(0.);\n" \
    "     vec2 dir=light.xy/horizontal,axis=vec2(-dir.y,dir.x);\n" \
    "     vec2 halfSize=.5*(pane.zw-pane.xy),q=p-.5*(pane.xy+pane.zw);\n" \
    "     float radius=min(profile.y,min(halfSize.x,halfSize.y));\n" \
    "     vec2 core=halfSize-radius,ray=dir,border=q,outward=dir;float entryCos=0.;\n" \
    /* The boundary must meet the ray inside the glass, not its air direction.
       Two Snell corrections refine the side normal around a rounded corner;
       all three wavelengths then share this geometric entrance. */ \
    "     for(int i=0;i<3;i++){\n" \
    "         vec2 toWall=(halfSize-sign(ray)*q)/max(abs(ray),vec2(.0001));\n" \
    "         float t=max(0.,min(toWall.x,toWall.y));border=q+ray*t;\n" \
    "         if(all(greaterThan(abs(border),core))){\n" \
    "             vec2 fromArc=q-clamp(border,-core,core),crossRay=vec2(-ray.y,ray.x);\n" \
    "             float across=dot(fromArc,crossRay);\n" \
    "             t=max(0.,sqrt(max(0.,radius*radius-across*across))-dot(fromArc,ray));border=q+t*ray;\n" \
    "         }\n" \
    "         outward=border-clamp(border,-core,core);outward/=max(.001,length(outward));\n" \
    "         entryCos=max(0.,dot(outward,light.xy));\n" \
    "         if(i<2){float ct=sqrt(1.-etaWave.g*etaWave.g*(1.-entryCos*entryCos));\n" \
    "             vec2 bent=etaWave.g*light.xy+(ct-etaWave.g*entryCos)*outward;\n" \
    "             vec2 entry=q+bent*(dot(border-q,outward)/ct);\n" \
    "             if((abs(outward.x)<.001 && abs(entry.x)<=core.x)||(abs(outward.y)<.001 && abs(entry.y)<=core.y)){border=entry;break;}\n" \
    "             ray=normalize(bent);}\n" \
    "     }\n" \
    "     vec2 tangent=vec2(-outward.y,outward.x);\n" \
    "     float depth=max(0.,dot(border-q,outward))/profile.x;\n" \
    "     vec3 travel=depth*inversesqrt(1.-etaWave*etaWave*(1.-entryCos*entryCos));\n" \
    "     vec3 offset=etaWave*dot(light.xy,tangent)*travel;\n" \
    "     vec3 chord=vec3(dot(q,axis)/profile.x)+dot(outward,axis)*depth+dot(tangent,axis)*offset;\n" \
    "     float sourceWidth=max(.57,.72*min(halfSize.x,halfSize.y)/profile.x);vec3 width=sourceWidth+.11*travel;\n" \
    "     vec3 aperture=exp(-(chord*chord)/(width*width));\n" \
    "     vec3 height=etaWave*max(light.z,0.)*travel;\n" \
    "     vec3 footprint=.5+.5*cos(3.14159265*(height-.46));\n" \
    "     vec3 spread=exp(-.10*travel*travel);\n" \
    "     vec3 phase=18.3469*(365.+75.*clamp(dot(border/halfSize,axis),-1.,1.))*sqrt(1.-(1.-entryCos*entryCos)/2.1316)/vec3(610.,550.,465.);\n" \
    "     vec3 spectrum=.24+.76*(.5+.5*cos(phase));\n" \
    "     return spectrum*aperture*exp(-.075*travel)*mix(vec3(.64),.33+.67*footprint,spread)\n" \
    "            *entryCos*smoothstep(.025,.25,horizontal);\n" \
    " }\n"
#define GG_FACE_REFLECTION \
    GG_SIDE_TRANSMISSION \
    "uniform vec4 crownBeam,roomView;uniform vec2 viewShift,entrySlope;uniform vec3 eyeDelta,flatView,flatSlope;uniform sampler2D printLayer,roomPanels;\n" \
    "uniform vec3 crownNormal,crownAxisU,crownAxisV,roomFront,roomTangent;uniform vec4 roomUp;\n" \
    "flat in highp vec2 fluxShape;\n" \
    "uniform sampler2D printLight;uniform float printPower;\n" \
    "vec3 illuminatedPrint(vec3 rgb,vec2 at){\n" \
    "    if(fluxShape.y<=0. || printPower<=0.) return rgb;\n" \
    "    vec2 uv=(at-box.xy)/(box.zw-box.xy);\n" \
    "    uv=clamp(uv,vec2(.5/32.,.5/24.),vec2(1.-.5/32.,1.-.5/24.));vec3 fields=texture(printLight,vec2(uv.x*.5,(fluxShape.x+uv.y)*.25)).rgb;\n" \
    "    vec3 field=(fields*255.-128.)*fluxShape.y;\n" \
    "    vec3 gain=max(vec3(.01),1.+field*printPower);\n" \
    "    vec3 linear=mix(rgb/12.92,pow((rgb+.055)/1.055,vec3(2.4)),step(vec3(.04045),rgb))*gain;\n" \
    "    return mix(12.92*linear,1.055*pow(linear,vec3(1./2.4))-.055,step(vec3(.0031308),linear));\n" \
    "}\n" \
    "vec3 pageSample(vec2 at){\n" \
    "    return PX(texture(surround,clamp(at,sceneClip.xy,sceneClip.zw)/res)).rgb;\n" \
    "}\n" \
    "vec3 faceReflection(vec3 col,vec2 p,vec2 bend,float ink,vec2 profile,float crownHeight){\n" \
    "    vec2 h=(box.zw-box.xy)*.5,pn=(p-box.xy)/h-1.,dir=lite.xy;\n" \
    /* At normal incidence the in-plane azimuth is undefined. A broad source
       appears centred and the residual directional image tends to zero. */ \
    "    float orient=smoothstep(.012,.34,lite.z);vec3 axialImage=col;\n" \
    "    if(orient<1.){vec2 axial=pn+.52*bend;\n" \
    "      float zenith=.045*exp(-1.6*dot(axial,axial))*clamp(power,0.,1.)*(1.-.45*ink);\n" \
    "      axialImage=mix(col,env1,zenith);if(orient==0. && roomView.w==0.)return axialImage;}\n" \
    "     vec2 scatterAt=p+.5*profile.x*(viewShift+bend*.18);\n" \
    "     vec3 through=sideTransmission(scatterAt,box,profile,sun,eta);\n" \
    "     col+=.32*clamp(power,0.,1.)*(1.-.52*ink)*(1.-.53*clamp(col,0.,1.))*through;\n" \
    "    float grazing=1.-smoothstep(.15,.80,sun.z);\n" \
    /* The reflected image of a finite area source moves across the face.
       At low elevation the tile lies almost wholly inside its projected cone. */ \
    "    float flood=1.-smoothstep(.42,.70,sun.z);\n" \
    "    float roomZ=roomView.z;vec2 roomDir=roomView.xy,roomAxis=vec2(-roomDir.y,roomDir.x);\n" \
    "    float roomGrazing=1.-smoothstep(.15,.80,roomZ),roomFlood=1.-smoothstep(.42,.70,roomZ);\n" \
    "    vec2 field=pn+.52*bend-roomDir*mix(1.38,.05-.15*roomFlood,roomGrazing);\n" \
    "    vec2 lens=vec2(dot(field,roomDir)/(mix(.70,1.58,roomGrazing)+.52*roomFlood),dot(field,roomAxis)/(1.52+.83*roomFlood));\n" \
    "    float fieldMask=1.-smoothstep(.08,1.60,dot(lens,lens));\n" \
    "    float along=dot(pn+.30*bend,roomDir),across=dot(pn,roomAxis);\n" \
    "    float sweep=along-.26*across*across-mix(1.02,-.88,roomGrazing);\n" \
    "    float exposure=fieldMask*mix(.12+.88*smoothstep(-.30,.26,sweep),1.,roomFlood)*clamp(power,0.,1.4);\n" \
    /* The change in mirror direction is linear in the change in incident
       direction at a fixed surface normal. Project it onto a finite room at
       1.55 slab heights so the image stays finite across the horizon. */ \
    "    float normalXY2=dot(bend,bend);vec3 surface=vec3(bend,sqrt(max(1.-normalXY2,0.)));\n" \
    "    vec3 mirrorChange=reflect(-eyeDelta,surface);\n" \
    "    vec2 crown=pn+.20*bend+(viewShift+1.55*mirrorChange.xy)*profile.x/h,windowNormal=crownBeam.zw;\n" \
    "    float side=dot(crown,vec2(-windowNormal.y,windowNormal.x)),front=dot(crown,windowNormal);\n" \
    "    float arc=front-(1.00-.55*grazing)+.12*side*side-.09*side;\n" \
    "    float aperture=1.-smoothstep(.32,1.22,abs(side+.28)*max(1.,.58*h.x/h.y));\n" \
    "    float width=mix(.19,.055,smoothstep(-.82,.70,side));\n" \
    "    float window=smoothstep(-.54,-.27,arc/width)*(1.-smoothstep(1.25,4.0,arc/width))*aperture;\n" \
    "    float strength=min(power,1.)*(1.-.52*ink);\n" \
    /* Project the receiver back through the finite upper aperture. Its signed
       distance is continuous around the corner and between adjacent edges. */ \
    "    vec2 origin=p-crownBeam.xy*profile.x,halfBox=max(h-profile.y,vec2(0.));\n" \
    "    vec2 outside=abs(origin-(box.xy+h))-halfBox;\n" \
    "    float sd=length(max(outside,0.))+min(max(outside.x,outside.y),0.)-profile.y;\n" \
    /* Keep the returned edge image in slab units along the projected rounded
       aperture, so its width does not grow with the pane aspect ratio. */ \
    "    float lip=(sd+.12*profile.x)/max(.13*profile.x,1.);\n" \
    "    float underLip=exp(-lip*lip)*aperture;\n" \
    "    float deficit=smoothstep(-.35*profile.x,.45*profile.x,sd);\n" \
    "    float shoulder=smoothstep(-.16,.52,front)*(1.-smoothstep(.88,1.08,front));\n" \
    "    float keyShade=deficit*shoulder*aperture;\n" \
    "    vec2 sideOrigin=abs(p-(box.xy+h)+entrySlope*profile.x)-halfBox;\n" \
    "    float sideDistance=length(max(sideOrigin,0.))+min(max(sideOrigin.x,sideOrigin.y),0.)-profile.y;\n" \
    "    float sideShade=smoothstep(-.16*profile.x,.26*profile.x,sideDistance)*smoothstep(.10,1.32,dot(pn,dir));\n" \
    /* The rounded entrance redistributes part of the incident light away
       from the backing. Combine the two shadows of the same source by union. */ \
    "    float edgeLoss=1.-smoothstep(.0,1.55,-sideDistance/max(profile.x,1.));\n" \
    "    float sourceSide=smoothstep(-.62,.84,dot(pn,dir));\n" \
    "    float softShade=edgeLoss*sourceSide*smoothstep(.03,.52,normalXY2)*(1.-.90*window);\n" \
    /* The traced print field already includes direct-source occlusion. Its
       analytic fallback may attenuate only that source's share: the diffuse
       room fill must not acquire a second opaque silhouette. */ \
    "    float directShare=max(sun.z,0.)/(2.+max(sun.z,0.));\n" \
    "    float residual=(1.-fluxShape.y*step(.000001,printPower))*directShare;\n" \
    "    col*=1.-residual*strength*(1.-.91*window)*max(max(keyShade*vec3(.363,.351,.349),sideShade*vec3(.48,.43,.37)),softShade*vec3(.27,.22,.20));\n" \
    /* The curved lower-interface return is already traced in GG_GLASS_FS.
       An additional aspect-scaled ellipse on the flat face created a dark
       diagonal on long rows and counted that return a second time. */ \
    "    col*=1.-directShare*strength*.16*underLip*(.18+.82*aperture*smoothstep(-.30,-.10,arc));\n" \
    /* Mirror the eye ray at the actual crown height and intersect a finite
       diffuser in the moving light frame. The hit and signed distances
       retain their positive perspective denominator until edge filtering.
       Positions and diffuser dimensions are measured in slab thicknesses. */ \
    "    vec3 origin3=vec3((p-box.xy-h)/max(profile.x,1.),crownHeight);\n" \
    "    vec3 cameraRay=vec3(2.*surface.z*bend,1.-2.*normalXY2)+mirrorChange;\n" \
    "    float facing=dot(cameraRay,crownNormal),planeDistance=2.80728-dot(origin3,crownNormal);\n" \
    "    if(facing>.0001 && planeDistance>0.){\n" \
    "      vec3 hit=origin3*facing+cameraRay*planeDistance;\n" \
    "      vec2 rim=abs(vec2(dot(hit,crownAxisU),dot(hit,crownAxisV))-vec2(.556406,-1.177154)*facing)-vec2(4.306418,.815419)*facing;\n" \
    "      float width=.433757*(facing+.14*planeDistance);\n" \
    "      if(max(rim.x,rim.y)<.15*facing+.5*width && hit.z>-.113*facing){\n" \
    "        float edge=length(max(rim,0.))+min(max(rim.x,rim.y),0.)-.15*facing;\n" \
    "        float coverage=smoothstep(0.,1.,.5-edge/width)*smoothstep(0.,.10,facing);\n" \
    "        coverage*=smoothstep(-.113*facing,-.013*facing,hit.z);\n" \
    /* A finite bright diffuser is reflected by the same dielectric interface
       as the room. Its flat-crown footprint must retain the low Fresnel share;
       a constant 71% replacement made a white polygon across every tile. */ \
    "        float cosine=clamp(dot(surface,eyeDelta+vec3(0.,0.,1.)),0.,1.),grazingEye=1.-cosine;\n" \
    "        float r0=(1.-eta.g)/(1.+eta.g);r0*=r0;float r2=grazingEye*grazingEye;\n" \
    "        float reflectance=r0+(1.-r0)*r2*r2*grazingEye;\n" \
    "        float sourceShare=4.*reflectance/(1.+4.*reflectance);\n" \
    "        col=mix(col,vec3(.965,.973,1.),coverage*strength*sourceShare*(1.-.77*flood));\n" \
    "      }\n" \
    "    }\n" \
    /* A second image of the finite source is seen through the lower coating.
       Its offset scales with slab height and its extent follows the curved
       source across both axes as the incident direction changes. */ \
    "    float lowerScale=profile.x*length(windowNormal/h);\n" \
    "    float lowerAngle=(arc+lowerScale*(.38+.22*(1.-sun.z)))/max(.09,.27*lowerScale);\n" \
    "    vec2 tangentAxis=vec2(-windowNormal.y,windowNormal.x);\n" \
    "    float lowerSide=side+2.*profile.x*dot(entrySlope/h,tangentAxis);\n" \
    "    float lowerAperture=1.-smoothstep(.32,1.22,abs(lowerSide+.28)*max(1.,.58*h.x/h.y));\n" \
    "    float spectralImage=exp(-lowerAngle*lowerAngle)*lowerAperture*(1.-window)*strength;\n" \
    /* Thickness in nm across the coating. 18.34 is 4*pi*n for n=1.46.
       The incidence term uses Snell at the coating, at three wavelengths. */ \
    "    float pathPhase=18.34*(474.91-141.49*lowerSide-122.20*front)*sqrt(1.-.45*(1.-sun.z*sun.z));\n" \
    "    vec3 lowerFilm=.5+.5*cos(pathPhase/vec3(610.,550.,465.));\n" \
    "    vec3 broadImage=mix(col,env1*(.31+.69*lowerFilm),.12*spectralImage);\n" \
    /* Multiple reflections inside a lossless coating give the Airy transmission
       below. Thickness in nm belongs to the polished surface.
       Its apparent spectrum changes with the refracted viewing angle. The
       projected side area sets its share over the broader source image. */ \
    "    if(normalXY2>0. && lowerAperture>0. && window<1.){\n" \
    "      float thicknessNm=558.65373+17.32627*pn.x+168.85367*pn.y+371.93409*(1.-crownHeight);\n" \
    "      float cosEye=clamp(dot(surface,eyeDelta+vec3(0.,0.,1.)),0.,1.);\n" \
    "      float cosCoating=sqrt(1.-(1.-cosEye*cosEye)/(1.46*1.46));\n" \
    "      vec3 phase=18.3469011*thicknessNm*cosCoating/vec3(610.,550.,465.);\n" \
    "      vec3 passBand=1./(1.+.855904*(1.-cos(phase)));\n" \
    "      float rayAngle=(lowerAngle-.039505)/1.452433;\n" \
    "      float shoulderImage=exp(-rayAngle*rayAngle)*lowerAperture*(1.-window)*strength;\n" \
    "      vec3 coated=mix(col,env1*mix(vec3(1.),passBand,.998391),.49*shoulderImage);\n" \
    "      col=mix(broadImage,coated,sqrt(normalXY2));\n" \
    "    }else col=broadImage;\n" \
    "    if(orient<1.)col=mix(axialImage,col,orient);if(exposure<=0.||roomView.w<=0.)return col;vec3 directImage=col;\n" \
    "    vec3 room=env1;\n" \
    "    if(roomGrazing>0.){\n" \
    "        float support=dot(abs(roomDir),h),depth=support-dot(p-(box.xy+h),roomDir);\n" \
    "        vec2 hit=p+roomDir*(2.+1.72*depth)+.10*min(h.x,h.y)*bend;\n" \
    "        vec2 at=clamp(hit,sceneClip.xy,sceneClip.zw);\n" \
    "        float aperture=1.-smoothstep(0.,8.,length(hit-at));\n" \
    "        if(aperture>0.)room=pageSample(at);\n" \
    /* At the screen boundary, use the visible strip beyond the tile. Compress
       its depth into the available distance while keeping the reflection reversed. */ \
    "        if(aperture<1.){\n" \
    "            vec2 side=mix(box.xy,box.zw,step(vec2(0.),roomDir));\n" \
    "            vec2 limit=mix(sceneClip.xy,sceneClip.zw,step(vec2(0.),roomDir));\n" \
    "            vec2 gap=max((limit-side)*sign(roomDir),vec2(0.));\n" \
    "            vec2 depthToSide=abs(p-side);\n" \
    "            vec2 travel=1.+gap*depthToSide/(gap+depthToSide+1.);\n" \
    "            vec2 w=abs(roomDir)*smoothstep(vec2(1.),vec2(7.),gap);\n" \
    "            vec2 xHit=vec2(side.x+sign(roomDir.x)*travel.x,p.y+.13*roomDir.y*depthToSide.x);\n" \
    "            vec2 yHit=vec2(p.x+.13*roomDir.x*depthToSide.y,side.y+sign(roomDir.y)*travel.y);\n" \
    "            vec3 sides=(w.x*pageSample(clamp(xHit,sceneClip.xy,sceneClip.zw))+w.y*pageSample(clamp(yHit,sceneClip.xy,sceneClip.zw)))/max(.001,w.x+w.y);\n" \
    "            room=mix(mix(col,sides,min(1.,w.x+w.y)),room,aperture);\n" \
    "        }\n" \
    "    }\n" \
    "    float image=exposure*roomGrazing*(.19+.055*roomFlood-.07*ink);\n" \
    "    col=mix(col,room,image);\n" \
    "    float fringe=smoothstep(.04,1.08,dot(lens,lens));\n" \
    "    float film=400.+85.*dot(field,roomDir)+38.*roomZ;\n" \
    "    vec3 coating=.5+.5*cos(18.34*film/vec3(610.,550.,465.));\n" \
    "    vec3 source=env1*mix(vec3(1.),.36+.64*coating,.38+.46*fringe);\n" \
    "    col=mix(col,source,exposure*(.045+.065*roomGrazing)*(1.-.46*ink));return roomView.w==1.?col:mix(directImage,col,roomView.w);\n" \
    "}\n"
/* A pane's flat middle: FRAME + clear * (UNDER * (FLAT_A - 1) + FLAT_B + the wide highlight), as the glass's whole
   shader has it there. */
static const char*GG_IN_FS=
    "precision highp float;precision mediump sampler2D;\n"
    "in vec4 uvt;in vec4 e;flat in mediump vec4 fa,fb,inkOptics;out mediump vec4 o;\n"
    "uniform sampler2D frame,under,surround;uniform vec4 mat0,mat1,matb,matc;\n"
    "flat in vec4 box,sceneClip;flat in vec2 opticalProfile;uniform vec2 res;uniform vec4 lite;uniform vec3 sun,env1,eta;uniform float power;\n"
    GG_FACE_REFLECTION
    "void main(){\n"
    "  mediump vec4 fr=PX(texture(frame,uvt.xy));if(fr.a==0.){o=vec4(fr.rgb,1.);return;}mediump vec4 backing=PX(texture(under,uvt.xy));mediump vec3 un=backing.rgb;\n"
    "  mediump float t=uvt.z,wide=-mat1.w*smoothstep(.1,1.2,-t);\n"
    "  if(t>matb.x){float d=min(min(e.x,e.y),min(e.z,e.w));wide+=fa.a*smoothstep(matb.x,matb.x+matb.y,t)*exp(-max(d,0.)*fb.a);}\n"
    "  vec3 original=un;if(inkOptics.a>0.){vec2 at=clamp(uvt.xy*res+opticalProfile.x*viewShift,max(sceneClip.xy,box.xy+.5),min(sceneClip.zw,box.zw-.5));if(any(notEqual(viewShift,vec2(0.)))){backing=PX(texture(printLayer,at/res));un=backing.rgb;}un=illuminatedPrint(un,at);}"
    "  mediump vec3 delta=mix(un*(fa.rgb-1.)+fb.rgb,inkOptics.rgb-flatView.y*un,backing.a*inkOptics.a);\n"
    "  if(inkOptics.a>0.){vec3 c=faceReflection(un+delta+.14*wide*smoothstep(.012,.34,lite.z),uvt.xy*res,vec2(0.),backing.a,opticalProfile,1.);o=vec4(fr.rgb+fr.a*(c-original),1.);}\n"
    "  else o=vec4(fr.rgb+fr.a*(delta+wide),1.);}\n";
/* The page as the CPU drew it (its bytes are B G R x). */
static const char*GG_COPY_VS="#version 300 es\n"
    "uniform float flip;out vec2 uv;void main(){vec2 p=vec2(float((gl_VertexID<<1)&2),float(gl_VertexID&2));uv=vec2(p.x,1.-p.y);gl_Position=vec4(p.x*2.-1.,(p.y*2.-1.)*flip,0.,1.);}\n";
/* A native-pixel overlay on the CPU's tinted page. FRAME alpha protects
   foreground ink. The material has no backing, environment or atlas samplers. */
static const char*GG_READABLE_VS=
    "layout(location=0) in vec4 rect;layout(location=1) in vec4 clip;layout(location=2) in vec4 profile;\n"
    "layout(location=3) in vec4 tint;layout(location=4) in vec4 glow;layout(location=5) in vec4 look;\n"
    "uniform vec2 res;uniform float flip;out vec2 pos;flat out vec4 box,shape,pigment,lamp,material;\n"
    "void main(){int v=gl_VertexID;vec2 c=vec2(float(v==1||v==2||v==4),float(v>=2&&v!=3));\n"
    "float pad=glow.a>0.?16.:0.;vec2 lo=max(rect.xy-pad,clip.xy),hi=max(lo,min(rect.zw+pad,clip.zw));\n"
    "pos=mix(lo,hi,c);box=rect;shape=profile;pigment=tint;lamp=glow;material=look;\n"
    "gl_Position=vec4(pos.x/res.x*2.-1.,(1.-pos.y/res.y*2.)*flip,0.,1.);}\n";
static const char*GG_READABLE_FS=
    "precision highp float;in vec2 pos;flat in vec4 box,shape,pigment,lamp,material;\n"
    "uniform sampler2D frame;uniform vec3 light;out vec4 o;\n"
    "void main(){vec2 h=(box.zw-box.xy)*.5,p=pos-box.xy-h,q=abs(p)-h+shape.x;\n"
    "vec2 arc=max(q,0.);float d=length(arc)+min(max(q.x,q.y),0.)-shape.x;\n"
    "float mask=texelFetch(frame,ivec2(pos),0).a;\n"
    "vec2 normal=sign(p)*(length(arc)>.001?normalize(arc):(q.x>q.y?vec2(1.,0.):vec2(0.,1.)));\n"
    "float sun=dot(normal,light.xy),face=1.-smoothstep(-.6,.6,d);\n"
    "float edge=exp2(-abs(d+1.)*.95),shoulder=exp2(-abs(d+3.)/max(2.,shape.y*.15));\n"
    "float spec=light.z*(.06+.20*max(sun,0.))*shoulder+.32*edge;\n"
    "float shade=(1.-face)*(1.-smoothstep(0.,16.,d))*min(lamp.a*.015,.24)*(.8-.4*sun);\n"
    "float film=face*(.09+.13*material.x);vec3 color=mix(pigment.rgb,vec3(1.),clamp(spec,0.,.75));\n"
    "float a=mask*face*clamp(film+spec,0.,.85);shade*=mask;\n"
    "o=vec4(color*a+lamp.rgb*.16*shade, (1.-a)*(1.-shade));}\n";
/* Only the current pose is sampled. The optical difference belongs to the
   caption-free scene. The native foreground carries exact glyph coverage. */
static const char*GG_PREVIEW_RESOLVE_FS=
    "precision highp float;in vec2 uv;out vec4 o;uniform highp sampler2D frame,room,base,anchor;\n"
    "void main(){ivec2 p=clamp(ivec2(uv*vec2(textureSize(frame,0))),ivec2(0),textureSize(frame,0)-1);vec4 f=texelFetch(frame,p,0),r=texelFetch(room,p,0);\n"
    "float coverage=r.a>0.?min(1.,f.a/r.a):float(all(equal(r.rgb,f.rgb)));\n"
    "o=vec4(f.rgb+coverage*(texture(base,uv).rgb-(r.a>0.?r.rgb:texture(anchor,uv).rgb)),1.);}\n";
/* Static depth admits native rays for printed artwork and the edge footprint. */
static const char*GG_DETAIL_MASK_FS=
    "precision highp float;in vec2 uv;out vec4 o;uniform highp sampler2D printLayer;void main(){\n"
    "vec2 margin=vec2(4.)/vec2(textureSize(printLayer,0));float art=texture(printLayer,uv).a;\n"
    "art=max(art,max(texture(printLayer,uv+margin).a,texture(printLayer,uv-margin).a));\n"
    "art=max(art,max(texture(printLayer,uv+vec2(margin.x,-margin.y)).a,texture(printLayer,uv+vec2(-margin.x,margin.y)).a));\n"
    "gl_FragDepth=art>0.?1.:0.;o=vec4(0.);}\n";
static const char*GG_COPY_FS=
    "precision mediump float;in vec2 uv;out vec4 o;uniform sampler2D frame;void main(){o=vec4(PX(texture(frame,uv)).rgb,1.);}\n";
/* A button's shadow on the page (2026-11-30, the owner: «the shadows must be real, and the light in the far corner must
   break through onto the page under the button, as on the white ground»): the cast shadow, sharp where the button
   touches the page and softer the farther from it (a penumbra); the contact's dark line all round, more away from the
   light; and inside the shadow, by the far edge, the pool of light that glass lets through and gathers, in the glass's
   colour. Laid as  page * (1 - dark) + pool. */
_Static_assert(GG_PANES <= 8 * 12, "one private light cell per pane");
#include "glass_gpu_floor.h"
static const char*GG_SHADOW_FS=
    "precision highp float;precision mediump sampler2D;\n"
    "in vec2 uv;flat in vec4 box,prm,tint,glow,look,sampleBox,sceneClip;out vec4 o;\n"
    "flat in vec2 fluxShape;uniform float transferOn;\n"
    "flat in highp int lowerCell;uniform sampler2D lowerLighting;uniform float lowerActive;\n"
    "uniform sampler2D under,frame;\n"
    "uniform vec2 res;uniform vec4 lite,matf,crownBeam;uniform vec3 L,eta,eyeDelta;uniform float shadow,power;\n"
    GG_SIDE_TRANSMISSION
    "vec4 sideReceiver(vec4 optical,vec2 at,vec3 gain,vec3 scattered){\n"
    "    if(all(equal(gain,vec3(0.))) && all(equal(scattered,vec3(0.))))return optical;\n"
    "    vec3 page=PX(texture(frame,at)).rgb,rgb=optical.rgb+page*optical.a;\n"
    "    vec3 linear=mix(rgb/12.92,pow((rgb+.055)/1.055,vec3(2.4)),step(vec3(.04045),rgb));\n"
    "    linear*=max(vec3(.05),1.+gain);\n"
    "    vec3 lit=mix(12.92*linear,1.055*pow(linear,vec3(1./2.4))-.055,step(vec3(.0031308),linear));\n"
    "    vec3 ratio=lit/max(page,vec3(.00001));ratio=mix(vec3(1.),ratio,step(vec3(.00001),page));\n"
    "    float retain=min(1.,min(ratio.r,min(ratio.g,ratio.b)));\n"
    "    return vec4(max(vec3(0.),lit-page*retain)+scattered,retain);\n"
    "}\n"
    "float sdb(vec2 p,vec4 b,float r){vec2 c=(b.xy+b.zw)*.5,h=(b.zw-b.xy)*.5-r,q=abs(p-c)-h;return length(max(q,0.))+min(max(q.x,q.y),0.)-r;}\n"
    "float floorRay(vec2 outward,float self,float etaWave,float height,float gap,float curvature){\n"
    "    vec3 inside=refract(-L,vec3(0.,0.,1.),etaWave);\n"
    "    vec3 exitNormal=normalize(vec3(.48*outward,-1.));\n"
    "    vec3 air=refract(inside,-exitNormal,1./etaWave);\n"
    "    if(air.z>=-.025)return 0.;\n"
    "    vec2 shift=inside.xy*(height/-inside.z)+air.xy*(gap/-air.z);\n"
    "    float along=dot(shift,outward);\n"
    "    float side=dot(shift,vec2(-outward.y,outward.x));\n"
    "    float spot=along+.5*side*side*curvature;\n"
    "    float spread=3.+.24*height+.24*gap;\n"
    "    float x=(self-spot)/spread;\n"
    "    return exp(-x*x)*smoothstep(0.,4.,along);\n"
    "}\n"
    GG_SHADOW_REACH
    /* Fade the entire premultiplied shadow to the blending identity before
       reaching the real scroll viewport, including the receiver-atlas path. */
    "vec4 shadowCoverage(vec4 optical,vec2 p,float self){\n"
    "  vec2 inside=min(p-sceneClip.xy,sceneClip.zw-p);float reach=shadowReach(glow.a);\n"
    "  float viewport=smoothstep(0.,min(reach,30.),min(inside.x,inside.y));\n"
    "  float penumbra=1.-smoothstep(.20*reach,reach,self);\n"
    "  return mix(vec4(0.,0.,0.,1.),optical,viewport*penumbra);}\n"
    "void main(){vec2 p=uv*res;float self=sdb(p,box,prm.x);if(self<0.||self>=shadowReach(glow.a))discard;\n"
    "  vec3 sideSpill=vec3(0.),sideGain=vec3(0.);\n"
    "   if(prm.w>1.5 && power>0.){\n"
    "     vec2 center=.5*(box.xy+box.zw),halfSize=.5*(box.zw-box.xy);\n"
    "     vec2 v=p-center,core=halfSize-prm.x;\n"
    "     vec2 edgeNormal=v-clamp(v,-core,core);edgeNormal/=max(.001,length(edgeNormal));\n"
    /* Both finite studio sources illuminate the side entrance. Resolve the
       narrow coloured image and the wider source footprint separately:
       adding RGB alone clips a coloured caustic to white on bright pages. */
    "     for(int beamIndex=0;beamIndex<2;beamIndex++){\n"
    "       vec3 source=beamIndex==0?L:secondarySource(L);\n"
    "       float sourcePower=power*(beamIndex==0?1.:.58)*smoothstep(.012,.34,lite.z)*smoothstep(0.,.20,source.z);\n"
    "       float farSide=max(0.,-dot(edgeNormal,source.xy));\n"
    "       if(farSide>0. && sourcePower>0.){\n"
    "         float T=1.22*prm.y*prm.z,gap=.25*glow.a;\n"
    "         float reach=gap+.22*T*farSide,blur=2.+.09*T,wide=1.65*blur;\n"
    "         float offset=(self-reach)/blur,donor=(self-reach)/wide;\n"
    "         if(abs(donor)<3.5){vec2 exitAt=p-edgeNormal*(self+.5);\n"
    "           vec3 beam=sideTransmission(exitAt,box,vec2(T,prm.x),source,eta);\n"
    "           float concentration=((2.+.13*T)/blur)*exp(-offset*offset);\n"
    "           float footprint=((2.+.13*T)/wide)*exp(-donor*donor);\n"
    "           sideGain+=1.05*sourcePower*farSide*(concentration*beam-.40*footprint);\n"
    "           sideSpill+=.18*sourcePower*farSide*concentration*beam;\n"
    "         }\n"
    "       }\n"
    "     }\n"
    "   }\n"
    "  vec2 lxy=lite.xy*(prm.w>1.5?smoothstep(.012,.34,lite.z):1.);float up=glow.a*lite.z,sd=sdb(p+lxy*up,box,prm.x);\n"
    "  float blur=3.+self*.6+up*.2;if(prm.w>1.5)blur+=min(up*.18,6.);float s=1.-smoothstep(-blur,blur,sd);\n"
    "  float away=.5+.5*dot(normalize(p-(box.xy+box.zw)*.5),-lxy);\n"
    "  float ao=exp(-self/(2.5+up*.1))*(.3+.7*away);\n"
    "  float pw=(self-up*matf.y)/(up*matf.z+2.),a2=away*away,pool=exp(-pw*pw)*a2*a2*smoothstep(-blur,blur*.5,-sd+up*.2);\n"
    "  vec3 spill=vec3(0.),floorPass=vec3(1.);float mirror=0.,directFloor=0.;\n"
    "float fluxMix=0.;vec4 fluxResult=vec4(0.);\n"
    "  if(prm.w>1.5){\n"
    "    float thickness=1.22*prm.y*prm.z, gap=.25*glow.a;\n"
    "    vec2 eyeSlope=-eyeDelta.xy/(1.+eyeDelta.z);\n"
    "    float belly=.23*thickness,seam=gap+belly;\n"
    "    float width=0.44*seam,rad=prm.x;\n"
    "    vec2 center=p+eyeSlope*seam-(box.xy+box.zw)*.5;\n"
    "    vec2 cornerCoord=abs(center)-(box.zw-box.xy)*.5+rad;\n"
    "    vec2 arcOffset=max(cornerCoord,0.);\n"
    "    float ar=length(arcOffset),distance=ar+min(max(cornerCoord.x,cornerCoord.y),0.)-rad;\n"
    "    float den=length(vec2(distance,width));\n"
    "    float halfPlane=.5*(1.-distance/max(den,.0001));\n"
    "    float num=rad*rad-width*width-ar*ar;\n"
    "    float disk=.5*(1.+num/max(length(vec2(num,2.*rad*width)),.0001));\n"
    "    float occupancy=mix(halfPlane,disk,smoothstep(-width,width,min(cornerCoord.x,cornerCoord.y)));\n"
    "    float fade=1.-smoothstep(2.*width,3.*width,distance);\n"
    "    mirror=0.32*occupancy*fade;\n"
    "    if(mirror>.0005 && seam>.001){\n"
    "      vec2 side=ar>.0001?arcOffset/ar:(cornerCoord.x>cornerCoord.y?vec2(1.,0.):vec2(0.,1.));\n"
    "      vec2 normal=side*sign(center);\n"
    "      vec2 ray=eyeSlope-normal*((distance+den)/seam);\n"
    "      float lo=0.,hi=belly,baseWidth=.55*prm.y;\n"
    "      float shrink=clamp(max(min(.5,rad/(1.15*prm.y)),1.-(min(box.z-box.x,box.w-box.y)*.5-rad)/prm.y),0.,1.);\n"
    "      for(int i=0;i<5;i++){\n"
    "        float z=.5*(lo+hi),u=1.-z/belly;\n"
    "        float backInset=baseWidth*(1.-sqrt(max(0.,1.-u*u)));\n"
    "        vec4 section=box+vec4(backInset,backInset,-backInset,-backInset);\n"
    "        float s=sdb(p+ray*(gap+z),section,rad-shrink*backInset);\n"
    "        if(s<0.)hi=z;else lo=z;\n"
    "      }\n"
    "      vec2 hit=p+ray*(gap+.5*(lo+hi));\n"
    "      vec2 tangent=vec2(-normal.y,normal.x)*(.18*width+.10*max(0.,distance));\n"
    "vec4 ink=.5*(PX(texture(under,clamp(hit-tangent,sampleBox.xy,sampleBox.zw)/res))+PX(texture(under,clamp(hit+tangent,sampleBox.xy,sampleBox.zw)/res)));\n"
    "      vec3 backing=ink.rgb*tint.rgb;\n"
    "      if(lowerActive>.5){\n"
    "          vec2 pos=(p+eyeSlope*seam-box.xy+1.32*seam)/(box.zw-box.xy+2.64*seam);\n"
    "          pos=clamp(pos,.5/vec2(64.,40.),1.-.5/vec2(64.,40.));\n"
    "          vec2 cell=vec2(lowerCell%8,lowerCell/8);\n"
    "          vec4 illumination=texture(lowerLighting,(cell+pos)/vec2(16.,12.));\n"
    "          backing+=(1.-ink.a)*(2.*illumination.rgb-illumination.a*backing);\n"
    "      }else backing=mix(backing,mix(glow.rgb,vec3(1.),.66),.26);\n"
    "      spill+=mirror*backing;\n"
    "    }\n"
    "    vec3 underside=spill;\n"
    "    fluxMix=lowerActive*transferOn*fluxShape.y*(1.-smoothstep(.85*thickness,1.25*thickness,self));\n"
    "    if(fluxMix>0.){\n"
    "        vec2 st=(p-box.xy+1.25*thickness)/(box.zw-box.xy+2.5*thickness);\n"
    "        st=clamp(st,.5/vec2(64.,40.),1.-.5/vec2(64.,40.));\n"
    "        vec2 cell=vec2(8+lowerCell%8,lowerCell/8);\n"
    "        vec3 value=(255.*texture(lowerLighting,(cell+st)/vec2(16.,12.)).rgb-128.)/127.;\n"
    "        vec3 rgb=PX(texture(frame,uv)).rgb,lit=rgb*(1.+value*abs(value));\n"
    "        vec3 ratio=lit/max(rgb,vec3(.00001));ratio=mix(vec3(1.),ratio,step(vec3(.00001),rgb));\n"
    "        float retain=min(1.,min(ratio.r,min(ratio.g,ratio.b)));\n"
    "        fluxResult=vec4(underside+(1.-mirror)*max(vec3(0.),lit-rgb*retain),(1.-mirror)*retain);\n"
    "        if(fluxMix>=1.){o=shadowCoverage(sideReceiver(fluxResult,uv,sideGain,sideSpill),p,self);return;}\n"
    "    }\n"
    "\n"
    "    vec2 q=p-(box.xy+box.zw)*.5;\n"
    "    vec2 arc=sign(q)*max(abs(q)-((box.zw-box.xy)*.5-prm.x),0.);\n"
    "    vec2 outward=arc/max(length(arc),.001);\n"
    "    float corner=4.*outward.x*outward.x*outward.y*outward.y;\n"
    "    float curvature=smoothstep(.0,.16,corner)/max(prm.x,4.);\n"
    "    float rayHeight=thickness*mix(.23,.72,corner);\n"
    "    vec3 rays=vec3(floorRay(outward,self,eta.r,rayHeight,gap,curvature),\n"
    "                   floorRay(outward,self,eta.g,rayHeight,gap,curvature),\n"
    "                   floorRay(outward,self,eta.b,rayHeight,gap,curvature));\n"
    "    float facing=max(dot(outward,-lxy),0.);\n"
    "    vec3 normal=vec3(.99015*outward,.14);float ndl=max(dot(normal,L),0.);\n"
    "    vec3 bounce=reflect(-L,normal);float lateral=dot(bounce.xy,outward);\n"
    "    if(ndl>0.&&bounce.z<-.06&&lateral>0.){\n"
    "      float slope=lateral/-bounce.z,wallHeight=.40*thickness;\n"
    "      float near=gap*slope,far=(gap+wallHeight)*slope,blur=2.+.14*far;\n"
    "      float footprint=smoothstep(near-blur,near+blur,self)*(1.-smoothstep(far-blur,far+blur,self));\n"
    "      vec3 f0=(1.-eta)/(1.+eta);f0*=f0;float m=1.-ndl,m2=m*m;\n"
    "      vec3 reflected=f0+(1.-f0)*m2*m2*m;\n"
    "      spill+=PX(texture(frame,uv)).rgb*reflected*(ndl*wallHeight/max(1.,far-near+blur)*footprint*power);\n"
    "    }\n"
    "    vec3 pigment=glow.rgb/max(max(glow.r,glow.g),max(glow.b,.01));\n"
    "vec3 inGlass=refract(-L,vec3(0.,0.,1.),eta.g);\n"
    "        vec3 outGlass=refract(inGlass,-normalize(vec3(.48*outward,-1.)),1./eta.g);\n"
    "        vec2 onGlass=p-outGlass.xy*(gap+.23*thickness)/max(.08,-outGlass.z);\n"
    "        vec2 onFace=clamp((onGlass-(box.xy+box.zw)*.5)/((box.zw-box.xy)*.5),-1.,1.);\n"
    "float coatingWedge=dot(onFace,vec2(-47.8080917,70.0680239));\n"
    "    float cosExit=clamp(.90*(-L.z)+.44*dot(outward,L.xy),-1.,1.);\n"
    "    float film=(350.0000000+coatingWedge)*sqrt(1.-(1.-cosExit*cosExit)/2.13)+32.*L.z-24.*corner;\n"
    "    vec3 transmitted=.73-.27*cos(18.34*film/vec3(610.,550.,465.));\n"
    "    vec3 narrow=(.04+.17*facing*facing+.18*pow(facing,4.)*corner)*rays*transmitted*mix(pigment*pigment,tint.rgb,.55)*power*look.w;spill+=narrow;\n"
    "    spill+=pigment*.095*s*away*power*smoothstep(0.,5.,self);\n"
    "    vec2 halfSize=(box.zw-box.xy)*.5,pn=q/halfSize;\n"
    "    vec2 win=crownBeam.zw;float tangent=dot(pn,vec2(-win.y,win.x));\n"
    "    float windowCoverage=1.-smoothstep(.16,.97,abs(tangent));\n"
    "    vec3 incoming=normalize(L-vec3(q/(3.2*max(halfSize.x,halfSize.y)),0.));\n"
    "    float incidence=clamp(-.90*incoming.z+.44*dot(outward,incoming.xy),-1.,1.);\n"
    "    float opticalFilm=(266.1462571+coatingWedge)*sqrt(1.-(1.-incidence*incidence)/2.13);\n"
    "    floorPass=.67-.33*cos(18.34*opticalFilm/vec3(610.,550.,465.));\n"
    "    float spotWidth=3.+.24*rayHeight+.24*gap;\n"
    "    floorPass*=1.+.46*rayHeight/(1.77245*spotWidth);\n"
    "    directFloor=.41*facing*max(dot(outward,-win),0.)*windowCoverage*dot(rays,vec3(.2126,.7152,.0722))*clamp(power,0.,1.);\n"
    "  }else if(tint.a>0.){\n"
    "    vec2 q=p-(box.xy+box.zw)*.5;vec2 arc=sign(q)*max(abs(q)-((box.zw-box.xy)*.5-prm.x),0.);\n"
    "    float align=max(dot(arc,-lxy)/max(length(arc),.001),0.);\n"
    "    spill=vec3(.18,.087,.013)*(pow(align,16.)*exp(-pw*pw*1.4)*min(up,40.)/24.)*power;\n"
    "  }\n"
    "  float dark=shadow*max(s*(1.-.7*pool),ao*.85*(1.-pool))*smoothstep(0.,1.5,self);\n"
    "  if(prm.w>1.5)dark=clamp(dark+(.27*s+.18*ao)*smoothstep(0.,2.,self),0.,.85);\n"
    "  if(prm.w>1.5){\n"
    "    float clear=dot(tint.rgb,vec3(.2126,.7152,.0722));\n"
    "    float coverage=smoothstep(.35,.83,away)*exp(-self/(6.+.42*up));\n"
    "    dark*=1.-.95*clear*coverage;\n"
    "  }\n"
    "  if(directFloor>0.){float incident=(1.-dark)*(1.-mirror)*directFloor;\n"
    "    spill+=incident*PX(texture(frame,uv)).rgb*floorPass;dark+=(1.-dark)*directFloor;}\n"
    "  o=mix(vec4(spill+mix(vec3(1.),glow.rgb,.8)*(pool*matf.x*power*min(up,40.)/24.),(1.-dark)*(1.-mirror)),fluxResult,fluxMix);\n"
    "  if(prm.w>1.5)o=sideReceiver(o,uv,sideGain,sideSpill);\n"
    "  o=shadowCoverage(o,p,self);\n"
    "}\n";
/* A pane's glass: UNDER bent per colour through a slab with a rounded rim (Snell, Cauchy), Beer-Lambert in the glass's
   colour and the glass's own colour, Fresnel with the room mirrored, the light's glint, the caustic on the far rim, the
   edge's line, the wide highlight toward the light; then the pane's front surface back over it:
   FRAME + clear * (GLASS - UNDER). The flat middle, most of a pane, takes the vertex shader's two constants. What the
   rim adds to the flat's light is less the flat's own share of it, so no line shows where the rim meets the flat. */
static const char*GG_GLASS_FS=
    "#ifdef INLAY\n#define INLAID true\n#elif defined(BUTTON)\n#define INLAID false\n#else\n#define INLAID (prm.w>1.5)\n#endif\n"
    "#define PLAIN_BUTTON (prm.w<1.5)\n#define HAS_TINT (tint.a>0.||INLAID)\n"
    "precision highp float;precision mediump sampler2D;\n"
    "in vec2 uv;flat in vec4 box,prm,geo,sampleBox,sceneClip;flat in mediump vec4 tint,glow,look;flat in mediump vec3 flat_a,flat_b;flat in vec3 sig;out mediump vec4 o;\n"
    "uniform sampler2D frame,under,geometry,surround;uniform vec2 res;uniform float power;\n"   /* the vertex shader's too: the same precision */
    "uniform vec3 env0,env1,eta,hh3,sun;uniform vec4 mat0,mat1,matb,matc,matd,mate,matg,lite;uniform vec2 nf;\n"   /* lite: the light along the screen, a lift's throw, its height; hh3: the half vector of the light and the eye; sun: the light's direction for the mirrored room; nf: the flat face's two glints (what a rim's are less); mat0: fresnel0 glint sheen caustic; mat1: rim edge_dark band shade; matb: band_at band_soft inner band_near; matc: wall */
    "float sdb(vec2 p,vec4 b,float r,out vec2 g){vec2 c=(b.xy+b.zw)*.5,h=(b.zw-b.xy)*.5-r,q=abs(p-c)-h;"
    "  vec2 s=sign(p-c);vec2 m=max(q,0.);float out_=length(m);float in_=min(max(q.x,q.y),0.);"
    "  if(out_>0.)g=s*m/out_;else g=(q.x>q.y)?vec2(s.x,0.):vec2(0.,s.y);return out_+in_-r;}\n"
    /* A camera ray crosses the glass, exits its base, and hits the backing plane.
       The reciprocal path carries the backing's diffuse reflection to the eye.
       UV clamping implements a finite printed backing at the clip boundary. */
    "#ifndef ROOT\n"
    GG_FACE_REFLECTION
    "vec2 backingUV(vec2 p,vec2 outward,float travel){return clamp(p+outward*travel,sampleBox.xy,sampleBox.zw)/res;}\n"
    "#endif\n"
    "vec3 flatDelta(vec3 un,float ink){\n"
    "  vec3 delta=un*(flat_a-1.)+flat_b;\n"
    "  float sky=.5+.5*sun.z,baseF=mat0.x;\n"
    "#ifndef ROOT\n"
    "  if(INLAID){sky=flatView.x;baseF=flatView.y;}\n"
    "#endif\n"
    "  vec3 clearDelta=baseF*(mix(env0,env1,sky*sky)-un);\n"
    "  return mix(delta,clearDelta,INLAID?.80*ink:0.); }\n"
    "vec3 flatLight(vec3 un,float ink,float wide,vec2 p){vec3 delta=flatDelta(un,ink);\n"
    "#ifndef ROOT\n"
    "  if(INLAID){vec3 original=un;vec2 at=clamp(p+viewShift*(1.22*prm.y*prm.z),sampleBox.xy,sampleBox.zw);if(any(notEqual(viewShift,vec2(0.)))){vec4 sampleInk=PX(texture(printLayer,at/res));un=sampleInk.rgb;ink=sampleInk.a;}un=illuminatedPrint(un,at);delta=flatDelta(un,ink);return faceReflection(un+delta+.14*wide*smoothstep(.012,.34,lite.z),p,vec2(0.),ink,vec2(1.22*prm.y*prm.z,prm.x),1.)-original;}\n"
    "#endif\n"
    "  return delta+wide;}\n"
    "void main(){\n"
    "  vec2 p=uv*res,g;float d=-sdb(p,box,prm.x,g);\n"
    "  mediump vec4 fr=PX(texture(frame,uv));\n"
    "#ifdef ROOT\n"
    "  if(d<0.){o=vec4(fr.rgb,1.);return;}\n"
    "#else\n"
    "  if(d<0.){discard;}\n"
    "#endif\n"
    /* A fully opaque front pixel is independent of every glass ray. It also prevents unnecessary
       texture and optical work behind text and solid icons; rounded-corner rejection is already done. */
    "#ifdef FLAT_COMPLEMENT\n"
    "  if(fr.a==0.){discard;}\n"
    "#else\n"
    "  if(fr.a==0.){o=vec4(fr.rgb,1.);return;}\n"
    "#endif\n"
    "  mediump vec4 backing=PX(texture(under,uv));mediump vec3 un=backing.rgb;\n"
    "  float B=prm.y;vec2 lxy=lite.xy*(INLAID?smoothstep(.012,.34,lite.z):1.);\n"
    /* the wide highlight: across the pane toward the light (t 0 at its middle, 1 at its edge), and the far half a little darker */
    "  mediump float t=dot((p-(box.xy+box.zw)*.5)/((box.zw-box.xy)*.5),lxy);\n"
    /* it hugs the lit rim: strongest where the top face begins, fading inward over a share of the pane's smaller side */
    "  mediump float wide=-mat1.w*smoothstep(.1,1.2,-t);\n"
    "  if(t>matb.x){mediump float side=min(box.z-box.x,box.w-box.y);wide+=look.y*mat1.z*smoothstep(matb.x,matb.x+matb.y,t)*exp(-max(d-B,0.)/(matb.w*side))*power;}\n"
    /* The atlas contains only geometry: unit-height derivatives, unit height, and inset/B.
       Light, material, refraction, reflection and front-surface content are evaluated every frame. */
    "  float T=B*prm.z*(INLAID?1.22:1.),D,hh,cz;vec3 N;vec2 G;\n"
    "#ifdef GEOMETRY_ONLY\n"
    "  {\n"
    "#else\n"
    "  if(geo.z>0.){\n"
    "#endif\n"
    "    vec2 local=min(p-box.xy,box.zw-p);ivec2 at=ivec2(geo.xy+clamp(floor(local),vec2(0.),geo.zw-1.));vec4 shape=texelFetch(geometry,at,0);\n"
    "    D=shape.w*B;\n"
    "#ifdef RIM_ONLY\n"
    "    if(D>=B){discard;}\n"
    "#elif defined(FLAT_COMPLEMENT)\n"
    "    if(D>=B){o=vec4(fr.rgb+fr.a*flatLight(un,backing.a,wide,p),1.);return;}else{discard;}\n"
    "#else\n"
    "    if(D>=B){o=vec4(fr.rgb+fr.a*flatLight(un,backing.a,wide,p),1.);return;}\n"
    "#endif\n"
    "\n"
    "    hh=shape.z*T;vec2 grad=shape.xy*T*sign(p-(box.xy+box.zw)*.5);cz=inversesqrt(1.+dot(grad,grad));N=vec3(grad*cz,cz);\n"
    "  }\n"
    "#ifndef GEOMETRY_ONLY\n"
    "  else{\n"
    /* One nested rounded rectangle for each height. Its inset is D and its radius r-s*D.
       A positive radius up to the flat top and a radius no larger than the inset's short half-side
       keep the shoulder smooth at corner centres and capsule axes. The normal below is the exact
       implicit derivative of this same surface; the outer rounded rectangle is unchanged. */
    "  vec2 c=(box.xy+box.zw)*.5,qb=abs(p-c)-((box.zw-box.xy)*.5-prm.x);G=g;float r=prm.x,H=min(box.z-box.x,box.w-box.y)*.5;\n"
    "  float shrink=clamp(max(min(.5,r/(1.15*B)),1.-(H-r)/B),0.,1.),k=1.-shrink;D=r-max(qb.x,qb.y);\n"
    "  bool corner=min(qb.x,qb.y)+k*D>0.;vec2 v=vec2(0.);float ri=0.;\n"
    "  if(corner){float aa=2.*k*k-shrink*shrink,bb=k*(qb.x+qb.y)+r*shrink,cc=dot(qb,qb)-r*r;\n"
    "    float root=sqrt(max(bb*bb-aa*cc,0.));D=bb>=0.?-cc/max(bb+root,1e-6):(root-bb)/max(aa,1e-6);v=qb+vec2(k*D);ri=r-shrink*D;}\n"
    "  D=max(D,0.);\n"
    "#ifdef RIM_ONLY\n"
    "    if(D>=B){discard;}\n"
    "#elif defined(FLAT_COMPLEMENT)\n"
    "    if(D>=B){o=vec4(fr.rgb+fr.a*flatLight(un,backing.a,wide,p),1.);return;}else{discard;}\n"
    "#else\n"
    "    if(D>=B){o=vec4(fr.rgb+fr.a*flatLight(un,backing.a,wide,p),1.);return;}\n"
    "#endif\n"
    "\n"
    "  if(corner)G=sign(p-c)*v/max(k*(v.x+v.y)+shrink*ri,1e-6);\n"
    /* the rim: a quarter superellipse (k 2.5) from the edge to the flat */
    "  float q=1.-D/B,qk=q*q*sqrt(q),base=max(1.-qk,0.);hh=T*pow(base,.4);\n"
    "  float slope=T/B*q*sqrt(q)*pow(max(base,1e-6),-.6);\n"
    /* the normal, and a ray straight down the screen bent into the glass (Snell, a colour at a time): with the eye's
       ray (0, 0, -1) the refracted one is (A * N.xy, A * N.z - eta), A = eta * N.z - sqrt(1 - eta^2 (1 - N.z^2)) */
    "  cz=inversesqrt(1.+slope*slope*dot(G,G));N=vec3(G*(slope*cz),cz);\n"
    "  }\n"
    "#endif\n"
    "#ifndef FLAT_COMPLEMENT\n"
    "  G=N.xy/max(length(N.xy),1e-7);\n"
    "  vec3 ra=eta*cz-sqrt(1.-eta*eta*(1.-cz*cz)),len=hh/max(eta-ra*cz,.05),off=ra*len;vec2 inv=N.xy/res;highp vec3 col;\n"
    "  float path=len.g,ink=0.;vec2 focusShift=vec2(0.);\n"
    "#ifndef ROOT\n"
    "  if(INLAID){\n"
    /* Resolve the camera ray along and across the local bevel. Both interface
       normals lie in the same radial plane; tangential optical momentum is
       conserved at each refraction. eyeDelta is relative to normal viewing. */
    "    vec2 tangent=vec2(-G.y,G.x);vec3 eye=eyeDelta+vec3(0.,0.,1.);\n"
    "    float radialEye=dot(eye.xy,G),alongEye=dot(eye.xy,tangent);\n"
    "    float incidentCos=clamp(dot(N,eye),0.,1.);\n"
    "    vec3 radialFactor=eta*incidentCos-sqrt(1.-eta*eta*(1.-incidentCos*incidentCos));\n"
    "    vec3 insideXY=radialFactor*length(N.xy)-eta*radialEye,ci=eta*eye.z-radialFactor*cz;\n"
    "    path=hh/ci.g;\n"
    /* Round the underside back toward the top profile at the footprint. A
       returning ray sees a second, displaced image through the upper face. */
    "    vec3 baseTravel=hh*insideXY/ci;\n"
    "    float foot=clamp((D-baseTravel.g)/B,0.,1.);\n"
    "    float bevel=.82*(1.-smoothstep(.015,.72,foot));\n"
    "    vec2 baseNormal=normalize(vec2(-bevel,1.));\n"
    "    vec3 cosBase=clamp(ci*baseNormal.y-insideXY*baseNormal.x,0.,1.);\n"
    "    vec3 ct=sqrt(max(1.-(1.-cosBase*cosBase)/(eta*eta),vec3(0.)));\n"
    "    vec3 k=cosBase/eta-ct,exitX=insideXY/eta+k*baseNormal.x,exitZ=-ci/eta+k*baseNormal.y;\n"
    /* The concentrated light lies at the lower interface. A tilted eye
       samples it where its bent ray arrives. Subtract the normal-view
       footprint used to calibrate the profile. */
    "    focusShift=G*baseTravel.g-tangent*(hh*eta.g*alongEye/ci.g)-N.xy*off.g;\n"
    "    vec3 travel=baseTravel+.25*glow.a*exitX/max(-exitZ,vec3(.025));\n"
    "    bool oblique=any(notEqual(viewShift,vec2(0.)));vec2 anchor=p+hh*viewShift;vec4 printSample;vec2 printAt;\n"
    "    float gap=.25*glow.a;vec3 exitDown=max(-exitZ,vec3(.025));\n"
    /* Reference the plane-parallel displacement used by the flat face. Only
       the difference from a parallel slab is chromatic at the shoulder. */
    "    if(oblique){vec3 origin=hh*flatSlope+gap/eye.z;\n"
    "      vec3 radial=travel+radialEye*origin,along=alongEye*(origin-hh*eta/ci-gap/exitDown);\n"
    "      col.r=PX(texture(printLayer,backingUV(anchor+tangent*along.r,G,radial.r))).r;\n"
    "      printAt=backingUV(anchor+tangent*along.g,G,radial.g);printSample=texture(printLayer,printAt);\n"
    "      col.b=PX(texture(printLayer,backingUV(anchor+tangent*along.b,G,radial.b))).b;}\n"
    "    else{col.r=PX(texture(under,backingUV(p,G,travel.r))).r;printAt=backingUV(p,G,travel.g);printSample=texture(under,printAt);col.b=PX(texture(under,backingUV(p,G,travel.b))).b;}col.g=printSample.g;col=illuminatedPrint(col,printAt*res);\n"
    /* Fresnel at the glass-to-air boundary, including total internal reflection. */
    "    vec3 rs=(cosBase-eta*ct)/max(cosBase+eta*ct,vec3(.0001)),rp=(eta*cosBase-ct)/max(eta*cosBase+ct,vec3(.0001));\n"
    "    vec3 baseF=clamp((.5*(rs*rs+rp*rp)-mat0.x)/(1.-mat0.x),0.,1.);\n"
    "    vec2 bounce=reflect(vec2(insideXY.g,-ci.g),baseNormal);\n"
    "    vec3 reflected=vec3(G*bounce.x-tangent*(eta.g*alongEye),bounce.y);float room=.5+.5*dot(reflected,sun);\n"
    "    vec3 indirect=mix(env0,env1,room*room);\n"
    "    if(baseF.g>.004){\n"
    /* Finite dark surfaces beside the studio window shape the room radiance
       seen in the lower interface. Coordinates are tangent and height on
       the two opposing planes, relative to the moving incident light. */
    "      float front=dot(reflected,roomFront);\n"
    "      vec2 disc=vec2(dot(reflected,roomTangent),dot(reflected,roomUp.xyz))/(1.+abs(front));\n"
    "      vec2 atRoom=disc*vec2(.25,.5)+vec2(front>=0.?.25:.75,.5);\n"
    "      vec4 field=texture(roomPanels,atRoom);\n"
    "      vec2 tangentDistance=abs(p-(box.xy+box.zw)*.5)-(box.zw-box.xy)*.5+prm.x;\n"
    "      float corner=smoothstep(-.3928,.06,min(tangentDistance.x,tangentDistance.y)/max(T,.001));\n"
    "      indirect=indirect*(1.-field.rgb*roomUp.w)+vec3(1.2518,.8766,.6323)*(field.a*corner*roomUp.w);\n"
    "      vec2 basePoint=anchor+hh*flatSlope.g*eye.xy+G*baseTravel.g-tangent*(hh*eta.g*alongEye/ci.g);\n"
    "      vec2 exitPoint=basePoint+hh*reflected.xy/max(bounce.y,.08);\n"
    "      vec2 at=clamp(exitPoint,sceneClip.xy,sceneClip.zw);\n"
    "      float visible=1.-smoothstep(0.,6.,length(at-exitPoint));\n"
    "      vec2 relative=exitPoint-clamp(exitPoint,box.xy,box.zw);\n"
    "      float outside=smoothstep(0.,5.,length(relative));\n"
    "      float escape=smoothstep(.10,.36,bounce.y);\n"
    "      indirect=mix(indirect,pageSample(at),outside*visible*escape);\n"
    /* A ray reflected at the rising underside can still travel down and
       inward. Integrate the lower bevel slope to get its height above the
       inner base, then follow that ray to the diffuse backing. */
    "      if(bounce.y<0.){\n"
    "        float u=clamp((foot-.015)/.705,0.,1.);\n"
    "        float lift=.82*B*(max(.015-foot,0.)+.705*(.5-u+u*u*u*(1.-.5*u)));\n"
    "        float walk=min(3.*B,lift/max(-bounce.y,.04));\n"
    "        vec2 lowerPoint=clamp(basePoint+reflected.xy*walk,sampleBox.xy,sampleBox.zw);\n"
    "        vec3 lower=PX(texture(printLayer,lowerPoint/res)).rgb;\n"
    "        indirect=mix(indirect,illuminatedPrint(lower,lowerPoint)*exp(-sig*walk),smoothstep(.0,.24,-bounce.y));\n"
    "      }\n"
    "    }\n"
    /* Curved sidewalls show a compressed, reversed strip of the surrounding
       page. Project onto its rounded outline, then sample progressively farther
       outside as the eye moves inward. ROOM carries wallpaper and artwork between panes, below caption ink. */
    "    float shoulder=1.-smoothstep(.06,.43,D/B);\n"
    "    if(shoulder>0.){\n"
    "      vec2 boundary=p+g*d,tangent=sun.xy-g*dot(sun.xy,g);\n"
    "      float magnification=1.+1.8*(1.-cz);\n"
    "      vec2 hit=boundary+g*(1.+d*magnification)+tangent*(.20*T*shoulder);\n"
    /* On a steep shoulder the reflected eye ray meets the backing plane.
       Reuse the surrounding-scene lookup for its footprint. Where the
       intersection leaves the known scene the side view supplies the return. */
    "      float twice=2.*incidentCos,down=eye.z-twice*cz;\n"
    "      if(down>0.){\n"
    "        vec2 shift=(N.xy-eye.xy*(cz/eye.z))*((hh+gap)*twice/down);\n"
    "        vec2 floorHit=p+shift;\n"
    "        float beyond=dot(shift,g)-d;\n"
    "        vec2 outside=max(sceneClip.xy-floorHit,floorHit-sceneClip.zw);\n"
    "        float visible=smoothstep(.0,2.,beyond)*(1.-smoothstep(.0,4.,max(outside.x,outside.y)));\n"
    "        hit=mix(hit,floorHit,visible);\n"
    "      }\n"
    "      vec2 sampleAt=clamp(hit,sceneClip.xy,sceneClip.zw);\n"
    "      float aperture=1.-smoothstep(0.,3.,length(hit-sampleAt));\n"
    "      vec3 surround=pageSample(sampleAt);\n"
    "      float weight=shoulder*aperture;\n"
    "      indirect=mix(indirect,surround,.25*weight);\n"
    "      col=mix(col,surround,weight*(.17+.50*(1.-cz)));\n"
    "    }\n"
    "    col=mix(col,indirect,baseF);ink=.80*printSample.a*(1.-baseF.g);\n"
    "  }else\n"
    "#endif\n"
    "  {\n"
    "    col.r=PX(texture(under,uv+off.r*inv)).r;\n"
    "    col.g=texture(under,uv+off.g*inv).g;\n"
    "    col.b=PX(texture(under,uv+off.b*inv)).b;\n"
    "  }\n"
    "  mediump float m1=1.-N.z,m2=m1*m1,F=mat0.x+(1.-mat0.x)*m2*m2*m1;\n"
    "  vec3 Rf=vec3(N.xy*(2.*cz),2.*cz*cz-1.);mediump float sky=.5+.5*dot(normalize(Rf),sun);\n"
    "#ifndef ROOT\n"
    "  if(INLAID){vec3 eye=eyeDelta+vec3(0.,0.,1.);float grazing=1.-clamp(dot(eye,N),0.,1.);\n"
    "    F=mat0.x+(1.-mat0.x)*grazing*grazing*grazing*grazing*grazing;\n"
    "    Rf+=reflect(-eyeDelta,N);sky=.5+.5*dot(normalize(Rf),sun);}\n"
    "#endif\n"
    "  float nh=max(dot(N,hh3),0.);\n"
    /* the light itself mirrored by the curved face: a window's worth of it (wide, soft-edged), seen where the face is
       turned halfway to the light. On a drop's shoulder that is a patch that bends round with the face (2026-11-30,
       the owner: «the highlight must bend too») */
    /* the key light as a wide source (a window, a softbox): mirrored where the face is tilted toward it by half its
       angle from the eye (LITE.W, from the CPU), in a band across the rim as wide as MATC.Z (radians of tilt), along
       every part of the rim that faces it, falling off as its turn from the light to the power MATC.W. On a drop it is
       an arc round the corner toward the light and along the sides beside it, as the references' buttons have it; a
       cone round one direction made a dot in the corner (2026-11-30) */
    "  mediump float facing=max(dot(G,lxy),0.),area=0.;\n"
    /* The angular source has exactly zero support on the opposing normals.
       Avoid acos/exp/pow there; this is the same zero, not a dimmer material. */
    "  if(facing>0. && matc.y!=0. && power!=0. && look.y!=0.){\n"
    "    mediump float tilt=acos(clamp(cz,-1.,1.)),tq=(tilt-lite.w)/max(matc.z,.01);\n"
    "    area=matc.y*exp(-tq*tq)*pow(facing,max(matc.w,.05))*power*look.y;\n"
    "  }\n"
    "  mediump float far=max(dot(-G,lxy),0.),bd=(D/B-matd.y)/matd.z,fq=far*far,caus=fq*fq*exp(-bd*bd)*2.7;\n"
    "#ifndef ROOT\n"
    /* A finite strip light reflected in the rounded shoulder. Its long and short axes
       rotate with the light. The surface position gives the nearer edge parallax. */
    "  float windowLight=0.,wallPath=0.;\n"
    "  if(HAS_TINT){\n"
    "    if(PLAIN_BUTTON){\n"
    "    vec2 shortAxis=vec2(.92*lxy.x-.392*lxy.y,.392*lxy.x+.92*lxy.y);\n"
    "    vec2 longAxis=vec2(-shortAxis.y,shortAxis.x);\n"
    "    vec2 position=(2.*p-box.xy-box.zw)/(box.zw-box.xy);\n"
    "    vec2 footprint=Rf.xy+.64*position;\n"
    "    vec2 w=vec2((dot(footprint,longAxis)+.27)/1.2,(dot(footprint,shortAxis)-.99)/.36);\n"
    "    float windowMask=1.-smoothstep(.79,1.1,dot(w,w));\n"
    "    float shoulder=1.-smoothstep(.64,.98,D/B);\n"
    "    windowLight=windowMask*shoulder*smoothstep(-.1,.35,Rf.z)*(.085+.41*clamp(.53-w.x,0.,1.))*(.83+.43*w.y)*look.y*power;\n"
    "    area*=.76;\n"
    /* The angular source image follows the curved normal along the shoulder.
       Keep its broad-crown counterpart in faceReflection Fresnel weighted. */
    "    }else area*=.68;\n"
    "    float wallDepth=(d-4.5)/3.2;wallPath=exp(-wallDepth*wallDepth)*smoothstep(0.,2.,d);\n"
    "    caus=0.;\n"
    "  }\n"
    "#endif\n"
    "  mediump vec3 cc=mix(glow.rgb,mix(vec3(1.,.95,.86),vec3(1.,.80,.52),mate.y),clamp(caus-.6,0.,1.));\n"
    "  mediump float lit=max(dot(g,lxy),0.);\n"
    /* the edge's line: bright toward the light and, where the light leaves the glass, on the far side (MATD.W of it) */
    "  mediump float el_=max(lit,fq*matd.w),l2=lit*lit;\n"
    /* and wider on the corner that faces the light (MATE.X pixels more there): the arc of light the references'
       buttons carry on that corner */
    "  mediump vec3 edge=mix(glow.rgb,vec3(1.),.2+.8*lit)*((1.-smoothstep(0.,max(mate.z+mate.x*l2*l2,.001),d))*(.35+.65*el_)*power*mat1.x*look.z);\n"
    /* a thick slab's second contour, where its top face begins (white toward the light, the glass's colour away from
       it), and its side wall a little lighter than its face */
    "  mediump float ic=(d-(matg.x>0.?matg.x:B-3.))/matg.y,inner=exp(-ic*ic)*matb.z*look.z*power,wall=matc.x*(1.-smoothstep(B*.6,B,D));\n"
    "  mediump vec3 extra=cc*(caus*power*mat0.w*look.w)+edge+mix(glow.rgb,vec3(1.),.25+.75*lit)*(inner*(.05+.95*lit*lit+.22*far))+vec3(wall)-vec3((1.-smoothstep(.8,2.4,d))*mat1.y);\n"
    "  float n2=nh*nh,n4=n2*n2,n8=n4*n4,n16=n8*n8,n32=n16*n16,n64=n32*n32,n128=n64*n64;\n"

    "#ifndef ROOT\n"
    /* The direct light returned from beneath the shoulder loses a Fresnel
       share on entry. A bright diffuse backing fills more of that shadow. */
    "  if(INLAID){\n"
    "    float direct=clamp(dot(N,sun),0.,1.)*(1.-dot(un,vec3(.2126,.7152,.0722)));\n"
    "    col*=1.-mat0.x*direct*(1.-smoothstep(.65,1.,D/B))*clamp(power,0.,1.);\n"
    "  }\n"
    "#endif\n"
    "  col=mix(mix(col*exp(-sig*path),tint.rgb,look.x),col,ink);\n"
    "  float sheen=max(n16*n8-nf.y,0.)*mat0.z*power;\n"
    "  float key=max(n128*n32-nf.x,0.)*mat0.y*power;\n"
    "#ifndef ROOT\n"
    "  if(HAS_TINT)key=key/(1.+.67*key);if(INLAID){key=0.;sheen=0.;extra*=.36;wide*=.14*smoothstep(.012,.34,lite.z);}\n"
    "#endif\n"
    "  col=mix(col,mix(env0,env1,sky*sky),F)+key+sheen+extra+wide+mix(glow.rgb,vec3(1.),.85)*area;\n"
    "#ifndef ROOT\n"
    "  if(HAS_TINT){\n"
    "    vec3 focusColor=vec3(0.),cornerShare=vec3(0.),cornerLight=vec3(0.);\n"
    /* The rounded corners reflect two narrower strips of the environment. The
       reflected ray selects each glint and the bevel depth limits its extent. */
    "    float crossLight=dot(G,vec2(-lxy.y,lxy.x));\n"
    "    float corner=4.*G.x*G.x*G.y*G.y;\n"
    "    float crossDepth=(D/B-.12)/.048,lipDepth=(D/B-.045)/.019;\n"
    "    vec3 lip=mix(glow.rgb,vec3(1.),.45)*(1.-.85*dot(un,vec3(.2126,.7152,.0722)));\n"
    "    focusColor=lip*(.36*exp(-crossDepth*crossDepth)*corner*crossLight*crossLight+.16*exp(-lipDepth*lipDepth)*far)*look.z*power;\n"
    "    float focusAt=INLAID?(.052+.075*sun.z+.033*far):.087;vec3 focusDepth=vec3((D-dot(focusShift,G))/B-focusAt)-(eta-eta.g)*6.*far;\n"
    "    vec3 focus=exp(-focusDepth*focusDepth/(matd.z*matd.z*.16));\n"
    "    float sideReturn=corner*crossLight*crossLight*crossLight*crossLight;\n"
    "    if(INLAID){\n"
    "      vec2 position=(2.*p-box.xy-box.zw)/(box.zw-box.xy);\n"
    "      position+=2.*focusShift/(box.zw-box.xy);float across=dot(position,vec2(-lxy.y,lxy.x))-.40*(1.-sun.z);\n"
    "      float lobe=exp(-2.2*across*across)*smoothstep(.0,.90,-dot(position,lxy));\n"
    "      vec3 transmitted=mix(glow.rgb,vec3(1.,.72,.38),.22*lobe);\n"
    "      vec3 spread=exp(-focusDepth*focusDepth/(matd.z*matd.z*.48));\n"
    /* Only the facet facing the transmitted window receives its focused light.
       Its finite width limits the return along the tangent around a corner. */
    "      float incidence=max(-dot(G,crownBeam.zw),0.);\n"
    "      float side=dot(position,vec2(-crownBeam.w,crownBeam.z));\n"
    "      float axial=smoothstep(.012,.34,lite.z);\n"
    "      float emitter=incidence*incidence*(1.-smoothstep(.48,1.30,abs(side-.08)))*axial;\n"
    /* The backing intercepts a projected solid angle. Combine this direct
       irradiance with the ambient fill at the calibration elevation. */
    /* Resolve the narrow return of the second finite source on the same
       curved shoulder. It rotates with illumination, shifts with the eye,
       and disperses with the existing IOR; straight sides receive no ring. */
    "      if(corner>0.){\n"
    "      vec3 secondary=secondarySource(sun);float secondaryIncidence=max(-dot(G,secondary.xy),0.);\n"
    "      vec2 secondaryDir=secondary.xy/max(.001,length(secondary.xy)),secondaryAxis=vec2(-secondaryDir.y,secondaryDir.x);\n"
    "      float secondaryAcross=dot(position,secondaryAxis),secondaryAperture=exp(-1.3*secondaryAcross*secondaryAcross);\n"
    "      vec3 secondaryDepth=vec3((D-dot(focusShift,G))/B-(.06+.09*secondary.z))-(eta-eta.g)*8.*secondaryIncidence;\n"
    "      vec3 secondaryBand=exp(-secondaryDepth*secondaryDepth/(matd.z*matd.z*.28));\n"
    "      float filmCos=sqrt(1.-(1.-secondaryIncidence*secondaryIncidence)/2.1316);\n"
    "      vec3 passBand=.18+.82*(.5-.5*cos(18.3469*(365.+75.*clamp(secondaryAcross,-1.,1.))*filmCos/vec3(610.,550.,465.)));\n"
    "      float secondaryEmitter=corner*secondaryIncidence*secondaryAperture*axial*smoothstep(0.,.20,secondary.z);\n"
    "      focusColor+=.85*passBand*secondaryBand*secondaryEmitter*mat0.w*power*look.w;\n"
    "      float entryCos=max(-dot(G,sun.xy),0.);\n"
    "      float coatingCos=sqrt(1.-(1.-entryCos*entryCos)/2.1316);\n"
    "      vec3 spectrum=.12+.88*(.5-.5*cos(18.3469*(365.+35.*across)*coatingCos/vec3(610.,550.,465.)));\n"
    "      cornerLight=1.5*mix(glow.rgb,spectrum,.35);\n"
    "      cornerShare=clamp(.85*smoothstep(0.,.45,corner)*emitter*spread*power*look.w,0.,.60);\n"
    "      }\n"
    "      focusColor*=.52;\n"
    "      float projected=max(0.,sun.z)*1.41421356237;float directShare=2.*projected/(1.+projected);\n"
    "      focusColor+=directShare*transmitted*((.07+.42*lobe)*focus+(.18+.45*lobe)*spread)*mat0.w*power*look.w*emitter;\n"
    "    }else focusColor+=(glow.rgb*(.87*fq+.68*sideReturn)+vec3(1.,.74,.35)*corner*fq*fq*2.7)*focus*power*mat0.w*look.w;\n"
    "    col=(col+focusColor)*(1.-wallPath*(vec3(.22)-.11*glow.rgb));\n"
    "    if(INLAID)col=mix(col,cornerLight,cornerShare);\n"
    "    float back=smoothstep(-.48,.8,-dot(G,lxy));\n"
    /* Light returning from a bright substrate is strongest near the base of the bevel. */
    "    float ground=dot(un,vec3(.2126,.7152,.0722));\n"
    "    float receiverDepth=d-dot(focusShift,g);float outer=(receiverDepth-1.6)/1.8,base=(receiverDepth-11.)/9.;\n"
    "    float groundReturn=ground*ground*back*(.19*exp(-outer*outer)+.14*exp(-base*base))*look.w*power;\n"
    "    if(INLAID){\n"
    "      vec2 position=(2.*p-box.xy-box.zw)/(box.zw-box.xy);\n"
    /* The thickness of the transmitting shoulder coating is fixed on the slab.
       Snell's law changes the optical path to the eye as the device tilts. */
    "      float viewCos=clamp(dot(N,eyeDelta+vec3(0.,0.,1.)),0.,1.);\n"
    "      float cosFilm=sqrt(1.-(1.-viewCos*viewCos)/(1.46*1.46));\n"
    "      float layerDepth=256.471451+69.624177*position.y+58.704104*(1.-hh/max(T,.001));\n"
    "      vec3 passBand=.5-.5*cos(18.3469011*layerDepth*cosFilm/vec3(610.,550.,465.));\n"
    "      float shoulder=back*(1.-smoothstep(.18,.48,D/B))*clamp(power,0.,1.);\n"
    "      col*=1.-.14*shoulder*(1.-passBand);\n"
    "      col+=groundReturn*mix(vec3(1.),(.32+.68*passBand)*clamp(2.3*(1.-col),0.,1.),shoulder);\n"
    /* The lower bevel redirects a finite bundle of source rays. The broader
       incident footprint loses the light concentrated into the narrower
       exit band. Use the same light direction as the reflection in the face. */
    "      float outward=max(-dot(G,crownBeam.zw),0.)*smoothstep(.012,.34,lite.z);\n"
    "      if(outward>0. && T>0.){\n"
    "        vec2 axis=vec2(-crownBeam.w,crownBeam.z);float lateral=dot(position,axis);\n"
    "        float t=(0.7030+0.1184*lateral)*length(entrySlope);\n"
    "        float depth=D/max(T,.01);\n"
    "        float outDist=(depth-t)/0.1543,inDist=(depth-t-0.1894)/0.2698;\n"
    "        float concentration=exp(-outDist*outDist)*1.7492,donor=exp(-inDist*inDist);\n"
    "        float local=(lateral+0.8500)/0.4441;\n"
    "        float flux=outward*ground*look.w*clamp(power,0.,1.)*exp(-local*local)*0.4025;\n"
    "        float incidence=dot(N,vec3(crownBeam.zw*length(sun.xy),sun.z));\n"
    "        float cosFilm=sqrt(.55+.45*incidence*incidence);\n"
    "        vec3 phase=18.34*(440.20-106.60*lateral-180.69*D/B)*cosFilm/vec3(610.,550.,465.);\n"
    "        vec3 transmitted=1.-0.9187*(.5+.5*cos(phase));\n"
    "        col*=1.+flux*(concentration*transmitted-donor);\n"
    "      }\n"
    "    }else col+=groundReturn;\n"
    "    float depth=(D/B-.18)/.067;\n"
    "    vec3 returnColor=mix(tint.rgb/max(max(tint.r,tint.g),max(tint.b,.01)),glow.rgb,.25);\n"
    "    col+=(1.-clamp(col,0.,1.))*returnColor*(.055+.33*back)*exp(-depth*depth)*power*look.w;\n"
    /* Optical path difference of the two reflected rays in a thin coating.
       Evaluate at representative visible wavelengths and limit it to reflected light. */
    "    if(INLAID){\n"
    "    float cosI=clamp(dot(N,hh3),0.,1.);\n"
    "    float cosFilm=sqrt(1.-(1.-cosI*cosI)/2.13);\n"
    "    float filmDepth=mix(355.,525.,smoothstep(.0,.68,D/B));\n"
    "    vec3 phase=vec3(18.34)*filmDepth*cosFilm/vec3(610.,550.,465.);\n"
    "    vec3 coating=.5+.5*cos(phase);\n"
    "    float reflected=(.18+.28*(1.-sun.z))*max(F-mat0.x,0.)*facing*power*look.z;\n"
    "    vec3 iridescence=coating*coating;\n"
    "    col+=reflected*(iridescence-.35)*(1.-smoothstep(.72,1.,D/B));\n"
    "    col=faceReflection(col,p,N.xy,ink/.80,vec2(T,prm.x),hh/max(T,.001));\n"
    /* Ambient light on the two sides of the bevel remains when the moving
       source leaves the face. Keep it confined to the shoulder. */
    "    float bevel=1.-smoothstep(.0,.68,D/B),lip=exp2(-abs(d-1.6)*.58);\n"
    "    float skySide=.5+.5*dot(G,vec2(-.45,-.893));\n"
    "    col*=1.-bevel*(.08+.07*(1.-skySide));\n"
    "    vec3 ambientRim=mix(tint.rgb,vec3(.78,.84,.88),.72);\n"
    "    col=mix(col,ambientRim,lip*(.16+.15*skySide)+bevel*.07);\n"
    "    }else col=mix(col,vec3(1.),clamp(windowLight,0.,1.));\n"
    "  }\n"
    "#endif\n"
    "  col=clamp(col,0.,1.);\n"
    "  o=vec4(fr.rgb+fr.a*(col-un),1.);\n"
    "#endif\n"
    "}\n";
/* The frames' texels: uploaded, their bytes B G R x are read as r g b a and turned here; imported as dma-bufs they come
   in their own order. */
/* A parallel-sided slab displaces a ray relative to the same air path.
   For eye slope s, Snell's law gives s/sqrt(n²+(n²-1)|s|²) in glass.
   Store the difference per unit local height. A missing pose is normal incidence. */
static void gg_view_pose(Gg*g,const GgShared*shared,uint32_t serial){
    float sx=shared->view_slope[0],sy=shared->view_slope[1];
    if(!serial||shared->view_serial!=serial||!isfinite(sx)||!isfinite(sy)||sx*sx+sy*sy>1.f)sx=sy=0.f;
    float n2=1.52f*1.52f,offset=1.f-1.f/sqrtf(n2+(n2-1.f)*(sx*sx+sy*sy));
    g->view_shift[0]=sx*offset;g->view_shift[1]=sy*offset;
    float inv=1.f/sqrtf(1.f+sx*sx+sy*sy);
    g->eye_delta[0]=sx*inv;g->eye_delta[1]=sy*inv;g->eye_delta[2]=inv-1.f;
}
enum{GG_PLAIN,GG_ROOT_V,GG_INTERIOR,GG_INLAY,GG_BUTTON_V,GG_GEOMETRY_ONLY=8,GG_RIM_ONLY=16,GG_FLAT_COMPLEMENT=32};
static const char*gg_px_define(const Gg*g){
    static char prefix[180];int variant=g->variant&7;
    snprintf(prefix,sizeof(prefix),"#version 300 es\n#define PX(t) %s\n%s%s%s%s",g->shared?"(t)":"(t).bgra",
        variant==GG_ROOT_V?"#define ROOT 1\n":(variant==GG_INTERIOR?"#define INTERIOR 1\n":variant==GG_INLAY?"#define INLAY 1\n":variant==GG_BUTTON_V?"#define BUTTON 1\n":""),
        (g->variant&GG_GEOMETRY_ONLY)?"#define GEOMETRY_ONLY 1\n":"",
        (g->variant&GG_RIM_ONLY)?"#define RIM_ONLY 1\n":"",
        (g->variant&GG_FLAT_COMPLEMENT)?"#define FLAT_COMPLEMENT 1\n":"");return prefix;
}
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
/* Angular radiance in two paraboloid hemispheres. RGB is the attenuation
   by the two matte panels, alpha the elongated diffuser. Both are sampled
   by the reflected ray in the incident light frame. */
static float gg_panel_smooth(float low,float high,float x){
    float t=fminf(1.f,fmaxf(0.f,(x-low)/(high-low)));
    return t*t*(3.f-2.f*t);
}
static GgGLuint gg_room_panels(void){
    enum{side=96,width=2*side};
    unsigned char pixels[side][width][4];
    for(int y=0;y<side;y++)for(int x=0;x<width;x++){
        float u=2.f*((float)(x%side)+.5f)/side-1.f;
        float v=2.f*((float)y+.5f)/side-1.f;
        float radius=u*u+v*v,front=(1.f-radius)/(1.f+radius);
        float weight=0.f,emitter=0.f;
        float red=.97f,green=.97f,blue=.97f;
        if(front>0.f){
            float denom=(1.f+radius)*fmaxf(front,.08f);
            float horizontal=2.f*u/denom,vertical=2.f*v/denom;
            float lateral,height;
            if(x<side){
                lateral=fabsf(horizontal-.2722f);
                height=(vertical-.3552f)/.7205f;
                weight=gg_panel_smooth(.2470f,.3674f,lateral)*(1.f-gg_panel_smooth(.9862f,2.1862f,lateral));
            }else{
                lateral=horizontal-1.0536f;
                height=(vertical-.3278f+.1717f*lateral)/.4033f;
                weight=1.f-gg_panel_smooth(1.1907f,1.8683f,fabsf(lateral));
                red=.7658f;green=.3376f;blue=.7702f;
            }
            weight*=gg_panel_smooth(0.f,.24f,front)*expf(-height*height);
            /* A finite elongated diffuser reflected in the return from
               the curved ends. Its alpha stores angular radiance. */
            float face=x<side?front:-front,cross=2.f*u/(1.f+radius),up=2.f*v/(1.f+radius);
            float toward=-.1266f*face+.9920f*cross;
            if(toward>0.f){
                float across=(-.9920f*face-.1266f*cross)/toward;
                float elevation=(up/toward-.2691f+.4708f*across)/.19f;
                float lateral=across/1.0585f,squared=lateral*lateral;
                emitter=gg_panel_smooth(0.f,.3f,toward)*expf(-elevation*elevation-squared*squared);
            }
        }
        pixels[y][x][0]=(unsigned char)(255.f*weight*red+.5f);
        pixels[y][x][1]=(unsigned char)(255.f*weight*green+.5f);
        pixels[y][x][2]=(unsigned char)(255.f*weight*blue+.5f);
        pixels[y][x][3]=(unsigned char)(255.f*emitter+.5f);
    }
    return gg_texture(width,side,pixels,GG_GL_LINEAR);
}
#include "glass_gpu_geom.h"
/* Rebuild the spatial modes and directional RGB weights with
   ui/tools/trace_floor_light.py followed by ui/tools/generate_floor_light.py.
   The four calibrated pane shapes blend into analytic lighting for other sizes. */
#include "glass_transfer.h"
static void gg_timer_setup(Gg*g){
    const char*ext=(const char*)gg_glGetString(0x1f03u);
    if(!ext||!strstr(ext,"GL_EXT_disjoint_timer_query"))return;
    gg_glGenQueriesEXT=(void(*)(GgGLsizei,GgGLuint*))gg_eglGetProcAddress("glGenQueriesEXT");
    gg_glDeleteQueriesEXT=(void(*)(GgGLsizei,const GgGLuint*))gg_eglGetProcAddress("glDeleteQueriesEXT");
    gg_glBeginQueryEXT=(void(*)(GgGLenum,GgGLuint))gg_eglGetProcAddress("glBeginQueryEXT");
    gg_glEndQueryEXT=(void(*)(GgGLenum))gg_eglGetProcAddress("glEndQueryEXT");
    gg_glGetQueryObjectui64vEXT=(void(*)(GgGLuint,GgGLenum,uint64_t*))gg_eglGetProcAddress("glGetQueryObjectui64vEXT");
    gg_glGetIntegervOptional=(void(*)(GgGLenum,GgGLint*))gg_eglGetProcAddress("glGetIntegerv");
    if(!gg_glGenQueriesEXT||!gg_glDeleteQueriesEXT||!gg_glBeginQueryEXT||!gg_glEndQueryEXT||!gg_glGetQueryObjectui64vEXT||!gg_glGetIntegervOptional)return;
    g->timer_setup_prior_error=gg_glGetError();gg_glGenQueriesEXT(1,&g->timer_query);g->timer_error=gg_glGetError();g->timer_ready=g->timer_query&&!g->timer_error;
    fprintf(stderr,"glass_gpu: timer setup ready=%d prior_gl_error=0x%x query_error=0x%x query=%u\n",g->timer_ready,g->timer_setup_prior_error,g->timer_error,g->timer_query);
}
static void gg_timer_begin(Gg*g){gg_glBeginQueryEXT(0x88bfu,g->timer_query);}
static void gg_timer_end(void){gg_glEndQueryEXT(0x88bfu);}
static bool gg_timer_result(Gg*g,uint64_t*ns){
    g->timer_disjoint=1;gg_glGetIntegervOptional(0x8fbbu,&g->timer_disjoint);*ns=0;
    if(g->timer_disjoint){g->timer_error=gg_glGetError();return false;}
    gg_glGetQueryObjectui64vEXT(g->timer_query,0x8866u,ns);g->timer_error=gg_glGetError();
    return !g->timer_error&&*ns>0;
}
/* Some drivers advertise timer queries but return zero even for completed multi-millisecond draws.
   Do not keep submitting useless timestamp jobs throughout an evidence run. Disjoint/error/short or
   deliberately skipped draws do not establish that condition; a fresh EGL context tries again. */
static void gg_timer_observe_frame(Gg*g,uint64_t ns,uint64_t wall_us,bool complete_draw){
    if(!g->timer_ready)return;
    if(g->timer_disjoint||g->timer_error||ns||!complete_draw||wall_us<1000u){g->timer_zero_results=0;return;}
    if(++g->timer_zero_results<8u)return;
    g->timer_ready=false;
    fprintf(stderr,"glass_gpu: GPU timer unavailable after 8 zero-valued completed draws; disabling queries for this context\n");
}
static void gg_stop(Gg*g){
    if(g->display){if(g->context){if(g->timer_query&&gg_glDeleteQueriesEXT)gg_glDeleteQueriesEXT(1,&g->timer_query);gg_eglMakeCurrent(g->display,NULL,NULL,NULL);gg_eglDestroyContext(g->display,g->context);}gg_eglTerminate(g->display);}
    g->display=NULL;g->context=NULL;g->started=false;
}
/* A context with no window system (through the GPU's render node), the textures of a W x H page, the programs. */
static bool gg_share(Gg*g,int memfd,uint64_t first,uint64_t slot);
/* MEMFD (or -1): the interface's shared memory, whose FRAME and UNDER slots (SLOT bytes each, the first at FIRST) are
   imported as the textures when the kernel and EGL allow it. */
static void gg_configure_material(Gg *g,int k,GgGLuint program){
    gg_glUseProgram(program);gg_glUniform2f(gg_glGetUniformLocation(program,"res"),(float)g->w,(float)g->h);gg_glUniform1f(gg_glGetUniformLocation(program,"flip"),g->flip);
#define GG_U(name) g->u[k].name=gg_glGetUniformLocation(program,#name)
        GG_U(printPower);GG_U(L);GG_U(power);GG_U(mode);GG_U(env0);GG_U(env1);GG_U(mat0);GG_U(mat1);GG_U(matb);GG_U(matc);GG_U(matd);GG_U(mate);GG_U(matf);GG_U(matg);GG_U(eta);GG_U(roomView);GG_U(lite);GG_U(crownBeam);GG_U(viewShift);GG_U(entrySlope);GG_U(eyeDelta);GG_U(roomFront);GG_U(roomTangent);GG_U(roomUp);GG_U(crownNormal);GG_U(crownAxisU);GG_U(crownAxisV);GG_U(flatView);GG_U(flatSlope);GG_U(sun);GG_U(nf);g->u[k].hh=gg_glGetUniformLocation(program,"hh3");
#undef GG_U
        gg_glUniform1i(gg_glGetUniformLocation(program,"under"),1);gg_glUniform1i(gg_glGetUniformLocation(program,"surround"),3);gg_glUniform1i(gg_glGetUniformLocation(program,"printLayer"),4);
        gg_glUniform1i(gg_glGetUniformLocation(program,"printLight"),8);gg_glUniform1i(gg_glGetUniformLocation(program,"roomPanels"),5);gg_glUniform1i(gg_glGetUniformLocation(program,"lowerLighting"),6);
        gg_glUniform1i(gg_glGetUniformLocation(program,"frame"),0);
        if(k)gg_glUniform1i(gg_glGetUniformLocation(program,"geometry"),2);
}
/* Keep optional, scene-dependent programs out of the helper handshake.
   Both are ready before the first draw that can use them. */
static void gg_lower_setup(Gg *g){
    g->lower_attempted=true;
    g->prog_lower=gg_program(g,GG_LOWER_VS,GG_LOWER_FS);
    if(g->prog_lower){
        g->lower_light=gg_texture(16*64,12*40,NULL,GG_GL_LINEAR);
        gg_glGenFramebuffers(1,&g->lower_fbo);gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->lower_fbo);
        gg_glFramebufferTexture2D(GG_GL_FRAMEBUFFER,GG_GL_COLOR_ATTACHMENT0,GG_GL_TEXTURE_2D,g->lower_light,0);
        if(gg_glCheckFramebufferStatus(GG_GL_FRAMEBUFFER)!=GG_GL_FRAMEBUFFER_COMPLETE || gg_glGetError())g->prog_lower=0;
    }
    if(!g->prog_lower)return;
    gg_configure_material(g,6,g->prog_lower);
    gg_glUniform1i(gg_glGetUniformLocation(g->prog_lower,"transferTable"),7);
    const float scale=g->print_light?1.f:0.f;
    gg_glUniform4f(gg_glGetUniformLocation(g->prog_lower,"receiverStep"),
                   scale*gg_receiver_step[0],scale*gg_receiver_step[1],
                   scale*gg_receiver_step[2],scale*gg_receiver_step[3]);
    for(int c=0;c<3;c++)for(int i=0;i<4;i++){
        char name[16];snprintf(name,sizeof(name),"flux%c[%d]","RGB"[c],i);
        g->transfer_weights[c][i]=gg_glGetUniformLocation(g->prog_lower,name);
    }
}

static bool gg_start_shared(Gg*g,int w,int h,int stride,int memfd,uint64_t first,uint64_t slot){
    memset(g,0,sizeof(*g));g->w=w;g->h=h;g->stride=stride;g->flip=1.f;for(int k=0;k<(int)GG_SLOTS;k++)g->shared_fd[k]=-1;
    if(!gg_load(g))return false;
#ifdef __ANDROID__
    /* Android exposes the app's vendor driver through EGL_DEFAULT_DISPLAY. */
    GgEGLDisplay (*default_display)(void*)=(GgEGLDisplay(*)(void*))dlsym(g->egl_lib,"eglGetDisplay");
    if(default_display)g->display=default_display(NULL);
#else
    g->display=gg_eglGetPlatformDisplay(GG_EGL_PLATFORM_SURFACELESS_MESA,NULL,NULL);
#endif
    GgEGLint maj,min;
    if(!g->display||!gg_eglInitialize(g->display,&maj,&min)){snprintf(g->error,sizeof(g->error),"no EGL display (0x%x)",(unsigned)gg_eglGetError());g->display=NULL;return false;}
    gg_eglBindAPI(GG_EGL_OPENGL_ES_API);
    GgEGLint want[]={GG_EGL_RENDERABLE_TYPE,GG_EGL_OPENGL_ES3_BIT,GG_EGL_SURFACE_TYPE,GG_EGL_PBUFFER_BIT,GG_EGL_NONE},count=0;GgEGLConfig cfg=NULL;
    if(!gg_eglChooseConfig(g->display,want,&cfg,1,&count)||!count){GgEGLint any[]={GG_EGL_RENDERABLE_TYPE,GG_EGL_OPENGL_ES3_BIT,GG_EGL_NONE};gg_eglChooseConfig(g->display,any,&cfg,1,&count);}
    GgEGLint ctxa[]={GG_EGL_CONTEXT_MAJOR_VERSION,3,GG_EGL_NONE};g->context=gg_eglCreateContext(g->display,count?cfg:NULL,NULL,ctxa);
    if(!g->context||!gg_eglMakeCurrent(g->display,NULL,NULL,g->context)){snprintf(g->error,sizeof(g->error),"no GLES 3 context (0x%x)",(unsigned)gg_eglGetError());gg_stop(g);return false;}
    const char*ext=gg_eglQueryString(g->display,GG_EGL_EXTENSIONS);g->dmabuf=ext&&strstr(ext,"EGL_EXT_image_dma_buf_import")&&gg_glEGLImageTargetTexture2DOES;
    snprintf(g->renderer,sizeof(g->renderer),"%s",(const char*)gg_glGetString(GG_GL_RENDERER));snprintf(g->version,sizeof(g->version),"%s",(const char*)gg_glGetString(GG_GL_VERSION));
    g->shared=memfd>=0&&g->dmabuf&&gg_share(g,memfd,first,slot);
    if(!g->shared){g->frame=gg_texture(w,h,NULL,GG_GL_NEAREST);g->under=gg_texture(w,h,NULL,GG_GL_LINEAR);g->room=gg_texture(w,h,NULL,GG_GL_LINEAR);g->back=gg_texture(w,h,NULL,GG_GL_NEAREST);}
    bool complete=true;
    if(g->shared)for(int k=0;k<2;k++){gg_glGenFramebuffers(1,&g->out_fbo[k]);gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->out_fbo[k]);gg_glFramebufferTexture2D(GG_GL_FRAMEBUFFER,GG_GL_COLOR_ATTACHMENT0,GG_GL_TEXTURE_2D,g->out_tex[k],0);
        if(gg_glCheckFramebufferStatus(GG_GL_FRAMEBUFFER)!=GG_GL_FRAMEBUFFER_COMPLETE)complete=false;}
    gg_glGenFramebuffers(1,&g->back_fbo);gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->back_fbo);
    if(!g->shared){gg_glFramebufferTexture2D(GG_GL_FRAMEBUFFER,GG_GL_COLOR_ATTACHMENT0,GG_GL_TEXTURE_2D,g->back,0);complete=gg_glCheckFramebufferStatus(GG_GL_FRAMEBUFFER)==GG_GL_FRAMEBUFFER_COMPLETE;}
    if(!complete){
        if(!g->shared){snprintf(g->error,sizeof(g->error),"framebuffer incomplete");gg_stop(g);return false;}
        /* an OUT cannot be drawn into after all: plain textures, uploads and a read back */
        fprintf(stderr,"glass_gpu: the shared OUT frames are no render targets: frames are uploaded and read back\n");
        for(int k=0;k<(int)GG_SLOTS;k++){gg_eglDestroyImage(g->display,g->shared_image[k]);close(g->shared_fd[k]);g->shared_image[k]=NULL;g->shared_fd[k]=-1;}
        g->shared=false;g->flip=1.f;g->frame=gg_texture(w,h,NULL,GG_GL_NEAREST);g->under=gg_texture(w,h,NULL,GG_GL_LINEAR);g->room=gg_texture(w,h,NULL,GG_GL_LINEAR);g->back=gg_texture(w,h,NULL,GG_GL_NEAREST);
        gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->back_fbo);gg_glFramebufferTexture2D(GG_GL_FRAMEBUFFER,GG_GL_COLOR_ATTACHMENT0,GG_GL_TEXTURE_2D,g->back,0);
        if(gg_glCheckFramebufferStatus(GG_GL_FRAMEBUFFER)!=GG_GL_FRAMEBUFFER_COMPLETE){snprintf(g->error,sizeof(g->error),"framebuffer incomplete");gg_stop(g);return false;}
    }
    g->prog_readable=gg_program(g,GG_READABLE_VS,GG_READABLE_FS);
    if(!g->prog_readable){gg_stop(g);return false;}
    gg_glUseProgram(g->prog_readable);
    gg_glUniform2f(gg_glGetUniformLocation(g->prog_readable,"res"),(float)w,(float)h);
    gg_glUniform1f(gg_glGetUniformLocation(g->prog_readable,"flip"),g->flip);
    g->readable_light=gg_glGetUniformLocation(g->prog_readable,"light");
    g->prog_copy=gg_program(g,GG_COPY_VS,GG_COPY_FS);g->variant=GG_PLAIN;g->prog_shadow=gg_program(g,GG_VS,GG_SHADOW_FS);
    /* Compile the inlaid material once. Both button programs retain the
       analytic geometry path for atlas misses. */
    const char*specialize=getenv("A22X_GG_SPECIALIZED");
    if(!specialize||strcmp(specialize,"0")){
        /* Each half keeps the original MODE=2 quads and exact D>=B test.
           Install the pair only when both programs link; otherwise use the
           existing complete material, never a rim with its flat area missing. */
        g->variant=GG_INLAY|GG_RIM_ONLY;GgGLuint rim=gg_program(g,GG_VS,GG_GLASS_FS);
        g->variant=GG_INLAY|GG_FLAT_COMPLEMENT;GgGLuint flat=gg_program(g,GG_VS,GG_GLASS_FS);
        if(rim&&flat){g->prog_inlay=rim;g->prog_inlay_flat=flat;}
        else{
            if(rim)gg_glDeleteProgram(rim);
            if(flat)gg_glDeleteProgram(flat);
            fprintf(stderr,"glass_gpu: split inlay unavailable; using complete material\n");
            g->variant=GG_INLAY;g->prog_inlay=gg_program(g,GG_VS,GG_GLASS_FS);
        }
    }
    g->variant=g->prog_inlay?GG_BUTTON_V:GG_PLAIN;g->prog_glass=gg_program(g,GG_VS,GG_GLASS_FS);
    g->variant=GG_ROOT_V;g->prog_root=gg_program(g,GG_VS,GG_GLASS_FS);g->variant=GG_INTERIOR;g->prog_in=gg_program(g,GG_VS,GG_IN_FS);g->variant=GG_PLAIN;
    if(!g->prog_copy||!g->prog_shadow||!g->prog_glass||!g->prog_root||!g->prog_in){gg_stop(g);return false;}
    /* The copied page stays pixel-exact on unit 0. Unit 3 samples the same
       page as a bilinear reflection without four fragment texture reads. */
    gg_glGenSamplers(1,&g->surround_sampler);
    gg_glSamplerParameteri(g->surround_sampler,GG_GL_TEXTURE_MIN_FILTER,GG_GL_LINEAR);
    gg_glSamplerParameteri(g->surround_sampler,GG_GL_TEXTURE_MAG_FILTER,GG_GL_LINEAR);
    gg_glSamplerParameteri(g->surround_sampler,GG_GL_TEXTURE_WRAP_S,GG_GL_CLAMP_TO_EDGE);
    gg_glSamplerParameteri(g->surround_sampler,GG_GL_TEXTURE_WRAP_T,GG_GL_CLAMP_TO_EDGE);
    gg_glBindSampler(3,g->surround_sampler);gg_glBindSampler(4,g->surround_sampler);
    g->print_light=gg_texture(64,24*4,NULL,GG_GL_LINEAR);
    if(gg_glGetError()){gg_glDeleteTextures(1,&g->print_light);g->print_light=0;}
    g->room_panels=gg_room_panels();
    if(gg_glGetError()){
        gg_glDeleteTextures(1,&g->room_panels);
        g->room_panels=0;
        fprintf(stderr,"glass_gpu: room illumination texture unavailable; using ambient reflection\n");
    }
    g->transfer=gg_texture(512,320,gg_transfer_field,GG_GL_LINEAR);
    if(gg_glGetError()){gg_glDeleteTextures(1,&g->transfer);g->transfer=0;}
    gg_geometry_setup(g);
    gg_glGenVertexArrays(1,&g->vao);gg_glBindVertexArray(g->vao);gg_glGenBuffers(1,&g->vbo);gg_glBindBuffer(GG_GL_ARRAY_BUFFER,g->vbo);
    for(GgGLuint k=0;k<GG_ATTRS;k++){gg_glEnableVertexAttribArray(k);gg_glVertexAttribPointer(k,4,GG_GL_FLOAT,0,(GgGLsizei)sizeof(GgPane),(const void*)(uintptr_t)gg_attr_offset[k]);gg_glVertexAttribDivisor(k,1);}
    gg_glUseProgram(g->prog_copy);gg_glUniform1i(gg_glGetUniformLocation(g->prog_copy,"frame"),0);gg_glUniform1f(gg_glGetUniformLocation(g->prog_copy,"flip"),g->flip);
    GgGLuint ps[8]={g->prog_shadow,g->prog_glass,g->prog_root,g->prog_in,g->prog_inlay,g->prog_root_cached,g->prog_lower,g->prog_inlay_flat};
    for(int k=0;k<8;k++)if(ps[k])gg_configure_material(g,k,ps[k]);
    gg_glUseProgram(g->prog_shadow);
    g->transfer_on=gg_glGetUniformLocation(g->prog_shadow,"transferOn");
    g->lower_active=gg_glGetUniformLocation(g->prog_shadow,"lowerActive");g->u_shadow=gg_glGetUniformLocation(g->prog_shadow,"shadow");
    gg_timer_setup(g);gg_glViewport(0,0,w,h);g->started=true;return true;
}
static bool gg_start(Gg*g,int w,int h){return gg_start_shared(g,w,h,w,-1,0,0);}
/* The page and what lies under its panes, as the CPU drew them (W x H pixels of B G R clear, rows top down): uploaded,
   or, shared, already made the GPU's to read by the client's completed CPU-access interval. */
static void gg_upload(Gg*g,const uint32_t*frame,const uint32_t*under,const uint32_t*room){
    if(g->shared)return;  /* GG10: the client ended its CPU writes before sending the frame. */
    gg_glActiveTexture(GG_GL_TEXTURE0);gg_glPixelStorei(GG_GL_UNPACK_ROW_LENGTH,g->stride);
    if(frame){gg_glBindTexture(GG_GL_TEXTURE_2D,g->frame);gg_glTexSubImage2D(GG_GL_TEXTURE_2D,0,0,0,g->w,g->h,GG_GL_RGBA,GG_GL_UNSIGNED_BYTE,frame);}
    if(room){gg_glBindTexture(GG_GL_TEXTURE_2D,g->room);gg_glTexSubImage2D(GG_GL_TEXTURE_2D,0,0,0,g->w,g->h,GG_GL_RGBA,GG_GL_UNSIGNED_BYTE,room);}
    if(under){gg_glBindTexture(GG_GL_TEXTURE_2D,g->under);gg_glTexSubImage2D(GG_GL_TEXTURE_2D,0,0,0,g->w,g->h,GG_GL_RGBA,GG_GL_UNSIGNED_BYTE,under);}
}
/* The panes of the page, in the order the page drew them: the roots first in the buffer, then the buttons. */
static void gg_panes(Gg*g,const GgPane*panes,int count){
    if(g->readable){
        g->readable_count=count;
        gg_glBindBuffer(GG_GL_ARRAY_BUFFER,g->vbo);
        gg_glBufferData(GG_GL_ARRAY_BUFFER,(intptr_t)((size_t)count*sizeof(*panes)),panes,GG_GL_DYNAMIC_DRAW);
        return;
    }
    static GgPane sorted[GG_PANES];int n=0;g->roots=g->buttons=0;
    for(int i=0;i<count&&n<GG_PANES;i++)if(panes[i].kind<.5f){sorted[n++]=panes[i];g->roots++;}
    for(int i=0;i<count&&n<GG_PANES;i++)if(panes[i].kind>=.5f){g->inlaid[g->buttons]=panes[i].kind>1.5f;sorted[n++]=panes[i];g->buttons++;}
    /* Finish the rim and interior of an underlying sheet before drawing any
       root on top of it. Disjoint roots still use one pair of instanced draws. */
    int first_root=0;
    for(int i=1;i<g->roots;i++){
        const float*b=sorted[i].box;
        for(int j=first_root;j<i;j++){
            const float*a=sorted[j].box;
            if(a[0]<b[2]&&b[0]<a[2]&&a[1]<b[3]&&b[1]<a[3]){
                g->root_batch_end[first_root]=i;first_root=i;break;
            }
        }
    }
    if(g->roots)g->root_batch_end[first_root]=g->roots;
    gg_geometry_panes(g,sorted,n);
    if(g->buttons&&!g->lower_attempted)gg_lower_setup(g);
    g->geometry_all=g->roots&&g->geometry_enabled&&g->prog_inlay;
    for(int i=0;i<n;i++)if(sorted[i].spare[2]<=0.f){g->geometry_all=false;break;}
    if(g->geometry_all&&!g->root_cache_attempted){
        g->root_cache_attempted=true;
        g->variant=GG_ROOT_V|GG_GEOMETRY_ONLY;
        g->prog_root_cached=gg_program(g,GG_VS,GG_GLASS_FS);
        g->variant=GG_PLAIN;
        if(g->prog_root_cached)gg_configure_material(g,5,g->prog_root_cached);
    }
    g->geometry_all=g->geometry_all&&g->prog_root_cached!=0;
    gg_glBindBuffer(GG_GL_ARRAY_BUFFER,g->vbo);gg_glBufferData(GG_GL_ARRAY_BUFFER,(intptr_t)((size_t)n*sizeof(GgPane)),sorted,GG_GL_DYNAMIC_DRAW);
}
static void gg_pane_offset(int first){
    for(GgGLuint k=0;k<GG_ATTRS;k++)gg_glVertexAttribPointer(k,4,GG_GL_FLOAT,0,(GgGLsizei)sizeof(GgPane),(const void*)(uintptr_t)((size_t)first*sizeof(GgPane)+gg_attr_offset[k]));
}
/* The frame into the back buffer: the page, the roots' glass, the buttons' shadows and glass, lit from the light at
   AZIMUTH (degrees, 0 up the screen, clockwise) and HEIGHT (degrees over the screen), POWER strong. */
static int gg_skip;  /* a measurement's switch: passes left out (1 the page, 2 the roots, 4 the shadows, 8 the buttons) */
/* Update both irradiance grids when the illumination changes. In each
   shape's 64-by-24 band the left half lights the print under the glass.
   The right half covers the surrounding surface, including the shadow. */
static void gg_print_light(Gg *g,float azimuth,float elevation){
    if(!g->print_light || !g->buttons)return;
    gg_glActiveTexture(GG_GL_TEXTURE0+8);
    gg_glBindTexture(GG_GL_TEXTURE_2D,g->print_light);
    if(!g->print_current || azimuth!=g->print_azimuth || elevation!=g->print_elevation){
        float heading=fmodf(azimuth,360.f)/15.f;
        if(heading<0.f)heading+=24.f;
        float level=fminf(18.f,fmaxf(0.f,elevation/5.f));
        int a=(int)heading%24,b=(a+1)%24,lo=(int)level,hi=lo<18?lo+1:lo;
        float u=heading-floorf(heading),v=level-lo;
        float weights[3][GG_PRINT_MODES];
        for(int channel=0;channel<3;channel++){
            int lowerA=(lo*24+a)*3+channel,lowerB=(lo*24+b)*3+channel;
            int upperA=(hi*24+a)*3+channel,upperB=(hi*24+b)*3+channel;
            for(int j=0;j<GG_PRINT_MODES;j++){
                float bottom=(1.f-u)*gg_print_coeff[lowerA][j]+u*gg_print_coeff[lowerB][j];
                float top=(1.f-u)*gg_print_coeff[upperA][j]+u*gg_print_coeff[upperB][j];
                weights[channel][j]=((1.f-v)*bottom+v*top)*gg_print_units[j];
            }
        }
        int bottom=0;
        int last=(int)(sizeof(gg_receiver_levels)/sizeof(gg_receiver_levels[0]))-1;
        while(bottom+1<last && elevation>gg_receiver_levels[bottom+1])bottom++;
        float heightBlend=fmaxf(0.f,fminf(1.f,(elevation-gg_receiver_levels[bottom])/
                                            (gg_receiver_levels[bottom+1]-gg_receiver_levels[bottom])));
        unsigned char rgba[4*24*64][4];
        for(int i=0;i<4*24*32;i++){
            int row=(i/32)*64+i%32;
            int opposite=(i/768)*768+767-i%768;
            int ia=a>=12?opposite:i,ib=b>=12?opposite:i;
            for(int c=0;c<3;c++){
                float code=128.f;
                for(int j=0;j<GG_PRINT_MODES;j++)code+=gg_print_modes[i][j]*weights[c][j];
                rgba[row][c]=(unsigned char)lrintf(fmaxf(0.f,fminf(255.f,code)));
                float beam[2];
                for(int l=0;l<2;l++){
                    const unsigned char (*maps)[3072][3]=gg_receiver_field[bottom+l];
                    float first=gg_receiver_decode[maps[a%12][ia][c]];
                    float next=gg_receiver_decode[maps[b%12][ib][c]];
                    beam[l]=first+(next-first)*u;
                }
                float flux=beam[0]+(beam[1]-beam[0])*heightBlend;
                rgba[row+32][c]=(unsigned char)lrintf(fmaxf(0.f,fminf(255.f,128.f+flux)));
            }
            rgba[row][3]=rgba[row+32][3]=255;
        }
        /* The previous page upload can have a padded source stride. */
        gg_glPixelStorei(GG_GL_UNPACK_ROW_LENGTH,0);
        gg_glTexSubImage2D(GG_GL_TEXTURE_2D,0,0,0,64,24*4,GG_GL_RGBA,GG_GL_UNSIGNED_BYTE,rgba);
        g->print_current=true;
        g->print_azimuth=azimuth;
        g->print_elevation=elevation;
    }
    gg_glActiveTexture(GG_GL_TEXTURE0);
}
static void gg_draw_optics(Gg*g,const GgLook*look,float azimuth,float height,float power,GgGLuint target,int viewport_y,int width,int height_px){
    float az=azimuth*3.14159265f/180.f,el=height*3.14159265f/180.f,lx=sinf(az)*cosf(el),ly=-cosf(az)*cosf(el),lz=sinf(el);
    gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,target);gg_glViewport(0,viewport_y,width,height_px);gg_glDisable(GG_GL_BLEND);
    if(g->readable){
        gg_glActiveTexture(GG_GL_TEXTURE0);gg_glBindTexture(GG_GL_TEXTURE_2D,g->frame);
        gg_glBindVertexArray(g->vao);gg_glBindBuffer(GG_GL_ARRAY_BUFFER,g->vbo);gg_pane_offset(0);
        gg_glUseProgram(g->prog_copy);gg_glDrawArrays(GG_GL_TRIANGLES,0,3);
        gg_glUseProgram(g->prog_readable);
        gg_glUniform3f(g->readable_light,lx,ly,fminf(1.f,power));
        gg_glEnable(GG_GL_BLEND);gg_glBlendFunc(GG_GL_ONE,GG_GL_SRC_ALPHA);
        gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,6,g->readable_count);
        gg_glDisable(GG_GL_BLEND);return;
    }
    gg_print_light(g,azimuth,height);
    gg_glActiveTexture(GG_GL_TEXTURE0+5);gg_glBindTexture(GG_GL_TEXTURE_2D,g->room_panels);
    gg_glActiveTexture(GG_GL_TEXTURE0+4);gg_glBindTexture(GG_GL_TEXTURE_2D,g->shared&&g->under_cur?g->under2:g->under);
    gg_glActiveTexture(GG_GL_TEXTURE0+3);gg_glBindTexture(GG_GL_TEXTURE_2D,g->room);
    gg_glActiveTexture(GG_GL_TEXTURE0+2);gg_glBindTexture(GG_GL_TEXTURE_2D,g->geometry);
    gg_glActiveTexture(GG_GL_TEXTURE0+1);gg_glBindTexture(GG_GL_TEXTURE_2D,g->shared&&g->under_cur?g->under2:g->under);gg_glActiveTexture(GG_GL_TEXTURE0);gg_glBindTexture(GG_GL_TEXTURE_2D,g->frame);
    gg_glBindVertexArray(g->vao);gg_glBindBuffer(GG_GL_ARRAY_BUFFER,g->vbo);
    if(!g->lighting.detail){
    float abbe=90.f-70.f*look->dispersion,nd=1.52f,dn=(nd-1.f)/abbe,Bc=dn/(1.f/(.4861f*.4861f)-1.f/(.6563f*.6563f)),Ac=nd-Bc/(.5876f*.5876f);
    /* what of the light is the same for every pixel of a frame, worked out here and not in the shaders (2026-11-30: an
       arcsine, a sine, a cosine and three square roots a rim's pixel): its direction along the screen, a lift's throw,
       the half vector of the light and the eye and the flat face's share of the two glints */
    float ll=sqrtf(lx*lx+ly*ly),ux=ll>1e-6f?lx/ll:0.f,uy=ll>1e-6f?ly/ll:-1.f,sz=lz<.05f?.05f:(lz>1.f?1.f:lz),elc=asinf(sz),ce=cosf(elc),se=sinf(elc);
    float hx=ux*ce,hy=uy*ce,hz=se+1.f,hl=sqrtf(hx*hx+hy*hy+hz*hz);hx/=hl;hy/=hl;hz/=hl;
    /* The incident direction and bevel used to project the finite source
       are constant across the frame. Snell's vector formula in the plane
       of that ray gives one lateral displacement per unit slab height. */
    float wx=.766f*ux-.643f*uy,wy=.766f*uy+.643f*ux;
    float incidence=.8f*ll*(wx*wx+wy*wy)+.6f*lz,etaSource=1.f/nd;
    float refractNormal=etaSource*incidence-sqrtf(fmaxf(0.f,1.f-etaSource*etaSource*(1.f-incidence*incidence)));
    float beamSlope=(-etaSource*ll+.8f*refractNormal)/fmaxf(.1f,etaSource*lz-.6f*refractNormal);
    float flatRay=1.f/sqrtf(nd*nd-1.f+lz*lz);
    float f0=(nd-1.f)/(nd+1.f);f0*=f0;
    /* The three planar ray slopes and the flat face's Fresnel, room sample
       and attenuation are constant for an entire frame. */
    float indices[3]={Ac+Bc/(.610f*.610f),Ac+Bc/(.550f*.550f),Ac+Bc/(.465f*.465f)};
    float inv_index[3],slope[3],sin2=g->eye_delta[0]*g->eye_delta[0]+g->eye_delta[1]*g->eye_delta[1];
    for(int c=0;c<3;c++){inv_index[c]=1.f/indices[c];slope[c]=1.f/sqrtf(indices[c]*indices[c]-sin2);}
    float ez=1.f+g->eye_delta[2],flatSky=.5f+.5f*(ez*lz-g->eye_delta[0]*lx-g->eye_delta[1]*ly);
    /* Express the source in the frame of the eye reflected by a flat pane.
       The minimum rotation taking the mirror axis to +Z preserves azimuth
       at a neutral view. Fade the directional image on that axis, where its
       azimuth is undefined. The same transform applies to every pane. */
    float mx=-g->eye_delta[0],my=-g->eye_delta[1];
    float tilt=lz+(lx*mx+ly*my)/(1.f+ez);
    float rx=lx-mx*tilt,ry=ly-my*tilt,rr=sqrtf(rx*rx+ry*ry);
    float rz=fminf(1.f,fmaxf(-1.f,lz*ez+lx*mx+ly*my));
    float room_slope=rr/fmaxf(.25f,rz);
    float room_weight=fminf(1.f,fmaxf(0.f,(room_slope-.012f)/(.34f-.012f)));
    room_weight*=room_weight*(3.f-2.f*room_weight);
    float room_x=rr>1.e-6f?rx/rr:ux,room_y=rr>1.e-6f?ry/rr:uy;
    float m=-g->eye_delta[2],m2=m*m,faceF=f0+(1.f-f0)*m2*m2*m;
    float f2=hz*hz,f4=f2*f2,f8=f4*f4,f16=f8*f8,f32=f16*f16,f64=f32*f32,f128=f64*f64;
    /* The photographed room is calibrated at an assumed lamp elevation of
       45 degrees. Rotate its frame with both live light angles. */
    const float roomC=-.38805f,roomS=.92164f;
    float elevC=.70710678f*(ll+lz),elevS=.70710678f*(lz-ll);
    float roomGain=g->room_panels?gg_panel_smooth(.012f,.34f,ce/fmaxf(se,.25f))*fminf(1.f,fmaxf(0.f,power)):0.f;
    /* The three axes of the photographed diffuser in the light frame.
       Rotate them once for the frame. The first is its plane normal. */
    const float panel_local[3][3]={{0.71516291f, 0.61418697f, 0.33364111f}, {-0.27185938f, 0.68418088f, -0.67674884f}, {-0.64392119f, 0.39328220f, 0.65627328f}};
    float panel_world[3][3];
    for(int axis=0;axis<3;axis++){
        const float *v=panel_local[axis];
        float radial=elevC*v[0]-elevS*v[2];
        panel_world[axis][0]=radial*ux-v[1]*uy;
        panel_world[axis][1]=radial*uy+v[1]*ux;
        panel_world[axis][2]=elevS*v[0]+elevC*v[2];
    }
    GgGLuint ps[8]={g->prog_shadow,g->prog_glass,g->prog_root,g->prog_in,g->prog_inlay,g->prog_root_cached,g->prog_lower,g->prog_inlay_flat};
    for(int k=0;k<8;k++){if(!ps[k])continue;gg_glUseProgram(ps[k]);gg_glUniform3f(g->u[k].L,lx,ly,lz);gg_glUniform1f(g->u[k].power,power);gg_glUniform1f(g->u[k].mode,k==0?1.f:(k==3?3.f:2.f));
        gg_glUniform4f(g->u[k].roomView,room_x,room_y,rz,room_weight);gg_glUniform4f(g->u[k].lite,ux,uy,ce/(se>.25f?se:.25f),acosf(hz));gg_glUniform3f(g->u[k].hh,hx,hy,hz);gg_glUniform3f(g->u[k].sun,lx,ly,lz);gg_glUniform3f(g->u[k].eyeDelta,g->eye_delta[0],g->eye_delta[1],g->eye_delta[2]);gg_glUniform2f(g->u[k].entrySlope,lx*flatRay,ly*flatRay);
        gg_glUniform1f(g->u[k].printPower,g->print_light?fmaxf(0.f,fminf(1.f,power))*GG_PRINT_STEP:0.f);
        gg_glUniform2f(g->u[k].viewShift,g->view_shift[0],g->view_shift[1]);gg_glUniform4f(g->u[k].crownBeam,wx*beamSlope,wy*beamSlope,wx,wy);gg_glUniform2f(g->u[k].nf,f128*f32,f16*f8);
        gg_glUniform3f(g->u[k].env0,look->env_dark[0],look->env_dark[1],look->env_dark[2]);gg_glUniform3f(g->u[k].env1,look->env_light[0],look->env_light[1],look->env_light[2]);
        gg_glUniform4f(g->u[k].mat0,f0,look->glint,look->sheen,look->caustic);gg_glUniform4f(g->u[k].mat1,look->rim,look->edge_dark,look->band,look->shade);
        gg_glUniform4f(g->u[k].matb,look->band_at,look->band_soft,look->inner,look->band_near);gg_glUniform4f(g->u[k].matc,look->wall,look->gloss,look->gloss_at,look->gloss_curve);gg_glUniform4f(g->u[k].matd,look->fres,look->caustic_at,look->caustic_wide,look->edge_far);gg_glUniform4f(g->u[k].mate,look->edge_lit,look->hot_warm,look->edge_wide,0.f);gg_glUniform4f(g->u[k].matf,look->spill,look->spill_at,look->spill_wide,0.f);gg_glUniform4f(g->u[k].matg,look->inner_at,look->inner_wide,0.f,0.f);
        gg_glUniform3f(g->u[k].eta,inv_index[0],inv_index[1],inv_index[2]);
        if(g->u[k].crownNormal>=0){
            gg_glUniform3f(g->u[k].crownNormal,panel_world[0][0],panel_world[0][1],panel_world[0][2]);
            gg_glUniform3f(g->u[k].crownAxisU,panel_world[1][0],panel_world[1][1],panel_world[1][2]);
            gg_glUniform3f(g->u[k].crownAxisV,panel_world[2][0],panel_world[2][1],panel_world[2][2]);
        }
        if(g->u[k].roomUp>=0){
            gg_glUniform3f(g->u[k].roomFront,roomC*elevC*ux-roomS*uy,roomC*elevC*uy+roomS*ux,roomC*elevS);
            gg_glUniform3f(g->u[k].roomTangent,-roomS*elevC*ux-roomC*uy,-roomS*elevC*uy+roomC*ux,-roomS*elevS);
            gg_glUniform4f(g->u[k].roomUp,-elevS*ux,-elevS*uy,elevC,roomGain);
        }
        gg_glUniform3f(g->u[k].flatView,flatSky,faceF,indices[1]*slope[1]);
        gg_glUniform3f(g->u[k].flatSlope,slope[0],slope[1],slope[2]);}
    if(g->buttons && !(gg_skip&4)){
        gg_glUseProgram(g->prog_shadow);gg_glUniform1f(g->transfer_on,g->transfer?1.f:0.f);
    }
    if(g->buttons && !(gg_skip&4) && g->prog_lower){
        gg_glUseProgram(g->prog_lower);
        float heading=fmodf(azimuth,360.f)/15.f;if(heading<0.f)heading+=24.f;
        float elevation=fmaxf(0.f,fminf(9.f,height/10.f));
        int a=(int)heading%24,b=(a+1)%24,e=(int)elevation,h=e<9?e+1:e;
        float u=heading-floorf(heading),v=elevation-(float)e;
        for(int c=0;c<3;c++)for(int i=0;i<4;i++){
            float coeff[4];
            for(int j=0;j<4;j++){
                int k=4*i+j;float t0=gg_transfer_lights[e][a][c][k],t1=gg_transfer_lights[h][a][c][k];
                t0+=u*(gg_transfer_lights[e][b][c][k]-t0);t1+=u*(gg_transfer_lights[h][b][c][k]-t1);
                coeff[j]=t0+v*(t1-t0);
            }
            gg_glUniform4f(g->transfer_weights[c][i],coeff[0],coeff[1],coeff[2],coeff[3]);
        }
        gg_glActiveTexture(GG_GL_TEXTURE0+7);gg_glBindTexture(GG_GL_TEXTURE_2D,g->transfer);gg_glActiveTexture(GG_GL_TEXTURE0);
    }
    if(g->prog_lower && g->buttons && !(gg_skip&4)){
        gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->lower_fbo);gg_glViewport(0,0,16*64,12*40);
        gg_pane_offset(g->roots);gg_glUseProgram(g->prog_lower);
        gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,12,g->buttons);gg_pane_offset(0);
        gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,target);gg_glViewport(0,viewport_y,width,height_px);
        gg_glActiveTexture(GG_GL_TEXTURE0+6);gg_glBindTexture(GG_GL_TEXTURE_2D,g->lower_light);gg_glActiveTexture(GG_GL_TEXTURE0);
    }
    }
    /* the page, then the roots' glass over it: a root's shader throws no fragment away (outside its rounded corners it
       writes the page again), so the GPU may drop the copy's fragments it covers (a depth buffer to keep the copy from
       under the roots cost more than it saved on the Mali-G57: 16.6 ms a frame for 12.8) */
    if(!(gg_skip&1)){gg_glUseProgram(g->prog_copy);gg_glDrawArrays(GG_GL_TRIANGLES,0,3);}
    if(g->roots&&!(gg_skip&2)){
        for(int first=0;first<g->roots;first=g->root_batch_end[first]){
            int count=g->root_batch_end[first]-first;
            if(first)gg_pane_offset(first);
            gg_glUseProgram(g->geometry_all?g->prog_root_cached:g->prog_root);gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,48,count);
            gg_glUseProgram(g->prog_in);gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,18,count);
        }
        gg_pane_offset(0);
    }
    if(g->buttons){
        /* the buttons' data begin after the roots': the attributes' offsets moved to them */
        gg_pane_offset(g->roots);
        gg_glUseProgram(g->prog_shadow);gg_glUniform1f(g->u_shadow,look->shadow);gg_glUniform1f(g->lower_active,g->prog_lower?1.f:0.f);
        if(!(gg_skip&4)){gg_glEnable(GG_GL_BLEND);gg_glBlendFunc(GG_GL_ONE,GG_GL_SRC_ALPHA);gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,24,g->buttons);gg_glDisable(GG_GL_BLEND);}
        if(!(gg_skip&8)){
            if(g->prog_inlay){
                for(int first=0;first<g->buttons;){
                    int end=first+1;while(end<g->buttons&&g->inlaid[end]==g->inlaid[first])end++;
                    if(g->inlaid[first]&&g->prog_inlay_flat){
                        /* Pair the complementary draws per pane to retain
                           the original order even when pane boxes overlap.
                           All eight quads are needed: strips include a one
                           pixel flat margin as well as the corner squares. */
                        for(int pane=first;pane<end;pane++){
                            gg_pane_offset(g->roots+pane);
                            gg_glUseProgram(g->prog_inlay);gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,48,1);
                            gg_glUseProgram(g->prog_inlay_flat);gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,48,1);
                        }
                    }else{
                        gg_pane_offset(g->roots+first);
                        gg_glUseProgram(g->inlaid[first]?g->prog_inlay:g->prog_glass);
                        gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,48,end-first);
                    }
                    first=end;
                }
                gg_pane_offset(g->roots);
            }else{
                gg_glUseProgram(g->prog_glass);
                gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,48,g->buttons);
            }
            gg_glUseProgram(g->prog_in);gg_glDrawArraysInstanced(GG_GL_TRIANGLES,0,18,g->buttons);
        }
        gg_pane_offset(0);
    }
}
static bool gg_lighting_setup(Gg*g){
    if(g->lighting.attempted)return g->lighting.program!=0;
    g->lighting.attempted=true;g->lighting.w=(g->w+2)/3;g->lighting.h=(g->h+2)/3;
    for(int i=0;i<3;i++){
        g->lighting.color[i]=gg_texture(i==2?g->w:g->lighting.w,i==2?g->h:g->lighting.h,NULL,i==2?GG_GL_NEAREST:GG_GL_LINEAR);
        gg_glGenFramebuffers(1,&g->lighting.fbo[i]);
        gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->lighting.fbo[i]);
        gg_glFramebufferTexture2D(GG_GL_FRAMEBUFFER,GG_GL_COLOR_ATTACHMENT0,GG_GL_TEXTURE_2D,g->lighting.color[i],0);
        if(gg_glCheckFramebufferStatus(GG_GL_FRAMEBUFFER)!=GG_GL_FRAMEBUFFER_COMPLETE)return false;
    }
    GgGLuint program=gg_program(g,GG_COPY_VS,GG_PREVIEW_RESOLVE_FS);
    if(!program)return false;
    gg_glUseProgram(program);
    const char*names[]={"frame","room","base","anchor"};
    for(int i=0;i<4;i++)gg_glUniform1i(gg_glGetUniformLocation(program,names[i]),i);
    gg_glUniform1f(gg_glGetUniformLocation(program,"flip"),g->flip);
    g->lighting.native_program=gg_program(g,GG_COPY_VS,
        "precision highp float;in vec2 uv;out vec4 o;uniform highp sampler2D frame,room,base;"
        "void main(){ivec2 p=clamp(ivec2(uv*vec2(textureSize(frame,0))),ivec2(0),textureSize(frame,0)-1);"
        "vec4 f=texelFetch(frame,p,0),r=texelFetch(room,p,0);float ink=r.a>0.?min(1.,f.a/r.a):float(all(equal(r.rgb,f.rgb)));"
        "o=vec4(f.rgb+ink*(texelFetch(base,p,0).rgb-r.rgb),1.);}");
    if(!g->lighting.native_program)return false;
    gg_glUseProgram(g->lighting.native_program);
    for(int i=0;i<3;i++)gg_glUniform1i(gg_glGetUniformLocation(g->lighting.native_program,names[i]),i);
    gg_glUniform1f(gg_glGetUniformLocation(g->lighting.native_program,"flip"),g->flip);
    g->lighting.detail_program=gg_program(g,GG_COPY_VS,GG_DETAIL_MASK_FS);
    if(!g->lighting.detail_program)return false;
    gg_glUseProgram(g->lighting.detail_program);
    gg_glUniform1f(gg_glGetUniformLocation(g->lighting.detail_program,"flip"),g->flip);
    gg_glGenRenderbuffers(1,&g->lighting.detail_depth);
    gg_glBindRenderbuffer(GG_GL_RENDERBUFFER,g->lighting.detail_depth);
    gg_glRenderbufferStorage(GG_GL_RENDERBUFFER,GG_GL_DEPTH_COMPONENT16,g->w,g->h);
    g->lighting.program=program;return true;
}
static void gg_draw_target(Gg*g,const GgLook*look,float azimuth,float height,float power,GgGLuint target,int viewport_y){
    if(!g->lighting.enabled||!g->shared||g->readable||!gg_lighting_setup(g)){
        gg_draw_optics(g,look,azimuth,height,power,target,viewport_y,g->w,g->h);return;
    }
    GgGLuint frame=g->frame;
    if(!g->lighting.moving){
        /* Foreground-only clock/stat updates can reuse this native scene
           only for the identical light and eye. Motion never samples it. */
        const float pose[]={azimuth,height,power,g->eye_delta[0],g->eye_delta[1],g->eye_delta[2]};
        if(!g->lighting.native_valid||memcmp(pose,g->lighting.native_pose,sizeof(pose))){
            g->frame=g->room;
            gg_draw_optics(g,look,azimuth,height,power,g->lighting.fbo[2],0,g->w,g->h);
            g->frame=frame;memcpy(g->lighting.native_pose,pose,sizeof(pose));g->lighting.native_valid=true;
        }
        gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,target);gg_glViewport(0,viewport_y,g->w,g->h);
        gg_glUseProgram(g->lighting.native_program);
        GgGLuint textures[]={frame,g->room,g->lighting.color[2]};
        for(int i=2;i>=0;i--){gg_glActiveTexture(GG_GL_TEXTURE0+i);gg_glBindTexture(GG_GL_TEXTURE_2D,textures[i]);}
        gg_glDrawArrays(GG_GL_TRIANGLES,0,3);return;
    }
    g->frame=g->room;
    gg_draw_optics(g,look,azimuth,height,power,g->lighting.fbo[0],0,g->lighting.w,g->lighting.h);
    g->frame=frame;
    if(!g->lighting.guide_valid){
        gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->lighting.fbo[1]);gg_glActiveTexture(GG_GL_TEXTURE0);
        gg_glBindTexture(GG_GL_TEXTURE_2D,g->room);gg_glUseProgram(g->prog_copy);gg_glDrawArrays(GG_GL_TRIANGLES,0,3);
        g->lighting.guide_valid=true;
    }
    gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,target);gg_glViewport(0,viewport_y,g->w,g->h);
    gg_glFramebufferRenderbuffer(GG_GL_FRAMEBUFFER,GG_GL_DEPTH_ATTACHMENT,GG_GL_RENDERBUFFER,g->lighting.detail_depth);
    if(gg_glCheckFramebufferStatus(GG_GL_FRAMEBUFFER)!=GG_GL_FRAMEBUFFER_COMPLETE){
        gg_glFramebufferRenderbuffer(GG_GL_FRAMEBUFFER,GG_GL_DEPTH_ATTACHMENT,GG_GL_RENDERBUFFER,0);
        gg_draw_optics(g,look,azimuth,height,power,target,viewport_y,g->w,g->h);return;
    }
    if(!g->lighting.detail_valid){
        gg_glEnable(GG_GL_DEPTH_TEST);gg_glDepthFunc(GG_GL_ALWAYS);gg_glDepthMask(1);
        gg_glUseProgram(g->lighting.detail_program);gg_glActiveTexture(GG_GL_TEXTURE0);
        gg_glBindTexture(GG_GL_TEXTURE_2D,g->under_cur?g->under2:g->under);gg_glDrawArrays(GG_GL_TRIANGLES,0,3);
        gg_glDisable(GG_GL_DEPTH_TEST);g->lighting.detail_valid=true;
    }
    gg_glUseProgram(g->lighting.program);
    GgGLuint textures[]={frame,g->room,g->lighting.color[0],g->lighting.color[1]};
    for(int i=3;i>=0;i--){gg_glActiveTexture(GG_GL_TEXTURE0+i);gg_glBindTexture(GG_GL_TEXTURE_2D,textures[i]);}
    gg_glDrawArrays(GG_GL_TRIANGLES,0,3);
    /* Native artwork and its projected margin get the identical material
       passes and compositing order as the still frame. Other pixels have
       depth zero and reject all of these fragments. */
    gg_glEnable(GG_GL_DEPTH_TEST);gg_glDepthFunc(GG_GL_LESS);gg_glDepthMask(0);g->lighting.detail=true;
    gg_draw_optics(g,look,azimuth,height,power,target,viewport_y,g->w,g->h);
    g->lighting.detail=false;gg_glDepthMask(1);gg_glDisable(GG_GL_DEPTH_TEST);
    gg_glFramebufferRenderbuffer(GG_GL_FRAMEBUFFER,GG_GL_DEPTH_ATTACHMENT,GG_GL_RENDERBUFFER,0);
}
static void gg_draw(Gg*g,const GgLook*look,float azimuth,float height,float power){
    gg_draw_target(g,look,azimuth,height,power,g->shared?g->out_fbo[g->out]:g->back_fbo,0);
}
/* The interface's FRAME, UNDER and OUT as the GPU's own with no copy: each slot of the memfd made a dma-buf (udmabuf: the
   very pages the CPU draws into and reads) and imported into EGL, FRAME and UNDER as textures, OUT as what frames are
   drawn into. Their rows are STRIDE pixels long: this GPU imports only rows of a multiple of 64 bytes (2026-11-30:
   «WSI pitch not properly aligned» for 1080 pixels). False (no udmabuf, an EGL that will not take it): uploads and a
   read back. */
static bool gg_share(Gg*g,int memfd,uint64_t first,uint64_t slot){
    int ud=open("/dev/udmabuf",O_RDWR|O_CLOEXEC);if(ud<0){fprintf(stderr,"glass_gpu: no udmabuf (%s): frames are uploaded\n",strerror(errno));return false;}
    const char*why="";
    GgGLuint tex[GG_SLOTS]={0};bool ok=true;
    for(int k=0;k<(int)GG_SLOTS&&ok;k++){   /* FRAME, UNDER 0, OUT 0, OUT 1, UNDER 1 */
        struct udmabuf_create c;memset(&c,0,sizeof(c));c.memfd=(uint32_t)memfd;c.flags=UDMABUF_FLAGS_CLOEXEC;c.offset=first+(uint64_t)k*slot;c.size=slot;
        g->shared_fd[k]=ioctl(ud,UDMABUF_CREATE,&c);
        if(g->shared_fd[k]<0){why=strerror(errno);ok=false;break;}
        /* B G R x in memory: ARGB8888 as DRM names it for the frames (the top byte the front surface's clearness), XRGB8888 for OUT */
        intptr_t at[]={GG_EGL_WIDTH,g->w,GG_EGL_HEIGHT,g->h,GG_EGL_LINUX_DRM_FOURCC_EXT,(intptr_t)(k<2||k==4||k==GG_ROOM_SLOT?0x34325241:0x34325258),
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
    if(!ok){for(int k=0;k<(int)GG_SLOTS;k++){if(g->shared_image[k])gg_eglDestroyImage(g->display,g->shared_image[k]);if(g->shared_fd[k]>=0)close(g->shared_fd[k]);g->shared_image[k]=NULL;g->shared_fd[k]=-1;}
        while(gg_glGetError()){}
        fprintf(stderr,"glass_gpu: the shared frames are not imported (%s, EGL 0x%x): they are uploaded\n",why,(unsigned)gg_eglGetError());
        return false;}
    /* OUT's memory runs top down and GL's rows bottom up: frames are drawn turned over, so memory has them upright */
    g->frame=tex[0];g->under=tex[1];g->out_tex[0]=tex[2];g->out_tex[1]=tex[3];g->under2=tex[4];g->room=tex[GG_ROOM_SLOT];g->flip=-1.f;return true;
}
/* The frame drawn, in OUT (rows of STRIDE pixels 0x..RRGGBB, top down) for the interface to show or keep: shared, it is
   there once the GPU has finished; else it is read back (14 ms on the phone: only where nothing can be shared). */
static void gg_out(Gg*g,uint32_t*out){
    if(g->shared){gg_glFinish();return;}  /* The client begins its CPU read only after the completed-frame reply. */
    uint8_t*raw=malloc((size_t)g->w*(size_t)g->h*4u);if(!raw)return;
    gg_glBindFramebuffer(GG_GL_FRAMEBUFFER,g->back_fbo);gg_glReadPixels(0,0,g->w,g->h,GG_GL_RGBA,GG_GL_UNSIGNED_BYTE,raw);
    for(int y=0;y<g->h;y++){const uint8_t*row=raw+(size_t)(g->h-1-y)*(size_t)g->w*4u;uint32_t*to=out+(size_t)y*(size_t)g->stride;
        for(int x=0;x<g->w;x++)to[x]=(uint32_t)row[x*4]<<16|(uint32_t)row[x*4+1]<<8|(uint32_t)row[x*4+2];}
    free(raw);
}
#endif
