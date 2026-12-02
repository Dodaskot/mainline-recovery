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
    /* the agreed shell has no desktop: a page is always a window the screen's width */
    w->desktop=false;w->max[t]=true;
    if(w->state[t]!=W7_OPEN)w->state[t]=W7_OPEN;
}
/* The window of tab T, before a finger moved it (points): under the status row, down to the taskbar. */
/* Which pages keep the taskbar (2026-11-29, the owner: the programs and the navigation at the bottom of every page):
   all but those of the whole screen (the splash, the lock, a picture or a video seen whole, the power key's menu)
   and those whose keyboard takes the bottom (a prompt, the terminal, the browser with its own bar). */
static bool w7_taskbar_page(const App*a){
    switch(a->screen){
    case SPLASH:case LOCKSCREEN:case PHOTO_VIEW:case POWER_MENU:case FILE_PROMPT:case TERMINAL:case WEB_BROWSER:case ACCESS_REQUEST:return false;
    default:return !a->mu.full&&!a->source_sheet;
    }
}
static Rect w7_window(const App*a,int t){
    (void)t;int bottom=tab_bar_shown(a)?tab_top(a)-6:CH;
    return (Rect){0,W7_STATUS_H,CW,bottom-W7_STATUS_H};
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
#define W7_ICON_CELLS2 15
static const int w7_icon_ids2[W7_ICON_CELLS2]={ICON_INSTALL_LINUX,ICON_INSTALL_ANDROID,ICON_LINUX_SYSTEM,ICON_DIAGNOSTICS,
    ICON_EFFECTS,ICON_TERM_COLORS,ICON_ANIMATION,ICON_INSTALL,ICON_APP_PLAYER,
    ICON_DRIVE,ICON_DRIVE_SYSTEM,ICON_DRIVE_SD,ICON_DRIVE_USB,ICON_DRIVE_LOCKED,ICON_DRIVE_ERROR};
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
static void __attribute__((unused)) w7_caption(App*a,Rect r,bool max){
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
    W7State*w=&a->w7;int t=a->shell.tab;w->max[t]=true;
    Rect r=w7_window(a,t);if(client_top<W7_PROGRAM_Y)client_top=W7_PROGRAM_Y;  /* a program's window: from under its title */
    w->framed=true;w->win.x=r.x;w->win.y=r.y;w->win.w=r.w;w->win.h=r.h;w->client_top=client_top;w->shift_from=a->button_count;
    Bounds b=canvas_bounds(a);int x0=nx(r.x),y0=nx(r.y),x1=nx(r.x+r.w),y1=nx(r.y+r.h);
    fx_over(a,r);
    const uint32_t*frost=fx_frost(a);
    bool clip=a->clip_active;Rect saved=a->clip;a->clip_active=false;
    if(frost)frost_fill(a,r,0,frost);
    else canvas_rounded(a->pixels,b,x0,y0,x1,y1,0.f,PANEL,PANEL,230);
    a->clip_active=clip;a->clip=saved;
    /* the title's glass a little lighter at its top, as Windows 7's caption */
    glass_sheen(a,(Rect){r.x,r.y,r.w,client_top-r.y},0,0xffffffu,46u);
    int f=W7_EDGE;Rect c={r.x+f,client_top,r.w-2*f,r.y+r.h-client_top};
    if(c.h>0){
        glass_edge(a,(Rect){c.x-1,c.y-1,c.w+2,c.h+2},1,2,0,0xffffffu,150u,120u);
        canvas_rounded(a->pixels,b,nx(c.x),nx(c.y),nx(c.x+c.w),nx(c.y+c.h),0.f,0xffffffu,0xffffffu,255);
        canvas_rect(a->pixels,b,nx(c.x),nx(c.y),nx(c.x+c.w),nx(c.y)+2,0x8d9fb8u,255);
    }
}
static bool w7_window_picture(App*a,int t,int cx,int cy,int size);
/* The page's own icon in its title (the theme's picture for it): its program's, or its window's. */
static int w7_page_glyph(const App*a){
    switch(a->screen){
    case TERMINAL:return ICON_LINUX;
    case TERMINAL_THEME:return ICON_TERM_COLORS;
    case PLAYER:case PHOTO_VIEW:return ICON_APP_PLAYER;
    case WEB_BROWSER:return ICON_BROWSER;
    case WIFI:return ICON_WIFI;
    case BT_PAGE:return ICON_BLUETOOTH;
    case SYSTEM:return ICON_OVERVIEW;
    case LANGUAGE:return ICON_LANGUAGE;
    case THEME:case WINDOW_COLOR:case THEME_EDITOR:return ICON_THEME;
    case ANIMATIONS:return ICON_ANIMATION;
    case DISPLAY_SETTINGS:return ICON_DISPLAY;
    case GLASS_SETTINGS:return ICON_EFFECTS;
    case POWER:case POWER_MENU:case POWER_CONFIRM:return A_POWER;
    case USB_FILES:return ICON_USB;
    case STORAGE:case CARD_PAGE:return A_STORAGE;
    case BACKUP:return A_BACKUP;
    case LIST:case DETAIL:return A_RESTORE;
    case TOOLS_EXPORT:return ICON_DIAGNOSTICS;
    case LOCKSCREEN:return ICON_LOCK;
    default:return -1;
    }
}
/* The title bar and the address bar (2026-11-29, the owner's mock-ups): the page's icon and short name on the glass,
   the button of Quick Settings at its right; under them Back and where the page is (its tab, then the page). The
   page's own Back is the one in the address bar, so the taskbar's Back and the gestures find it. */
/* The window a page belongs to: Files' pages are Files' wherever they were opened from */
static int w7_page_tab(const App*a){
    switch(a->screen){case FILE_VOLUMES:case FILE_VOLUME:case FILE_BROWSER:return TAB_FILES;default:break;}
    return a->shell.tab<0||a->shell.tab>=TAB_COUNT?0:a->shell.tab;
}
static void w7_titlebar(App*a,const char*title,bool back,bool back_enabled){
    Bounds b=canvas_bounds(a);int t=w7_page_tab(a);
    bool glow=aero_text_glow;aero_text_glow=true;
    /* the icon: the page's, else its window's */
    int glyph=w7_page_glyph(a),cy=W7_STATUS_H+W7_TITLE_H/2;
    if(glyph<0||!w7_icon_box(a,glyph,(Rect){18,cy-20,40,40},true))
        if(!w7_window_picture(a,t,38,cy,40))icon(a,glyph<0?tab_glyph[t]:glyph,20,cy-18,36,0x1e395bu);
    /* the button of Quick Settings: a small glass button, its sliders; none while the recovery is locked */
    Rect qs={CW-84,cy-26,66,52};bool down=pressed(a,A_W7_TRAY);
    if(!a->locked){
    canvas_rounded(a->pixels,b,nx(qs.x),nx(qs.y),nx(qs.x+qs.w),nx(qs.y+qs.h),5.f,down?0xd9ecffu:0xf6faffu,down?0x8fbbe6u:0xc9dcf0u,235);
    canvas_rounded(a->pixels,b,nx(qs.x),nx(qs.y),nx(qs.x+qs.w),nx(qs.y)+nx(qs.h)*45/100,5.f,0xffffffu,0xffffffu,90);
    glass_edge(a,qs,4,2,0,0x3c6ea5u,230u,230u);
    icon(a,ICON_TUNE,qs.x+qs.w/2-17,qs.y+qs.h/2-17,34,0x1f5fa8u);
    register_button(a,qs,A_W7_TRAY,true,0);}
    /* the title: as much of it as fits before the button */
    raw_text(false);
    int room=qs.x-76-12;
    if(text_width(title,2)<=room)text(a,70,cy-23,2,0x10243eu,title);
    else ellipsis(a,70,cy-16,room,1,0x10243eu,title);
    aero_text_glow=glow;
    if(w7_program_window(a))return;  /* a program: its own bars under the title */
    /* the address bar: Back, then a white field with where the page is */
    int ay=W7_ADDRESS_Y,acy=ay+W7_ADDRESS_H/2,field_x=16;
    if(back){
        bool bdown=pressed(a,A_BACK);
        if(back_enabled)aero_sphere(a,40,acy,21,ICON_BACK,24,bdown?0x7cc0ffu:0x4f9ee8u,bdown?0x1258b8u:0x0e4a9cu,0x8fd0ffu,bdown?120u:0u);
        else aero_sphere(a,40,acy,21,ICON_BACK,24,0xdfe3e8u,0x9aa5b3u,0,0u);
        register_button(a,(Rect){0,ay-4,80,W7_ADDRESS_H+8},A_BACK,back_enabled,0);
        field_x=72;
    }
    Rect field={field_x,ay+4,CW-16-field_x,W7_ADDRESS_H-8};
    canvas_rounded(a->pixels,b,nx(field.x),nx(field.y),nx(field.x+field.w),nx(field.y+field.h),3.f,0xffffffu,0xeef4fbu,235);
    glass_edge(a,field,2,2,0,0x7d93b2u,230u,230u);
    /* where: the tab, then the page; the tab's own first page is the recovery's */
    const char*root=tab_root(t)==a->screen?"Mainline Recovery":tab_label[t];
    const char*leaf=tab_root(t)==a->screen?tab_label[t]:(title&&title[0]?title:tab_label[t]);
    /* a folder: its volume, then the folder's own name, as Explorer's address shows where it is (2026-11-29) */
    char folder[160];bool raw_leaf=false;
    if(a->screen==FILE_BROWSER&&!a->fs_select){FileVolume*v=current_volume(a);
        if(v){root=v->label[0]?v->label:v->id;const char*name=strrchr(a->fs_path,'/');name=name&&name[1]?name+1:a->fs_path;
            copy(folder,sizeof(folder),name[0]?name:"/");leaf=folder;raw_leaf=true;}}
    int x=field.x+12,ty=field.y+field.h/2-14;
    if(!w7_window_picture(a,t,x+12,field.y+field.h/2,26))icon(a,tab_glyph[t],x,field.y+field.h/2-12,24,0x1f5fa8u);
    x+=32;
    float s=(float)nx(5);
    {float ax=(float)nx(x),ay2=(float)nx(field.y+field.h/2);const float tri[6]={ax,ay2-s,ax,ay2+s,ax+s*1.1f,ay2};canvas_triangle(a->pixels,b,tri,.8f,0x2c3e55u);}
    x+=16;
    /* a volume's label and a folder's name are the user's, never translated */
    bool raw=ui_raw;raw_text(raw_leaf);
    int rw=text_width(root,0),space=field.x+field.w-12-x;if(rw>space*55/100)rw=space*55/100;
    ellipsis(a,x,ty,rw,0,0x16253au,root);x+=rw+12;
    if(x<field.x+field.w-60){
        {float ax=(float)nx(x),ay2=(float)nx(field.y+field.h/2);const float tri[6]={ax,ay2-s,ax,ay2+s,ax+s*1.1f,ay2};canvas_triangle(a->pixels,b,tri,.8f,0x2c3e55u);}
        x+=16;ellipsis(a,x,ty,field.x+field.w-12-x,0,0x16253au,leaf);
    }
    raw_text(raw);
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
static int w7_bar_h(const App*a){(void)a;return W7_BAR_THIN;}
/* The Start button's middle: in the middle of the thin bar's glass, else where it was. */
static int w7_orb_cy(const App*a){return tab_top(a)+(W7_BAR_THIN-6)/2;}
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
/* The taskbar's buttons after Start (2026-11-29, the owner's mock-ups, his point 2): Back, then Overview and Files
   pinned, then the programs open: the page in use when it is another tab's, the terminal with its session, the player
   with something to play, the browser running. The one in use lit, the others open framed, a pinned one not open
   bare; a program pinned and opened keeps its one button. */
typedef struct{int action,glyph,tab;bool active,open;}W7Slot;
#define W7_SLOTS 5
static int w7_app_of_screen(const App*a){
    switch(a->screen){case TERMINAL:return A_TERMINAL;case PLAYER:case PHOTO_VIEW:return A_PLAYER;case WEB_BROWSER:return A_BROWSER;default:return 0;}
}
static int w7_slots(const App*a,W7Slot*s){
    int n=0,app=w7_app_of_screen(a),t=a->shell.tab<0||a->shell.tab>=TAB_COUNT?0:a->shell.tab;
    s[n++]=(W7Slot){A_NAV_BACK,ICON_BACK,-1,false,true};
    s[n++]=(W7Slot){A_W7_TASK+TAB_OVERVIEW,-1,TAB_OVERVIEW,!app&&t==TAB_OVERVIEW,true};
    s[n++]=(W7Slot){A_W7_TASK+TAB_FILES,-1,TAB_FILES,!app&&t==TAB_FILES,a->w7.state[TAB_FILES]!=W7_CLOSED};
    if(!app&&(t==TAB_SYSTEMS||t==TAB_TOOLS))s[n++]=(W7Slot){A_W7_TASK+t,-1,t,true,true};
    const struct{int action,glyph;bool open;}progs[3]={{A_TERMINAL,ICON_LINUX,terminal_session_open(a)},
        {A_PLAYER,ICON_APP_PLAYER,media_card_shown(a)||a->mu.local.playing},{A_BROWSER,ICON_BROWSER,a->web_fd>=0}};
    for(int k=0;k<3&&n<W7_SLOTS;k++)if(progs[k].action==app)s[n++]=(W7Slot){progs[k].action,progs[k].glyph,-1,true,true};
    for(int k=0;k<3&&n<W7_SLOTS;k++)if(progs[k].action!=app&&progs[k].open)s[n++]=(W7Slot){progs[k].action,progs[k].glyph,-1,false,true};
    return n;
}
/* Windows 7's taskbar: its glass the width of the screen down to its edge, the Start button at its left, then the
   buttons of w7_slots. */
static void w7_taskbar(App*a){
    a->w7.taskbar_first=a->button_count;
    int top=tab_top(a)-6,bottom=CH;
    Rect bar={0,top,CW,bottom-top};Bounds b=canvas_bounds(a);int y0=nx(top);
    fx_over(a,bar);
    canvas_shadow(a->pixels,b,0,y0,NW,NH,0,0x000000u,70u);
    const uint32_t*frost=aero_bar_frost(a);
    bool clip=a->clip_active;Rect saved=a->clip;a->clip_active=false;
    if(frost)frost_fill(a,bar,0,frost);
    a->clip_active=clip;a->clip=saved;
    w7_bar_shade(a,b,y0,NH,true);
    aero_bar_streaks(a,bar,256);  /* the frames' reflection on the taskbar too, sliding as the phone is tilted */
    /* the Start button */
    int bar_h=w7_bar_h(a);
    Rect orb={0,top,W7_ORB_W,bar_h+6};
    w7_orb(a,52,w7_orb_cy(a),30,pressed(a,A_W7_START),a->w7.start);
    register_button(a,orb,A_W7_START,true,0);
    W7Slot s[W7_SLOTS];int count=w7_slots(a,s),cw=(CW-W7_ORB_W)/W7_SLOTS;
    int bpw=0,bph=0;const uint8_t*button=w7_theme_picture(W7_PIC_TASKBAR_BUTTON,&bpw,&bph);
    bool back_enabled=nav_back_action(a)!=0||a->mu.output_sheet||a->qs.visible||a->w7.start||a->screen==WEB_BROWSER||a->screen==RECENTS;
    for(int k=0;k<count;k++){
        Rect cell={W7_ORB_W+k*cw,tab_top(a),cw,bar_h};int cx=cell.x+cw/2,cy=cell.y+bar_h/2-2;
        bool down=pressed(a,s[k].action),back=s[k].action==A_NAV_BACK;
        Rect task={cell.x+4,cell.y+4,cw-8,cell.h-8};
        if(button&&bph>=10*8&&(s[k].active||s[k].open||down||back))w7_nine(a,button,bpw,bph/10,s[k].active?(down?5:3):(down?2:0),task,3);
        else if(s[k].active||s[k].open||down||back){
            unsigned int fill=down?96u:(s[k].active?70u:28u),gloss=down?60u:(s[k].active?42u:18u);
            canvas_rounded(a->pixels,b,nx(task.x),nx(task.y),nx(task.x+task.w),nx(task.y+task.h),(float)AERO_CORNER*1.5f,0xffffffu,0xc8dcf0u,fill);
            canvas_rounded(a->pixels,b,nx(task.x),nx(task.y),nx(task.x+task.w),nx(task.y)+(nx(task.y+task.h)-nx(task.y))*45/100,(float)AERO_CORNER*1.5f,0xffffffu,0xffffffu,gloss);
            glass_edge(a,task,AERO_CORNER,2,0,0x000000u,s[k].active?120u:90u,s[k].active?140u:100u);
        }
        int side=bar_h==W7_BAR_THIN?48:58;
        if(back){
            if(back_enabled)aero_sphere(a,cx,cy,side*2/5,ICON_BACK,side/2,down?0x7cc0ffu:0x4f9ee8u,down?0x1258b8u:0x0e4a9cu,0x8fd0ffu,down?120u:0u);
            else aero_sphere(a,cx,cy,side*2/5,ICON_BACK,side/2,0xdfe3e8u,0x9aa5b3u,0,0u);
            register_button(a,cell,A_NAV_BACK,back_enabled,0);continue;
        }
        if(s[k].tab>=0){if(!w7_window_picture(a,s[k].tab,cx,cy,side))icon(a,tab_glyph[s[k].tab],cx-side*24/58,cy-side*24/58,side*48/58,0xffffffu);}
        else if(!w7_icon_box(a,s[k].glyph,(Rect){cx-side/2,cy-side/2,side,side},true))icon(a,s[k].glyph,cx-side*24/58,cy-side*24/58,side*48/58,0xffffffu);
        register_button(a,cell,s[k].action,true,0);if(s[k].tab>=0)button_glyph(a,s[k].action,tab_glyph[s[k].tab]);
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
     }
     /* the part up to the thumb in the selection's blue, as the owner's mock-ups (2026-11-29) and Windows 7's
        trackbar with a selection range: the value read at a glance */
     int fill=nx(knob);if(fill>cx1-2)fill=cx1-2;
     if(enabled&&fill>cx0+3){canvas_rounded(a->pixels,b,cx0+2,cy0+2,fill,cy1-2,1.f,0x5fb0ffu,0x1f6fd0u,255);
         canvas_rect(a->pixels,b,cx0+2,cy0+2,fill,cy0+2+(cy1-cy0-4)/2,0xffffffu,60);}}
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
#define W7_TRAY_H W7_STATUS_H
#define W7_CAMERA_HALF 64  /* the camera's notch in the middle of the top: nothing of the bar under it (points) */
static void w7_tray_text(App*a,int x,int y,int font,const char*s){
    raw_text(true);text(a,x+1,y+1,font,0x000000u,s);text(a,x,y,font,0xffffffu,s);raw_text(false);
}
/* The device's status bar (2026-11-29, the owner's mock-ups, his point 2): the time at the left; at the right the
   network, the sound and the battery with its percent, each only when the backend has said it (an unknown network
   draws nothing rather than bars); the camera's place empty. They only inform: the whole bar opens Quick Settings. */
static void w7_tray(App*a){
    Rect bar={0,0,CW,W7_STATUS_H};Bounds b=canvas_bounds(a);int y1=nx(W7_STATUS_H);
    bool glow=aero_text_glow;aero_text_glow=false;
    fx_over(a,bar);
    const uint32_t*frost=aero_bar_frost(a);
    bool clip=a->clip_active;Rect saved=a->clip;a->clip_active=false;
    if(frost)frost_fill(a,bar,0,frost);
    w7_bar_shade(a,b,0,y1,false);
    aero_bar_streaks(a,bar,256);
    time_t value=a->preview?(time_t)1793990700:time(NULL);struct tm t;recovery_time(a,value,&t);
    char now[16];snprintf(now,sizeof(now),"%02d:%02d",t.tm_hour,t.tm_min);
    w7_tray_text(a,22,4,1,now);
    if(!a->device||a->preview){raw_text(true);int tw=text_width(now,1);raw_text(false);w7_tray_text(a,22+tw+16,10,0,a->preview?"PREVIEW":"FILE TEST");}
    int x=CW-18,cy=W7_STATUS_H/2,size=28;
    if(a->battery[0]){
        int level=a->battery_percent<0?0:(a->battery_percent>100?100:a->battery_percent);
        if(a->battery_percent>=0){char pct[8];snprintf(pct,sizeof(pct),"%d%%",level);raw_text(true);int pw=text_width(pct,1);raw_text(false);x-=pw;w7_tray_text(a,x,4,1,pct);x-=8;}
        bool shown=a->battery_charging?w7_frame(a,W7_PIC_TRAY_BATTERY,(level*10+50)/100,1,2,x-size/2,cy,size+6)
                                       :w7_frame(a,W7_PIC_TRAY_BATTERY,(level*8+50)/100,0,2,x-size/2,cy,size+6);
        if(!shown){
            int x0=nx(x-size+2),x1=nx(x-6),yt=nx(cy-9),yb=nx(cy+9),fill=(x1-x0-6)*level/100;
            canvas_rounded(a->pixels,b,x0,yt,x1,yb,3.f,0xffffffu,0xffffffu,230);canvas_rounded(a->pixels,b,x0+3,yt+3,x1-3,yb-3,2.f,0x0b1a2eu,0x0b1a2eu,255);
            if(fill>0)canvas_rect(a->pixels,b,x0+3,yt+3,x0+3+fill,yb-3,a->battery_charging?0x7ee06cu:0xffffffu,255);
            canvas_rect(a->pixels,b,x1,nx(cy-4),x1+nx(3),nx(cy+4),0xffffffu,230);
        }
        x-=size+12;
    }
    if(a->sound_available){
        int v=a->sound_volume,frame=v<=0?0:(v<25?1:(v<50?2:(v<75?3:4)));
        if(!w7_frame(a,W7_PIC_TRAY_VOLUME,frame,0,1,x-size/2,cy,size+4))icon(a,v<=0?ICON_MUTE:ICON_SPEAKER,x-size,cy-size/2,size,0xffffffu);
        x-=size+12;
    }
    if(a->wifi_known){
        unsigned int bars=0;for(unsigned int n=0;n<a->wifi_count;n++)if(a->wifi_nets[n].connected)bars=a->wifi_nets[n].bars;
        if(a->wifi_connected&&!bars)bars=3;
        int frame=a->wifi_connected?1+(int)(bars>4?4:bars):0;
        if(!w7_frame(a,W7_PIC_TRAY_NETWORK,frame,0,1,x-size/2,cy,size+4))icon(a,ICON_WIFI,x-size,cy-size/2,size,a->wifi_connected?0xffffffu:0x8a9bb0u);
    }
    register_button(a,bar,A_W7_TRAY,true,0);
    a->clip_active=clip;a->clip=saved;aero_text_glow=glow;
}

/* --- Windows 7's controls (2026-11-29, the owner's mock-ups): a group box, a push button, a check box, a drop-down ---- */
/* Photo Viewer's light bar over a picture: pale glass, a light rim */
static void w7_photo_strip(App*a,Rect r){
    Bounds b=canvas_bounds(a);
    canvas_shadow(a->pixels,b,nx(r.x),nx(r.y),nx(r.x+r.w),nx(r.y+r.h),8.f,0x000000u,90u);
    canvas_rounded(a->pixels,b,nx(r.x),nx(r.y),nx(r.x+r.w),nx(r.y+r.h),9.f,0xf4f8fdu,0xcfdff1u,236);
    canvas_rounded(a->pixels,b,nx(r.x),nx(r.y),nx(r.x+r.w),nx(r.y)+nx(r.h)*45/100,9.f,0xffffffu,0xffffffu,70);
    glass_edge(a,r,6,2,0,0x8ea9c6u,255u,255u);
}
/* Explorer's frame of a group: white, a light rim, hardly round; a hairline between its parts */
static void w7_group_frame(App*a,Rect r){
    Bounds b=canvas_bounds(a);
    canvas_rounded(a->pixels,b,nx(r.x),nx(r.y),nx(r.x+r.w),nx(r.y+r.h),3.f,0xffffffu,0xfbfcfeu,255);
    glass_edge(a,r,2,2,0,0xc9d5e3u,255u,255u);
}
static void w7_divider(App*a,int x,int y,int w,int h){
    Bounds b=canvas_bounds(a);int x1=nx(x+w),y1=nx(y+h);if(x1<=nx(x))x1=nx(x)+2;if(y1<=nx(y))y1=nx(y)+2;
    canvas_rect(a->pixels,b,nx(x),nx(y),w<=1?nx(x)+2:x1,h<=1?nx(y)+2:y1,0xdfe6eeu,255);
}
static void w7_group(App*a,Rect r){
    Bounds b=canvas_bounds(a);
    canvas_rounded(a->pixels,b,nx(r.x),nx(r.y),nx(r.x+r.w),nx(r.y+r.h),4.f,0xfdfeffu,0xeef4fau,255);
    glass_edge(a,r,3,2,0,0xb4c6dcu,255u,255u);
}
/* LIT: chosen (a light blue, as Windows 7's selected button); DOWN: pressed. */
static void w7_button_face(App*a,Rect r,bool lit,bool down,bool enabled){
    Bounds b=canvas_bounds(a);
    uint32_t top=down?0xe5f4fcu:(lit?0xeaf6fdu:0xf8f8f8u),bottom=down?0xc4e5f6u:(lit?0xbee6fdu:0xdcdcdcu),edge=down||lit?0x3c7fb1u:0x8e8f8fu;
    if(!enabled){top=0xf4f4f4u;bottom=0xf4f4f4u;edge=0xadb2b5u;}
    canvas_rounded(a->pixels,b,nx(r.x),nx(r.y),nx(r.x+r.w),nx(r.y+r.h),4.f,top,bottom,255);
    canvas_rounded(a->pixels,b,nx(r.x),nx(r.y),nx(r.x+r.w),nx(r.y)+nx(r.h)/2,4.f,0xffffffu,0xffffffu,down?40:90);
    glass_edge(a,r,3,2,0,edge,255u,255u);
}
static void w7_push_button(App*a,Rect r,const char*label,int action,bool enabled){
    w7_button_face(a,r,false,pressed(a,action),enabled);
    centered(a,r,0,enabled?0x10243eu:0x8d939bu,label);
    register_button(a,r,action,enabled,0);
}
static void w7_checkbox(App*a,int x,int y,bool checked,bool enabled){
    Bounds b=canvas_bounds(a);Rect r={x,y,26,26};
    canvas_rounded(a->pixels,b,nx(r.x),nx(r.y),nx(r.x+r.w),nx(r.y+r.h),2.f,0xffffffu,0xe5edf5u,255);
    glass_edge(a,r,2,2,0,enabled?0x8e8f8fu:0xbcbcbcu,255u,255u);
    if(checked){uint32_t ink=enabled?0x2a4a75u:0x8d939bu;vector_line(a,x+6,y+13,x+11,y+19,4,ink);vector_line(a,x+11,y+19,x+21,y+7,4,ink);}
}
static void w7_dropdown(App*a,Rect r,int glyph,const char*label,int action){
    Bounds b=canvas_bounds(a);bool down=pressed(a,action);
    w7_button_face(a,r,false,down,true);
    int x=r.x+16;
    if(glyph>=0){int s=r.h-16;if(s>44)s=44;if(!w7_icon_box(a,glyph,(Rect){x-4,r.y+(r.h-s)/2,s,s},true))icon(a,glyph,x,r.y+(r.h-s)/2+4,s-8,0x1f5fa8u);x+=s+6;}
    raw_text(true);ellipsis(a,x,r.y+r.h/2-14,r.x+r.w-48-x,0,0x10243eu,label);raw_text(false);
    float s=(float)nx(7),cx=(float)nx(r.x+r.w-26),cy=(float)nx(r.y+r.h/2);const float tri[6]={cx-s,cy-s*.45f,cx+s,cy-s*.45f,cx,cy+s*.6f};canvas_triangle(a->pixels,b,tri,.8f,0x1e2a38u);
    register_button(a,r,action,true,0);
}

/* --- Quick Settings in Windows 7's look (2026-11-29, the owner's mock-ups, his point 6) ---------------------------
   A window that comes down from under the status bar, its title on the glass with the red ×; on its white Wi-Fi and
   Bluetooth (each its state and a button to its list, and Bluetooth's switch; Wi-Fi turns on by its search, it has
   none), four buttons (the flashlight, the sound, the browser, the terminal), the brightness, the flashlight's level
   and the volume with where the sound goes, on Windows 7's trackbars, and All settings. The taskbar stays under it. */
#define W7_QS_TOP (W7_STATUS_H+4)
static int w7_qs_body(App*a,int x,int y,int w,bool draw);
static int w7_qs_full(App*a){return W7_QS_TOP+62+w7_qs_body(a,0,0,CW,false)+18;}
static int w7_qs_body(App*a,int x,int y,int w,bool draw){
    int y0=y;y+=16;int bx=x+14,bw=w-28,half=(bw-16)/2;
    /* Wi-Fi and Bluetooth */
    if(draw){
        Rect wifi={bx,y,half,176},bt={bx+half+16,y,half,176};
        w7_group(a,wifi);w7_group(a,bt);
        const char*state=!a->wifi_known?"Wi-Fi":(a->wifi_connected&&a->wifi_ssid[0]?a->wifi_ssid:(a->wifi_on?tr("Not connected"):tr("Off")));
        if(!w7_icon_box(a,ICON_WIFI,(Rect){wifi.x+14,wifi.y+16,64,64},true))icon(a,ICON_WIFI,wifi.x+20,wifi.y+22,52,0x1f5fa8u);
        text(a,wifi.x+92,wifi.y+12,1,0x10243eu,"Wi-Fi");raw_text(a->wifi_connected);ellipsis(a,wifi.x+92,wifi.y+56,wifi.w-104,0,0x3a4b60u,state);raw_text(false);
        w7_push_button(a,(Rect){wifi.x+wifi.w-14-140,wifi.y+wifi.h-62,140,48},"Networks",A_QS_WIFI,true);
        char status[96];bt_tile_status(a,status,sizeof(status));
        if(!w7_icon_box(a,ICON_BLUETOOTH,(Rect){bt.x+14,bt.y+16,64,64},true))icon(a,ICON_BLUETOOTH,bt.x+20,bt.y+22,52,0x1f5fa8u);
        text(a,bt.x+92,bt.y+12,1,0x10243eu,"Bluetooth");raw_text(true);ellipsis(a,bt.x+92,bt.y+56,bt.w-104,0,0x3a4b60u,status);raw_text(false);
        bool usable=!(a->bt.known&&!a->bt.available),on=a->bt.known&&a->bt.powered;
        w7_checkbox(a,bt.x+16,bt.y+bt.h-50,on,usable);text(a,bt.x+52,bt.y+bt.h-54,0,usable?0x10243eu:0x8d939bu,"On");
        register_button(a,(Rect){bt.x+6,bt.y+bt.h-66,130,60},A_QS_BT,usable,0);
        w7_push_button(a,(Rect){bt.x+bt.w-14-140,bt.y+bt.h-62,140,48},"Devices",A_BLUETOOTH,true);
    }
    y+=176+16;
    /* four buttons, lit while what they stand for is on */
    if(draw){
        const struct{int glyph,action;bool lit,enabled;const char*label;}tiles[4]={
            {ICON_TORCH,A_QS_TORCH,a->torch_on,torch_ready(a),"Flashlight"},
            {a->sound_available&&a->sound_volume==0?ICON_MUTE:ICON_SPEAKER,A_QS_SOUND,false,a->sound_available,"Sound"},
            {ICON_BROWSER,A_QS_BROWSER,a->web_fd>=0,true,"Browser"},
            {ICON_LINUX,A_QS_TERMINAL,terminal_session_open(a),true,"Terminal"}};
        int tw=(bw-36)/4;
        for(int k=0;k<4;k++){
            Rect r={bx+k*(tw+12),y,tw,132};
            w7_button_face(a,r,tiles[k].lit,pressed(a,tiles[k].action),tiles[k].enabled);
            if(!w7_icon_box(a,tiles[k].glyph,(Rect){r.x+r.w/2-30,r.y+12,60,60},tiles[k].enabled))icon(a,tiles[k].glyph,r.x+r.w/2-24,r.y+16,48,0x1f5fa8u);
            centered(a,(Rect){r.x+4,r.y+r.h-48,r.w-8,40},0,tiles[k].enabled?0x10243eu:0x8d939bu,tiles[k].label);
            register_button(a,r,tiles[k].action,tiles[k].enabled,0);
        }
    }
    y+=132+18;
    if(draw)canvas_rect(a->pixels,canvas_bounds(a),nx(bx),nx(y),nx(bx+bw),nx(y)+2,0xc5d3e4u,255);
    y+=10;
    /* the sliders: each an icon, its name and its value, Windows 7's trackbar under them */
    struct{int glyph,action;const char*label;bool shown;}rows[3]={{ICON_SUN,A_QS_BRIGHTNESS,"Brightness",true},
        {ICON_TORCH,A_QS_TORCH_BAR,"Flashlight",torch_ready(a)},{a->sound_volume==0?ICON_MUTE:ICON_SPEAKER,A_QS_VOLUME,sound_volume_label(),true}};
    for(int k=0;k<3;k++){
        if(!rows[k].shown)continue;
        if(draw){
            Rect card={bx-14,y,bw+28,116};
            if(!w7_icon_box(a,rows[k].glyph,(Rect){bx+4,y+6,48,48},true))icon(a,rows[k].glyph,bx+8,y+10,40,0x1f5fa8u);
            text(a,bx+66,y+10,1,0x10243eu,rows[k].label);
            char value[24];unsigned int percent=0;bool usable=true;
            if(k==0){usable=display_slider_ready(a);percent=display_shown_percent(a);  /* the value chosen until confirmed (#21) */
                if(usable)snprintf(value,sizeof(value),"%u%%",percent);else copy(value,sizeof(value),"—");}
            else if(k==1){snprintf(value,sizeof(value),"%u / %u",a->torch_level,a->torch_max);percent=a->torch_max>1?(a->torch_level-1)*100u/(a->torch_max-1):100u;}
            else{usable=a->sound_available;percent=usable?(unsigned int)a->sound_volume:0u;if(usable)snprintf(value,sizeof(value),"%d%%",a->sound_volume);else copy(value,sizeof(value),"—");
                /* where the sound goes: Windows 7's drop-down between the name and the value */
                int left=bx+66+text_width(rows[k].label,1)+20,right=bx+bw-text_width(value,1)-20;
                if(right-left>=160)w7_dropdown(a,(Rect){left,y+4,right-left,50},-1,player_output_label(a),A_QS_OUTPUT);}
            text(a,bx+bw-text_width(value,1),y+10,1,0x10243eu,value);
            qs_slider(a,card,percent,usable,rows[k].action);
        }
        y+=116;
    }
    if(draw)canvas_rect(a->pixels,canvas_bounds(a),nx(bx),nx(y),nx(bx+bw),nx(y)+2,0xc5d3e4u,255);
    y+=14;
    /* All settings: its window, Tools */
    if(draw){
        Rect r={bx,y,bw,68};w7_button_face(a,r,false,pressed(a,A_QS_GEAR),true);
        int lw=text_width("All settings",1),cx=r.x+r.w/2;
        if(!w7_icon_box(a,ICON_GEAR,(Rect){cx-lw/2-58,r.y+10,48,48},true))icon(a,ICON_GEAR,cx-lw/2-54,r.y+14,40,0x1f5fa8u);
        text(a,cx-lw/2+4,r.y+14,1,0x10243eu,"All settings");
        register_button(a,r,A_QS_GEAR,true,0);
    }
    y+=68+10;
    return y-y0;
}
static void w7_render_shade(App*a){
    int full=w7_qs_full(a);float progress=a->qs.height/(float)full;if(progress>1.f)progress=1.f;if(progress<0.f)progress=0.f;
    memcpy(a->pixels,a->qs.backdrop,(size_t)NW*NH*sizeof(uint32_t));
    veil(a,(Rect){0,0,CW,CH},0,0x000000u,(unsigned int)(36.f*progress));
    int h=(int)(a->qs.height+.5f);if(h<1)return;
    Bounds b=canvas_bounds(a);
    Rect sheet={8,W7_QS_TOP,CW-16,full-W7_QS_TOP};
    a->clip_active=true;a->clip=(Rect){0,0,CW,h};
    /* the window: its glass, its title with the red × that closes it */
    fx_over(a,sheet);
    const uint32_t*frost=fx_frost(a);
    if(frost)frost_fill(a,sheet,AERO_CORNER,frost);else canvas_rounded(a->pixels,b,nx(sheet.x),nx(sheet.y),nx(sheet.x+sheet.w),nx(sheet.y+sheet.h),(float)AERO_CORNER*1.5f,PANEL,PANEL,235);
    glass_sheen(a,(Rect){sheet.x,sheet.y,sheet.w,62},AERO_CORNER,0xffffffu,46u);
    aero_rims(a,sheet,AERO_CORNER,0x000000u,150u,0xffffffu,170u,70u);
    {bool glow=aero_text_glow;aero_text_glow=true;
     if(!w7_icon_box(a,ICON_TUNE,(Rect){sheet.x+16,sheet.y+11,40,40},true))icon(a,ICON_TUNE,sheet.x+18,sheet.y+13,36,0x1e395bu);
     text(a,sheet.x+68,sheet.y+12,1,0x10243eu,"Quick Settings");aero_text_glow=glow;}
    {Rect x={sheet.x+sheet.w-14-86,sheet.y+8,86,44};bool down=pressed(a,A_NAV_BACK);
     if(down)canvas_shadow(a->pixels,b,nx(x.x),nx(x.y),nx(x.x+x.w),nx(x.y+x.h),6.f,0xff5a32u,150u);
     canvas_rounded(a->pixels,b,nx(x.x),nx(x.y),nx(x.x+x.w),nx(x.y+x.h),4.5f,down?0xf3a08bu:0xe8a493u,down?0xd8371cu:0xc13d22u,255);
     canvas_rounded(a->pixels,b,nx(x.x),nx(x.y),nx(x.x+x.w),nx(x.y)+nx(x.h)*45/100,4.5f,0xf4c0b4u,0xe07e68u,150);
     glass_edge(a,x,4,2,0,0x5a1a0eu,220u,220u);
     int cx=x.x+x.w/2,cy=x.y+x.h/2;
     vector_line(a,cx-9,cy-8,cx+9,cy+8,6,0x4a1208u);vector_line(a,cx+9,cy-8,cx-9,cy+8,6,0x4a1208u);
     vector_line(a,cx-8,cy-7,cx+8,cy+7,3,0xffffffu);vector_line(a,cx+8,cy-7,cx-8,cy+7,3,0xffffffu);
     register_button(a,x,A_NAV_BACK,true,0);}
    Rect body={sheet.x+6,sheet.y+62,sheet.w-12,sheet.h-68};
    canvas_rounded(a->pixels,b,nx(body.x),nx(body.y),nx(body.x+body.w),nx(body.y+body.h),3.f,0xffffffu,0xffffffu,255);
    glass_edge(a,body,2,2,0,0x8d9fb8u,255u,255u);
    (void)w7_qs_body(a,body.x,body.y,body.w,true);
    a->clip_active=false;
    /* the status bar over it, and the taskbar under it, as on every page */
    w7_tray(a);
    w7_taskbar(a);
}

static int w7_command_lit(App*a,int x,int y,int glyph,const char*label,int action,bool enabled,bool lit);
/* --- Files as Windows Explorer (2026-11-29, the owner's mock-ups) -------------------------------------------------
   Under the address bar Explorer's command bar (Internal storage, Refresh); the volumes in groups, as Computer shows its
   drives: the device's own, the removable ones (microSD, USB), the system's partitions (images, raw ones); each a tile:
   the drive's icon, its name, what it is, its state now; at the foot the details pane: how many, how many mounted, and the
   page's note. The list scrolls under a finger, as before. */
#define W7_FILES_CMD_H 54
#define W7_FILES_ROW 116
#define W7_FILES_HEAD 50
#define W7_FILES_DETAILS 124
enum{W7_VOL_DEVICE,W7_VOL_REMOVABLE,W7_VOL_SYSTEM,W7_VOL_GROUPS};
static int w7_volume_group(const FileVolume*v){
    enum VolumeKind k=volume_kind(v);
    if(k==V_SD||!strncmp(v->id,"usb-",4))return W7_VOL_REMOVABLE;
    if(k==V_IMAGE||k==V_RAW||k==V_UNSUPPORTED||!strncmp(v->id,"super-",6))return W7_VOL_SYSTEM;
    return W7_VOL_DEVICE;
}
static int w7_volume_glyph(const FileVolume*v){
    enum VolumeKind k=volume_kind(v);
    if(!strncmp(v->id,"usb-",4))return ICON_DRIVE_USB;
    if(k==V_SD)return ICON_DRIVE_SD;
    if(k==V_LOCKED)return ICON_DRIVE_LOCKED;
    if(k==V_UNSUPPORTED)return ICON_DRIVE_ERROR;
    if(k==V_IMAGE)return ICON_DRIVE_SYSTEM;
    return ICON_DRIVE;
}
static Rect w7_volumes_viewport(const App*a){
    int top=W7_CLIENT_Y+W7_FILES_CMD_H+2,bottom=shell_bottom(a)-W7_FILES_DETAILS-4;
    return (Rect){0,top,CW,bottom>top+60?bottom-top:60};
}
static int64_t w7_volumes_content(const App*a){
    bool seen[W7_VOL_GROUPS]={false,false,false};int groups=0;
    for(int i=0;i<a->volume_count;i++){int g=w7_volume_group(&a->volumes[i]);if(!seen[g]){seen[g]=true;groups++;}}
    return (int64_t)groups*W7_FILES_HEAD+(int64_t)a->volume_count*W7_FILES_ROW+16;
}
/* One button of Explorer's command bar: flat until pressed; its width */
static int w7_command(App*a,int x,int y,int glyph,const char*label,int action,bool enabled){return w7_command_lit(a,x,y,glyph,label,action,enabled,false);}
/* LIT: a command that is on (a filter in use), framed as Windows 7 frames a chosen one */
static int w7_command_lit(App*a,int x,int y,int glyph,const char*label,int action,bool enabled,bool lit){
    int w=text_width(label,0)+(glyph>=0?66:32);Rect r={x,y,w,W7_FILES_CMD_H-12};
    if(pressed(a,action)||lit)w7_button_face(a,r,true,pressed(a,action),true);
    int tx=r.x+16;
    if(glyph>=0){if(!w7_icon_box(a,glyph,(Rect){r.x+10,r.y+(r.h-34)/2,34,34},enabled))icon(a,glyph,r.x+12,r.y+(r.h-30)/2,30,enabled?0x1f5fa8u:0x9aa3adu);tx=r.x+52;}
    text(a,tx,r.y+r.h/2-13,0,enabled?0x10243eu:0x8d939bu,label);
    register_button(a,r,action,enabled,0);
    return w+6;
}
static void w7_render_file_volumes(App*a,const char*title,const char*sub){
    heading(a,title,NULL,true);
    Bounds b=canvas_bounds(a);
    /* the command bar */
    {Rect bar={W7_EDGE,W7_CLIENT_Y,CW-2*W7_EDGE,W7_FILES_CMD_H};
     canvas_rounded(a->pixels,b,nx(bar.x),nx(bar.y),nx(bar.x+bar.w),nx(bar.y+bar.h),0.f,0xf6f9fdu,0xdce7f3u,255);
     canvas_rect(a->pixels,b,nx(bar.x),nx(bar.y+bar.h)-2,nx(bar.x+bar.w),nx(bar.y+bar.h),0xa8bcd4u,255);
     int x=14,data=-1;for(int i=0;i<a->volume_count;i++)if(!strcmp(a->volumes[i].id,"userdata")){data=i;break;}
     if(data>=0&&(!files_picking(a)||a->flash_pick)){
         bool allowed=!a->flash_pick||flash_source_allowed(&a->volumes[data]);
         x+=w7_command(a,x,bar.y+6,ICON_DRIVE,"Internal storage",A_FS_INTERNAL,allowed&&(ui_free(a)||(files_beside(a)&&a->volumes[data].mounted)));
     }
     x+=w7_command(a,x,bar.y+6,-1,"Refresh",A_FS_REFRESH,files_browse(a));
     (void)x;}
    /* the volumes in their groups */
    Rect view=w7_volumes_viewport(a);
    a->volume_scroll=(int64_t)scroll_clamp((double)a->volume_scroll,(double)volume_max_scroll(a));
    bool clip=a->clip_active;Rect saved=a->clip;a->clip_active=true;a->clip=view;
    static const char*const groups[W7_VOL_GROUPS]={"Device storage","Removable storage","System partitions"};
    int y=view.y+8-(int)a->volume_scroll,mounted=0;
    for(int g=0;g<W7_VOL_GROUPS;g++){
        int count=0;for(int i=0;i<a->volume_count;i++)if(w7_volume_group(&a->volumes[i])==g)count++;
        if(!count)continue;
        if(y+W7_FILES_HEAD>view.y&&y<view.y+view.h){
            char head[96];snprintf(head,sizeof(head),"%s (%d)",tr(groups[g]),count);
            raw_text(true);text(a,24,y+10,1,W7_GROUP_INK,head);int tw=text_width(head,1);raw_text(false);
            int x0=nx(24+tw+16),x1=nx(CW-24),ly=nx(y+28);
            for(int x=x0;x<x1;x++){unsigned int k=(unsigned int)(255-(x-x0)*200/(x1-x0>1?x1-x0:1));canvas_rect(a->pixels,b,x,ly,x+1,ly+2,0xb7cbe3u,k);}
        }
        y+=W7_FILES_HEAD;
        for(int i=0;i<a->volume_count;i++){
            FileVolume*v=&a->volumes[i];if(w7_volume_group(v)!=g)continue;
            if(v->mounted)mounted++;
            Rect r={12,y,CW-24,W7_FILES_ROW-6};
            if(y+W7_FILES_ROW>view.y&&y<view.y+view.h){
                if(pressed(a,A_FS_VOLUME_ITEM+i))aero_select(a,r,3,true);
                if(!w7_icon_box(a,w7_volume_glyph(v),(Rect){r.x+10,r.y+(r.h-76)/2,76,76},true))volume_icon(a,v,r.x+26,r.y+(r.h-44)/2);
                raw_text(true);ellipsis(a,r.x+100,r.y+8,r.w-112,1,0x10243eu,v->label[0]?v->label:v->id);raw_text(false);
                char line[256],size[64];human_bytes(v->bytes,size,sizeof(size));
                snprintf(line,sizeof(line),"%s  ·  %.24s  ·  %s",tr(volume_type_label(v)),v->fs_type[0]?v->fs_type:tr("raw"),v->bytes?size:tr("size unknown"));
                raw_text(true);ellipsis(a,r.x+100,r.y+46,r.w-112,0,0x4e5d6eu,line);raw_text(false);
                const char*state=v->mounted?(v->read_only||!v->write_supported?"Mounted read-only":"Mounted with write access"):(v->mountable?"Not mounted":(v->reason[0]?v->reason:"File browsing unavailable"));
                ellipsis(a,r.x+100,r.y+76,r.w-112,0,v->mounted?0x2f7d14u:(v->mountable?0x4e5d6eu:0xb3470eu),state);
                register_button(a,r,A_FS_VOLUME_ITEM+i,volume_enabled(a,v),0);
            }
            y+=W7_FILES_ROW;
        }
    }
    a->clip_active=clip;a->clip=saved;
    scroll_indicator(a,(Rect){CW-10,view.y,5,view.h},a->volume_scroll,w7_volumes_content(a),0x7b9cc4u);
    if(!a->volume_count)wrapped(a,40,view.y+40,CW-80,1,0x4e5d6eu,files_reading(a,J_FS_INVENTORY)?"Reading storage volumes...":(a->fs_beside_busy?BESIDE_BUSY_LONG:"No volume inventory received. Tap Refresh to try again."),5);
    /* the details pane */
    {Rect d={W7_EDGE,view.y+view.h+4,CW-2*W7_EDGE,W7_FILES_DETAILS};
     canvas_rounded(a->pixels,b,nx(d.x),nx(d.y),nx(d.x+d.w),nx(d.y+d.h),0.f,0xf3f7fcu,0xdde7f2u,255);
     canvas_rect(a->pixels,b,nx(d.x),nx(d.y),nx(d.x+d.w),nx(d.y)+2,0xb3c4d8u,255);
     if(!w7_window_picture(a,TAB_FILES,d.x+52,d.y+d.h/2,72))icon(a,A_FILES,d.x+20,d.y+d.h/2-32,64,0x1f5fa8u);
     char line[96];snprintf(line,sizeof(line),T("Volumes: %d"),a->volume_count);
     raw_text(true);text(a,d.x+104,d.y+12,1,0x10243eu,line);raw_text(false);
     snprintf(line,sizeof(line),T("Mounted: %d"),mounted);raw_text(true);text(a,d.x+104,d.y+50,0,0x4e5d6eu,line);raw_text(false);
     if(a->fs_status[0]){raw_text(true);ellipsis(a,d.x+104,d.y+82,d.w-120,0,0x4e5d6eu,a->fs_status);raw_text(false);}
     else ellipsis(a,d.x+104,d.y+82,d.w-120,0,0x4e5d6eu,sub);}
}

/* --- About phone as Windows 7's System (2026-11-29, the owner's mock-ups) -----------------------------------------
   «View basic information about your computer»: the computer's picture, the device's name, model and this recovery's
   version; then groups with a blue head and a light line, their rows a name and a value in two columns; the phone's
   summary (clock, cores, memory, storage) as the System group; the partitions, the note and Refresh under them; the
   page's own line at its foot. The page scrolls as before. */
static void w7_group_head(App*a,int y,const char*name){
    char buf[192];const char*shown=w7_header_text(name,tr(name),buf,sizeof(buf));if(!shown)shown=tr(name);
    bool raw=ui_raw;raw_text(true);text(a,28,y,1,W7_GROUP_INK,shown);int tw=text_width(shown,1);raw_text(raw);
    Bounds b=canvas_bounds(a);int x0=nx(28+tw+14),x1=nx(CW-28),ly=nx(y+20);
    for(int x=x0;x<x1;x++){unsigned int k=(unsigned int)(255-(x-x0)*200/(x1-x0>1?x1-x0:1));canvas_rect(a->pixels,b,x,ly,x+1,ly+2,0xb7cbe3u,k);}
}
#define W7_SYS_ROW 46
#define W7_SYS_VALUE 330
static void w7_sys_row(App*a,int y,const char*label,const char*value,bool raw_value,uint32_t ink){
    Bounds b=canvas_bounds(a);
    ellipsis(a,40,y+10,W7_SYS_VALUE-56,0,0x2b3a4cu,label);
    bool raw=ui_raw;raw_text(raw_value);ellipsis(a,W7_SYS_VALUE,y+10,CW-28-W7_SYS_VALUE,0,ink,value);raw_text(raw);
    canvas_rect(a->pixels,b,nx(36),nx(y+W7_SYS_ROW)-1,nx(CW-28),nx(y+W7_SYS_ROW)+1,0xe6ebf1u,255);
}
static void w7_render_system(App*a){
    heading(a,"About phone",NULL,true);
    Bounds b=canvas_bounds(a);Rect view=page_viewport(a);
    a->page_scroll=(int64_t)scroll_clamp((double)a->page_scroll,(double)page_max_scroll(a));
    int top=W7_CLIENT_Y+8,y=top-(int)a->page_scroll;
    a->clip_active=true;a->clip=(Rect){0,top-8,CW,view.y+view.h-(top-8)};
    raw_text(false);text(a,28,y+4,1,W7_GROUP_INK,"Basic information about this phone");y+=58;
    /* the computer's picture, the name, the model, this recovery */
    if(!w7_window_picture(a,TAB_OVERVIEW,96,y+64,132))icon(a,ICON_PHONE,40,y+8,112,0x1f5fa8u);
    {const char*name=a->sys_name[0]?a->sys_name:tr("This phone");  /* translated before raw text is on */
     raw_text(true);ellipsis(a,184,y+8,CW-210,2,0x10243eu,name);raw_text(false);}
    {char line[96];snprintf(line,sizeof(line),a->sys_codename[0]?"%s  ·  %s":"%s",a->sys_model,a->sys_codename);raw_text(true);ellipsis(a,184,y+62,CW-210,0,0x2b3a4cu,line);
     snprintf(line,sizeof(line),"Mainline Recovery  ·  %s",a->sys_version[0]?a->sys_version:"—");ellipsis(a,184,y+94,CW-210,0,0x2b3a4cu,line);raw_text(false);}
    y+=148;
    /* the summary, as Windows' System group */
    if(a->sys_summary_count){
        w7_group_head(a,y,"System");y+=44;
        for(unsigned int n=0;n<a->sys_summary_count;n++){const SysRow*row=&a->sys_summary[n];char value[112];snprintf(value,sizeof(value),row->unit[0]?"%s %s":"%s",row->value,tr(row->unit));
            w7_sys_row(a,y,row->label,value,false,0x10243eu);y+=W7_SYS_ROW;}
        y+=20;
    }
    if(!a->sys_section_count){wrapped(a,40,y+10,640,0,0x4e5d6eu,a->job.pid&&a->job.kind==J_SYSINFO?"Reading the phone...":"The phone details are not available yet.",3);y+=90;}
    for(unsigned int section=0;section<a->sys_section_count;section++){
        unsigned int count=0;for(unsigned int n=0;n<a->sys_row_count;n++)if(a->sys_rows[n].section==section&&a->sys_rows[n].value[0])count++;
        if(!count)continue;
        w7_group_head(a,y,a->sys_titles[section]);y+=44;
        for(unsigned int n=0;n<a->sys_row_count;n++){
            const SysRow*row=&a->sys_rows[n];if(row->section!=section||!row->value[0])continue;
            char value[112];snprintf(value,sizeof(value),row->unit[0]?"%s %s":"%s",row->value,tr(row->unit));
            w7_sys_row(a,y,row->label,value,false,0x10243eu);y+=W7_SYS_ROW;
        }
        y+=20;
    }
    w7_group_head(a,y,"Partitions");y+=44;
    for(int i=0;i<a->partition_count;i++){
        PartitionEntry*p=&a->partitions[i];char bytes[64],state[160];human_bytes(p->bytes,bytes,sizeof(bytes));
        snprintf(state,sizeof(state),"%s  ·  %s",p->available?bytes:tr("unavailable"),tr(p->mounted?"mounted":"offline"));
        bool raw=ui_raw;raw_text(true);w7_sys_row(a,y,p->label,state,true,p->mounted?0x2f7d14u:0x10243eu);raw_text(raw);y+=W7_SYS_ROW;
    }
    if(!a->partition_count){ellipsis(a,40,y+10,CW-80,0,0x4e5d6eu,a->message[0]?a->message:"No partition inventory received.");y+=W7_SYS_ROW;}
    y+=16;
    wrapped(a,28,y,CW-56,0,0x4e5d6eu,"Recovery runs from RAM. Mounted Linux volumes can be maintained independently of the installed system. Encrypted volumes require their own unlock support.",4);y+=128;
    ellipsis(a,28,y,CW-56,0,a->restore_qualified||a->linux_restore_available?0x2f7d14u:0xb3470eu,a->restore_qualified?"Restore admitted for regular-file fixtures":
             a->linux_restore_available?"Linux snapshots: restore and wipe available":"Linux snapshots: restore unavailable on this phone");y+=48;
    w7_push_button(a,(Rect){28,y,300,60},"Refresh inventory",A_REFRESH,ui_free(a));y+=80;
    /* the page's own line, as Windows' at its foot */
    {Rect foot={28,y,CW-56,40};(void)b;ellipsis(a,foot.x,foot.y,foot.w,0,0x5a6a7cu,"Read from this phone each time.");y+=56;}
    a->page_content=y+a->page_scroll-top;a->clip_active=false;
    scroll_indicator(a,(Rect){CW-9,top,5,view.y+view.h-top},a->page_scroll,a->page_content,0x7b9cc4u);
}

/* A folder in Explorer's look: the path in a white field, Explorer's command bar (Up, Volume, Search and filters,
   Refresh), the rows on the white with Windows 7's selection (render_file_browser draws them, these its parts). */
static void w7_path_field(App*a,Rect r){
    Bounds b=canvas_bounds(a);
    canvas_rounded(a->pixels,b,nx(r.x),nx(r.y),nx(r.x+r.w),nx(r.y+r.h),2.f,0xffffffu,0xf4f8fcu,255);
    glass_edge(a,r,2,2,0,0x8ea9c6u,255u,255u);
}
static void w7_command_strip(App*a,int y,int h){
    Bounds b=canvas_bounds(a);Rect bar={W7_EDGE,y,CW-2*W7_EDGE,h};
    canvas_rounded(a->pixels,b,nx(bar.x),nx(bar.y),nx(bar.x+bar.w),nx(bar.y+bar.h),0.f,0xf6f9fdu,0xdce7f3u,255);
    canvas_rect(a->pixels,b,nx(bar.x),nx(bar.y),nx(bar.x+bar.w),nx(bar.y)+2,0xc9d6e6u,255);
    canvas_rect(a->pixels,b,nx(bar.x),nx(bar.y+bar.h)-2,nx(bar.x+bar.w),nx(bar.y+bar.h),0xa8bcd4u,255);
}
static void w7_folder_commands(App*a,int y,bool up,bool volume,bool query,bool filtered,bool refresh){
    w7_command_strip(a,y,W7_FILES_CMD_H+10);
    int x=12,cy=y+11;
    x+=w7_command_lit(a,x,cy,-1,"Up",A_FS_UP,up,false);
    x+=w7_command_lit(a,x,cy,ICON_DRIVE,"Volume",A_FS_VOLUME,volume,false);
    x+=w7_command_lit(a,x,cy,-1,"Search and filters",A_FS_QUERY,query,filtered);
    (void)w7_command_lit(a,x,cy,-1,"Refresh",A_FS_REFRESH,refresh,false);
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
/* The owner's mock-up (2026-11-29): at the left, white, the four windows, then the programs, then All tools; at the
   right, on the glass, the device's picture in its frame, the links (each a page of this recovery, named as it is
   here) and Power. No search box: this recovery has no search of its tools yet (the owner: working or left out). */
#define W7_MENU_LEFT 9
static const W7MenuItem w7_menu[W7_MENU_ITEMS]={
    {"Overview",ICON_OVERVIEW,TAB_OVERVIEW,0},{"Systems",A_OS,TAB_SYSTEMS,0},{"Files",A_FILES,TAB_FILES,0},{"Tools",ICON_TUNE,TAB_TOOLS,0},
    {"Terminal",ICON_LINUX,TAB_TOOLS,A_TERMINAL},{"Wi-Fi",ICON_WIFI,TAB_TOOLS,A_WIFI},{"Browser",ICON_BROWSER,TAB_TOOLS,A_HOME_CATALOG},
    {"Player",ICON_APP_PLAYER,TAB_OVERVIEW,A_PLAYER},{"All tools",-1,TAB_TOOLS,0},
    {"Device",-1,TAB_OVERVIEW,A_SYSTEM},{"Network",-1,TAB_TOOLS,A_WIFI},{"Quick Settings",-1,-1,A_W7_TRAY},{"Theme",-1,TAB_TOOLS,A_THEME},
    {"Updates",-1,TAB_TOOLS,A_UPDATES},{"Power",-1,-1,A_POWER},{NULL,-1,-1,0},{NULL,-1,-1,0},
};
#define W7_MENU_POWER 14
/* the device's picture in Windows 7's frame of the user's picture: a pale glass square, the picture in it */
static void w7_picture_frame(App*a,int cx,int cy,int size){
    Bounds b=canvas_bounds(a);int h=size/2;Rect f={cx-h,cy-h,size,size};
    canvas_shadow(a->pixels,b,nx(f.x),nx(f.y),nx(f.x+f.w),nx(f.y+f.h),8.f,0x000000u,120u);
    canvas_rounded(a->pixels,b,nx(f.x),nx(f.y),nx(f.x+f.w),nx(f.y+f.h),9.f,0xf7fbffu,0xa9c2dcu,235);
    canvas_rounded(a->pixels,b,nx(f.x),nx(f.y),nx(f.x+f.w),nx(f.y)+nx(f.h)*45/100,9.f,0xffffffu,0xffffffu,70);
    glass_edge(a,f,6,2,0,0x3b4f66u,230u,230u);
    Rect in={f.x+10,f.y+10,f.w-20,f.h-20};
    canvas_rounded(a->pixels,b,nx(in.x),nx(in.y),nx(in.x+in.w),nx(in.y+in.h),3.f,0x5b9be0u,0x0f4f9eu,255);
    glass_edge(a,in,2,2,0,0x1d2f45u,200u,200u);
    if(!w7_window_picture(a,TAB_OVERVIEW,cx,cy,in.w-8))icon(a,ICON_OVERVIEW,cx-in.w/3,cy-in.w/3,in.w*2/3,0xffffffu);
}
static void w7_start_menu(App*a){
    W7State*w=&a->w7;if(!w->on||!w->start)return;
    /* the menu alone answers, as Windows 7's: a tap beside it closes it */
    a->button_count=0;
    register_button(a,(Rect){0,0,CW,CH},A_W7_START,true,0);
    const int row_h=64,sep=14;
    int content=8*row_h+2*sep+row_h+24;
    int bottom=tab_top(a)-6;Rect m={6,bottom-content-24,CW-12,content+24};Bounds b=canvas_bounds(a);
    fx_over(a,(Rect){m.x,m.y-60,m.w,m.h+60});
    canvas_shadow(a->pixels,b,nx(m.x),nx(m.y),nx(m.x+m.w),nx(m.y+m.h),12.f,0x000000u,150u);
    const uint32_t*frost=fx_frost(a);
    if(frost)frost_fill(a,m,AERO_CORNER,frost);
    canvas_rounded(a->pixels,b,nx(m.x),nx(m.y),nx(m.x+m.w),nx(m.y+m.h),12.f,0x2d5a8cu,0x0f2a4du,150);
    glass_sheen(a,m,AERO_CORNER,0xffffffu,40u);
    aero_rims(a,m,AERO_CORNER,0x000000u,180u,0xffffffu,150u,60u);
    /* the left column: white, the windows (the one in use lit), the programs, All tools */
    Rect left={m.x+12,m.y+12,CW*58/100,m.h-24};
    canvas_rounded(a->pixels,b,nx(left.x),nx(left.y),nx(left.x+left.w),nx(left.y+left.h),4.5f,0xffffffu,0xffffffu,255);
    glass_edge(a,left,3,2,0,0x5c6f87u,230u,230u);
    int y=left.y+12;
    for(int n=0;n<W7_MENU_LEFT;n++){
        Rect row={left.x+8,y,left.w-16,row_h};int id=A_W7_MENU+n;bool all=n==W7_MENU_LEFT-1;
        bool current=n<TAB_COUNT&&!w->desktop&&a->shell.tab==w7_menu[n].window;
        if(pressed(a,id)||current)aero_select(a,row,3,pressed(a,id));
        if(all){
            float s=(float)nx(8),cx=(float)nx(row.x+28),cy=(float)nx(row.y+row.h/2);const float tri[6]={cx-s*.5f,cy-s,cx-s*.5f,cy+s,cx+s*.6f,cy};
            canvas_triangle(a->pixels,b,tri,.8f,0x1e2a38u);
            text(a,row.x+56,row.y+16,0,0x000000u,w7_menu[n].label);
        }else{
            Rect chip={row.x+6,row.y+(row.h-52)/2,52,52};
            /* the theme's icon of each, a glyph on a chip when it has none */
            if(!(n<TAB_COUNT&&w7_window_picture(a,w7_menu[n].window,chip.x+chip.w/2,chip.y+chip.h/2,52))&&!w7_icon_box(a,w7_menu[n].glyph,chip,true)){
                aero_gloss_fill(a,chip,6,450,0xfdfeffu,0xeaf3fcu,0xd3e3f4u,0xe0ebf7u,255u);
                aero_rims(a,chip,6,0x8fa6bfu,200u,0xffffffu,200u,100u);
                icon(a,w7_menu[n].glyph,chip.x+10,chip.y+10,32,ORANGE);
            }
            text(a,row.x+74,row.y+16,0,0x000000u,w7_menu[n].label);
        }
        register_button(a,row,id,true,0);
        y+=row.h;
        if(n==3||n==7){canvas_rect(a->pixels,b,nx(left.x+16),nx(y+sep/2-1),nx(left.x+left.w-16),nx(y+sep/2-1)+2,0xd5dfe5u,255);y+=sep;}
    }
    /* the right column: the picture over the menu's edge, the name, the links in white on the glass, Power */
    Rect right={left.x+left.w+12,m.y+16,m.x+m.w-(left.x+left.w+12)-12,m.h-32};
    w7_picture_frame(a,right.x+right.w/2,m.y-6,112);
    {bool glow=aero_text_glow;aero_text_glow=true;raw_text(true);
     ellipsis(a,right.x+10,m.y+62,right.w-20,1,0xffffffu,"Recovery");raw_text(false);aero_text_glow=glow;}
    y=m.y+120;
    for(int n=W7_MENU_LEFT;n<W7_MENU_POWER;n++){
        Rect row={right.x,y,right.w,row_h-4};int id=A_W7_MENU+n;
        if(pressed(a,id)){canvas_rounded(a->pixels,b,nx(row.x),nx(row.y),nx(row.x+row.w),nx(row.y+row.h),4.5f,0xffffffu,0xbcd4ecu,110);glass_edge(a,row,3,2,0,0xffffffu,170u,90u);}
        ellipsis(a,row.x+13,row.y+15,row.w-20,0,0x000000u,w7_menu[n].label);
        ellipsis(a,row.x+12,row.y+14,row.w-20,0,0xffffffu,w7_menu[n].label);
        register_button(a,row,id,true,0);
        y+=row_h;
    }
    /* Power: Windows 7's Shut down button, its arrow at the right (here the page of power: restart, off, modes) */
    Rect off={right.x+4,m.y+m.h-84,right.w-8,60};bool down=pressed(a,A_W7_MENU+W7_MENU_POWER);
    aero_gloss_fill(a,off,4,500,down?0xa9c4e2u:0x8aa3c0u,down?0x6f8fb4u:0x5e7898u,down?0x3a5a80u:0x33465fu,down?0x4c6d93u:0x40587au,255u);
    aero_rims(a,off,4,0x0d1520u,255u,0xffffffu,110u,40u);
    {int ax=off.x+off.w-40;canvas_rect(a->pixels,b,nx(ax),nx(off.y+8),nx(ax)+2,nx(off.y+off.h-8),0x0d1520u,200);canvas_rect(a->pixels,b,nx(ax)+2,nx(off.y+8),nx(ax)+4,nx(off.y+off.h-8),0xffffffu,60);
     float s=(float)nx(7),cx=(float)nx(ax+20),cy=(float)nx(off.y+off.h/2);const float tri[6]={cx-s*.45f,cy-s,cx-s*.45f,cy+s,cx+s*.6f,cy};canvas_triangle(a->pixels,b,tri,.8f,0xffffffu);
     Rect label={off.x,off.y,off.w-40,off.h};centered(a,(Rect){label.x+1,label.y+1,label.w,label.h},0,0x000000u,w7_menu[W7_MENU_POWER].label);centered(a,label,0,0xffffffu,w7_menu[W7_MENU_POWER].label);}
    register_button(a,off,A_W7_MENU+W7_MENU_POWER,true,0);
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
    if(n<0||n>=W7_MENU_ITEMS||!w7_menu[n].label)return;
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
        /* the tab's window; its first page when it is the one in use, as a tab does */
        if(a->shell.tab==t){tab_go(a,t);a->dirty=true;return true;}
        w7_open(a,t,true);return true;}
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
