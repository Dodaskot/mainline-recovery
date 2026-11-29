/* SPDX-License-Identifier: MIT
 * Windows 7's desktop for a theme with the "aero" look (2026-11-29, the owner: «combine the tiles into one window
 * with Windows 7's look, its frame with the buttons on the right, – □ ×, and the semi-transparent frame of Aero»;
 * «the bottom bar a copy of Windows 7's, with the Windows button»; «a window's closing animation as Windows 7's;
 * the windows kept at the bottom instead of the tabs; moved with a finger; the controls may change, but they must
 * be easy; every other theme as it was»).
 *
 * Each tab is a window. The taskbar keeps the four pinned, as Windows 7 pins its programs, so each is still one tap
 * away; a running one is framed, the one in use lit. A tap on the one in use minimizes it, as on Windows 7. A page
 * is drawn in its window: a frame of glass (the theme's picture blurred and coloured as Windows 7 colours its glass)
 * holding the title, Back and the caption buttons, and below them the page's white client area. A restored window
 * is moved by its glass with a finger; a double tap on the glass maximizes or restores it. One window shows at a
 * time; behind it the desktop, with an icon for each window. The Start button opens a menu of the windows and the
 * pages used most, with Shut down. Closing a window shrinks it a little as it fades, minimizing it falls into its
 * taskbar button, opening one grows it from a little smaller, as Windows 7 does.
 * Nothing here runs for any other look (w7_on).
 */

enum { W7_CLOSED, W7_OPEN, W7_MINIMIZED };
enum { W7_ANIM_NONE, W7_ANIM_OPEN, W7_ANIM_CLOSE, W7_ANIM_MIN };
#define W7_FRAME 8          /* a restored window's glass at its sides and bottom (points) */
#define W7_TOP 70           /* a restored window's top, under the status row */
#define W7_CAPTION_H 30
#define W7_OPEN_MS 200u
#define W7_CLOSE_MS 220u
#define W7_MIN_MS 260u
#define W7_MENU_ITEMS 17
#define W7_ORB_W 100        /* the Start button's part of the taskbar */
#define W7_TASK_W 116       /* a window's button on the taskbar: its icon, no name */

static bool w7_on(void){return fx_aero()&&fx_light();}
static bool w7_desktop_shown(const App*a){return a->w7.on&&a->w7.desktop&&!a->locked;}

/* --- the windows' state ---------------------------------------------------------------------------------------- */
/* Each frame: the look set up or left; the window in use open whatever brought it forward (a link of a page, the old
   tabs' keys, an operation's result). */
static void w7_frame_begin(App*a){
    W7State*w=&a->w7;
    w->framed=false;
    if(!w7_on()){if(w->on){w->on=false;w->desktop=false;w->start=false;w->anim=W7_ANIM_NONE;w->dragging=false;}return;}
    if(!w->on){
        memset(w->state,0,sizeof(w->state));memset(w->max,0,sizeof(w->max));memset(w->dx,0,sizeof(w->dx));memset(w->dy,0,sizeof(w->dy));
        w->on=true;w->desktop=false;w->start=false;w->anim=W7_ANIM_NONE;
    }
    int t=a->shell.tab<0||a->shell.tab>=TAB_COUNT?0:a->shell.tab;
    if(!w->desktop&&w->state[t]!=W7_OPEN)w->state[t]=W7_OPEN;
}
/* The window of tab T, before a finger moved it (points): under the status row, down to the taskbar. */
static Rect w7_window(const App*a,int t){
    int bottom=tab_bar_shown(a)?tab_top(a)-10:(a->nav_mode==NAV_BUTTONS?1512:1566);
    if(a->w7.max[t])return (Rect){0,66,CW,bottom-66};
    return (Rect){6,W7_TOP,CW-12,bottom-W7_TOP};
}
#define W7_SCALE_MIN .5f
#define W7_GRIP 64  /* the size grip's square for a finger, at a restored window's lower right corner (points) */
/* A restored window's size, as its grip left it (1: as it opens); a maximized one is whole. */
static float w7_scale(const App*a){int t=a->shell.tab;float s=a->w7.scale[t];return a->w7.max[t]||s<=0.f||s>1.f?1.f:s;}
static int w7_offset_x(const App*a){int t=a->shell.tab;return a->w7.max[t]?0:a->w7.dx[t];}
static int w7_offset_y(const App*a){int t=a->shell.tab;return a->w7.max[t]?0:a->w7.dy[t];}
/* The theme's own pictures (theme_files.h theme_file_picture), read once for the theme in use: "orb", the Start
   button, its three states one above the other (normal, lit, pressed); "overview", "systems", "files" and "tools",
   the icons of the four windows on the taskbar, the desktop and the Start menu (2026-11-29, the owner: Windows 7's
   own icons in a theme of one's own). Without one, the interface's glyph. */
enum { W7_PIC_ORB, W7_PIC_WINDOW, W7_PIC_TRAY_NETWORK=W7_PIC_WINDOW+TAB_COUNT, W7_PIC_TRAY_BLUETOOTH, W7_PIC_TRAY_VOLUME,
       W7_PIC_TRAY_BATTERY, W7_PIC_TRAY_FLAG, W7_PIC_TRACKBAR_THUMB, W7_PIC_TRACKBAR_TRACK, W7_PIC_PALETTE,
       W7_PIC_CAPTION_MIN, W7_PIC_CAPTION_MAX, W7_PIC_CAPTION_CLOSE, W7_PIC_GLYPH_MIN, W7_PIC_GLYPH_MAX, W7_PIC_GLYPH_RESTORE,
       W7_PIC_GLYPH_CLOSE, W7_PIC_TASKBAR_BUTTON, W7_PIC_SHOW_DESKTOP, W7_PIC_TRAY_ARROW, W7_PIC_ICONS, W7_PIC_ICONS2, W7_PICS };
/* the tray's (2026-11-29): "tray-network" frames side by side, not connected and then one to five bars; "tray-volume"
   muted and then four levels; "tray-battery" two rows, discharging (nine levels) over charging (eleven);
   "tray-bluetooth" and "tray-flag" one each. "trackbar-thumb": a slider's thumb, its five states one above the other
   (normal, hot, pressed, focused, disabled); "trackbar-track": its channel, a nine-slice with one-pixel edges.
   The caption buttons' (2026-11-29, the owner: the maximize button was black inside): "caption-min", "caption-max"
   and "caption-close", each button's glass, its four states one above the other (normal, hot, pressed, inactive), its
   width to its height kept; "glyph-min", "glyph-max", "glyph-restore" and "glyph-close", their signs alike, at one and
   a half times the buttons' scale. "taskbar-button": a window's button on the taskbar, ten states one above the other
   as Windows 7's (running, hot, pressed, in use, in use hot, in use pressed, ...), a nine-slice with three-pixel
   edges; "show-desktop": the button at the tray's end, three states (normal, hot, pressed); "tray-arrow": the arrow
   of the hidden icons, three states. "icons": the interface's icons (w7_icon_ids); "icons-2", more (w7_icon_ids2). */
static const char*const w7_picture_names[W7_PICS]={"orb","overview","systems","files","tools","tray-network","tray-bluetooth",
                                                   "tray-volume","tray-battery","tray-flag","trackbar-thumb","trackbar-track","palette",
                                                   "caption-min","caption-max","caption-close","glyph-min","glyph-max",
                                                   "glyph-restore","glyph-close","taskbar-button","show-desktop","tray-arrow",
                                                   "icons","icons-2"};
static struct{uint8_t*rgba;int w,h;}w7_pics[W7_PICS];static const Theme*w7_pics_theme;static unsigned int w7_pics_generation;
/* The interface's icons in the theme's "icons" (2026-11-29, the owner: «replace all the icons with Windows 7's»):
   square cells an eighth of its width, eight to a row, in this order; a cell left empty, or one past its end, keeps
   the interface's own glyph. THEMES_API.md names them. */
#define W7_ICON_CELLS 64
static const int w7_icon_ids[W7_ICON_CELLS]={
    A_BACKUP,A_RESTORE,A_VERIFY,A_FILES,A_STORAGE,A_POWER,A_SYSTEM,ICON_NAV,
    ICON_TRASH,ICON_KEYBOARD,ICON_ERASE,A_OS,A_SYSTEMS,ICON_LINUX,A_ANDROID,ICON_PHONE,
    ICON_FLASH,ICON_CHEVRON,ICON_BACK,ICON_LANGUAGE,ICON_VIBRATE,ICON_DISPLAY,ICON_CLOCK,ICON_BROWSER,
    ICON_TORCH,ICON_BLUETOOTH,ICON_GEAR,ICON_SUN,ICON_SPEAKER,ICON_MUTE,ICON_PLAY,ICON_PAUSE,
    ICON_PREV,ICON_NEXT,ICON_MUSIC,ICON_VIDEO,ICON_HEADPHONES,ICON_KEYBOARD_BT,ICON_MOUSE,ICON_EARBUDS,
    ICON_SPEAKER_BOX,ICON_SHUFFLE,ICON_REPEAT,ICON_EXPAND,ICON_CLOSE,ICON_QUEUE,ICON_CHECK,ICON_CPU,
    ICON_RAM,ICON_THERMO,ICON_LEAF,ICON_IMAGE,ICON_ROTATE,ICON_ZOOM,ICON_SHIELD,ICON_INFO,
    ICON_ANDROID,ICON_OVERVIEW,ICON_PHONE_BT,ICON_WIFI,ICON_LOCK,ICON_THEME,ICON_USB,ICON_TUNE};
/* "icons-2", made the same way: the icons of a function that had shared another's (2026-11-29, the owner: no icon
   twice), each drawn otherwise as the one it stood in for (recovery_ui.c icon). */
#define W7_ICON_CELLS2 8
static const int w7_icon_ids2[W7_ICON_CELLS2]={ICON_INSTALL_LINUX,ICON_INSTALL_ANDROID,ICON_LINUX_SYSTEM,ICON_DIAGNOSTICS,
    ICON_EFFECTS,ICON_TERM_COLORS,ICON_ANIMATION,ICON_INSTALL};
