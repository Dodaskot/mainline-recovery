/* Glass on the GPU, a qualification prototype (2026-11-29, the owner: «copy the buttons of the pictures 1:1, with the
   physics of ray tracing, optimised; is the maximum effects mode on the GPU? if not, do it: it is needed for a full Linux
   shell of our own»).

   glass_gpu BACKGROUND.ppm PANES.txt OUT.ppm [FRAMES] [AZIMUTH HEIGHT] [FRONT.pam]
   Renders the page BACKGROUND (P6, the CPU's frame without glass) with the panes of PANES.txt laid over it as glass,
   on the GPU through EGL (surfaceless, no window system) and OpenGL ES 3.0, reads the frame back into OUT.ppm and times
   FRAMES frames with the light turning as the phone's tilt turns it. EGL and GLES are opened at run time (dlopen): a
   recovery without Mesa runs this to a clean «no GPU» and the interface keeps its CPU glass.

   FRONT.pam (P7 RGB_ALPHA): what the panes hold (text, icons) as their front surface, laid over the glass unbent.
   PANES.txt: one pane a line, native pixels: x0 y0 x1 y1 radius r g b (its glass's colour, 0..255; 255 255 255 clear).

   The glass, per pixel, one fragment shader (no tables):
   - the pane is a slab with a rounded rim: its height over the page rises from the edge over the bevel as a quarter of a
     superellipse to the flat; its normal is the height's gradient along the outward direction of the rounded box;
   - the eye's ray (straight down) is refracted by Snell's law into the slab for red, green and blue apart (Cauchy's
     n = A + B / lambda^2 from n_d 1.52 and an Abbe number), crosses the slab to its flat back face and reads the page
     there: what lies under the rim is bent and split into colours; under the flat it is not moved;
   - the coloured glass absorbs by Beer-Lambert over the path the ray took (thicker: deeper colour);
   - Fresnel (Schlick) mixes in the reflection: a sky brighter toward the light, and the light itself as a glint
     (Blinn-Phong) on the rim turned to it; the far rim gathers the light that went through (a caustic in the glass's
     colour);
   - outside the pane, its soft shadow cast away from the light, as long as the light is low, and the light the glass
     lets through tinting that shadow.
   One light for all panes: its azimuth (on the screen) and its height. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef void*EGLDisplay;typedef void*EGLConfig;typedef void*EGLContext;typedef void*EGLSurface;typedef int32_t EGLint;typedef unsigned int EGLBoolean;typedef unsigned int EGLenum;
typedef unsigned int GLuint;typedef int GLint;typedef int GLsizei;typedef unsigned int GLenum;typedef float GLfloat;typedef char GLchar;typedef unsigned char GLboolean;typedef unsigned int GLbitfield;
#define EGL_PLATFORM_SURFACELESS_MESA 0x31DD
#define EGL_NONE 0x3038
#define EGL_RENDERABLE_TYPE 0x3040
#define EGL_OPENGL_ES3_BIT 0x0040
#define EGL_SURFACE_TYPE 0x3033
#define EGL_PBUFFER_BIT 0x0001
#define EGL_OPENGL_ES_API 0x30A0
#define EGL_CONTEXT_MAJOR_VERSION 0x3098
#define EGL_VENDOR 0x3053
#define EGL_EXTENSIONS 0x3055
#define GL_TEXTURE_2D 0x0DE1
#define GL_RGBA 0x1908
#define GL_RGBA8 0x8058
#define GL_UNSIGNED_BYTE 0x1401
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_LINEAR 0x2601
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_FRAMEBUFFER 0x8D40
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_TRIANGLES 0x0004
#define GL_RENDERER 0x1F01
#define GL_VERSION 0x1F02
#define GL_TEXTURE0 0x84C0
#define GL_BLEND 0x0BE2
#define GL_ZERO 0
#define GL_SRC_COLOR 0x0300
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_COLOR_BUFFER_BIT 0x00004000
#define GL_NEAREST 0x2600

#define FN(ret,name,args) static ret(*p_##name)args;
#define EGL_FNS \
    FN(EGLDisplay,eglGetPlatformDisplay,(EGLenum,void*,const intptr_t*)) FN(EGLBoolean,eglInitialize,(EGLDisplay,EGLint*,EGLint*)) \
    FN(EGLBoolean,eglBindAPI,(EGLenum)) FN(EGLBoolean,eglChooseConfig,(EGLDisplay,const EGLint*,EGLConfig*,EGLint,EGLint*)) \
    FN(EGLContext,eglCreateContext,(EGLDisplay,EGLConfig,EGLContext,const EGLint*)) FN(EGLBoolean,eglMakeCurrent,(EGLDisplay,EGLSurface,EGLSurface,EGLContext)) \
    FN(const char*,eglQueryString,(EGLDisplay,EGLint)) FN(EGLBoolean,eglTerminate,(EGLDisplay)) FN(EGLint,eglGetError,(void))
#define GL_FNS \
    FN(void,glGenTextures,(GLsizei,GLuint*)) FN(void,glBindTexture,(GLenum,GLuint)) FN(void,glTexImage2D,(GLenum,GLint,GLint,GLsizei,GLsizei,GLint,GLenum,GLenum,const void*)) \
    FN(void,glTexParameteri,(GLenum,GLenum,GLint)) FN(void,glGenFramebuffers,(GLsizei,GLuint*)) FN(void,glBindFramebuffer,(GLenum,GLuint)) \
    FN(void,glFramebufferTexture2D,(GLenum,GLenum,GLenum,GLuint,GLint)) FN(GLenum,glCheckFramebufferStatus,(GLenum)) \
    FN(GLuint,glCreateShader,(GLenum)) FN(void,glShaderSource,(GLuint,GLsizei,const GLchar*const*,const GLint*)) FN(void,glCompileShader,(GLuint)) \
    FN(void,glGetShaderiv,(GLuint,GLenum,GLint*)) FN(void,glGetShaderInfoLog,(GLuint,GLsizei,GLsizei*,GLchar*)) FN(GLuint,glCreateProgram,(void)) \
    FN(void,glAttachShader,(GLuint,GLuint)) FN(void,glLinkProgram,(GLuint)) FN(void,glGetProgramiv,(GLuint,GLenum,GLint*)) \
    FN(void,glGetProgramInfoLog,(GLuint,GLsizei,GLsizei*,GLchar*)) FN(void,glUseProgram,(GLuint)) FN(GLint,glGetUniformLocation,(GLuint,const GLchar*)) \
    FN(void,glUniform1i,(GLint,GLint)) FN(void,glUniform1f,(GLint,GLfloat)) FN(void,glUniform2f,(GLint,GLfloat,GLfloat)) FN(void,glUniform3f,(GLint,GLfloat,GLfloat,GLfloat)) \
    FN(void,glUniform4fv,(GLint,GLsizei,const GLfloat*)) FN(void,glUniform3fv,(GLint,GLsizei,const GLfloat*)) FN(void,glUniform1fv,(GLint,GLsizei,const GLfloat*)) \
    FN(void,glViewport,(GLint,GLint,GLsizei,GLsizei)) FN(void,glDrawArrays,(GLenum,GLint,GLsizei)) FN(void,glFinish,(void)) FN(void,glActiveTexture,(GLenum)) \
    FN(void,glReadPixels,(GLint,GLint,GLsizei,GLsizei,GLenum,GLenum,void*)) FN(const unsigned char*,glGetString,(GLenum)) \
    FN(void,glGenVertexArrays,(GLsizei,GLuint*)) FN(void,glBindVertexArray,(GLuint)) \
    FN(void,glDrawArraysInstanced,(GLenum,GLint,GLsizei,GLsizei)) FN(void,glEnable,(GLenum)) FN(void,glDisable,(GLenum)) FN(void,glBlendFunc,(GLenum,GLenum)) \
    FN(void,glBlitFramebuffer,(GLint,GLint,GLint,GLint,GLint,GLint,GLint,GLint,GLbitfield,GLenum)) FN(void,glReadBuffer,(GLenum))
EGL_FNS GL_FNS
#undef FN

static double now_ms(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (double)t.tv_sec*1e3+(double)t.tv_nsec/1e6;}

static int load(void){
    void*egl=dlopen("libEGL.so.1",RTLD_NOW|RTLD_LOCAL),*gl=dlopen("libGLESv2.so.2",RTLD_NOW|RTLD_LOCAL);
    if(!egl||!gl){fprintf(stderr,"no GPU: %s\n",dlerror());return 0;}
#define FN(ret,name,args) if(!(p_##name=(ret(*)args)dlsym(egl,#name))){fprintf(stderr,"no GPU: %s missing\n",#name);return 0;}
    EGL_FNS
#undef FN
#define FN(ret,name,args) if(!(p_##name=(ret(*)args)dlsym(gl,#name))){fprintf(stderr,"no GPU: %s missing\n",#name);return 0;}
    GL_FNS
#undef FN
    return 1;
}

/* One quad a pane (instanced): its box, or (SPREAD > 0) its box widened toward its shadow. The fragment shader sees its
   pane's index and works on it alone: a frame touches the panes and their shadows, not the whole screen (on the Mali-G57 a
   full-screen pass over all panes cost 53 ms). */
