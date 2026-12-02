/* What the interface and its GPU helper (glass_gpu --serve) share: the panes, the look, the shared memory's layout and
   the messages (2026-11-30). The interface is a static program and the GPU's libraries (Mesa) are not its libc's, so the
   renderer runs as a process of its own: a driver that hangs or dies takes the helper with it and the interface goes on
   with its CPU glass.

   Shared memory (a memfd the interface makes, sealed against shrinking, and the helper maps): a GgShared header, then
   five frames of W x H pixels, their rows gg_stride(W) pixels long, each in its slot (gg_frame_slot): FRAME (the page
   as the CPU drew it, B G R clear), UNDER (what lies under each pane), two OUTs (the frames the helper draws, for the
   interface to show) and a second UNDER. Messages over a SOCK_SEQPACKET pair: one GgMsg from the interface, one
   GgReply back; the interface does not touch FRAME, the panes and the UNDER a message names between that message and
   its reply. There are two UNDERs so that the interface may draw its next page (into the other one) while the helper
   draws this one (2026-11-30: a scrolled page took the CPU's 13 ms and then the GPU's 14, 33 frames a second).

   GG10 CPU ownership. The successful shared-mode hello carries the five DMA-buffer file descriptors in one
   SCM_RIGHTS message, in slot order. The UI brackets its actual FRAME and inactive UNDER writes with
   DMA_BUF_IOCTL_SYNC START/END WRITE, and finishes them before submitting a frame. After the helper's glFinish
   reply the UI begins an OUT READ interval; it ends that interval after all CPU readers, including the presenter,
   have finished and before the helper may reuse that OUT. The helper never issues CPU-access ioctls on the UI's
   behalf. Upload fallback sends no descriptors and retains ordinary coherent process-memory handover. */
#ifndef A22X_GLASS_GPU_PROTO_H
#define A22X_GLASS_GPU_PROTO_H
#include <stdint.h>
/* A pane of glass as the interface hands it over: native pixels. */
enum{GG_ROOT,GG_BUTTON,GG_INLAID_BUTTON};          /* a root pane (a container, a card, a bar) or a button on one */
#define GG_PANES 96
typedef struct{
    float box[4];                 /* x0 y0 x1 y1 */
    float clip[4];                /* what of it may be drawn (a scrolling page's view) */
    float radius,bevel,thick,kind;/* the corners; the rim's width; its height over the page, of the rim's width; GG_INLAID_BUTTON uses UNDER alpha for printed artwork coverage */
    float tint[4];                /* the glass's colour, and how much of what lies under it that colour absorbs over a rim's width */
    float glow[4];                /* the colour of the light through it (the caustic, the rim), and its lift over the page (the shadow) */
    float body,band,rim,hot;      /* how much of its own colour its flat takes; its share of the wide highlight, of the rim's light, of the caustic */
    float spare[4];             /* helper-private geometry atlas coordinates; zero in the UI protocol */
}GgPane;
/* What a theme's glass is like: the shader's material, the same for every pane. */
typedef struct{
    float env_dark[3],env_light[3];   /* the room mirrored: away from the light and toward it */
    float fresnel0;                   /* legacy profile slot; live reflectance is derived from the same IOR as refraction */
    float glint,sheen;                /* the light mirrored on the rim: its sharp glint and its broad one */
    float caustic,rim;                /* the light gathered on the far rim; the thin line of light on the edge */
    float shadow;                     /* how dark a button's contact shadow is */
    float dispersion;                 /* 0..1: how far apart the colours are bent (the Abbe number from 90 down to 20) */
    float edge_dark;                  /* a darker line round a pane, for a light ground */
    float band,band_at,band_soft;     /* the wide highlight over a pane toward the light: its strength, where it begins (0 the middle, 1 the edge) and how softly */
    float shade;                      /* the pane's far half a little darker (a convex face turned from the light) */
    float inner,wall;                 /* a thick slab's second contour (the line where its top face begins) and its side wall's own light */
    float band_near;                  /* how far from the lit rim the wide highlight reaches, of the pane's smaller side */
    /* the light itself mirrored by a curved face (a window's worth of it): its strength, and between which cosines of
       the angle from the face's normal to the half vector it comes up (the flat face is at cos 22.5 deg = .924) */
    float gloss,gloss_at,gloss_curve;
    float fres;                       /* legacy profile slot; the live renderer keeps physical Fresnel at every angle */
    float caustic_at,caustic_wide;    /* where across the rim the gathered light lies (0 the edge, 1 the flat) and how wide, of the rim */
    float edge_far;                   /* the edge's line on the side away from the light, of the lit side's */
    float edge_lit;                   /* how many pixels wider the edge's line is on the corner that faces the light */
    float hot_warm;                   /* 0..1: how warm (orange) the hottest of the gathered light is */
    /* the light a button's glass lets through onto the page inside its shadow: its strength, how far inside the
       shadow's edge its pool lies and how wide it is (both of the shadow's throw) */
    float spill,spill_at,spill_wide;
    float edge_wide;                  /* the edge's line: how many pixels in from the edge it fades (2.2: one bright pixel's line) */
    float inner_at,inner_wide;        /* the second contour: how many pixels in from the edge it lies (0: where the rim ends) and how wide */
}GgLook;
static const GgLook gg_look_default={{.10f,.11f,.14f},{1.f,1.f,1.f},.04f,6.f,.35f,.55f,.5f,.55f,.6f,0.f,.10f,.25f,.5f,.04f,.3f,.04f,.3f,0.f,.3f,.4f,1.f,.35f,.22f,0.f,0.f,0.f,0.f,.5f,.4f,2.2f,0.f,1.5f};