static uint64_t w7_icon_mask,w7_icon_mask2;  /* the cells the theme's "icons" and "icons-2" fill */
/* The cells of a picture of icons (square, an eighth of its width, eight to a row) that are not all transparent. */
static uint64_t w7_cells_filled(const uint8_t*p,int pw,int ph,int cells){
    uint64_t mask=0;int side=pw/8;
    for(int k=0;p&&side>0&&k<cells&&k<64;k++){
        int cx=(k%8)*side,cy=(k/8)*side;if(cy+side>ph)break;
        for(int y=0;y<side&&!(mask>>k&1u);y++)for(int x=0;x<side;x++)if(p[((size_t)(cy+y)*(size_t)pw+(size_t)(cx+x))*4u+3u]){mask|=1ull<<k;break;}
    }
    return mask;
}
static const uint8_t*w7_theme_picture(int which,int*w,int*h){
    if(w7_pics_theme!=ui_theme||w7_pics_generation!=theme_files_generation){
        for(int k=0;k<W7_PICS;k++){free(w7_pics[k].rgba);w7_pics[k].rgba=NULL;}
        w7_pics_theme=ui_theme;w7_pics_generation=theme_files_generation;
        for(unsigned int n=0;n<theme_file_count;n++)if(&theme_files[n].theme==ui_theme){
            for(int k=0;k<W7_PICS;k++)w7_pics[k].rgba=theme_file_picture(&theme_files[n],w7_picture_names[k],&w7_pics[k].w,&w7_pics[k].h);
            break;
        }
        w7_icon_mask=w7_cells_filled(w7_pics[W7_PIC_ICONS].rgba,w7_pics[W7_PIC_ICONS].w,w7_pics[W7_PIC_ICONS].h,W7_ICON_CELLS);
        w7_icon_mask2=w7_cells_filled(w7_pics[W7_PIC_ICONS2].rgba,w7_pics[W7_PIC_ICONS2].w,w7_pics[W7_PIC_ICONS2].h,W7_ICON_CELLS2);
    }
    if(which<0||which>=W7_PICS||!w7_pics[which].rgba)return NULL;
    *w=w7_pics[which].w;*h=w7_pics[which].h;return w7_pics[which].rgba;
}
static const uint8_t*w7_orb_picture(int*w,int*h){return w7_theme_picture(W7_PIC_ORB,w,h);}
static void w7_blit_part(App*a,const uint8_t*rgba,int pw,int sx0,int sy0,int sw,int sh,int x0,int y0,int w,int h);
/* The caption buttons' widths (points): the theme's pictures keep their proportions, else 46, 46 and 82. */
static void w7_caption_widths(int*mn,int*mx,int*cl){
    int pw=0,ph=0;*mn=46;*mx=46;*cl=82;
    if(w7_theme_picture(W7_PIC_CAPTION_MIN,&pw,&ph)&&ph>=4)*mn=(W7_CAPTION_H*pw*4+ph/2)/ph;
    if(w7_theme_picture(W7_PIC_CAPTION_MAX,&pw,&ph)&&ph>=4)*mx=(W7_CAPTION_H*pw*4+ph/2)/ph;
    if(w7_theme_picture(W7_PIC_CAPTION_CLOSE,&pw,&ph)&&ph>=4)*cl=(W7_CAPTION_H*pw*4+ph/2)/ph;
}
/* Where the caption buttons begin (points), for a title to keep clear of them. */
static int w7_caption_left(const App*a){int mn,mx,cl;w7_caption_widths(&mn,&mx,&cl);Rect r=w7_window(a,a->shell.tab);return r.x+r.w-(a->w7.max[a->shell.tab]?0:W7_FRAME)-mn-mx-cl-8;}

/* --- drawing ------------------------------------------------------------------------------------------------------ */
/* A bar of a sign, [X0, X1) x [Y0, Y1) native, leaving out EX (native; none when its width is 0). */
static void w7_bar(App*a,Bounds b,int x0,int y0,int x1,int y1,Rect ex,uint32_t c,unsigned int alpha){
    if(ex.w<=0||x1<=ex.x||x0>=ex.x+ex.w||y1<=ex.y||y0>=ex.y+ex.h){canvas_rect(a->pixels,b,x0,y0,x1,y1,c,alpha);return;}
    if(y0<ex.y)canvas_rect(a->pixels,b,x0,y0,x1,ex.y,c,alpha);
    if(y1>ex.y+ex.h)canvas_rect(a->pixels,b,x0,ex.y+ex.h,x1,y1,c,alpha);
    int ya=y0>ex.y?y0:ex.y,yb=y1<ex.y+ex.h?y1:ex.y+ex.h;
    if(x0<ex.x)canvas_rect(a->pixels,b,x0,ya,ex.x,yb,c,alpha);
    if(x1>ex.x+ex.w)canvas_rect(a->pixels,b,ex.x+ex.w,ya,x1,yb,c,alpha);
}
/* A window in a sign (maximize, restore): its white frame, thicker at the top, edged in dark inside and out, the
   button's glass showing through it (2026-11-29, the owner: it was black inside); EX: what it keeps out of. */
static void w7_sign_frame(App*a,Bounds b,Rect q,Rect ex){
    int x0=nx(q.x),y0=nx(q.y),x1=nx(q.x+q.w),y1=nx(q.y+q.h),s=nx(2),top=nx(4),o=2;
    const int bars[4][4]={{x0,y0,x1,y0+top},{x0,y0,x0+s,y1},{x1-s,y0,x1,y1},{x0,y1-s,x1,y1}};
    for(int k=0;k<4;k++)w7_bar(a,b,bars[k][0]-o,bars[k][1]-o,bars[k][2]+o,bars[k][3]+o,ex,0x1b2a3cu,200);
    for(int k=0;k<4;k++)w7_bar(a,b,bars[k][0],bars[k][1],bars[k][2],bars[k][3],ex,0xffffffu,255);
}
/* A caption button's glass from the theme (WHICH: four states one above the other) in Q; false without it. */
static bool w7_caption_back(App*a,int which,Rect q,int state){
    int pw=0,ph=0;const uint8_t*p=w7_theme_picture(which,&pw,&ph);if(!p||ph<4)return false;
    int fh=ph/4;w7_blit_part(a,p,pw,0,state*fh,pw,fh,nx(q.x),nx(q.y),nx(q.x+q.w)-nx(q.x),nx(q.y+q.h)-nx(q.y));return true;
}
/* A caption button's sign from the theme in the middle of Q, at one and a half times the scale of the buttons'
   pictures (BH: their frame's height); false without it. */
static bool w7_caption_glyph(App*a,int which,Rect q,int state,int bh){
    int pw=0,ph=0;const uint8_t*p=w7_theme_picture(which,&pw,&ph);if(!p||ph<4||bh<1)return false;
    int fh=ph/4;float s=(float)(nx(q.y+q.h)-nx(q.y))/(float)bh/1.5f;
    int w=(int)((float)pw*s+.5f),h=(int)((float)fh*s+.5f),x0=(nx(q.x)+nx(q.x+q.w))/2-w/2,y0=(nx(q.y)+nx(q.y+q.h))/2-h/2;
    w7_blit_part(a,p,pw,0,state*fh,pw,fh,x0,y0,w,h);return true;
}
/* The caption buttons of Windows 7: minimize and maximize (restore, when maximized) on glass, close in red, the three
   joined, their bottom corners round; the theme's own pictures of them when it brings them. */
static void w7_caption(App*a,Rect r,bool max){
    int mn,mx,cl;w7_caption_widths(&mn,&mx,&cl);
    int right=r.x+r.w-(max?0:W7_FRAME),top=r.y+(max?0:1),h=W7_CAPTION_H;
    Rect close={right-cl,top,cl,h},maxb={close.x-mx,top,mx,h},minb={maxb.x-mn,top,mn,h},group={minb.x,top,minb.w+maxb.w+close.w,h};
    Bounds b=canvas_bounds(a);uint32_t white=0xffffffu,dark=0x1b2a3cu;
    fx_over(a,(Rect){group.x-4,group.y,group.w+8,group.h+6});
    bool dmin=pressed(a,A_W7_MIN),dmax=pressed(a,A_W7_MAX),dclose=pressed(a,A_W7_CLOSE);
    int pw=0,ph=0;
    bool pics=w7_theme_picture(W7_PIC_CAPTION_MIN,&pw,&ph)&&w7_theme_picture(W7_PIC_CAPTION_MAX,&pw,&ph)&&w7_theme_picture(W7_PIC_CAPTION_CLOSE,&pw,&ph)&&ph>=4;
    int bh=pics?ph/4:0;
    if(pics){w7_caption_back(a,W7_PIC_CAPTION_MIN,minb,dmin?2:0);w7_caption_back(a,W7_PIC_CAPTION_MAX,maxb,dmax?2:0);w7_caption_back(a,W7_PIC_CAPTION_CLOSE,close,dclose?2:0);}
    else{
        /* the glass pair */
        for(int k=0;k<2;k++){Rect q=k?maxb:minb;bool down=pressed(a,k?A_W7_MAX:A_W7_MIN);
            canvas_rounded(a->pixels,b,nx(q.x),nx(q.y),nx(q.x+q.w),nx(q.y+q.h),2.f,down?0xd9ecffu:0xe9f2fbu,down?0x6e9cc8u:0x9db9d6u,down?235:200);
            canvas_rounded(a->pixels,b,nx(q.x),nx(q.y),nx(q.x+q.w),nx(q.y)+nx(q.h)*45/100,2.f,white,white,down?70:55);}
        /* close: the red of Windows 7's, glossy, a little glow when pressed */
        {bool down=pressed(a,A_W7_CLOSE);
         if(down)canvas_shadow(a->pixels,b,nx(close.x),nx(close.y),nx(close.x+close.w),nx(close.y+close.h),6.f,0xff5a32u,150u);
         canvas_rounded(a->pixels,b,nx(close.x),nx(close.y),nx(close.x+close.w),nx(close.y+close.h),4.5f,down?0xf3a08bu:0xe8a493u,down?0xd8371cu:0xc13d22u,255);
         canvas_rounded(a->pixels,b,nx(close.x),nx(close.y),nx(close.x+close.w),nx(close.y)+nx(close.h)*45/100,4.5f,0xf4c0b4u,0xe07e68u,150);}
        glass_edge(a,group,3,2,0,0x10202eu,190u,220u);
        canvas_rect(a->pixels,b,nx(maxb.x),nx(top),nx(maxb.x)+2,nx(top+h),0x10202eu,150);
        canvas_rect(a->pixels,b,nx(close.x),nx(top),nx(close.x)+2,nx(top+h),0x10202eu,150);
    }
    /* the signs: white with a dark outline, as Windows 7 draws them */
    int cy=top+h/2;
    if(!w7_caption_glyph(a,W7_PIC_GLYPH_MIN,minb,dmin?2:0,bh)){int cx=minb.x+minb.w/2;Rect bar={cx-8,cy+3,16,5};
     canvas_rect(a->pixels,b,nx(bar.x)-2,nx(bar.y)-2,nx(bar.x+bar.w)+2,nx(bar.y+bar.h)+2,dark,230);canvas_rect(a->pixels,b,nx(bar.x),nx(bar.y),nx(bar.x+bar.w),nx(bar.y+bar.h),white,255);}
    if(!w7_caption_glyph(a,max?W7_PIC_GLYPH_RESTORE:W7_PIC_GLYPH_MAX,maxb,dmax?2:0,bh)){int cx=maxb.x+maxb.w/2;Rect none={0,0,0,0};
     if(!max)w7_sign_frame(a,b,(Rect){cx-9,cy-7,18,14},none);
     else{Rect front={cx-9,cy-4,14,11},back={cx-5,cy-8,14,11};
          w7_sign_frame(a,b,back,(Rect){nx(front.x)-2,nx(front.y)-2,nx(front.x+front.w)-nx(front.x)+4,nx(front.y+front.h)-nx(front.y)+4});
          w7_sign_frame(a,b,front,none);}}
    if(!w7_caption_glyph(a,W7_PIC_GLYPH_CLOSE,close,dclose?2:0,bh)){int cx=close.x+close.w/2;
     vector_line(a,cx-8,cy-7,cx+8,cy+7,6,0x4a1208u);vector_line(a,cx+8,cy-7,cx-8,cy+7,6,0x4a1208u);
     vector_line(a,cx-7,cy-6,cx+7,cy+6,3,white);vector_line(a,cx+7,cy-6,cx-7,cy+6,3,white);}
    register_button(a,minb,A_W7_MIN,true,0);register_button(a,maxb,A_W7_MAX,true,0);register_button(a,close,A_W7_CLOSE,true,0);
}
/* The window of the page being drawn: called by heading() before it draws the title. CLIENT_TOP: where the page's
   white begins (under the subtitle). */