static const char*VS="#version 300 es\n"
    "uniform vec2 res;uniform vec4 box[24];uniform float spread;\n"
    "out vec2 uv;flat out int pane;\n"
    "void main(){vec2 c=vec2(float(gl_VertexID==1||gl_VertexID==2||gl_VertexID==4),float(gl_VertexID>=2&&gl_VertexID!=3));\n"
    "  vec4 b=box[gl_InstanceID]+vec4(-spread,-spread,spread,spread);vec2 p=mix(b.xy,b.zw,c);\n"
    "  pane=gl_InstanceID;uv=p/res;gl_Position=vec4(p.x/res.x*2.-1.,1.-p.y/res.y*2.,0.,1.);}\n";

#define MAXP 24
/* The shadows: each pane's cast away from the light, multiplied into the page (several overlap as light would). */
static const char*SHADOW_FS="#version 300 es\n"
    "precision highp float;\n"
    "in vec2 uv;flat in int pane;out vec4 o;\n"
    "uniform vec2 res;uniform vec4 box[24];uniform float rad[24];uniform vec3 tint[24];uniform vec3 L;\n"
    "float sdb(vec2 p,vec4 b,float r){vec2 c=(b.xy+b.zw)*.5,h=(b.zw-b.xy)*.5-r,q=abs(p-c)-h;return length(max(q,0.))+min(max(q.x,q.y),0.)-r;}\n"
    "void main(){vec2 p=uv*res;vec4 b=box[pane];float self=sdb(p,b,rad[pane]);if(self<0.){o=vec4(1.);return;}\n"
    "  vec2 lxy=normalize(L.xy);float el=asin(clamp(L.z,.05,1.)),h=min(b.w-b.y,b.z-b.x),up=min(h*.13,24.)*cos(el)/max(sin(el),.25),blur=8.+up*.65;\n"
    "  float s=(1.-smoothstep(-blur,blur,sdb(p+lxy*up,b,rad[pane])))*smoothstep(0.,2.,self);\n"
    "  o=vec4(1.-s*.55*mix(vec3(1.),1.-tint[pane]*.6,.6),1.);}\n";