#define GG_MAGIC 0x47473130u       /* "GG10": the UI owns CPU DMA-buffer access; hello transfers the shared slot descriptors */
typedef struct{
    uint32_t magic,w,h,pane_count;
    GgLook look;
    GgPane panes[GG_PANES];
    /* Optional at the end of the fixed-size header. Old clients leave these
       zero. The serial binds the filtered gravity sample to one submission. */
    uint32_t view_serial;
    float view_slope[2];
}GgShared;
_Static_assert(sizeof(GgPane)==112,"a pane is seven vec4");
#define GG_SHARED_HEAD 65536u      /* the header's room; the frames follow, each in a slot of whole 64 KiB pages */
_Static_assert(sizeof(GgShared)<=65536u,"the header fits its room");
/* A frame's slot: whole pages, so the helper can hand it to the GPU as a dma-buf (udmabuf) and nothing is uploaded. */
/* A row of a shared frame, pixels: the width rounded up to 16 (rows of a multiple of 64 bytes are what the GPU imports). */
static inline uint32_t gg_stride(uint32_t w){return (w+15u)&~15u;}
static inline uint64_t gg_frame_slot(uint32_t w,uint32_t h){return (((uint64_t)gg_stride(w)*h*4u)+65535u)&~(uint64_t)65535u;}
#define GG_ROOM_SLOT 5u            /* full page below typeset glyphs, stable until the full redraw completes */
#define GG_SLOTS 6u                /* FRAME, UNDER 0, OUT 0, OUT 1, UNDER 1 */
static inline uint64_t gg_shared_size(uint32_t w,uint32_t h){return (uint64_t)GG_SHARED_HEAD+GG_SLOTS*gg_frame_slot(w,h);}
/* GG_OUT: the frame drawn is wanted in an OUT (to show through the interface's own presenter, or to keep): OUT 1 with
   GG_OUT_SECOND, else OUT 0. There are two, so the interface may still be copying one to the panel while the next
   frame is drawn into the other. */
/* GG_UNDER_SECOND (with GG_UPLOAD_UNDER): what lies under the panes is in UNDER 1; it stays the one drawn from until
   the next GG_UPLOAD_UNDER. */
enum{GG_UPLOAD_FRAME=1,GG_UPLOAD_UNDER=2,GG_NEW_PANES=4,GG_PRESENT=8,GG_OUT=16,GG_QUIT=32,GG_OUT_SECOND=64,GG_UNDER_SECOND=128,GG_MEASURE=256,GG_READABLE=512,GG_DYNAMIC_LIGHT=1024,GG_INTERACTIVE=2048};
typedef struct{uint32_t magic,flags;float azimuth,height,power;uint32_t serial;}GgMsg;
typedef struct{uint32_t magic,serial;int32_t status;       /* 0: done */
    uint32_t upload_us,draw_us,present_us;                 /* what the helper spent: uploading, drawing (to glFinish), showing */
    uint64_t presented_ns;                                 /* CLOCK_MONOTONIC when the frame was on its way to the panel */
    uint64_t gpu_ns;                                    /* elapsed GPU commands, valid only when gpu_timer_valid */
    uint32_t gpu_timer_valid,helper_cpu_us;                /* EXT_disjoint_timer_query; actual helper thread CPU time */
    uint32_t shared_fd_count;                            /* hello only: GG_SLOTS SCM_RIGHTS, or zero for upload fallback */
    char note[96];}GgReply;
#endif