static void w7_window_draw(App*a,int client_top){
    W7State*w=&a->w7;int t=a->shell.tab;bool max=w->max[t];
    Rect r=w7_window(a,t);if(client_top<r.y+60)client_top=r.y+60;
    w->framed=true;w->win.x=r.x;w->win.y=r.y;w->win.w=r.w;w->win.h=r.h;w->client_top=client_top;w->shift_from=a->button_count;
    Bounds b=canvas_bounds(a);int x0=nx(r.x),y0=nx(r.y),x1=nx(r.x+r.w),y1=nx(r.y+r.h);float radius=max?0.f:(float)AERO_CORNER*1.5f;
    fx_over(a,r);
    const uint32_t*frost=fx_frost(a);
    bool clip=a->clip_active;Rect saved=a->clip;a->clip_active=false;
    if(frost)frost_fill(a,r,max?0:AERO_CORNER,frost);
    else canvas_rounded(a->pixels,b,x0,y0,x1,y1,radius,PANEL,PANEL,230);
    a->clip_active=clip;a->clip=saved;
    glass_sheen(a,(Rect){r.x,r.y,r.w,client_top-r.y},max?0:AERO_CORNER,0xffffffu,46u);
    if(!max)aero_rims(a,r,AERO_CORNER,0x000000u,150u,0xffffffu,170u,70u);
    int f=max?0:W7_FRAME;Rect c={r.x+f,client_top,r.w-2*f,r.y+r.h-f-client_top};
    if(c.h>0){
        glass_edge(a,(Rect){c.x-1,c.y-1,c.w+2,c.h+2},1,2,0,0xffffffu,150u,120u);
        canvas_rounded(a->pixels,b,nx(c.x),nx(c.y),nx(c.x+c.w),nx(c.y+c.h),max?0.f:3.f,0xffffffu,0xffffffu,255);
        glass_edge(a,c,1,2,0,0x828790u,255u,255u);
    }
    w7_caption(a,r,max);
}

/* --- the taskbar and its Start button ------------------------------------------------------------------------- */
/* Part (SX, SY, SW, SH) of a picture RGBA (PW wide) into the native rectangle (X0, Y0, W, H), smoothly scaled;
   w7_blit_alpha below 255 fades it (a disabled icon). */
static unsigned int w7_blit_alpha=255u;
static void w7_blit_part(App*a,const uint8_t*rgba,int pw,int sx0,int sy0,int sw,int sh,int x0,int y0,int w,int h){
    Bounds b=canvas_bounds(a);if(w<1||h<1||sw<1||sh<1)return;
    float sx=(float)sw/(float)w,sy=(float)sh/(float)h;
    for(int y=0;y<h;y++){
        int py=y0+y;if(py<b.y0||py>=b.y1)continue;
        float v=((float)y+.5f)*sy-.5f;int iy=(int)floorf(v);float ty=v-(float)iy;
        int r0=iy<0?0:(iy>=sh?sh-1:iy),r1=iy+1<0?0:(iy+1>=sh?sh-1:iy+1);
        const uint8_t*row0=rgba+((size_t)(sy0+r0)*(size_t)pw+(size_t)sx0)*4u,*row1=rgba+((size_t)(sy0+r1)*(size_t)pw+(size_t)sx0)*4u;
        uint32_t*out=a->pixels+(size_t)py*NW;
        for(int x=0;x<w;x++){
            int px=x0+x;if(px<b.x0||px>=b.x1)continue;
            float u=((float)x+.5f)*sx-.5f;int ix=(int)floorf(u);float tx=u-(float)ix;
            int c0=ix<0?0:(ix>=sw?sw-1:ix),c1=ix+1<0?0:(ix+1>=sw?sw-1:ix+1);
            const uint8_t*p00=row0+c0*4,*p01=row0+c1*4,*p10=row1+c0*4,*p11=row1+c1*4;
            float w00=(1.f-tx)*(1.f-ty)*(float)p00[3],w01=tx*(1.f-ty)*(float)p01[3],w10=(1.f-tx)*ty*(float)p10[3],w11=tx*ty*(float)p11[3],al=w00+w01+w10+w11;
            if(al<1.f)continue;
            float r=((float)p00[0]*w00+(float)p01[0]*w01+(float)p10[0]*w10+(float)p11[0]*w11)/al;
            float g=((float)p00[1]*w00+(float)p01[1]*w01+(float)p10[1]*w10+(float)p11[1]*w11)/al;
            float bl=((float)p00[2]*w00+(float)p01[2]*w01+(float)p10[2]*w10+(float)p11[2]*w11)/al;
            uint32_t c=(uint32_t)(r+.5f)<<16|(uint32_t)(g+.5f)<<8|(uint32_t)(bl+.5f);unsigned int alpha=(unsigned int)(al+.5f);
            if(w7_blit_alpha<255u)alpha=alpha*w7_blit_alpha/255u;
            out[px]=alpha>=255u?c:canvas_blend(out[px],c,alpha);
        }
    }
}
/* Part [FY, FY+FH) of a picture RGBA (PW wide), SIZE native pixels square about (CX, CY) in points, smoothly scaled. */
static void w7_picture(App*a,const uint8_t*rgba,int pw,int fy,int fh,int cx,int cy,int size){
    fx_over(a,(Rect){cx-size/3-2,cy-size/3-2,size*2/3+4,size*2/3+4});
    w7_blit_part(a,rgba,pw,0,fy,pw,fh,nx(cx)-size/2,nx(cy)-size/2,size,size);
}
/* Frame (COL, ROW) of a picture of square frames ROWS high, SIZE points square about (CX, CY); false without one. */
static bool w7_frame(App*a,int which,int col,int row,int rows,int cx,int cy,int size){
    int pw=0,ph=0;const uint8_t*p=w7_theme_picture(which,&pw,&ph);
    if(!p||rows<1||ph<rows)return false;
    int side=ph/rows;if(side<1||(col+1)*side>pw||row>=rows)return false;
    fx_over(a,(Rect){cx-size/2-2,cy-size/2-2,size+4,size+4});
    w7_blit_part(a,p,pw,col*side,row*side,side,side,nx(cx)-nx(size)/2,nx(cy)-nx(size)/2,nx(size),nx(size));return true;
}
/* Frame FRAME (FH high, frames one above the other) of a picture as a nine-slice of M-pixel edges into R (points): its
   corners scaled as its height is, its edges and middle stretched. */
static void w7_nine(App*a,const uint8_t*p,int pw,int fh,int frame,Rect r,int m){
    int x0=nx(r.x),y0=nx(r.y),x1=nx(r.x+r.w),y1=nx(r.y+r.h),top=frame*fh;if(fh<=2*m||pw<=2*m||x1<=x0||y1<=y0)return;
    int dm=(int)((float)m*(float)(y1-y0)/(float)fh+.5f);if(dm<1)dm=1;if(2*dm>x1-x0)dm=(x1-x0)/2;if(2*dm>y1-y0)dm=(y1-y0)/2;
    const int sx[4]={0,m,pw-m,pw},sy[4]={top,top+m,top+fh-m,top+fh},dx[4]={x0,x0+dm,x1-dm,x1},dy[4]={y0,y0+dm,y1-dm,y1};
    for(int j=0;j<3;j++)for(int i=0;i<3;i++)w7_blit_part(a,p,pw,sx[i],sy[j],sx[i+1]-sx[i],sy[j+1]-sy[j],dx[i],dy[j],dx[i+1]-dx[i],dy[j+1]-dy[j]);
}
/* Icon ID from the theme's "icons" filling BOX (points), faded when not ENABLED; false when the theme has none for it
   (and in any other look): the interface draws its own. */
/* Icon ID's cell, and in which of the two pictures (SHEET); -1 for one no theme draws. */
static int w7_icon_cell(int id,int*sheet){
    for(int n=0;n<W7_ICON_CELLS;n++)if(w7_icon_ids[n]==id){*sheet=0;return n;}
    for(int n=0;n<W7_ICON_CELLS2;n++)if(w7_icon_ids2[n]==id){*sheet=1;return n;}
    return -1;
}
/* Whether the theme draws icon ID (Windows 7's look). */
static bool w7_icon_known(int id){
    if(!w7_on())return false;
    int pw=0,ph=0,sheet=0,k=w7_icon_cell(id,&sheet);if(k<0)return false;
    (void)w7_theme_picture(sheet?W7_PIC_ICONS2:W7_PIC_ICONS,&pw,&ph);  /* the theme's pictures read, their cells known */
    return ((sheet?w7_icon_mask2:w7_icon_mask)>>k&1u)!=0;
}
static bool w7_icon_box(App*a,int id,Rect box,bool enabled){
    if(!w7_icon_known(id))return false;
    int pw=0,ph=0,sheet=0,k=w7_icon_cell(id,&sheet);const uint8_t*p=w7_theme_picture(sheet?W7_PIC_ICONS2:W7_PIC_ICONS,&pw,&ph);if(!p)return false;
    int side=pw/8;
    fx_over(a,box);
    w7_blit_alpha=enabled?255u:110u;
    w7_blit_part(a,p,pw,(k%8)*side,(k/8)*side,side,side,nx(box.x),nx(box.y),nx(box.x+box.w)-nx(box.x),nx(box.y+box.h)-nx(box.y));
    w7_blit_alpha=255u;return true;
}
static bool w7_icon(App*a,int id,int x,int y,int size,bool enabled){return w7_icon_box(a,id,(Rect){x,y,size,size},enabled);}
/* Window T's icon from the theme, SIZE points square about (CX, CY); false when the theme has none. */
static bool w7_window_picture(App*a,int t,int cx,int cy,int size){
    int pw=0,ph=0;const uint8_t*p=w7_theme_picture(W7_PIC_WINDOW+t,&pw,&ph);
    if(!p||pw<1||ph<1)return false;
    w7_picture(a,p,pw,0,ph,cx,cy,nx(size));return true;
}
/* The taskbar's height for its windows (points): Windows 7's own with no navigation under it, else the tabs'. */
static int w7_bar_h(const App*a){return a->nav_mode==NAV_OFF?W7_BAR_THIN:TAB_HEIGHT;}
/* The Start button's middle: in the middle of the thin bar's glass, else where it was. */
static int w7_orb_cy(const App*a){return a->nav_mode==NAV_OFF?tab_top(a)+(W7_BAR_THIN-6)/2:tab_top(a)+40;}
static void w7_orb(App*a,int cx,int cy,int radius,bool down,bool lit){
    int pw,ph;const uint8_t*orb=w7_orb_picture(&pw,&ph);
    if(orb&&pw>0&&ph>=pw){
        int frames=ph/pw>=3?3:1,fh=ph/frames,frame=down?2:(lit?1:0);if(frame>=frames)frame=0;
        w7_picture(a,orb,pw,frame*fh,fh,cx,cy,nx(2*radius+22));return;
    }
    aero_sphere(a,cx,cy,radius,ICON_OVERVIEW,30,down?0x4aa3ffu:0x2f7fd8u,down?0x0d3d86u:0x072a63u,0x6fc3ffu,down?160u:(lit?120u:70u));
}
/* The edge of Windows 7's bars on their glass (2026-11-29, the owner: «the bars are not Aero's but Vista's», then «more
   transparent, a light blue tint»): no dark veil over the glass, only at its edge toward the screen a dark line,
   then a light one, as Windows 7 and AeroThemePlasma draw their taskbar at the bottom or at the top. */