/* The glass of one pane: refraction per colour (Snell, Cauchy), Beer-Lambert, Fresnel, the glint, the caustic, the rim's
   line, and what the pane holds over it, unbent. */
static const char*FS="#version 300 es\n"
    "precision highp float;\n"
    "in vec2 uv;flat in int pane;out vec4 o;\n"
    "uniform sampler2D page,front;uniform vec2 res;\n"
    "uniform vec4 box[24];uniform float rad[24];uniform vec3 tint[24];\n"
    "uniform vec3 L;uniform float power,thick,bevel;uniform vec3 eta;\n"
    "float sdb(vec2 p,vec4 b,float r,out vec2 g){vec2 c=(b.xy+b.zw)*.5,h=(b.zw-b.xy)*.5-r,q=abs(p-c)-h;"
    "  vec2 s=sign(p-c);vec2 m=max(q,0.);float out_=length(m);float in_=min(max(q.x,q.y),0.);"
    "  if(out_>0.)g=s*m/out_;else g=(q.x>q.y)?vec2(s.x,0.):vec2(0.,s.y);return out_+in_-r;}\n"
    "void main(){\n"
    "  vec2 p=uv*res;vec4 b=box[pane];vec2 g;float d=-sdb(p,b,rad[pane],g);\n"
    "  if(d<0.){discard;}\n"
    "  vec2 lxy=normalize(L.xy);float el=asin(clamp(L.z,.05,1.));\n"
    "  float h_=min(b.w-b.y,b.z-b.x),B=min(h_*bevel,40.),T=B*thick;\n"
    "  vec3 col;float path;\n"
    "  if(d>=B){col=texture(page,uv).rgb;path=T;}\n"
    "  else{\n"
    /* the rim: a quarter superellipse (k 2.5) from the edge to the flat */
    "    float q=1.-d/B,qk=q*q*sqrt(q),base=max(1.-qk,1e-4),root=pow(base,.4),hh=T*root;\n"
    "    float slope=min(T/B*q*sqrt(q)*root/base,6.);\n"
    "    vec3 N=normalize(vec3(g*slope,1.)),V=vec3(0.,0.,-1.);\n"
    "    vec3 Rr=refract(V,N,eta.r),Rg=refract(V,N,eta.g),Rb=refract(V,N,eta.b);\n"
    "    vec2 inv=1./res;\n"
    "    col.r=texture(page,uv+Rr.xy*(hh/max(-Rr.z,.05))*inv).r;\n"
    "    float tg=hh/max(-Rg.z,.05);col.g=texture(page,uv+Rg.xy*tg*inv).g;path=tg;\n"
    "    col.b=texture(page,uv+Rb.xy*(hh/max(-Rb.z,.05))*inv).b;\n"
    "    float cosv=N.z,F=.04+.96*pow(1.-cosv,5.);\n"
    "    vec3 Rf=reflect(V,N);float sky=.5+.5*dot(normalize(Rf+vec3(0.,0.,.2)),normalize(vec3(lxy,L.z)));\n"
    "    vec3 env=mix(vec3(.10,.11,.14),vec3(1.),sky*sky);\n"
    "    vec3 Hh=normalize(vec3(lxy*cos(el),sin(el))+vec3(0.,0.,1.));float nh=max(dot(N,Hh),0.);\n"
    "    float n2=nh*nh,n4=n2*n2,n8=n4*n4,n16=n8*n8,n32=n16*n16,n64=n32*n32,n128=n64*n64;\n"
    "    float spec=n128*n32*6.+n16*n8*.35;\n"
    "    vec3 sig=-log(clamp(tint[pane],.02,1.))/max(T,1.);col*=exp(-sig*path*.9);\n"
    "    float far=max(dot(-g,lxy),0.),bd=(d/B-.35)/.22,caus=far*far*exp(-bd*bd)*1.6;\n"
    "    vec3 cc=mix(tint[pane],vec3(1.,.95,.86),clamp(caus-.6,0.,1.));\n"
    "    col=mix(col,env,F)+spec*power+cc*caus*power*.55;\n"
    "    col+=vec3(smoothstep(1.6,0.,d)*(.25+.5*max(dot(g,lxy),0.))*power);\n"
    "    o=vec4(clamp(col,0.,1.),1.);vec4 fr=texture(front,uv);o.rgb=mix(o.rgb,fr.rgb,fr.a);return;}\n"
    "  vec3 sg=-log(clamp(tint[pane],.02,1.))/max(T,1.);col*=exp(-sg*path*.9);\n"
    /* the flat: the same light as the rim's at its inner end (N straight up), so no line shows where they meet */
    "  vec3 Hh=normalize(vec3(lxy*cos(el),sin(el))+vec3(0.,0.,1.));float nh=Hh.z,n2=nh*nh,n4=n2*n2,n8=n4*n4,n16=n8*n8,n32=n16*n16,n64=n32*n32,n128=n64*n64;\n"
    "  float sky=.5+.5*dot(vec3(0.,0.,1.),normalize(vec3(lxy,L.z)));col=mix(col,mix(vec3(.10,.11,.14),vec3(1.),sky*sky),.04)+(n128*n32*6.+n16*n8*.35)*power;\n"
    "  vec4 fr=texture(front,uv);o=vec4(mix(clamp(col,0.,1.),fr.rgb,fr.a),1.);}\n";

