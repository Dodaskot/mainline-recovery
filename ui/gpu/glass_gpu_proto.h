/* What the interface and its GPU helper (glass_gpu --serve) share: the panes, the look, the shared memory's layout and
   the messages (2026-11-30). The interface is a static program and the GPU's libraries (Mesa) are not its libc's, so the
   renderer runs as a process of its own: a driver that hangs or dies takes the helper with it and the interface goes on
   with its CPU glass.

   Shared memory (a memfd the interface makes and the helper maps): a GgShared header, then three frames of W x H
   pixels: FRAME (the page as the CPU drew it, B G R clear), UNDER (what lies under each pane) and OUT (a frame read back,
   for screenshots and tests only). Messages over a SOCK_SEQPACKET pair: one GgMsg from the interface, one GgReply back;
   the interface does not touch FRAME and UNDER between a message that uploads them and its reply. */
#ifndef A22X_GLASS_GPU_PROTO_H
#define A22X_GLASS_GPU_PROTO_H
#include <stdint.h>
/* A pane of glass as the interface hands it over: native pixels. */
enum{GG_ROOT,GG_BUTTON};          /* a root pane (a container, a card, a bar) or a button on one */
#define GG_PANES 96
typedef struct{
    float box[4];                 /* x0 y0 x1 y1 */
    float clip[4];                /* what of it may be drawn (a scrolling page's view) */
    float radius,bevel,thick,kind;/* the corners; the rim's width; its height over the page, of the rim's width; GG_ROOT / GG_BUTTON */
    float tint[4];                /* the glass's colour (what a rim's width of it lets through), and how much of the look's absorption it takes */
    float glow[4];                /* the colour of the light through it (the caustic, the rim), and its lift over the page (the shadow) */
}GgPane;
/* What a theme's glass is like: the shader's material, the same for every pane. */
typedef struct{
    float env_dark[3],env_light[3];   /* the room mirrored: away from the light and toward it */
    float fresnel0;                   /* reflectance looking straight at the glass */
    float glint,sheen;                /* the light mirrored: its sharp glint and its broad one */
    float caustic,rim;                /* the light gathered on the far rim; the thin line of light on the edge */
    float shadow;                     /* how dark a button's contact shadow is */
    float dispersion;                 /* 0..1: how far apart the colours are bent (the Abbe number from 90 down to 20) */
    float edge_dark;                  /* a darker line round a button, for a light ground */
    float body;                       /* how much of the glass's colour its flat takes, apart from the absorption */
}GgLook;
static const GgLook gg_look_default={{.10f,.11f,.14f},{1.f,1.f,1.f},.04f,6.f,.35f,.55f,.5f,.55f,.6f,0.f,0.f};

#define GG_MAGIC 0x47473031u       /* "GG01" */
typedef struct{
    uint32_t magic,w,h,pane_count;
    GgLook look;
    GgPane panes[GG_PANES];
}GgShared;
_Static_assert(sizeof(GgPane)==80,"a pane is five vec4");
#define GG_SHARED_HEAD 16384u      /* the header's room; the frames follow, each W * H * 4 bytes */
_Static_assert(sizeof(GgShared)<=16384u,"the header fits its room");
static inline uint64_t gg_shared_size(uint32_t w,uint32_t h){return (uint64_t)GG_SHARED_HEAD+3u*(uint64_t)w*h*4u;}
enum{GG_UPLOAD_FRAME=1,GG_UPLOAD_UNDER=2,GG_NEW_PANES=4,GG_PRESENT=8,GG_READ=16,GG_QUIT=32};
typedef struct{uint32_t magic,flags;float azimuth,height,power;uint32_t serial;}GgMsg;
typedef struct{uint32_t magic,serial;int32_t status;       /* 0: done */
    uint32_t upload_us,draw_us,present_us;                 /* what the helper spent: uploading, drawing (to glFinish), showing */
    uint64_t presented_ns;                                 /* CLOCK_MONOTONIC when the frame was on its way to the panel */
    char note[96];}GgReply;
#endif