static const uint32_t*aero_bar_frost(App*a);
static void w7_bar_shade(App*a,Bounds b,int y0,int y1,bool edge_top){
    int line=2;
    if(edge_top){canvas_rect(a->pixels,b,0,y0,NW,y0+line,0x000000u,153);canvas_rect(a->pixels,b,0,y0+line,NW,y0+2*line,0xffffffu,102);}
    else{canvas_rect(a->pixels,b,0,y1-line,NW,y1,0x000000u,153);canvas_rect(a->pixels,b,0,y1-2*line,NW,y1-line,0xffffffu,102);}
}
/* Windows 7's taskbar: its glass the width of the screen down to its edge, the Start button at its left, then the
   four windows pinned: the one in use lit, the ones running framed. */
static void w7_taskbar(App*a){
    W7State*w=&a->w7;
    int top=tab_top(a)-6,bottom=CH;
    Rect bar={0,top,CW,bottom-top};Bounds b=canvas_bounds(a);int y0=nx(top);
    fx_over(a,bar);
    canvas_shadow(a->pixels,b,0,y0,NW,NH,0,0x000000u,70u);
    const uint32_t*frost=aero_bar_frost(a);
    bool clip=a->clip_active;Rect saved=a->clip;a->clip_active=false;
    if(frost)frost_fill(a,bar,0,frost);
    a->clip_active=clip;a->clip=saved;
    w7_bar_shade(a,b,y0,NH,true);
    /* the Start button */
    int bar_h=w7_bar_h(a);
    Rect orb={0,top,W7_ORB_W,bar_h+6};
    w7_orb(a,52,w7_orb_cy(a),30,pressed(a,A_W7_START),w->start);
    register_button(a,orb,A_W7_START,true,0);
    /* the windows: their icons only, side by side after the Start button, as Windows 7's taskbar has them (2026-11-29,
       the owner: 'the panel exactly like that') */
    int cw=W7_TASK_W;
    for(int t=0;t<TAB_COUNT;t++){
        Rect cell={W7_ORB_W+t*cw,tab_top(a),cw,bar_h};int cx=cell.x+cw/2,cy=cell.y+bar_h/2-2;
        bool active=!w->desktop&&a->shell.tab==t&&w->state[t]==W7_OPEN,running=w->state[t]!=W7_CLOSED,down=pressed(a,A_W7_TASK+t);
        Rect task={cell.x+5,cell.y+4,cw-10,cell.h-8};
        int bpw=0,bph=0;const uint8_t*button=w7_theme_picture(W7_PIC_TASKBAR_BUTTON,&bpw,&bph);
        if(button&&bph>=10*8&&(active||running||down))w7_nine(a,button,bpw,bph/10,active?(down?5:3):(down?2:0),task,3);
        else if(active||running||down){
            unsigned int fill=down?96u:(active?70u:28u),gloss=down?60u:(active?42u:18u);
            canvas_rounded(a->pixels,b,nx(task.x),nx(task.y),nx(task.x+task.w),nx(task.y+task.h),(float)AERO_CORNER*1.5f,0xffffffu,0xc8dcf0u,fill);
            canvas_rounded(a->pixels,b,nx(task.x),nx(task.y),nx(task.x+task.w),nx(task.y)+(nx(task.y+task.h)-nx(task.y))*45/100,(float)AERO_CORNER*1.5f,0xffffffu,0xffffffu,gloss);
            glass_edge(a,task,AERO_CORNER,2,0,0x000000u,active?120u:90u,active?140u:100u);
            glass_edge(a,task,AERO_CORNER,2,2,0xffffffu,active?160u:90u,active?90u:40u);
        }
        /* on the thin bar the icon keeps Windows 7's proportion to the bar (measured on its screenshots: 0.42 of it) */
        int side=bar_h==W7_BAR_THIN?48:58;
        if(!w7_window_picture(a,t,cx,cy,side))icon(a,tab_glyph[t],cx-side*24/58,cy-side*24/58,side*48/58,active?0xffffffu:0xd6e4f3u);
        register_button(a,cell,A_W7_TASK+t,true,0);button_glyph(a,A_W7_TASK+t,tab_glyph[t]);
    }
}

/* --- a slider ------------------------------------------------------------------------------------------------- */
/* Windows 7's trackbar (2026-11-29, the owner: 'the sliders as Windows has them'): a thin sunken channel and its
   thumb that points down, the theme's "trackbar-track" and "trackbar-thumb" when it brings them, drawn alike when not;
   larger than Windows' for a finger. False outside the Windows 7 look: the slider is drawn as before. */
#define W7_THUMB_W 30
#define W7_THUMB_H 52
static bool w7_trackbar(App*a,int x0,int x1,int y,int knob,bool enabled,bool down){
    if(!w7_on())return false;
    Bounds b=canvas_bounds(a);int pw=0,ph=0;
    /* the channel */
    {int cx0=nx(x0),cx1=nx(x1),cy0=nx(y-5),cy1=nx(y+5);const uint8_t*p=w7_theme_picture(W7_PIC_TRACKBAR_TRACK,&pw,&ph);
     if(p&&pw>=3&&ph>=3){
         /* nine-slice: one-pixel edges kept, the middle stretched */
         int e=nx(1)>1?nx(1):1;
         w7_blit_part(a,p,pw,0,0,1,1,cx0,cy0,e,e);w7_blit_part(a,p,pw,pw-1,0,1,1,cx1-e,cy0,e,e);
         w7_blit_part(a,p,pw,0,ph-1,1,1,cx0,cy1-e,e,e);w7_blit_part(a,p,pw,pw-1,ph-1,1,1,cx1-e,cy1-e,e,e);
         w7_blit_part(a,p,pw,1,0,pw-2,1,cx0+e,cy0,cx1-cx0-2*e,e);w7_blit_part(a,p,pw,1,ph-1,pw-2,1,cx0+e,cy1-e,cx1-cx0-2*e,e);
         w7_blit_part(a,p,pw,0,1,1,ph-2,cx0,cy0+e,e,cy1-cy0-2*e);w7_blit_part(a,p,pw,pw-1,1,1,ph-2,cx1-e,cy0+e,e,cy1-cy0-2*e);
         w7_blit_part(a,p,pw,1,1,pw-2,ph-2,cx0+e,cy0+e,cx1-cx0-2*e,cy1-cy0-2*e);
     }else{
         canvas_rounded(a->pixels,b,cx0,cy0,cx1,cy1,2.f,0xb6bcc6u,0xb6bcc6u,255);
         canvas_rounded(a->pixels,b,cx0+2,cy0+2,cx1-2,cy1-2,1.f,0xe7eaeeu,0xf6f7f9u,255);
     }}
    /* the thumb: its state normal, pressed or disabled */
    int frame=!enabled?4:(down?2:0);
    const uint8_t*p=w7_theme_picture(W7_PIC_TRACKBAR_THUMB,&pw,&ph);
    int tx=nx(knob)-nx(W7_THUMB_W)/2,ty=nx(y)-nx(W7_THUMB_H)*42/100;
    if(p&&pw>0&&ph>=5){int fh=ph/5;fx_over(a,(Rect){knob-W7_THUMB_W/2-2,y-W7_THUMB_H/2-2,W7_THUMB_W+4,W7_THUMB_H+8});
        w7_blit_part(a,p,pw,0,frame*fh,pw,fh,tx,ty,nx(W7_THUMB_W),nx(W7_THUMB_H));}
    else{
        int w=nx(W7_THUMB_W),h=nx(W7_THUMB_H),body=h*62/100;
        uint32_t top=down?0xb9e2f8u:0xf6f6f6u,bottom=down?0x6cb5e3u:0xdcdcdcu,edge=down?0x2c628bu:0x707070u;
        if(!enabled){top=bottom=0xf4f4f4u;edge=0xb5b5b5u;}
        canvas_rounded(a->pixels,b,tx,ty,tx+w,ty+body,3.f,edge,edge,255);
        canvas_rounded(a->pixels,b,tx+2,ty+2,tx+w-2,ty+body,2.f,top,bottom,255);
        const float tip[6]={(float)tx,(float)(ty+body-1),(float)(tx+w),(float)(ty+body-1),(float)(tx+w/2),(float)(ty+h)};
        canvas_triangle(a->pixels,b,tip,.8f,edge);
        const float in[6]={(float)(tx+3),(float)(ty+body-2),(float)(tx+w-3),(float)(ty+body-2),(float)(tx+w/2),(float)(ty+h-4)};
        canvas_triangle(a->pixels,b,in,.8f,bottom);
    }
    return true;
}

/* --- the notification area, at the top ------------------------------------------------------------------------- */
/* Windows 7's tray at the top of the screen, where the phone's status row was (2026-11-29, the owner: "the data on
   the right, Wi-Fi, the Bluetooth icon, the battery, the time and the date, at the top, instead of what is there";
   no name of the recovery). The taskbar's dark glass across the width; from the right: the clock over the date,
   the battery, the volume, the network, Bluetooth when it is on, the Action Center's flag and the arrow of the
   hidden icons. A tap on it opens Quick Settings. Each icon is the theme's picture when it brings one. */
#define W7_TRAY_H 64
#define W7_CAMERA_HALF 64  /* the camera's notch in the middle of the top: nothing of the tray under it (points) */
#define W7_SHOW_W 28       /* Show desktop, at the tray's right end (points) */
static void w7_tray_text(App*a,int x,int y,const char*s){
    raw_text(true);text(a,x+1,y+1,0,0x000000u,s);text(a,x,y,0,0xffffffu,s);raw_text(false);
}
/* The next icon's right edge, right to left: one that would reach the camera goes on at its left (2026-11-29, the
   owner: «spread the icons over the whole top bar if they do not fit, but leave the place under the camera empty»). */