static GLuint shader(GLenum type,const char*src){
    GLuint s=p_glCreateShader(type);p_glShaderSource(s,1,&src,NULL);p_glCompileShader(s);GLint ok=0;p_glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if(!ok){char log[4096];p_glGetShaderInfoLog(s,sizeof(log),NULL,log);fprintf(stderr,"shader: %s\n",log);exit(3);}
    return s;
}
static unsigned char*read_pam(const char*path,int w,int h){
    FILE*f=fopen(path,"rb");if(!f)return NULL;int pw,ph,depth,maxv;
    if(fscanf(f,"P7 WIDTH %d HEIGHT %d DEPTH %d MAXVAL %d TUPLTYPE RGB_ALPHA ENDHDR",&pw,&ph,&depth,&maxv)!=4||pw!=w||ph!=h||depth!=4){fclose(f);return NULL;}fgetc(f);
    unsigned char*px=malloc((size_t)w*h*4);if(!px||fread(px,4,(size_t)w*h,f)!=(size_t)w*h){fclose(f);free(px);return NULL;}fclose(f);return px;
}
static unsigned char*read_ppm(const char*path,int*w,int*h){
    FILE*f=fopen(path,"rb");if(!f)return NULL;int maxv;
    if(fscanf(f,"P6 %d %d %d",w,h,&maxv)!=3||maxv!=255){fclose(f);return NULL;}fgetc(f);
    size_t n=(size_t)*w*(size_t)*h;unsigned char*rgb=malloc(n*3),*rgba=malloc(n*4);
    if(!rgb||!rgba||fread(rgb,3,n,f)!=n){fclose(f);free(rgb);free(rgba);return NULL;}fclose(f);
    for(size_t i=0;i<n;i++){rgba[i*4]=rgb[i*3];rgba[i*4+1]=rgb[i*3+1];rgba[i*4+2]=rgb[i*3+2];rgba[i*4+3]=255;}
    free(rgb);return rgba;
}
int main(int argc,char**argv){
    if(argc<4){fprintf(stderr,"glass_gpu BACKGROUND.ppm PANES.txt OUT.ppm [FRAMES] [AZIMUTH HEIGHT]\n");return 2;}
    int frames=argc>4?atoi(argv[4]):60;float az0=argc>5?(float)atof(argv[5]):315.f,el0=argc>6?(float)atof(argv[6]):45.f;
    double t0=now_ms();
    if(!load())return 4;
    EGLDisplay d=p_eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA,NULL,NULL);EGLint maj,min;
    if(!d||!p_eglInitialize(d,&maj,&min)){fprintf(stderr,"no GPU: EGL display (0x%x)\n",p_eglGetError());return 4;}
    p_eglBindAPI(EGL_OPENGL_ES_API);
    EGLint want[]={EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_NONE},count=0;EGLConfig cfg=NULL;
    if(!p_eglChooseConfig(d,want,&cfg,1,&count)||!count){EGLint none[]={EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_NONE};p_eglChooseConfig(d,none,&cfg,1,&count);}
    EGLint ctxa[]={EGL_CONTEXT_MAJOR_VERSION,3,EGL_NONE};EGLContext ctx=p_eglCreateContext(d,count?cfg:NULL,NULL,ctxa);
    if(!ctx||!p_eglMakeCurrent(d,NULL,NULL,ctx)){fprintf(stderr,"no GPU: context (0x%x)\n",p_eglGetError());return 4;}
    double t_ctx=now_ms();
    int w,h;unsigned char*page=read_ppm(argv[1],&w,&h);if(!page){fprintf(stderr,"cannot read %s\n",argv[1]);return 2;}
    float boxes[MAXP*4],rads[MAXP],tints[MAXP*3];int n=0;FILE*pf=fopen(argv[2],"r");
    if(pf){float x0,y0,x1,y1,r,cr,cg,cb;while(n<MAXP&&fscanf(pf,"%f %f %f %f %f %f %f %f",&x0,&y0,&x1,&y1,&r,&cr,&cg,&cb)==8){
        boxes[n*4]=x0;boxes[n*4+1]=y0;boxes[n*4+2]=x1;boxes[n*4+3]=y1;rads[n]=r;tints[n*3]=cr/255.f;tints[n*3+1]=cg/255.f;tints[n*3+2]=cb/255.f;n++;}fclose(pf);}
    GLuint tex,target,fbo,vao;p_glGenTextures(1,&tex);p_glBindTexture(GL_TEXTURE_2D,tex);
    p_glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,page);
    p_glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);p_glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);p_glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    GLuint ftex;unsigned char*fpx=argc>7?read_pam(argv[7],w,h):NULL;if(!fpx){fpx=calloc((size_t)w*h,4);}
    p_glActiveTexture(GL_TEXTURE0+1);p_glGenTextures(1,&ftex);p_glBindTexture(GL_TEXTURE_2D,ftex);p_glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,fpx);
    p_glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);p_glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);free(fpx);
    p_glActiveTexture(GL_TEXTURE0);
    p_glGenTextures(1,&target);p_glBindTexture(GL_TEXTURE_2D,target);p_glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
    p_glGenFramebuffers(1,&fbo);p_glBindFramebuffer(GL_FRAMEBUFFER,fbo);p_glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,target,0);
    if(p_glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){fprintf(stderr,"framebuffer incomplete\n");return 5;}
    GLuint pagefbo;p_glGenFramebuffers(1,&pagefbo);p_glBindFramebuffer(GL_FRAMEBUFFER,pagefbo);p_glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);
    GLuint progs[2];const char*fss[2]={SHADOW_FS,FS};
    for(int k=0;k<2;k++){progs[k]=p_glCreateProgram();p_glAttachShader(progs[k],shader(GL_VERTEX_SHADER,VS));p_glAttachShader(progs[k],shader(GL_FRAGMENT_SHADER,fss[k]));p_glLinkProgram(progs[k]);
        GLint ok=0;p_glGetProgramiv(progs[k],GL_LINK_STATUS,&ok);if(!ok){char log[4096];p_glGetProgramInfoLog(progs[k],sizeof(log),NULL,log);fprintf(stderr,"link: %s\n",log);return 3;}}
    p_glGenVertexArrays(1,&vao);p_glBindVertexArray(vao);
    float eta[3];{float nd=1.52f,abbe=40.f,dn=(nd-1.f)/abbe,B=dn/(1.f/(.4861f*.4861f)-1.f/(.6563f*.6563f)),A=nd-B/(.5876f*.5876f);
     float lam[3]={.610f,.550f,.465f};for(int c=0;c<3;c++)eta[c]=1.f/(A+B/(lam[c]*lam[c]));}
    GLint uL[2];
    for(int k=0;k<2;k++){GLuint pr=progs[k];p_glUseProgram(pr);
        p_glUniform1i(p_glGetUniformLocation(pr,"page"),0);p_glUniform1i(p_glGetUniformLocation(pr,"front"),1);
        p_glUniform2f(p_glGetUniformLocation(pr,"res"),(float)w,(float)h);
        p_glUniform4fv(p_glGetUniformLocation(pr,"box"),n,boxes);p_glUniform1fv(p_glGetUniformLocation(pr,"rad"),n,rads);p_glUniform3fv(p_glGetUniformLocation(pr,"tint"),n,tints);
        p_glUniform3f(p_glGetUniformLocation(pr,"eta"),eta[0],eta[1],eta[2]);p_glUniform1f(p_glGetUniformLocation(pr,"power"),1.f);
        p_glUniform1f(p_glGetUniformLocation(pr,"thick"),.9f);p_glUniform1f(p_glGetUniformLocation(pr,"bevel"),.24f);
        p_glUniform1f(p_glGetUniformLocation(pr,"spread"),k==0?90.f:0.f);uL[k]=p_glGetUniformLocation(pr,"L");}
    p_glActiveTexture(GL_TEXTURE0+1);p_glBindTexture(GL_TEXTURE_2D,ftex);p_glActiveTexture(GL_TEXTURE0);p_glBindTexture(GL_TEXTURE_2D,tex);
    p_glViewport(0,0,w,h);
    double t_setup=now_ms(),worst=0.,sum=0.,parts[3]={0,0,0};
    for(int f=-1;f<frames;f++){
        float t=f<0?0.f:(float)f/30.f,az=(az0+40.f*sinf(t))*3.14159265f/180.f,el=(el0+(f<0?0.f:15.f*sinf(t*2.f)))*3.14159265f/180.f;
        float lx=sinf(az)*cosf(el),ly=-cosf(az)*cosf(el),lz=sinf(el);
        double a=now_ms();
        /* the page as the CPU left it (in the interface: its own frame, imported; here a copy) */
        p_glBindFramebuffer(GL_READ_FRAMEBUFFER,pagefbo);p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER,fbo);
        p_glBlitFramebuffer(0,0,w,h,0,h,w,0,GL_COLOR_BUFFER_BIT,GL_NEAREST);p_glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        p_glFinish();  /* timed apart: in the interface the page is the CPU's own frame, imported, not copied */
        double a1=now_ms();
        p_glUseProgram(progs[0]);p_glUniform3f(uL[0],lx,ly,lz);p_glEnable(GL_BLEND);p_glBlendFunc(GL_ZERO,GL_SRC_COLOR);
        p_glDrawArraysInstanced(GL_TRIANGLES,0,6,n);p_glDisable(GL_BLEND);
        p_glUseProgram(progs[1]);p_glUniform3f(uL[1],lx,ly,lz);p_glDrawArraysInstanced(GL_TRIANGLES,0,6,n);
        p_glFinish();double b=now_ms()-a1;
        if(f>=0){sum+=b;if(b>worst)worst=b;parts[0]+=a1-a;}
        if(f==-1){
            unsigned char*outp=malloc((size_t)w*h*4);double r0=now_ms();p_glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,outp);double rb=now_ms()-r0;
            FILE*of=fopen(argv[3],"wb");fprintf(of,"P6\n%d %d\n255\n",w,h);
            for(int y=h-1;y>=0;y--)for(int x=0;x<w;x++)fwrite(outp+((size_t)y*w+x)*4,1,3,of);  /* GL's rows run bottom-up */
            fclose(of);free(outp);fprintf(stderr,"readback_ms=%.2f\n",rb);
        }
    }
    fprintf(stderr,"page_copy_ms=%.2f (not a cost of the interface: its own frame is imported)\n",frames?parts[0]/frames:0.);
    printf("{\"renderer\":\"%s\",\"version\":\"%s\",\"panes\":%d,\"size\":\"%dx%d\",\"load_ms\":%.1f,\"setup_ms\":%.1f,\"frames\":%d,\"glass_and_shadows_mean_ms\":%.2f,\"max_ms\":%.2f}\n",
           (const char*)p_glGetString(GL_RENDERER),(const char*)p_glGetString(GL_VERSION),n,w,h,t_ctx-t0,t_setup-t_ctx,frames,frames?sum/frames:0.,worst);
    p_eglTerminate(d);free(page);return 0;
}