static int w7_tray_slot(int x,int size){int right=CW/2+W7_CAMERA_HALF,left=CW/2-W7_CAMERA_HALF;return x-size-4<right&&x+4>left?left-4:x;}
static void w7_tray(App*a){
    Rect bar={0,0,CW,W7_TRAY_H};Bounds b=canvas_bounds(a);int y1=nx(W7_TRAY_H);
    bool glow=aero_text_glow;aero_text_glow=false;
    fx_over(a,bar);
    const uint32_t*frost=aero_bar_frost(a);
    bool clip=a->clip_active;Rect saved=a->clip;a->clip_active=false;
    if(frost)frost_fill(a,bar,0,frost);
    w7_bar_shade(a,b,0,y1,false);
    /* Show desktop at the right end, as Windows 7 has it: a tap shows the desktop, another brings the window back */
    Rect show={CW-W7_SHOW_W,0,W7_SHOW_W,W7_TRAY_H};
    {bool down=pressed(a,A_W7_SHOW_DESKTOP);int pw=0,ph=0;const uint8_t*p=w7_theme_picture(W7_PIC_SHOW_DESKTOP,&pw,&ph);
     if(p&&ph>=3)w7_blit_part(a,p,pw,0,(down?2:0)*(ph/3),pw,ph/3,nx(show.x),0,NW-nx(show.x),y1);
     else{int x0=nx(show.x);canvas_rect(a->pixels,b,x0,0,x0+2,y1,0x000000u,120);canvas_rect(a->pixels,b,x0+2,0,x0+4,y1,0xffffffu,down?150u:70u);
          canvas_rect(a->pixels,b,x0+4,0,NW,y1,0xffffffu,down?70u:22u);}
     register_button(a,show,A_W7_SHOW_DESKTOP,true,0);}
    /* the clock: the time over the date, as Windows 7 has them */
    time_t value=a->preview?(time_t)1793990700:time(NULL);struct tm t;recovery_time(a,value,&t);
    char now[16],date[24];snprintf(now,sizeof(now),"%02d:%02d",t.tm_hour,t.tm_min);
    if(ui_language)snprintf(date,sizeof(date),"%02d.%02d.%04d",t.tm_mday,t.tm_mon+1,t.tm_year+1900);
    else snprintf(date,sizeof(date),"%d/%d/%04d",t.tm_mon+1,t.tm_mday,t.tm_year+1900);
    raw_text(true);int tw=text_width(now,0),dw=text_width(date,0);raw_text(false);
    int cw=(tw>dw?tw:dw)+16,cx=show.x-6-cw/2;
    w7_tray_text(a,cx-tw/2,2,now);w7_tray_text(a,cx-dw/2,30,date);
    /* the icons, right to left, the camera's place left empty */
    int x=show.x-6-cw-10,cy=W7_TRAY_H/2,size=30,step=40,left=x;
    if(a->battery[0]){x=w7_tray_slot(x,size);
        int level=a->battery_percent<0?0:(a->battery_percent>100?100:a->battery_percent);
        bool shown=a->battery_charging?w7_frame(a,W7_PIC_TRAY_BATTERY,(level*10+50)/100,1,2,x-size/2,cy,size+6)
                                       :w7_frame(a,W7_PIC_TRAY_BATTERY,(level*8+50)/100,0,2,x-size/2,cy,size+6);
        if(!shown){
            int x0=nx(x-size+2),x1=nx(x-6),yt=nx(cy-9),yb=nx(cy+9),fill=(x1-x0-6)*level/100;
            canvas_rounded(a->pixels,b,x0,yt,x1,yb,3.f,0xffffffu,0xffffffu,230);canvas_rounded(a->pixels,b,x0+3,yt+3,x1-3,yb-3,2.f,0x0b1a2eu,0x0b1a2eu,255);
            if(fill>0)canvas_rect(a->pixels,b,x0+3,yt+3,x0+3+fill,yb-3,a->battery_charging?0x7ee06cu:0xffffffu,255);
            canvas_rect(a->pixels,b,x1,nx(cy-4),x1+nx(3),nx(cy+4),0xffffffu,230);
        }
        left=x;x-=step;
    }
    if(a->sound_available){x=w7_tray_slot(x,size);
        int v=a->sound_volume,frame=v<=0?0:(v<25?1:(v<50?2:(v<75?3:4)));
        if(!w7_frame(a,W7_PIC_TRAY_VOLUME,frame,0,1,x-size/2,cy,size+4))icon(a,v<=0?ICON_MUTE:ICON_SPEAKER,x-size,cy-size/2,size,0xffffffu);
        left=x;x-=step;
    }
    {x=w7_tray_slot(x,size);unsigned int bars=0;for(unsigned int n=0;n<a->wifi_count;n++)if(a->wifi_nets[n].connected)bars=a->wifi_nets[n].bars;
     if(a->wifi_connected&&!bars)bars=3;
     int frame=a->wifi_connected?1+(int)(bars>4?4:bars):0;
     if(!w7_frame(a,W7_PIC_TRAY_NETWORK,frame,0,1,x-size/2,cy,size+4))icon(a,ICON_WIFI,x-size,cy-size/2,size,a->wifi_connected?0xffffffu:0x8a9bb0u);
     left=x;x-=step;}
    {bool powered=a->bt.known&&a->bt.available&&a->bt.powered;
     if(powered){x=w7_tray_slot(x,size);if(!w7_frame(a,W7_PIC_TRAY_BLUETOOTH,0,0,1,x-size/2,cy,size+2))icon(a,ICON_BLUETOOTH,x-size,cy-size/2,size,0xffffffu);left=x;x-=step;}}
    {int at=w7_tray_slot(x,size);if(w7_frame(a,W7_PIC_TRAY_FLAG,0,0,1,at-size/2,cy,size)){x=at;left=x;x-=step;}}
    /* the arrow of the hidden icons */
    x=w7_tray_slot(x,size);left=x;
    {int pw=0,ph=0;const uint8_t*p=w7_theme_picture(W7_PIC_TRAY_ARROW,&pw,&ph);
     if(p&&ph>=3&&pw>0){int fh=ph/3,side=nx(size+6),hh=side*fh/pw;w7_blit_part(a,p,pw,0,0,pw,fh,nx(x-size/2)-side/2,nx(cy)-hh/2,side,hh);}
     else{float ax=(float)nx(x-size/2),ay=(float)nx(cy),s=(float)nx(7);const float up[6]={ax-s,ay+s*.5f,ax+s,ay+s*.5f,ax,ay-s*.6f};canvas_triangle(a->pixels,b,up,.8f,0xffffffu);}}
    int from=left-size-6;
    register_button(a,(Rect){from,0,show.x-from,W7_TRAY_H},A_W7_TRAY,true,0);
    if(!a->device||a->preview){const char*mode=a->preview?"PREVIEW":"FILE TEST";raw_text(true);w7_tray_text(a,16,16,mode);raw_text(false);}
    a->clip_active=clip;a->clip=saved;aero_text_glow=glow;
}

/* --- the desktop ----------------------------------------------------------------------------------------------- */
static void status_row(App*a);
/* No window: the theme's picture, its status row, and an icon for each window at its left, as Windows 7's desktop
   has them, a white name under each with a dark shadow. */
static void w7_desktop_icons(App*a,bool interactive);
static void w7_desktop(App*a){status_row(a);w7_desktop_icons(a,true);}
/* The icons alone, answering a finger (the desktop) or not (behind the windows' switching, 2026-11-29). */
static void w7_desktop_icons(App*a,bool interactive){
    Bounds b=canvas_bounds(a);
    for(int t=0;t<TAB_COUNT;t++){
        Rect cell={14,92+t*176,152,160};int cx=cell.x+cell.w/2;bool down=pressed(a,A_W7_DESK+t);
        if(down)canvas_rounded(a->pixels,b,nx(cell.x),nx(cell.y),nx(cell.x+cell.w),nx(cell.y+cell.h),4.5f,0xcfe4fbu,0x9fc5ecu,120);
        Rect tile={cx-42,cell.y+10,84,84};
        /* the theme's own icon stands on the picture by itself, as Windows 7's do */
        if(!w7_window_picture(a,t,cx,tile.y+tile.h/2,92)){
            canvas_shadow(a->pixels,b,nx(tile.x),nx(tile.y),nx(tile.x+tile.w),nx(tile.y+tile.h),12.f,0x000000u,90u);
            aero_gloss_fill(a,tile,8,450,0xfdfeffu,0xe8f1fbu,0xcfe0f2u,0xdde9f6u,250u);
            aero_rims(a,tile,8,0x5f7e9eu,220u,0xffffffu,220u,120u);
            icon(a,tab_glyph[t],cx-24,tile.y+18,48,ORANGE);
        }
        /* white names with a dark shadow, no glow of the glass (2026-11-29, the owner: 'no white aura') */
        Rect label={cell.x,cell.y+104,cell.w,36};bool glow=aero_text_glow;aero_text_glow=false;
        centered(a,(Rect){label.x+2,label.y+2,label.w,label.h},0,0x000000u,tab_label[t]);
        centered(a,(Rect){label.x+1,label.y+1,label.w,label.h},0,0x000000u,tab_label[t]);
        centered(a,label,0,0xffffffu,tab_label[t]);aero_text_glow=glow;
        if(interactive)register_button(a,cell,A_W7_DESK+t,true,0);
    }
}

/* A window's card when the windows are switched: a small window of glass around its picture, its title on the glass
   (2026-11-29, the owner). */
static void w7_card_frame(App*a,Rect r,const char*title){
    Rect f={r.x-12,r.y-52,r.w+24,r.h+64};Bounds b=canvas_bounds(a);
    canvas_shadow(a->pixels,b,nx(f.x),nx(f.y),nx(f.x+f.w),nx(f.y+f.h),18.f,0x000000u,120u);
    fx_over(a,f);
    const uint32_t*frost=fx_frost(a);
    bool clip=a->clip_active;Rect saved=a->clip;a->clip_active=false;
    if(frost)frost_fill(a,f,AERO_CORNER,frost);
    else canvas_rounded(a->pixels,b,nx(f.x),nx(f.y),nx(f.x+f.w),nx(f.y+f.h),(float)AERO_CORNER*1.5f,PANEL,PANEL,230);
    a->clip_active=clip;a->clip=saved;
    glass_sheen(a,(Rect){f.x,f.y,f.w,52},AERO_CORNER,0xffffffu,46u);
    aero_rims(a,f,AERO_CORNER,0x000000u,150u,0xffffffu,170u,70u);
    glass_edge(a,(Rect){r.x-1,r.y-1,r.w+2,r.h+2},1,2,0,0x828790u,255u,255u);
    bool glow=aero_text_glow;aero_text_glow=false;
    raw_text(true);aero_glow(a,f.x+18,f.y+10,text_width(title,0)+8,34);ellipsis(a,f.x+22,f.y+12,f.w-44,0,0x000000u,title);raw_text(false);
    aero_text_glow=glow;
}

/* --- Window Color ----------------------------------------------------------------------------------------------- */
/* Windows 7's sixteen colours of the glass (2026-11-29, the owner: 'the Aero palettes as Windows has them'), read from
   its own swatches (themecpl.dll's bitmaps, the colour layer of each); Sky's intensity is aero.theme's ColorizationColor
   (0x6B74B8FC), the others' the alpha of their swatch. A theme may bring the swatches' picture "palette" (sixteen
   squares, four by four). */
static const struct{const char*name;uint32_t rgb;unsigned char intensity;}w7_palette[16]={
    {"Sky",0x74b8fcu,0x6b},{"Twilight",0x0046adu,0xa7},{"Sea",0x32cdcdu,0xcc},{"Leaf",0x14a600u,0xa5},
    {"Lime",0x97d937u,0xc2},{"Sun",0xfadc0eu,0x7f},{"Pumpkin",0xff9c00u,0xa7},{"Ruby",0xce0f0fu,0xbe},
    {"Fuchsia",0xff0099u,0x7f},{"Blush",0xfcc7f8u,0xbe},{"Violet",0x6e3ba1u,0xa5},{"Lavender",0x8d5a94u,0x59},
    {"Taupe",0x98844cu,0x7f},{"Chocolate",0x4f1b1bu,0xa7},{"Slate",0x555555u,0x7f},{"Frost",0xdededeu,0xb7}};
#define W7_INTENSITY_MIN 26   /* Windows 7's slider: about 10 % to 85 % */
#define W7_INTENSITY_MAX 217
/* The choice begins as the glass is now: the saved colour, or the theme's own. */
static void w7_color_begin(App*a){
    W7State*w=&a->w7;uint32_t tint=PANEL;unsigned int intensity=ui_theme->surface_alpha<255?ui_theme->surface_alpha:200u;
    w->pal_open=false;aero_glass_color(a,&tint,&intensity);
    w->pal_rgb=tint;w->pal_intensity=(int)intensity;w->pal_pick=-1;
    for(int n=0;n<16;n++)if(w7_palette[n].rgb==tint)w->pal_pick=n;
    w->pal_open=true;w->pal_drag=false;
}
static void w7_color_open(App*a){a->page_scroll=0;screen(a,WINDOW_COLOR);w7_color_begin(a);}
static void w7_color_intensity_at(App*a,Rect r,int x){
    int x0=r.x+24,x1=r.x+r.w-24;if(x1<=x0)return;
    int v=W7_INTENSITY_MIN+(x-x0)*(W7_INTENSITY_MAX-W7_INTENSITY_MIN)/(x1-x0);
    if(v<W7_INTENSITY_MIN)v=W7_INTENSITY_MIN;
    if(v>W7_INTENSITY_MAX)v=W7_INTENSITY_MAX;
    if(v!=a->w7.pal_intensity){a->w7.pal_intensity=v;a->dirty=true;}
}
static void render_w7_color(App*a){
    W7State*w=&a->w7;if(!w->pal_open)w7_color_begin(a);
    heading(a,"Window Color","Change the color of your window borders, Start menu, and taskbar",true);
    int y=254;Bounds b=canvas_bounds(a);int pw=0,ph=0;const uint8_t*swatches=w7_theme_picture(W7_PIC_PALETTE,&pw,&ph);
    for(int n=0;n<16;n++){
        Rect cell={28+(n%4)*166,y+(n/4)*178,160,172};int cx=cell.x+cell.w/2,cy=cell.y+66;bool chosen=w->pal_pick==n,down=pressed(a,A_W7_SWATCH+n);
        if(chosen||down)aero_select(a,(Rect){cell.x+6,cell.y,cell.w-12,cell.h-4},4,down);
        if(swatches&&pw>=4&&ph>=4){int side=pw/4;w7_blit_part(a,swatches,pw,(n%4)*side,(n/4)*side,side,side,nx(cx-54),nx(cy-54),nx(108),nx(108));}
        else{
            canvas_rounded(a->pixels,b,nx(cx-50),nx(cy-50),nx(cx+50),nx(cy+50),9.f,0x7f8a96u,0x7f8a96u,255);
            canvas_rounded(a->pixels,b,nx(cx-48),nx(cy-48),nx(cx+48),nx(cy+48),7.f,w7_palette[n].rgb,w7_palette[n].rgb,255);
            canvas_rounded(a->pixels,b,nx(cx-48),nx(cy-48),nx(cx+48),nx(cy-4),7.f,0xffffffu,0xffffffu,70);
        }
        centered(a,(Rect){cell.x,cell.y+128,cell.w,36},0,TEXT,w7_palette[n].name);
        register_button(a,cell,A_W7_SWATCH+n,true,0);
    }
    y+=4*178+20;
    text(a,40,y,0,TEXT,"Color intensity:");
    int x0=60,x1=660,knob=x0+(w->pal_intensity-W7_INTENSITY_MIN)*(x1-x0)/(W7_INTENSITY_MAX-W7_INTENSITY_MIN);
    if(knob<x0)knob=x0;
    if(knob>x1)knob=x1;
    w7_trackbar(a,x0,x1,y+76,knob,true,w->pal_drag);
    register_button(a,(Rect){x0-24,y+34,x1-x0+48,84},A_W7_INTENSITY,true,0);
    y+=150;
    button(a,(Rect){256,y,260,72},"Save changes",A_W7_COLOR_SAVE,true,true,0);
    button(a,(Rect){528,y,164,72},"Cancel",A_W7_COLOR_CANCEL,true,false,0);
}

/* --- the Start menu ------------------------------------------------------------------------------------------- */
typedef struct{const char*label;int glyph;int window;int action;}W7MenuItem;
/* The left column: the windows and the pages used most; the right: Windows 7's links, to what they are here. */
static const W7MenuItem w7_menu[W7_MENU_ITEMS]={
    {"Overview",ICON_OVERVIEW,TAB_OVERVIEW,0},{"Systems",A_OS,TAB_SYSTEMS,0},{"Files",A_FILES,TAB_FILES,0},{"Tools",ICON_TUNE,TAB_TOOLS,0},
    {"Terminal",ICON_LINUX,TAB_TOOLS,A_TERMINAL},{"Wi-Fi",ICON_WIFI,TAB_TOOLS,A_WIFI},{"Browser",ICON_BROWSER,TAB_TOOLS,A_HOME_CATALOG},
    {"Player",ICON_MUSIC,TAB_OVERVIEW,A_PLAYER},{"Bluetooth",ICON_BLUETOOTH,TAB_TOOLS,A_BLUETOOTH},{"Backup",A_BACKUP,TAB_OVERVIEW,A_BACKUP},
    {"Documents",-1,TAB_FILES,0},{"Computer",-1,TAB_SYSTEMS,0},{"Control Panel",-1,TAB_TOOLS,0},{"Devices and Printers",-1,TAB_TOOLS,A_BLUETOOTH},
    {"Default Programs",-1,TAB_TOOLS,A_THEME},{"Help and Support",-1,TAB_OVERVIEW,A_SYSTEM},{"Shut down",-1,-1,A_POWER},
};
static void w7_start_menu(App*a){
    W7State*w=&a->w7;if(!w->on||!w->start)return;
    /* the menu alone answers, as Windows 7's: a tap beside it closes it */
    a->button_count=0;
    register_button(a,(Rect){0,0,CW,CH},A_W7_START,true,0);
    int bottom=tab_top(a)-6;Rect m={4,bottom-920,620,920};Bounds b=canvas_bounds(a);
    fx_over(a,m);
    canvas_shadow(a->pixels,b,nx(m.x),nx(m.y),nx(m.x+m.w),nx(m.y+m.h),12.f,0x000000u,150u);
    const uint32_t*frost=fx_frost(a);
    if(frost)frost_fill(a,m,AERO_CORNER,frost);
    canvas_rounded(a->pixels,b,nx(m.x),nx(m.y),nx(m.x+m.w),nx(m.y+m.h),12.f,0x13263fu,0x0a1626u,120);
    glass_sheen(a,m,AERO_CORNER,0xffffffu,40u);
    aero_rims(a,m,AERO_CORNER,0x000000u,180u,0xffffffu,150u,60u);
    /* the left column: white, its items, a search box under them */
    Rect left={m.x+12,m.y+12,372,m.h-24};
    canvas_rounded(a->pixels,b,nx(left.x),nx(left.y),nx(left.x+left.w),nx(left.y+left.h),4.5f,0xffffffu,0xffffffu,255);
    glass_edge(a,left,3,2,0,0x5c6f87u,230u,230u);
    int y=left.y+12;
    for(int n=0;n<10;n++){
        Rect row={left.x+8,y,left.w-16,66};int id=A_W7_MENU+n;
        if(pressed(a,id))aero_select(a,row,3,false);
        Rect chip={row.x+8,row.y+9,48,48};
        /* the four windows with the theme's icons of them, the other pages with a glyph on a chip */
        if(!(n<TAB_COUNT&&w7_window_picture(a,w7_menu[n].window,chip.x+chip.w/2,chip.y+chip.h/2,52))){
            aero_gloss_fill(a,chip,6,450,0xfdfeffu,0xeaf3fcu,0xd3e3f4u,0xe0ebf7u,255u);
            aero_rims(a,chip,6,0x8fa6bfu,200u,0xffffffu,200u,100u);
            icon(a,w7_menu[n].glyph,chip.x+9,chip.y+9,30,ORANGE);
        }
        text(a,row.x+70,row.y+17,0,0x000000u,w7_menu[n].label);
        register_button(a,row,id,true,0);
        y+=row.h+4;
        if(n==3){canvas_rect(a->pixels,b,nx(left.x+16),nx(y+2),nx(left.x+left.w-16),nx(y+2)+2,0xd5dfe5u,255);y+=10;}
    }
    Rect search={left.x+14,left.y+left.h-62,left.w-28,46};
    canvas_rounded(a->pixels,b,nx(search.x),nx(search.y),nx(search.x+search.w),nx(search.y+search.h),3.f,0xffffffu,0xffffffu,255);
    glass_edge(a,search,2,2,0,0xa9b9ccu,255u,255u);
    ellipsis(a,search.x+14,search.y+9,search.w-60,0,0x7a7a7au,"Search programs and files");
    vector_circle(a,search.x+search.w-26,search.y+20,8,3,0x4e6a8cu);vector_line(a,search.x+search.w-20,search.y+26,search.x+search.w-13,search.y+33,3,0x4e6a8cu);
    /* the right column: on the glass, white names with a dark glow, Shut down at its foot */
    Rect right={left.x+left.w+12,m.y+16,m.x+m.w-(left.x+left.w+12)-12,m.h-32};
    raw_text(true);ellipsis(a,right.x+6,right.y+10,right.w-12,1,0xffffffu,"Mainline Recovery");raw_text(false);
    y=right.y+70;
    for(int n=10;n<16;n++){
        Rect row={right.x,y,right.w,62};int id=A_W7_MENU+n;
        if(pressed(a,id)){canvas_rounded(a->pixels,b,nx(row.x),nx(row.y),nx(row.x+row.w),nx(row.y+row.h),4.5f,0xffffffu,0xbcd4ecu,110);glass_edge(a,row,3,2,0,0xffffffu,170u,90u);}
        ellipsis(a,row.x+13,row.y+17,row.w-20,0,0x000000u,w7_menu[n].label);
        ellipsis(a,row.x+12,row.y+16,row.w-20,0,0xffffffu,w7_menu[n].label);
        register_button(a,row,id,true,0);
        y+=row.h+6;
    }
    Rect off={right.x+6,m.y+m.h-80,right.w-12,52};bool down=pressed(a,A_W7_MENU+16);
    aero_gloss_fill(a,off,4,500,down?0xa9c4e2u:0x8aa3c0u,down?0x6f8fb4u:0x5e7898u,down?0x3a5a80u:0x33465fu,down?0x4c6d93u:0x40587au,255u);
    aero_rims(a,off,4,0x0d1520u,255u,0xffffffu,110u,40u);
    centered(a,(Rect){off.x+1,off.y+1,off.w,off.h},0,0x000000u,"Shut down");centered(a,off,0,0xffffffu,"Shut down");
    register_button(a,off,A_W7_MENU+16,true,0);
    /* the Start button over it all, lit while the menu is open */
    w7_orb(a,52,w7_orb_cy(a),30,pressed(a,A_W7_START),true);
    register_button(a,(Rect){0,bottom,W7_ORB_W,CH-bottom},A_W7_START,true,0);
}

/* --- what the windows do -------------------------------------------------------------------------------------- */
static uint32_t*w7_buffer(uint32_t**buffer){if(!*buffer)*buffer=malloc((size_t)NW*NH*sizeof(uint32_t));return *buffer;}
/* The window as it was on the panel in the last frame, kept for its closing or minimizing. */
static bool w7_snap(App*a){
    W7State*w=&a->w7;if(!w->framed||!w7_buffer(&w->snap))return false;
    Rect r={w->win.x,w->win.y,w->win.w,w->win.h};int ox=w7_offset_x(a),oy=w7_offset_y(a);
    int x0=nx(r.x+ox),y0=nx(r.y+oy),x1=nx(r.x+r.w+ox),y1=nx(r.y+r.h+oy);
    if(x0<0)x0=0;
    if(y0<0)y0=0;
    if(x1>NW)x1=NW;
    if(y1>NH)y1=NH;
    if(x1<=x0||y1<=y0)return false;
    w->snap_x=x0;w->snap_y=y0;w->snap_w=x1-x0;w->snap_h=y1-y0;
    for(int y=0;y<w->snap_h;y++)memcpy(w->snap+(size_t)y*(size_t)w->snap_w,a->pixels+(size_t)(y0+y)*NW+(size_t)x0,(size_t)w->snap_w*4u);
    return true;
}
static int w7_next_open(const App*a,int except){for(int t=0;t<TAB_COUNT;t++)if(t!=except&&a->w7.state[t]==W7_OPEN)return t;return -1;}
static void w7_anim(App*a,int kind){a->w7.anim=kind;a->w7.anim_at=a->now?a->now:milliseconds();a->dirty=true;}
/* Window T to the front, opened if it was closed, restored if it was minimized. */
static void w7_open(App*a,int t,bool animate){
    W7State*w=&a->w7;if(t<0||t>=TAB_COUNT)return;
    w->state[t]=W7_OPEN;w->desktop=false;w->start=false;
    if(a->shell.tab!=t)tab_go(a,t);
    if(animate)w7_anim(a,W7_ANIM_OPEN);
    a->dirty=true;
}
/* The window in use, closed: it shrinks a little as it fades (Windows 7's), and the next one running comes forward,
   or the desktop when none runs. Its page starts again from its first when it is opened again. */
static void w7_close(App*a){
    W7State*w=&a->w7;int t=a->shell.tab;
    if(w7_snap(a))w7_anim(a,W7_ANIM_CLOSE);
    w->state[t]=W7_CLOSED;w->dx[t]=w->dy[t]=0;w->max[t]=false;w->start=false;
    int n=w7_next_open(a,t);
    if(n>=0)tab_go(a,n);
    else{w->desktop=true;if(t!=TAB_OVERVIEW)tab_go(a,TAB_OVERVIEW);else if(a->screen!=HOME){tab_trail(a,TAB_OVERVIEW,HOME);screen(a,HOME);}}
    a->shell.tab_page[t]=(int)tab_root(t);
    a->dirty=true;
}
/* The window in use, minimized: it falls into its taskbar button; the next one running comes forward, or the
   desktop. Its page is kept. */
static void w7_minimize(App*a){
    W7State*w=&a->w7;int t=a->shell.tab;
    if(w7_snap(a)){int lane=CW-W7_ORB_W-8,cw=lane/TAB_COUNT;w->anim_tx=nx(W7_ORB_W+t*cw+cw/2);w->anim_ty=nx(tab_top(a)+w7_bar_h(a)/2);w7_anim(a,W7_ANIM_MIN);}
    w->state[t]=W7_MINIMIZED;w->start=false;
    int n=w7_next_open(a,t);
    if(n>=0)tab_go(a,n);else w->desktop=true;
    a->dirty=true;
}
static void w7_menu_item(App*a,int n){
    if(n<0||n>=W7_MENU_ITEMS)return;
    const W7MenuItem*it=&w7_menu[n];
    if(it->window>=0)w7_open(a,it->window,true);
    else{a->w7.start=false;a->w7.desktop=false;}
    if(it->action)tap_action(a,it->action);
    a->dirty=true;
}
static bool w7_action(App*a,int id){
    W7State*w=&a->w7;if(!w->on)return false;
    if(id==A_W7_START){w->start=!w->start;a->dirty=true;return true;}
    if(id==A_W7_TRAY){w->start=false;qs_open(a,false);a->dirty=true;return true;}
    /* Show desktop: the desktop; again, the window it hid (2026-11-29) */
    if(id==A_W7_SHOW_DESKTOP){w->start=false;
        if(!w->desktop){w->peek=a->shell.tab+1;w->desktop=true;}
        else if(w->peek>0&&w->peek<=TAB_COUNT&&w->state[w->peek-1]!=W7_CLOSED){int t=w->peek-1;w->peek=0;w7_open(a,t,true);}
        else w->peek=0;
        a->dirty=true;return true;}
    if(id==A_W7_COLOR){w->start=false;w7_color_open(a);return true;}
    if(id>=A_W7_SWATCH&&id<A_W7_SWATCH+16){int n=id-A_W7_SWATCH;w->pal_pick=n;w->pal_rgb=w7_palette[n].rgb;w->pal_intensity=w7_palette[n].intensity;a->dirty=true;return true;}
    if(id==A_W7_INTENSITY)return true;  /* the finger's place sets it (w7_pointer) */
    if(id==A_W7_COLOR_SAVE&&w->pal_open){
        snprintf(a->aero_color,sizeof(a->aero_color),"%06x",(unsigned int)(w->pal_rgb&0xffffffu));a->aero_intensity=w->pal_intensity;
        w->pal_open=false;settings_changed(a);toast(a,"Window color saved");screen(a,THEME);return true;}
    if(id==A_W7_COLOR_CANCEL){w->pal_open=false;screen(a,THEME);return true;}
    if(id>=A_W7_TASK&&id<A_W7_TASK+TAB_COUNT){int t=id-A_W7_TASK;w->start=false;
        if(!w->desktop&&a->shell.tab==t&&w->state[t]==W7_OPEN){w7_minimize(a);return true;}
        w7_open(a,t,w->state[t]!=W7_OPEN||w->desktop||a->shell.tab!=t);return true;}
    if(id>=A_W7_DESK&&id<A_W7_DESK+TAB_COUNT){w7_open(a,id-A_W7_DESK,true);return true;}
    if(id==A_W7_MIN){w7_minimize(a);return true;}
    if(id==A_W7_MAX){int t=a->shell.tab;w->max[t]=!w->max[t];w->dx[t]=w->dy[t]=0;a->dirty=true;return true;}
    if(id==A_W7_CLOSE){w7_close(a);return true;}
    if(id>=A_W7_MENU&&id<A_W7_MENU+W7_MENU_ITEMS){w->start=false;w7_menu_item(a,id-A_W7_MENU);return true;}
    /* the old tabs' own ids (a key, a page's link to a tab): its window, opened */
    if(id>=A_TAB&&id<A_TAB+TAB_COUNT){int t=id-A_TAB;w->state[t]=W7_OPEN;w->desktop=false;w->start=false;return false;}
    return false;
}

/* --- a finger on the window's glass --------------------------------------------------------------------------- */
static void w7_clamp(App*a,int*dx,int*dy){
    Rect r=w7_window(a,a->shell.tab);float s=w7_scale(a);r.w=(int)((float)r.w*s);r.h=(int)((float)r.h*s);
    int minx=-(r.x+r.w-160),maxx=CW-160-r.x,miny=66-r.y-4,maxy=tab_top(a)-80-r.y;
    if(*dx<minx)*dx=minx;
    if(*dx>maxx)*dx=maxx;
    if(*dy<miny)*dy=miny;
    if(*dy>maxy)*dy=maxy;
}
/* A finger that lands on the glass of the window in use, not on a button of it, moves the window (a restored one);
   two taps on the glass maximize it or restore it. */
static bool w7_pointer(App*a,bool down,int x,int y,uint64_t now){
    W7State*w=&a->w7;if(!w->on)return false;
    int t=a->shell.tab;
    /* Window Color's intensity: the finger's place on the slider, while it is held */
    if(a->screen==WINDOW_COLOR&&w->pal_open){
        if(w->pal_drag){
            for(int i=0;i<a->button_count;i++)if(a->buttons[i].action==A_W7_INTENSITY){w7_color_intensity_at(a,a->buttons[i].r,x);break;}
            if(!down){w->pal_drag=false;a->pointer_down=false;a->dirty=true;}
            return true;
        }
        if(down&&!a->pointer_down){int i=button_at(a,x,y);
            if(i>=0&&a->buttons[i].action==A_W7_INTENSITY){w->pal_drag=true;a->pointer_down=true;a->pressed_action=0;w7_color_intensity_at(a,a->buttons[i].r,x);return true;}}
    }
    /* the size grip held: the window grows or shrinks from its top-left corner (2026-11-29, the owner: windows that
       can be made smaller) */
    if(w->resizing){
        if(down){
            Rect r={w->win.x,w->win.y,w->win.w,w->win.h};
            float sx=w->resize_s0+(float)(x-w->resize_x)/(float)r.w,sy=w->resize_s0+(float)(y-w->resize_y)/(float)r.h,s=sx>sy?sx:sy;
            if(s<W7_SCALE_MIN)s=W7_SCALE_MIN;
            if(s>1.f)s=1.f;
            if(s!=w->scale[t]){w->scale[t]=s;int dx=w->dx[t],dy=w->dy[t];w7_clamp(a,&dx,&dy);w->dx[t]=dx;w->dy[t]=dy;a->dirty=true;}
            return true;
        }
        w->resizing=false;a->pointer_down=false;a->dirty=true;return true;
    }
    if(w->dragging){
        if(down){
            int ndx=w->drag_dx+(x-w->drag_x),ndy=w->drag_dy+(y-w->drag_y);
            if(abs(x-w->drag_x)+abs(y-w->drag_y)>14)w->drag_moved=true;
            if(w->drag_moved&&!w->max[t]){w7_clamp(a,&ndx,&ndy);if(ndx!=w->dx[t]||ndy!=w->dy[t]){w->dx[t]=ndx;w->dy[t]=ndy;a->dirty=true;}}
            return true;
        }
        w->dragging=false;a->pointer_down=false;
        if(!w->drag_moved){
            if(w->title_tap&&now-w->title_tap<380u){w->max[t]=!w->max[t];w->dx[t]=w->dy[t]=0;w->title_tap=0;}
            else w->title_tap=now;
        }
        a->dirty=true;return true;
    }
    if(!down||a->pointer_down||!w->framed||w->desktop||w->start)return false;
    Rect r={w->win.x,w->win.y,w->win.w,w->win.h};int ox=w7_offset_x(a),oy=w7_offset_y(a);float s=w7_scale(a);
    int vw=(int)((float)r.w*s),vh=(int)((float)r.h*s),cap=(int)((float)(w->client_top-r.y)*s);
    if(!w->max[t]&&x>=r.x+ox+vw-W7_GRIP&&x<r.x+ox+vw+16&&y>=r.y+oy+vh-W7_GRIP&&y<r.y+oy+vh+16){
        w->resizing=true;w->resize_x=x;w->resize_y=y;w->resize_s0=s;a->pointer_down=true;a->pressed_action=0;return true;}
    if(!(x>=r.x+ox&&x<r.x+ox+vw&&y>=r.y+oy&&y<r.y+oy+cap))return false;
    if(button_at(a,x,y)>=0)return false;
    w->dragging=true;w->drag_moved=false;w->drag_x=x;w->drag_y=y;w->drag_dx=w->dx[t];w->drag_dy=w->dy[t];
    a->pointer_down=true;a->pressed_action=0;
    return true;
}

/* --- putting the frame together --------------------------------------------------------------------------------- */
/* SRC (SW by SH) into the native rectangle (DX0, DY0, DW, DH), each pixel the average of what it covers: a smaller
   window's text stays even (2026-11-29). */
static void w7_blit_area(App*a,const uint32_t*src,int sw,int sh,int dx0,int dy0,int dw,int dh){
    if(dw<1||dh<1||sw<1||sh<1)return;
    for(int y=0;y<dh;y++){
        int py=dy0+y;if(py<0||py>=NH)continue;
        int sy0=(int)((int64_t)y*sh/dh),sy1=(int)((int64_t)(y+1)*sh/dh);if(sy1<=sy0)sy1=sy0+1;if(sy1>sh)sy1=sh;
        uint32_t*row=a->pixels+(size_t)py*NW;
        for(int x=0;x<dw;x++){
            int px=dx0+x;if(px<0||px>=NW)continue;
            int sx0=(int)((int64_t)x*sw/dw),sx1=(int)((int64_t)(x+1)*sw/dw);if(sx1<=sx0)sx1=sx0+1;if(sx1>sw)sx1=sw;
            unsigned int r=0,g=0,b=0,n=0;
            for(int yy=sy0;yy<sy1;yy++){const uint32_t*s=src+(size_t)yy*(size_t)sw;for(int xx=sx0;xx<sx1;xx++){uint32_t c=s[xx];r+=c>>16&255u;g+=c>>8&255u;b+=c&255u;n++;}}
            row[px]=(r/n)<<16|(g/n)<<8|(b/n);
        }
    }
}
/* Windows 7's size grip: dots in a triangle at the lower right corner, ending at (X1, Y1) native. */
static void w7_size_grip(App*a,int x1,int y1){
    Bounds b=canvas_bounds(a);int d=nx(3),step=nx(7);
    for(int row=0;row<4;row++)for(int k=0;k<=row;k++){
        int x=x1-nx(10)-k*step,y=y1-nx(10)-(3-row)*step;
        canvas_rect(a->pixels,b,x+1,y+1,x+1+d,y+1+d,0xffffffu,230);
        canvas_rect(a->pixels,b,x,y,x+d,y+d,0x7a8aa0u,255);
    }
}
/* SRC (W by H native pixels) drawn SCALE times its size about (CX, CY), at ALPHA. */
static void w7_blit_scaled(App*a,const uint32_t*src,int sw,int sh,float cx,float cy,float scale,unsigned int alpha){
    if(scale<.02f||!alpha)return;
    int dw=(int)((float)sw*scale),dh=(int)((float)sh*scale),dx0=(int)(cx-(float)dw*.5f),dy0=(int)(cy-(float)dh*.5f);
    int xa=dx0<0?0:dx0,xb=dx0+dw>NW?NW:dx0+dw,ya=dy0<0?0:dy0,yb=dy0+dh>NH?NH:dy0+dh;
    if(xb<=xa||yb<=ya)return;
    static int columns[NW];float inv=1.f/scale;
    for(int x=xa;x<xb;x++){int s=(int)((float)(x-dx0)*inv);columns[x]=s<0?0:(s>=sw?sw-1:s);}
    for(int y=ya;y<yb;y++){
        int s=(int)((float)(y-dy0)*inv);if(s>=sh)s=sh-1;
        const uint32_t*from=src+(size_t)s*(size_t)sw;uint32_t*row=a->pixels+(size_t)y*NW;
        if(alpha>=255)for(int x=xa;x<xb;x++)row[x]=from[columns[x]];
        else for(int x=xa;x<xb;x++)row[x]=canvas_blend(row[x],from[columns[x]],alpha);
    }
}
/* After the page: a moved window is lifted to its place, an opening one grows into it, a closing or minimizing one is
   laid over the page behind it; the buttons of a moved window go with it. */
static void w7_compose(App*a){
    W7State*w=&a->w7;if(!w->on)return;
    uint64_t now=a->now?a->now:milliseconds();
    int t=a->shell.tab;int ox=w7_offset_x(a),oy=w7_offset_y(a);
    bool opening=w->framed&&w->anim==W7_ANIM_OPEN;
    float e=1.f;
    if(w->anim!=W7_ANIM_NONE){
        unsigned int span=w->anim==W7_ANIM_OPEN?W7_OPEN_MS:(w->anim==W7_ANIM_CLOSE?W7_CLOSE_MS:W7_MIN_MS);
        float p=(float)(now-w->anim_at)/(float)span;if(p>1.f)p=1.f;if(p<0.f)p=0.f;
        e=1.f-(1.f-p)*(1.f-p);
        if(p>=1.f){if(!opening)w->anim=W7_ANIM_NONE;}
        a->dirty=true;
    }
    float sc=w7_scale(a);bool scaled=w->framed&&sc<1.f;
    if(w->framed&&(ox||oy||opening||scaled)&&w7_buffer(&w->scratch)){
        Rect r={w->win.x,w->win.y,w->win.w,w->win.h};int x0=nx(r.x),y0=nx(r.y),x1=nx(r.x+r.w),y1=nx(r.y+r.h);
        if(x0<0)x0=0;
        if(y1>NH)y1=NH;
        if(x1>NW)x1=NW;
        int sw=x1-x0,sh=y1-y0;
        if(sw>0&&sh>0){
            for(int y=0;y<sh;y++)memcpy(w->scratch+(size_t)y*(size_t)sw,a->pixels+(size_t)(y0+y)*NW+(size_t)x0,(size_t)sw*4u);
            for(int y=y0;y<y1;y++){uint32_t*row=a->pixels+(size_t)y*NW;
                if(ui_theme->backdrop&&a->backdrop)memcpy(row+x0,a->backdrop+(size_t)y*NW+(size_t)x0,(size_t)sw*4u);
                else for(int x=x0;x<x1;x++)row[x]=BG;}
            int nx0=x0+nx(ox),ny0=y0+nx(oy);
            /* a smaller window: the desktop's icons show around it, as Windows 7's (2026-11-29) */
            if(scaled)w7_desktop_icons(a,false);
            if(opening){
                float s=(.92f+.08f*e)*sc;unsigned int al=(unsigned int)(255.f*e);
                if(e>=1.f){w->anim=W7_ANIM_NONE;s=sc;al=255;}
                w7_blit_scaled(a,w->scratch,sw,sh,(float)nx0+(float)sw*sc*.5f,(float)ny0+(float)sh*sc*.5f,s,al);
            }else if(scaled){
                int dw=(int)((float)sw*sc),dh=(int)((float)sh*sc);
                canvas_shadow(a->pixels,canvas_bounds(a),nx0,ny0,nx0+dw,ny0+dh,(float)AERO_CORNER*1.5f,0x000000u,110u);
                w7_blit_area(a,w->scratch,sw,sh,nx0,ny0,dw,dh);
                w7_size_grip(a,nx0+dw,ny0+dh);
            }else{
                canvas_shadow(a->pixels,canvas_bounds(a),nx0,ny0,nx0+sw,ny0+sh,(float)AERO_CORNER*1.5f,0x000000u,110u);
                w7_blit_scaled(a,w->scratch,sw,sh,(float)nx0+(float)sw*.5f,(float)ny0+(float)sh*.5f,1.f,255);
            }
            for(int i=w->shift_from;i<a->button_count;i++){Rect*q=&a->buttons[i].r;if(q->y>=r.y-2&&q->y<r.y+r.h){
                if(scaled){q->x=r.x+ox+(int)((float)(q->x-r.x)*sc);q->y=r.y+oy+(int)((float)(q->y-r.y)*sc);q->w=(int)((float)q->w*sc);q->h=(int)((float)q->h*sc);}
                else{q->x+=ox;q->y+=oy;}}}
        }
    }
    (void)t;
    if((w->anim==W7_ANIM_CLOSE||w->anim==W7_ANIM_MIN)&&w->snap){
        float cx=(float)w->snap_x+(float)w->snap_w*.5f,cy=(float)w->snap_y+(float)w->snap_h*.5f,s;unsigned int al;
        if(w->anim==W7_ANIM_CLOSE){s=1.f-.1f*e;al=(unsigned int)(255.f*(1.f-e));}
        else{s=1.f-.88f*e;al=(unsigned int)(255.f*(1.f-.7f*e));cx+=((float)w->anim_tx-cx)*e;cy+=((float)w->anim_ty-cy)*e;}
        w7_blit_scaled(a,w->snap,w->snap_w,w->snap_h,cx,cy,s,al);
    }
}
