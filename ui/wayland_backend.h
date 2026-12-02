/* SPDX-License-Identifier: MIT
 * Wayland output/input adapter for the existing recovery UI.
 * This translation unit is unprivileged; the compositor owns DRM and evdev.
 * wl_shm buffers remain immutable until wl_buffer.release.
 */
#ifndef MAINLINE_WAYLAND_BACKEND_H
#define MAINLINE_WAYLAND_BACKEND_H
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>
#include <xkbcommon/xkbcommon-compose.h>
#include <locale.h>
#include "wayland_profile.h"
#include "wayland_layout.h"
#include "xdg-shell-client-protocol.h"
#include "wlr-layer-shell-client-protocol.h"
#include "wlr-foreign-toplevel-client-protocol.h"

#define MS_WL_WINDOWS 64
#define MS_WL_BUFFERS 3
#define MS_WL_OUTPUTS 8
typedef struct {
    struct wl_buffer *buffer;
    uint32_t *pixels;
    size_t bytes;
    int width,height;
    bool busy;
} ShellWlBuffer;
typedef struct {
    struct zwlr_foreign_toplevel_handle_v1 *handle;
    char title[256],app_id[192];
    bool active;uint32_t id;
} ShellWlWindow;
typedef struct {
    struct wl_output *handle;
    uint32_t name;
    int scale,transform;
    char connector[64];
    bool entered;
} ShellWlOutput;
typedef struct {
    App *app;
    ShellLayout layout;
    struct wl_display *display;
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct xdg_wm_base *wm;
    struct wl_seat *seat;
    struct wl_pointer *pointer;
    struct wl_keyboard *keyboard;
    struct wl_touch *touch;
    struct zwlr_layer_shell_v1 *layer_shell;
    struct zwlr_foreign_toplevel_manager_v1 *toplevel_manager;
    struct wl_surface *surface;
    struct xdg_surface *xdg_surface;
    struct xdg_toplevel *xdg_toplevel;
    struct zwlr_layer_surface_v1 *layer_surface;
    struct wl_callback *frame;
    struct wl_callback *motion_probe;
    uint64_t last_visible,frame_requested,probe_requested;
    int motion_transform;
    bool motion_visible;
    struct xkb_context *xkb;
    struct xkb_keymap *keymap;
    struct xkb_state *keys;
    struct xkb_compose_table *compose_table;
    struct xkb_compose_state *compose;
    ShellWlBuffer buffers[MS_WL_BUFFERS];
    ShellWlWindow windows[MS_WL_WINDOWS];
    ShellWlOutput outputs[MS_WL_OUTPUTS];int scale;
    unsigned compositor_version,layer_version;
    uint32_t compositor_name,shm_name,wm_name,seat_name,next_window_id;
    int width,height,vx,vy,vw,vh,touch_id,touch_x,touch_y;
    unsigned touch_count;bool touch_blocked;
    int repeat_rate,repeat_delay;
    uint32_t repeat_key;
    uint64_t repeat_at;
    double pointer_x,pointer_y,axis;
    bool configured,ready,closed,pointer_inside,pointer_pressed,overlay;
    unsigned submitted,released,callbacks;
    char pid_path[PATH_LEN];
    int pid_fd;
} ShellWayland;
static ShellWayland shell_wl={.touch_id=-1,.pid_fd=-1};
static volatile sig_atomic_t shell_wl_toggle, shell_wl_home, shell_wl_apps;

static bool shell_wl_is_ours(const ShellWlWindow *w){
    return !strcmp(w->app_id,"org.dodaskot.MainlineShell");
}
static ShellWlWindow *shell_wl_window(int index){
    if(index<0)return NULL;
    for(int n=0;n<MS_WL_WINDOWS;n++){
        ShellWlWindow*w=&shell_wl.windows[n];
        if(w->handle&&!shell_wl_is_ours(w)){if(index==0)return w;index--;}
    }
    return NULL;
}
static int wayland_window_count(void){
    int count=0;for(int n=0;n<MS_WL_WINDOWS;n++)if(shell_wl.windows[n].handle&&!shell_wl_is_ours(&shell_wl.windows[n]))count++;
    return count;
}
static const char*wayland_window_title(int index){
    ShellWlWindow*w=shell_wl_window(index);return w?(w->title[0]?w->title:(w->app_id[0]?w->app_id:"Application")):"";
}
static const char*wayland_window_app_id(int index){
    ShellWlWindow*w=shell_wl_window(index);return w?w->app_id:"";
}
static uint32_t wayland_window_id(int index){ShellWlWindow*w=shell_wl_window(index);return w?w->id:0;}
static bool wayland_window_activate_id(uint32_t id){
    if(!id)return false;
    for(int n=0;n<wayland_window_count();n++)if(wayland_window_id(n)==id)return wayland_window_activate(n);
    return false;
}
static bool wayland_window_close_id(uint32_t id){
    if(!id)return false;
    for(int n=0;n<wayland_window_count();n++)if(wayland_window_id(n)==id)return wayland_window_close(n);
    return false;
}
static bool wayland_has_window_management(void){return shell_wl.toplevel_manager!=NULL;}
static void shell_wl_layer_keyboard(bool overlay){
    if(!shell_wl.layer_surface)return;
    unsigned mode=overlay?ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE:
        (shell_wl.layer_version>=4?ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND:ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
    zwlr_layer_surface_v1_set_keyboard_interactivity(shell_wl.layer_surface,mode);
}
static void wayland_home_hide(void){
    ShellWayland*w=&shell_wl;
    if(!w->layer_surface||!w->overlay||w->layer_version<2)return;
    w->overlay=false;
    zwlr_layer_surface_v1_set_layer(w->layer_surface,ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND);
    shell_wl_layer_keyboard(false);wl_surface_commit(w->surface);wl_display_flush(w->display);
}
static bool wayland_window_activate(int index){
    ShellWlWindow*w=shell_wl_window(index);if(!w||!shell_wl.seat)return false;
    wayland_home_hide();
    zwlr_foreign_toplevel_handle_v1_unset_minimized(w->handle);
    zwlr_foreign_toplevel_handle_v1_activate(w->handle,shell_wl.seat);
    wl_display_flush(shell_wl.display);return true;
}
static bool wayland_window_close(int index){
    ShellWlWindow*w=shell_wl_window(index);if(!w)return false;
    zwlr_foreign_toplevel_handle_v1_close(w->handle);wl_display_flush(shell_wl.display);return true;
}
static void shell_wl_windows_changed(bool layout){
    if(!shell_wl.app)return;
    shell_wl.app->dirty=true;
    if(layout){cancel_pointer(shell_wl.app);shell_wl.app->button_count=0;}
}
static void shell_wl_window_title_event(void*data,struct zwlr_foreign_toplevel_handle_v1*handle,const char*title){
    (void)handle;ShellWlWindow*w=data;copy(w->title,sizeof(w->title),title);shell_wl_windows_changed(false);
}
static void shell_wl_window_app_event(void*data,struct zwlr_foreign_toplevel_handle_v1*handle,const char*app){
    (void)handle;ShellWlWindow*w=data;copy(w->app_id,sizeof(w->app_id),app);shell_wl_windows_changed(true);
}
static void shell_wl_window_output(void*data,struct zwlr_foreign_toplevel_handle_v1*handle,struct wl_output*output){
    (void)data;(void)handle;(void)output;
}
static void shell_wl_window_state(void*data,struct zwlr_foreign_toplevel_handle_v1*handle,struct wl_array*states){
    (void)handle;ShellWlWindow*w=data;w->active=false;uint32_t*state;
    wl_array_for_each(state,states)if(*state==ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED)w->active=true;
    shell_wl_windows_changed(false);
}
static void shell_wl_window_done(void*data,struct zwlr_foreign_toplevel_handle_v1*handle){(void)data;(void)handle;shell_wl_windows_changed(false);}
static void shell_wl_window_closed(void*data,struct zwlr_foreign_toplevel_handle_v1*handle){
    ShellWlWindow*w=data;zwlr_foreign_toplevel_handle_v1_destroy(handle);memset(w,0,sizeof(*w));shell_wl_windows_changed(true);
}
static void shell_wl_window_parent(void*data,struct zwlr_foreign_toplevel_handle_v1*handle,struct zwlr_foreign_toplevel_handle_v1*parent){
    (void)data;(void)handle;(void)parent;
}
static const struct zwlr_foreign_toplevel_handle_v1_listener shell_wl_window_listener={
    .title=shell_wl_window_title_event,.app_id=shell_wl_window_app_event,
    .output_enter=shell_wl_window_output,.output_leave=shell_wl_window_output,
    .state=shell_wl_window_state,.done=shell_wl_window_done,.closed=shell_wl_window_closed,.parent=shell_wl_window_parent
};
static void shell_wl_toplevel(void*data,struct zwlr_foreign_toplevel_manager_v1*manager,struct zwlr_foreign_toplevel_handle_v1*handle){
    (void)data;(void)manager;
    for(int n=0;n<MS_WL_WINDOWS;n++)if(!shell_wl.windows[n].handle){
        ShellWlWindow*w=&shell_wl.windows[n];w->handle=handle;w->id=++shell_wl.next_window_id;if(!w->id)w->id=++shell_wl.next_window_id;zwlr_foreign_toplevel_handle_v1_add_listener(handle,&shell_wl_window_listener,w);
        shell_wl_windows_changed(true);return;
    }
    zwlr_foreign_toplevel_handle_v1_destroy(handle);
}
static void shell_wl_toplevel_finished(void*data,struct zwlr_foreign_toplevel_manager_v1*manager){
    (void)data;zwlr_foreign_toplevel_manager_v1_destroy(manager);shell_wl.toplevel_manager=NULL;shell_wl_windows_changed(true);
}
static const struct zwlr_foreign_toplevel_manager_v1_listener shell_wl_toplevel_listener={
    .toplevel=shell_wl_toplevel,.finished=shell_wl_toplevel_finished
};

/* Surface sizes/input are logical; the SHM buffers follow the output's
 * integer scale, preserving the existing native canvas on HiDPI phones. */
static void shell_wl_scale_update(void){
    ShellWayland*w=&shell_wl;int scale=1;
    if(w->compositor_version>=3)for(int n=0;n<MS_WL_OUTPUTS;n++)if(w->outputs[n].entered&&w->outputs[n].scale>scale)scale=w->outputs[n].scale;
    while(scale>1&&((int64_t)w->width*scale>8192||(int64_t)w->height*scale>8192||
          (uint64_t)w->width*w->height*(unsigned)scale*(unsigned)scale>16u*1024u*1024u))scale--;
    if(scale!=w->scale){w->scale=scale;if(w->app)w->app->dirty=true;}
}
static void shell_wl_output_geometry(void*data,struct wl_output*output,int32_t x,int32_t y,int32_t pw,int32_t ph,int32_t subpixel,const char*make,const char*model,int32_t transform){
    (void)output;(void)x;(void)y;(void)pw;(void)ph;(void)subpixel;(void)make;(void)model;
    ShellWlOutput *o=data;o->transform=transform;
}
static void shell_wl_output_mode(void*data,struct wl_output*output,uint32_t flags,int32_t width,int32_t height,int32_t refresh){
    (void)data;(void)output;(void)flags;(void)width;(void)height;(void)refresh;
}
static void shell_wl_output_done(void*data,struct wl_output*output){(void)data;(void)output;shell_wl_scale_update();}
static void shell_wl_output_scale(void*data,struct wl_output*output,int32_t scale){
    (void)output;ShellWlOutput*o=data;o->scale=scale<1?1:scale>8?8:scale;shell_wl_scale_update();
}
static void shell_wl_output_name(void *data,struct wl_output *output,const char *name){
    (void)output;ShellWlOutput *o=data;copy(o->connector,sizeof(o->connector),name);
}
static void shell_wl_output_description(void *data,struct wl_output *output,const char *description){
    (void)data;(void)output;(void)description;
}
static const struct wl_output_listener shell_wl_output_listener={
    .geometry=shell_wl_output_geometry,.mode=shell_wl_output_mode,.done=shell_wl_output_done,.scale=shell_wl_output_scale,
    .name=shell_wl_output_name,.description=shell_wl_output_description
};
static void shell_wl_release_output(struct wl_output *output){
    if(wl_output_get_version(output)>=WL_OUTPUT_RELEASE_SINCE_VERSION)wl_output_release(output);
    else wl_output_destroy(output);
}
static void shell_wl_surface_enter(void*data,struct wl_surface*surface,struct wl_output*output){
    (void)data;(void)surface;
    for(int n=0;n<MS_WL_OUTPUTS;n++)if(shell_wl.outputs[n].handle==output)shell_wl.outputs[n].entered=true;
    shell_wl_scale_update();
}
static void shell_wl_surface_leave(void*data,struct wl_surface*surface,struct wl_output*output){
    (void)data;(void)surface;
    for(int n=0;n<MS_WL_OUTPUTS;n++)if(shell_wl.outputs[n].handle==output)shell_wl.outputs[n].entered=false;
    shell_wl_scale_update();
}
static const struct wl_surface_listener shell_wl_surface_listener={.enter=shell_wl_surface_enter,.leave=shell_wl_surface_leave};

static void shell_wl_buffer_release(void*data,struct wl_buffer*buffer){
    (void)buffer;ShellWlBuffer*b=data;b->busy=false;shell_wl.released++;
}
static const struct wl_buffer_listener shell_wl_buffer_listener={.release=shell_wl_buffer_release};
static void shell_wl_buffer_free(ShellWlBuffer*b){
    if(b->buffer)wl_buffer_destroy(b->buffer);
    if(b->pixels)munmap(b->pixels,b->bytes);
    memset(b,0,sizeof(*b));
}
static ShellWlBuffer*shell_wl_buffer(void){
    ShellWayland*w=&shell_wl;errno=ENOMEM;
    int width=w->width*w->scale,height=w->height*w->scale;
    for(int n=0;n<MS_WL_BUFFERS;n++){
        ShellWlBuffer*b=&w->buffers[n];if(b->busy)continue;
        if(b->buffer&&(b->width!=width||b->height!=height))shell_wl_buffer_free(b);
        if(b->buffer)return b;
        size_t bytes=(size_t)width*(size_t)height*4u;
        int fd=memfd_create("mainline-shell-frame",MFD_CLOEXEC|MFD_ALLOW_SEALING);
        if(fd<0||ftruncate(fd,(off_t)bytes)<0){if(fd>=0)close(fd);return NULL;}
        (void)fcntl(fd,F_ADD_SEALS,F_SEAL_SHRINK|F_SEAL_GROW);
        void*p=mmap(NULL,bytes,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
        if(p==MAP_FAILED){close(fd);return NULL;}
        struct wl_shm_pool*pool=wl_shm_create_pool(w->shm,fd,(int)bytes);
        if(!pool){munmap(p,bytes);close(fd);return NULL;}
        b->buffer=wl_shm_pool_create_buffer(pool,0,width,height,width*4,WL_SHM_FORMAT_XRGB8888);
        wl_shm_pool_destroy(pool);close(fd);
        if(!b->buffer){munmap(p,bytes);return NULL;}
        b->pixels=p;b->bytes=bytes;b->width=width;b->height=height;
        wl_buffer_add_listener(b->buffer,&shell_wl_buffer_listener,b);return b;
    }
    errno=EAGAIN;return NULL;
}
static void shell_wl_frame_done(void*data,struct wl_callback*callback,uint32_t time){
    (void)data;(void)time;wl_callback_destroy(callback);shell_wl.frame=NULL;shell_wl.ready=true;shell_wl.callbacks++;
    shell_wl.last_visible=milliseconds();
}
static const struct wl_callback_listener shell_wl_frame_listener={.done=shell_wl_frame_done};

static void shell_wl_motion_probe_done(void *data,struct wl_callback *callback,uint32_t time){
    (void)time;ShellWayland *w=data;wl_callback_destroy(callback);
    w->motion_probe=NULL;w->last_visible=milliseconds();
}
static const struct wl_callback_listener shell_wl_motion_listener={.done=shell_wl_motion_probe_done};

/* A panel-mounted sensor cannot uniquely orient a surface spanning outputs. */
static const ShellWlOutput *shell_wl_motion_output(const ShellWayland *w){
    const ShellWlOutput *panel=NULL;
    unsigned outputs=0;
    for(int i=0;i<MS_WL_OUTPUTS;i++){
        const ShellWlOutput *o=&w->outputs[i];
        if(o->name)outputs++;
        if(!o->entered)continue;
        if(panel||g_str_has_prefix(o->connector,"HDMI-")||g_str_has_prefix(o->connector,"DP-")||
           g_str_has_prefix(o->connector,"DVI-")||g_str_has_prefix(o->connector,"VGA-"))return NULL;
        panel=o;
    }
    /* With multiple advertised displays, only Sway's internal-panel connector
     * names associate this surface with the chassis. A single virtual output
     * also serves rootless Android and nested compositor sessions. */
    if(panel&&outputs>1&&!g_str_has_prefix(panel->connector,"eDP-")&&
       !g_str_has_prefix(panel->connector,"LVDS-")&&!g_str_has_prefix(panel->connector,"DSI-"))return NULL;
    return panel;
}
static void shell_wl_motion(App *a){
    ShellWayland *w=&shell_wl;
    const ShellWlOutput *panel=shell_wl_motion_output(w);
    bool lit=ui_effects==FX_MAX||(gg.ready&&gg_readable());
    bool want=panel&&w->configured&&a->glass_motion&&lit&&glass_theme_profile()!=0&&!a->locked;
    int transform=panel?panel->transform:WL_OUTPUT_TRANSFORM_NORMAL;
    if(want&&desktop_motion_present()){
        /* Sway withholds callbacks for a covered, locked or powered-off surface.
         * During a still pose one callback-only commit checks visibility without
         * rendering pixels. A pending callback also wakes us when visibility returns. */
        uint64_t now=milliseconds();
        if(!w->frame&&!w->motion_probe&&now-w->last_visible>=700){
            w->motion_probe=wl_surface_frame(w->surface);
            wl_callback_add_listener(w->motion_probe,&shell_wl_motion_listener,w);
            w->probe_requested=now;wl_surface_commit(w->surface);
        }
        bool frame_overdue=w->frame&&now-w->frame_requested>=450;
        bool probe_overdue=w->motion_probe&&now-w->probe_requested>=450;
        want=w->last_visible&&!frame_overdue&&!probe_overdue;
    }
    if(shell_profile.enabled&&(want!=w->motion_visible||transform!=w->motion_transform))
        fprintf(stderr,"shell-profile motion gate=%d transform=%d\n",want,transform);
    w->motion_visible=want;w->motion_transform=transform;
    desktop_motion_tick(a,want,transform);
}
static bool shell_wl_size(int width,int height){
    ShellWayland*w=&shell_wl;
    if(width<=0)width=w->width;
    if(height<=0)height=w->height;
    if(width<1||height<1||width>8192||height>8192||(uint64_t)width*height>16u*1024u*1024u)return false;
    if(width!=w->width||height!=w->height){w->layout.count=0;cancel_pointer(w->app);w->app->dirty=true;}
    w->width=width;w->height=height;
    if((int64_t)width*CH<=(int64_t)height*CW){w->vw=width;w->vh=width*CH/CW;}
    else{w->vh=height;w->vw=height*CW/CH;}
    w->vx=(width-w->vw)/2;w->vy=(height-w->vh)/2;shell_wl_scale_update();
    return w->vw>0&&w->vh>0;
}
static bool shell_wl_position(double x,double y,int*px,int*py){
    ShellWayland*w=&shell_wl;
    /* The gesture begins at the physical output edge, including letterbox margins.
       Keep its coordinates continuous while it crosses reflowed content. */
    if(w->width>0&&w->height>0&&x>=0&&x<w->width&&
       ((y>=w->height-12&&y<w->height)||w->app->gesture==GESTURE_BOTTOM)){
        *px=(int)(x*CW/w->width);
        *py=(int)(fmax(0,fmin(w->height-1,y))*CH/w->height);
        return true;
    }
    if(w->layout.count){
        if(layout_position(&w->layout,x,y,px,py))return true;
        *px=(int)(fmax(0,fmin(w->width-1,x))*CW/w->width);
        *py=(int)(fmax(0,fmin(w->height-1,y))*CH/w->height);
        return x>=0&&x<w->width&&((y>=0&&y<12)||(y>=w->height-12&&y<w->height));
    }
    if(w->vw<=0||w->vh<=0)return false;
    bool inside=x>=w->vx&&y>=w->vy&&x<w->vx+w->vw&&y<w->vy+w->vh;
    int xx=(int)((x-w->vx)*CW/w->vw),yy=(int)((y-w->vy)*CH/w->vh);
    *px=xx<0?0:xx>=CW?CW-1:xx;*py=yy<0?0:yy>=CH?CH-1:yy;return inside;
}
static void shell_wl_pointer_location(double x,double y){
    ShellWayland*w=&shell_wl;App*a=w->app;w->pointer_x=x;w->pointer_y=y;a->now=milliseconds();
    bool inside=shell_wl_position(x,y,&a->mouse_x,&a->mouse_y);
    a->mouse_shown=inside;a->mouse_moved_at=a->now;a->last_activity=a->now;a->dirty=true;
    if(w->pointer_pressed)pointer(a,true,a->mouse_x,a->mouse_y,a->now);
}
static void shell_wl_pointer_enter(void*data,struct wl_pointer*p,uint32_t serial,struct wl_surface*surface,wl_fixed_t x,wl_fixed_t y){
    (void)data;(void)surface;shell_wl.pointer_inside=true;wl_pointer_set_cursor(p,serial,NULL,0,0);
    shell_wl_pointer_location(wl_fixed_to_double(x),wl_fixed_to_double(y));
}
static void shell_wl_pointer_leave(void*data,struct wl_pointer*p,uint32_t serial,struct wl_surface*surface){
    (void)data;(void)p;(void)serial;(void)surface;ShellWayland*w=&shell_wl;
    w->pointer_inside=w->pointer_pressed=false;w->app->mouse_down=false;w->app->mouse_shown=false;cancel_pointer(w->app);w->app->pointer_requires_release=false;
}
static void shell_wl_pointer_motion(void*data,struct wl_pointer*p,uint32_t time,wl_fixed_t x,wl_fixed_t y){
    profile_input();
    (void)data;(void)p;(void)time;shell_wl_pointer_location(wl_fixed_to_double(x),wl_fixed_to_double(y));
}
static void shell_wl_pointer_button(void*data,struct wl_pointer*p,uint32_t serial,uint32_t time,uint32_t button,uint32_t state){
    profile_input();
    (void)data;(void)p;(void)serial;(void)time;ShellWayland*w=&shell_wl;App*a=w->app;a->now=milliseconds();
    int x,y;bool inside=shell_wl_position(w->pointer_x,w->pointer_y,&x,&y);
    if(button==BTN_LEFT){
        if(state==WL_POINTER_BUTTON_STATE_PRESSED&&inside&&!a->pointer_down&&w->touch_count==0){
            w->pointer_pressed=true;a->mouse_down=true;pointer(a,true,x,y,a->now);
        }else if(state==WL_POINTER_BUTTON_STATE_RELEASED&&w->pointer_pressed){
            w->pointer_pressed=false;a->mouse_down=false;pointer(a,false,x,y,a->now);
        }
    }else if((button==BTN_RIGHT||button==BTN_SIDE)&&state==WL_POINTER_BUTTON_STATE_PRESSED&&inside)tap_action(a,A_NAV_BACK);
}
static void shell_wl_pointer_axis(void*data,struct wl_pointer*p,uint32_t time,uint32_t axis,wl_fixed_t value){
    profile_input();
    (void)data;(void)p;(void)time;if(axis!=WL_POINTER_AXIS_VERTICAL_SCROLL)return;
    shell_wl.axis+=wl_fixed_to_double(value)/10.;
    int notches=(int)shell_wl.axis;if(notches){shell_wl.axis-=notches;mouse_wheel(shell_wl.app,-notches);}
}
static const struct wl_pointer_listener shell_wl_pointer_listener={
    .enter=shell_wl_pointer_enter,.leave=shell_wl_pointer_leave,.motion=shell_wl_pointer_motion,
    .button=shell_wl_pointer_button,.axis=shell_wl_pointer_axis
};
static void shell_wl_touch_down(void*data,struct wl_touch*t,uint32_t serial,uint32_t time,struct wl_surface*surface,int32_t id,wl_fixed_t x,wl_fixed_t y){
    profile_input();
    (void)data;(void)t;(void)serial;(void)time;(void)surface;ShellWayland*w=&shell_wl;App*a=w->app;
    w->touch_count++;
    if(w->touch_count>1||a->mouse_down){
        w->touch_blocked=true;w->touch_id=-1;cancel_pointer(a);return;
    }
    int px,py;if(!shell_wl_position(wl_fixed_to_double(x),wl_fixed_to_double(y),&px,&py))return;
    w->touch_id=id;w->touch_x=px;w->touch_y=py;a->now=milliseconds();a->touch_seen=true;a->mouse_shown=false;pointer(a,true,px,py,a->now);
}
static void shell_wl_touch_up(void*data,struct wl_touch*t,uint32_t serial,uint32_t time,int32_t id){
    profile_input();
    (void)data;(void)t;(void)serial;(void)time;ShellWayland*w=&shell_wl;App*a=w->app;
    if(w->touch_count)w->touch_count--;
    if(w->touch_id==id&&!w->touch_blocked){
        w->touch_id=-1;a->now=milliseconds();pointer(a,false,w->touch_x,w->touch_y,a->now);
    }
    if(!w->touch_count){w->touch_blocked=false;w->touch_id=-1;a->pointer_requires_release=false;}
}
static void shell_wl_touch_motion(void*data,struct wl_touch*t,uint32_t time,int32_t id,wl_fixed_t x,wl_fixed_t y){
    profile_input();
    (void)data;(void)t;(void)time;ShellWayland*w=&shell_wl;if(w->touch_id!=id||w->touch_blocked)return;
    shell_wl_position(wl_fixed_to_double(x),wl_fixed_to_double(y),&w->touch_x,&w->touch_y);
    w->app->now=milliseconds();pointer(w->app,true,w->touch_x,w->touch_y,w->app->now);
}
static void shell_wl_touch_frame(void*data,struct wl_touch*t){(void)data;(void)t;}
static void shell_wl_touch_cancel(void*data,struct wl_touch*t){
    (void)data;(void)t;shell_wl.touch_id=-1;shell_wl.touch_count=0;shell_wl.touch_blocked=false;
    cancel_pointer(shell_wl.app);shell_wl.app->pointer_requires_release=false;
}
static const struct wl_touch_listener shell_wl_touch_listener={
    .down=shell_wl_touch_down,.up=shell_wl_touch_up,.motion=shell_wl_touch_motion,.frame=shell_wl_touch_frame,.cancel=shell_wl_touch_cancel
};

#include "desktop_system.h"
#include "desktop_accessibility.h"

/* Wayland virtual keyboards can assign any XKB symbol to an arbitrary keycode.
 * Only translated command keys enter the shared UI's evdev command dispatcher. */
static uint32_t shell_wl_command_key(xkb_keysym_t symbol){
    static const struct { xkb_keysym_t symbol; uint32_t key; } commands[]={
        {XKB_KEY_Return,KEY_ENTER},{XKB_KEY_KP_Enter,KEY_KPENTER},{XKB_KEY_BackSpace,KEY_BACKSPACE},
        {XKB_KEY_Tab,KEY_TAB},{XKB_KEY_ISO_Left_Tab,KEY_TAB},{XKB_KEY_Escape,KEY_ESC},{XKB_KEY_space,KEY_SPACE},
        {XKB_KEY_Left,KEY_LEFT},{XKB_KEY_Right,KEY_RIGHT},{XKB_KEY_Up,KEY_UP},{XKB_KEY_Down,KEY_DOWN},
        {XKB_KEY_Home,KEY_HOME},{XKB_KEY_End,KEY_END},{XKB_KEY_Page_Up,KEY_PAGEUP},{XKB_KEY_Page_Down,KEY_PAGEDOWN},
        {XKB_KEY_Delete,KEY_DELETE},{XKB_KEY_Insert,KEY_INSERT},{XKB_KEY_F12,KEY_F12},
        {XKB_KEY_Shift_L,KEY_LEFTSHIFT},{XKB_KEY_Shift_R,KEY_RIGHTSHIFT},{XKB_KEY_Control_L,KEY_LEFTCTRL},
        {XKB_KEY_Control_R,KEY_RIGHTCTRL},{XKB_KEY_Alt_L,KEY_LEFTALT},{XKB_KEY_Alt_R,KEY_RIGHTALT},
        {XKB_KEY_Caps_Lock,KEY_CAPSLOCK},{XKB_KEY_c,KEY_C},{XKB_KEY_C,KEY_C},{XKB_KEY_v,KEY_V},{XKB_KEY_V,KEY_V},
        {XKB_KEY_XF86AudioRaiseVolume,KEY_VOLUMEUP},{XKB_KEY_XF86AudioLowerVolume,KEY_VOLUMEDOWN},
        {XKB_KEY_XF86AudioPlay,KEY_PLAYPAUSE},{XKB_KEY_XF86AudioNext,KEY_NEXTSONG},{XKB_KEY_XF86AudioPrev,KEY_PREVIOUSSONG}
    };
    for(size_t n=0;n<sizeof(commands)/sizeof(commands[0]);n++)
        if(commands[n].symbol==symbol)return commands[n].key;
    return KEY_RESERVED;
}

static void shell_wl_key_text(uint32_t raw_key,bool pressed){
    ShellWayland*w=&shell_wl;App*a=w->app;a->now=milliseconds();a->last_activity=a->now;
    xkb_keysym_t symbol=w->keys?xkb_state_key_get_one_sym(w->keys,raw_key+8):XKB_KEY_NoSymbol;
    uint32_t key=w->keys?shell_wl_command_key(symbol):raw_key;
    bool editing=a->screen==TERMINAL||a->screen==FILE_EDIT||a->screen==FILE_PROMPT||
                 (a->screen==WEB_BROWSER&&a->web_mode)||(a->kb_drawn&&!desktop_apps_visible(a));
    if((!editing||a->qs.visible)&&!(a->hw_mods&(HW_CTRL|HW_ALT))){
        if(key==KEY_TAB){
            if(pressed&&a->button_count){
                cancel_pointer(a);
                int step=(a->hw_mods&HW_SHIFT)?-1:1;
                int f=a->focus<0?(step<0?0:-1):a->focus;
                for(int n=0;n<a->button_count;n++){
                    f=(f+step+a->button_count)%a->button_count;
                    if(a->buttons[f].enabled){a->focus=f;a->dirty=true;break;}
                }
            }
            return;
        }
        if(a->focus>=0&&a->focus<a->button_count&&(key==KEY_ENTER||key==KEY_KPENTER||key==KEY_SPACE)){
            Button *button=&a->buttons[a->focus];
            if(button->enabled){
                Rect r=button->r;
                pointer(a,pressed,r.x+r.w/2,r.y+r.h/2,a->now);
            }
            return;
        }
    }
    if(desktop_apps_visible(a)){
        if(key==KEY_BACKSPACE){if(pressed)action(a,A_KB_BACKSPACE);return;}
        if((key==KEY_ENTER||key==KEY_KPENTER)&&desktop_state.query[0]&&a->focus<0){
            if(pressed&&desktop_state.count&&!desktop_state.pid)action(a,D_APP);
            return;
        }
    }
    if(!pressed){if(!hw_modifier(key))key_event(a,key,0);return;}
    if(hw_modifier(key)||key==KEY_CAPSLOCK)return;
    if(key==KEY_F12){tap_action(a,A_NAV_HOME);return;}
    if(!w->keys){key_event(a,key,1);return;}
    bool ctrl=xkb_state_mod_name_is_active(w->keys,XKB_MOD_NAME_CTRL,XKB_STATE_MODS_EFFECTIVE)>0;
    bool alt=xkb_state_mod_name_is_active(w->keys,XKB_MOD_NAME_ALT,XKB_STATE_MODS_EFFECTIVE)>0;
    if(ctrl&&!alt&&(a->screen==FILE_EDIT||a->screen==FILE_TEXT)&&(key==KEY_C||key==KEY_V)){
        clipboard_start(a,key==KEY_V);return;
    }
    uint32_t cp=xkb_state_key_get_utf32(w->keys,raw_key+8);
    bool special=key==KEY_ENTER||key==KEY_KPENTER||key==KEY_BACKSPACE||key==KEY_TAB||key==KEY_ESC||
        key==KEY_LEFT||key==KEY_RIGHT||key==KEY_UP||key==KEY_DOWN||key==KEY_HOME||key==KEY_END||
        key==KEY_PAGEUP||key==KEY_PAGEDOWN||key==KEY_DELETE||key==KEY_INSERT;
    if(special){key_event(a,key,1);return;}
    char bytes[128]={0};int n=xkb_state_key_get_utf8(w->keys,raw_key+8,bytes,sizeof(bytes));
    if(w->compose&&!ctrl&&!alt){
        xkb_compose_state_feed(w->compose,symbol);
        enum xkb_compose_status status=xkb_compose_state_get_status(w->compose);
        if(status==XKB_COMPOSE_COMPOSING)return;
        if(status==XKB_COMPOSE_COMPOSED){
            n=xkb_compose_state_get_utf8(w->compose,bytes,sizeof(bytes));cp=xkb_keysym_to_utf32(xkb_compose_state_get_one_sym(w->compose));xkb_compose_state_reset(w->compose);
        }else if(status==XKB_COMPOSE_CANCELLED){xkb_compose_state_reset(w->compose);return;}
    }
    if(a->screen==TERMINAL&&terminal_input_ready(a)&&n>0&&n<(int)sizeof(bytes)){
        if(alt)terminal_queue(a,"\033",1);
        terminal_queue(a,bytes,(size_t)n);a->dirty=true;return;
    }
    if(!ctrl&&!alt&&desktop_apps_visible(a)&&n>0&&n<(int)sizeof(bytes)){
        const char *part=bytes;
        while(*part)desktop_search_append(a,utf8_next(&part));
        return;
    }
    if(!ctrl&&!alt&&cp>=32&&(a->kb_drawn||(a->screen==WEB_BROWSER&&a->web_mode))){
        hw_type_character(a,cp);a->dirty=true;return;
    }
    if(!ctrl&&!alt&&cp>=32&&a->screen==WEB_BROWSER&&web_page_shown(a)){
        char message[6]="T";message[1+utf8_encode(cp,message+1)]=0;web_send(a,message);return;
    }
    if(key&&(cp<32||ctrl||alt))key_event(a,key,1);
}
static void shell_wl_keymap(void*data,struct wl_keyboard*k,uint32_t format,int32_t fd,uint32_t size){
    (void)data;(void)k;ShellWayland*w=&shell_wl;
    if(format!=WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1||size<1||size>16u*1024u*1024u){close(fd);return;}
    char*map=mmap(NULL,size,PROT_READ,MAP_PRIVATE,fd,0);close(fd);if(map==MAP_FAILED)return;
    struct xkb_keymap*keymap=NULL;if(map[size-1]==0)keymap=xkb_keymap_new_from_string(w->xkb,map,XKB_KEYMAP_FORMAT_TEXT_V1,XKB_KEYMAP_COMPILE_NO_FLAGS);
    munmap(map,size);if(!keymap)return;
    struct xkb_state*state=xkb_state_new(keymap);if(!state){xkb_keymap_unref(keymap);return;}
    if(w->keys)xkb_state_unref(w->keys);
    if(w->keymap)xkb_keymap_unref(w->keymap);
    w->keymap=keymap;w->keys=state;w->repeat_at=0;if(w->compose)xkb_compose_state_reset(w->compose);
}
static void shell_wl_keyboard_enter(void*data,struct wl_keyboard*k,uint32_t serial,struct wl_surface*s,struct wl_array*keys){
    (void)data;(void)k;(void)serial;(void)s;(void)keys;shell_wl.repeat_at=0;
}
static void shell_wl_keyboard_leave(void*data,struct wl_keyboard*k,uint32_t serial,struct wl_surface*s){
    (void)data;(void)k;(void)serial;(void)s;shell_wl.repeat_at=0;shell_wl.app->hw_mods=0;if(shell_wl.compose)xkb_compose_state_reset(shell_wl.compose);
}
/* Browser chrome handles these once per physical key press, before text input or repeat. */
static bool shell_wl_browser_shortcut(ShellWayland*w,uint32_t raw_key){
    App*a=w->app;
    if(!w->keys||a->screen!=WEB_BROWSER||a->web_page||a->web_menu||a->web_grid||
       a->qs.visible||a->locked||a->display_input_blocked||a->soft_blanked)return false;
    if(xkb_state_mod_name_is_active(w->keys,XKB_MOD_NAME_LOGO,XKB_STATE_MODS_EFFECTIVE)>0)return false;

    xkb_keysym_t sym=xkb_keysym_to_lower(xkb_state_key_get_one_sym(w->keys,raw_key+8));
    int id=0;
    if(a->hw_mods==HW_CTRL){
        if(sym==XKB_KEY_t)id=A_WEB_NEW_TAB;
        if(sym==XKB_KEY_w)id=A_WEB_TAB_CLOSE+a->web_tab;
        if(sym==XKB_KEY_r)id=A_WEB_RELOAD;
    }else if(a->hw_mods==HW_ALT){
        if(sym==XKB_KEY_Left&&a->web_can_back)id=A_WEB_HISTORY;
        if(sym==XKB_KEY_Right&&a->web_can_forward)id=A_WEB_FORWARD;
    }else if(!a->hw_mods&&sym==XKB_KEY_F5)id=A_WEB_RELOAD;
    if(!id||(id==A_WEB_RELOAD&&!web_page_shown(a)))return false;

    a->last_activity=a->now=milliseconds();
    int previous_tabs=a->web_tab_count;
    action(a,id);
    if(id==A_WEB_NEW_TAB&&a->web_tab_count>previous_tabs)action(a,A_WEB_ADDRESS);
    a->dirty=true;
    return true;
}
static void shell_wl_keyboard_key(void*data,struct wl_keyboard*k,uint32_t serial,uint32_t time,uint32_t key,uint32_t state){
    profile_input();
    (void)data;(void)k;(void)serial;(void)time;ShellWayland*w=&shell_wl;bool pressed=state==WL_KEYBOARD_KEY_STATE_PRESSED;
    if(pressed&&shell_wl_browser_shortcut(w,key)){w->repeat_at=0;return;}
    shell_wl_key_text(key,pressed);
    if(pressed&&w->keymap&&w->repeat_rate>0&&xkb_keymap_key_repeats(w->keymap,key+8)){w->repeat_key=key;w->repeat_at=milliseconds()+(unsigned)w->repeat_delay;}
    else if(!pressed&&key==w->repeat_key)w->repeat_at=0;
}
static void shell_wl_keyboard_modifiers(void*data,struct wl_keyboard*k,uint32_t serial,uint32_t depressed,uint32_t latched,uint32_t locked,uint32_t group){
    (void)data;(void)k;(void)serial;ShellWayland*w=&shell_wl;if(!w->keys)return;
    xkb_state_update_mask(w->keys,depressed,latched,locked,0,0,group);
    w->app->hw_mods=(xkb_state_mod_name_is_active(w->keys,XKB_MOD_NAME_SHIFT,XKB_STATE_MODS_EFFECTIVE)>0?HW_SHIFT:0)|
        (xkb_state_mod_name_is_active(w->keys,XKB_MOD_NAME_CTRL,XKB_STATE_MODS_EFFECTIVE)>0?HW_CTRL:0)|
        (xkb_state_mod_name_is_active(w->keys,XKB_MOD_NAME_ALT,XKB_STATE_MODS_EFFECTIVE)>0?HW_ALT:0);
}
static void shell_wl_keyboard_repeat(void*data,struct wl_keyboard*k,int32_t rate,int32_t delay){
    (void)data;(void)k;shell_wl.repeat_rate=rate<0?0:rate>60?60:rate;shell_wl.repeat_delay=delay<0?0:delay>5000?5000:delay;if(!shell_wl.repeat_rate)shell_wl.repeat_at=0;
}
static const struct wl_keyboard_listener shell_wl_keyboard_listener={
    .keymap=shell_wl_keymap,.enter=shell_wl_keyboard_enter,.leave=shell_wl_keyboard_leave,
    .key=shell_wl_keyboard_key,.modifiers=shell_wl_keyboard_modifiers,.repeat_info=shell_wl_keyboard_repeat
};
static void shell_wl_seat_capabilities(void*data,struct wl_seat*seat,uint32_t caps){
    (void)data;ShellWayland*w=&shell_wl;
    if((caps&WL_SEAT_CAPABILITY_POINTER)&&!w->pointer){w->pointer=wl_seat_get_pointer(seat);wl_pointer_add_listener(w->pointer,&shell_wl_pointer_listener,w);}
    else if(!(caps&WL_SEAT_CAPABILITY_POINTER)&&w->pointer){wl_pointer_destroy(w->pointer);w->pointer=NULL;w->pointer_pressed=false;cancel_pointer(w->app);}
    if((caps&WL_SEAT_CAPABILITY_KEYBOARD)&&!w->keyboard){w->keyboard=wl_seat_get_keyboard(seat);wl_keyboard_add_listener(w->keyboard,&shell_wl_keyboard_listener,w);}
    else if(!(caps&WL_SEAT_CAPABILITY_KEYBOARD)&&w->keyboard){wl_keyboard_destroy(w->keyboard);w->keyboard=NULL;w->repeat_at=0;w->app->hw_mods=0;}
    if((caps&WL_SEAT_CAPABILITY_TOUCH)&&!w->touch){w->touch=wl_seat_get_touch(seat);wl_touch_add_listener(w->touch,&shell_wl_touch_listener,w);}
    else if(!(caps&WL_SEAT_CAPABILITY_TOUCH)&&w->touch){wl_touch_destroy(w->touch);w->touch=NULL;shell_wl_touch_cancel(NULL,NULL);}
}
static void shell_wl_seat_name(void*data,struct wl_seat*seat,const char*name){(void)data;(void)seat;(void)name;}
static const struct wl_seat_listener shell_wl_seat_listener={.capabilities=shell_wl_seat_capabilities,.name=shell_wl_seat_name};
static void shell_wl_wm_ping(void*data,struct xdg_wm_base*wm,uint32_t serial){(void)data;xdg_wm_base_pong(wm,serial);}
static const struct xdg_wm_base_listener shell_wl_wm_listener={.ping=shell_wl_wm_ping};
static void shell_wl_global(void*data,struct wl_registry*r,uint32_t name,const char*interface,uint32_t version){
    (void)data;ShellWayland*w=&shell_wl;
    if(!strcmp(interface,wl_compositor_interface.name)&&!w->compositor){w->compositor_name=name;w->compositor_version=version<4?version:4;w->compositor=wl_registry_bind(r,name,&wl_compositor_interface,w->compositor_version);}
    else if(shell_profile.enabled&&!strcmp(interface,wp_presentation_interface.name)&&!shell_profile.presentation){
        shell_profile.presentation=wl_registry_bind(r,name,&wp_presentation_interface,1);
        wp_presentation_add_listener(shell_profile.presentation,&profile_listener,NULL);
    }
    else if(!strcmp(interface,wl_shm_interface.name)&&!w->shm){w->shm_name=name;w->shm=wl_registry_bind(r,name,&wl_shm_interface,1);}
    else if(!strcmp(interface,wl_output_interface.name)){
        for(int n=0;n<MS_WL_OUTPUTS;n++)if(!w->outputs[n].handle){
            ShellWlOutput*o=&w->outputs[n];o->name=name;o->scale=1;
            o->handle=wl_registry_bind(r,name,&wl_output_interface,version<4?version:4);
            wl_output_add_listener(o->handle,&shell_wl_output_listener,o);break;
        }
    }
    else if(!strcmp(interface,xdg_wm_base_interface.name)&&!w->wm){w->wm_name=name;w->wm=wl_registry_bind(r,name,&xdg_wm_base_interface,1);xdg_wm_base_add_listener(w->wm,&shell_wl_wm_listener,w);}
    else if(!strcmp(interface,wl_seat_interface.name)&&!w->seat){
        /* Version 4 avoids pointer frame events; keyboard repeat_info starts at v4. */
        w->seat_name=name;w->seat=wl_registry_bind(r,name,&wl_seat_interface,version<4?version:4);wl_seat_add_listener(w->seat,&shell_wl_seat_listener,w);
    }else if(!strcmp(interface,zwlr_layer_shell_v1_interface.name)&&!w->layer_shell){
        w->layer_version=version<4?version:4;w->layer_shell=wl_registry_bind(r,name,&zwlr_layer_shell_v1_interface,w->layer_version);
    }else if(!strcmp(interface,zwlr_foreign_toplevel_manager_v1_interface.name)&&!w->toplevel_manager){
        w->toplevel_manager=wl_registry_bind(r,name,&zwlr_foreign_toplevel_manager_v1_interface,version<3?version:3);
        zwlr_foreign_toplevel_manager_v1_add_listener(w->toplevel_manager,&shell_wl_toplevel_listener,w);
    }
}
static void shell_wl_global_remove(void*data,struct wl_registry*r,uint32_t name){
    (void)data;(void)r;ShellWayland*w=&shell_wl;
    if(name==w->seat_name&&w->seat){
        if(w->pointer){wl_pointer_destroy(w->pointer);w->pointer=NULL;}
        if(w->keyboard){wl_keyboard_destroy(w->keyboard);w->keyboard=NULL;}
        if(w->touch){wl_touch_destroy(w->touch);w->touch=NULL;}
        wl_seat_destroy(w->seat);w->seat=NULL;w->seat_name=0;
        w->repeat_at=0;w->pointer_pressed=false;w->app->mouse_down=false;w->app->mouse_shown=false;w->app->hw_mods=0;
        shell_wl_touch_cancel(NULL,NULL);if(w->compose)xkb_compose_state_reset(w->compose);
    }
    for(int n=0;n<MS_WL_OUTPUTS;n++)if(w->outputs[n].handle&&w->outputs[n].name==name){shell_wl_release_output(w->outputs[n].handle);memset(&w->outputs[n],0,sizeof(w->outputs[n]));shell_wl_scale_update();}
    if(name==w->compositor_name||name==w->shm_name||(name==w->wm_name&&w->xdg_surface))w->closed=true;
}
static const struct wl_registry_listener shell_wl_registry_listener={.global=shell_wl_global,.global_remove=shell_wl_global_remove};
static void shell_wl_xdg_configure(void*data,struct xdg_surface*surface,uint32_t serial){
    (void)data;xdg_surface_ack_configure(surface,serial);shell_wl.configured=true;shell_wl.ready=true;shell_wl.app->dirty=true;
}
static const struct xdg_surface_listener shell_wl_xdg_listener={.configure=shell_wl_xdg_configure};
static void shell_wl_toplevel_configure(void*data,struct xdg_toplevel*toplevel,int32_t width,int32_t height,struct wl_array*states){
    (void)data;(void)toplevel;(void)states;if(!shell_wl_size(width,height))shell_wl.closed=true;
}
static void shell_wl_toplevel_close(void*data,struct xdg_toplevel*toplevel){
    (void)data;(void)toplevel;App*a=shell_wl.app;
    if(a->fs_dirty||a->fs_new_file){
        a->qs.visible=false;screen(a,FILE_EDIT);toast(a,"Save or discard this text before closing");return;
    }
    shell_wl.closed=true;
}
static const struct xdg_toplevel_listener shell_wl_xdg_toplevel_listener={.configure=shell_wl_toplevel_configure,.close=shell_wl_toplevel_close};
static void shell_wl_layer_configure(void*data,struct zwlr_layer_surface_v1*surface,uint32_t serial,uint32_t width,uint32_t height){
    (void)data;zwlr_layer_surface_v1_ack_configure(surface,serial);
    if(width>8192||height>8192||!shell_wl_size((int)width,(int)height)){shell_wl.closed=true;return;}
    shell_wl.configured=true;shell_wl.ready=true;shell_wl.app->dirty=true;
}
static void shell_wl_layer_closed(void*data,struct zwlr_layer_surface_v1*surface){(void)data;(void)surface;shell_wl.closed=true;}
static const struct zwlr_layer_surface_v1_listener shell_wl_layer_listener={.configure=shell_wl_layer_configure,.closed=shell_wl_layer_closed};

static bool shell_wl_open(App*a,bool layer){
    ShellWayland*w=&shell_wl;w->app=a;w->width=540;w->height=1200;w->scale=1;w->repeat_rate=25;w->repeat_delay=500;w->touch_id=-1;w->pid_fd=-1;
    const char*profile=getenv("MAINLINE_SHELL_PROFILE");shell_profile.enabled=profile&&!strcmp(profile,"1");
    const char*size=getenv("MAINLINE_SHELL_SIZE");int sw,sh;
    if(size&&sscanf(size,"%dx%d",&sw,&sh)==2&&!shell_wl_size(sw,sh))return false;
    if(!shell_wl_size(w->width,w->height))return false;
    w->xkb=xkb_context_new(XKB_CONTEXT_NO_FLAGS);if(!w->xkb)return false;
    const char*locale=setlocale(LC_CTYPE,"");if(!locale)locale="C";
    w->compose_table=xkb_compose_table_new_from_locale(w->xkb,locale,XKB_COMPOSE_COMPILE_NO_FLAGS);
    if(w->compose_table)w->compose=xkb_compose_state_new(w->compose_table,XKB_COMPOSE_STATE_NO_FLAGS);
    w->display=wl_display_connect(NULL);if(!w->display){fprintf(stderr,"mainline-shell: no Wayland display: %s\n",strerror(errno));return false;}
    w->registry=wl_display_get_registry(w->display);wl_registry_add_listener(w->registry,&shell_wl_registry_listener,w);
    if(wl_display_roundtrip(w->display)<0||wl_display_roundtrip(w->display)<0||!w->compositor||!w->shm)return false;
    w->surface=wl_compositor_create_surface(w->compositor);if(!w->surface)return false;
    wl_surface_add_listener(w->surface,&shell_wl_surface_listener,w);
    if(layer&&w->layer_shell){
        w->layer_surface=zwlr_layer_shell_v1_get_layer_surface(w->layer_shell,w->surface,NULL,ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND,"mainline-shell");
        zwlr_layer_surface_v1_add_listener(w->layer_surface,&shell_wl_layer_listener,w);
        zwlr_layer_surface_v1_set_anchor(w->layer_surface,ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP|ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM|ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT|ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_set_size(w->layer_surface,0,0);
        zwlr_layer_surface_v1_set_exclusive_zone(w->layer_surface,0);shell_wl_layer_keyboard(false);
    }else{
        if(layer)fprintf(stderr,"mainline-shell: layer-shell unavailable; using an xdg-shell preview window\n");
        if(!w->wm)return false;
        w->xdg_surface=xdg_wm_base_get_xdg_surface(w->wm,w->surface);xdg_surface_add_listener(w->xdg_surface,&shell_wl_xdg_listener,w);
        w->xdg_toplevel=xdg_surface_get_toplevel(w->xdg_surface);xdg_toplevel_add_listener(w->xdg_toplevel,&shell_wl_xdg_toplevel_listener,w);
        xdg_toplevel_set_title(w->xdg_toplevel,"Mainline Shell");xdg_toplevel_set_app_id(w->xdg_toplevel,"org.dodaskot.MainlineShell");
        xdg_toplevel_set_min_size(w->xdg_toplevel,240,400);
    }
    wl_surface_commit(w->surface);wl_display_flush(w->display);
    fprintf(stderr,"mainline-shell: backend=%s window_management=%s uid=%ld\n",w->layer_surface?"layer-shell":"xdg-shell",w->toplevel_manager?"available":"unavailable",(long)geteuid());
    return true;
}
static bool shell_wl_wait(int timeout){
    ShellWayland*w=&shell_wl;
    while(wl_display_prepare_read(w->display)!=0)if(wl_display_dispatch_pending(w->display)<0)return false;
    int flushed=wl_display_flush(w->display);
    if(flushed<0&&errno!=EAGAIN){wl_display_cancel_read(w->display);return false;}
    /* The AT-SPI bridge receives requests on GLib's main context. Include
     * those descriptors in the same wait as Wayland so an idle screen can
     * answer assistive clients immediately, without periodic busy polling. */
    enum { shell_fds=5, local_capacity=16 };
    GPollFD local[shell_fds+local_capacity],*fds=local;
    GMainContext *context=g_main_context_default();
    bool acquired=g_main_context_acquire(context);
    int priority=0,count=0;
    if(acquired){
        bool ready=g_main_context_prepare(context,&priority);
        int due=-1,capacity=local_capacity;
        while((count=g_main_context_query(context,priority,&due,fds+shell_fds,capacity))>capacity){
            if(fds!=local)g_free(fds);
            capacity=count;
            fds=g_new(GPollFD,(size_t)capacity+shell_fds);
        }
        if(ready)timeout=0;
        else if(due>=0)timeout=MIN(timeout,due);
    }
    fds[0]=(GPollFD){wl_display_get_fd(w->display),G_IO_IN|(flushed<0?G_IO_OUT:0),0};
    fds[1]=(GPollFD){w->app->job.pid?w->app->job.fdout:-1,G_IO_IN,0};
    fds[2]=(GPollFD){w->app->job.pid?w->app->job.fderr:-1,G_IO_IN,0};
    fds[3]=(GPollFD){w->app->web_fd,G_IO_IN,0};
    fds[4]=(GPollFD){desktop_motion_fd(),G_IO_IN,0};
    int rc=g_poll(fds,(guint)count+shell_fds,timeout);
    bool ok=rc>=0||errno==EINTR;
    if(rc>0&&(fds[0].revents&G_IO_IN))ok=wl_display_read_events(w->display)>=0;
    else wl_display_cancel_read(w->display);
    if(fds[0].revents&(G_IO_ERR|G_IO_HUP|G_IO_NVAL))ok=false;
    /* Dispatch callbacks only after completing the prepared Wayland read. */
    if(acquired){
        if(rc>=0&&ok&&g_main_context_check(context,priority,fds+shell_fds,count))
            g_main_context_dispatch(context);
        g_main_context_release(context);
    }
    if(fds!=local)g_free(fds);
    return ok&&wl_display_dispatch_pending(w->display)>=0;
}
static bool shell_wl_present(App*a,bool light_only){
    ShellWayland*w=&shell_wl;
    if(!w->configured||!w->ready||w->frame)return true;
    ShellWlBuffer*b=shell_wl_buffer();if(!b){a->dirty=true;return errno==EAGAIN;}
    uint64_t start_ns=shell_profile.enabled?profile_now(CLOCK_MONOTONIC):0,read_ns=start_ns,copy_ns=start_ns;
    const uint32_t*pixels=a->pixels;size_t stride=NW;
    if(gg_mode&&gg.ready){
        unsigned flags=light_only?GG_OUT:GG_UPLOAD_FRAME|GG_UPLOAD_UNDER|GG_NEW_PANES|GG_OUT;
        if(gg_client_frame(a,flags)){
            if(start_ns)read_ns=profile_now(CLOCK_MONOTONIC);
            pixels=gg.out;stride=GG_STRIDE;gg_synced=true;
        }else{fprintf(stderr,"mainline-shell: GPU helper failed; CPU material fallback\n");render(a);pixels=a->pixels;}
    }
    if(start_ns)copy_ns=profile_now(CLOCK_MONOTONIC);
    w->layout=layout_home(a,w->width,w->height);
    if(w->layout.count)layout_compose(a,&w->layout,pixels,stride,b->pixels,b->width,b->height,w->scale);
    else if(!compose_native_stride(pixels,stride,b->pixels,b->width,b->height,w->vx*w->scale,w->vy*w->scale,w->vw*w->scale,w->vh*w->scale))return false;
    if(start_ns){
        uint64_t composed=profile_now(CLOCK_MONOTONIC);
        fprintf(stderr,"shell-profile submit frame=%u draw_us=%" PRIu64 " helper_us=%" PRIu64 " copy_us=%" PRIu64 " compose_us=%" PRIu64 " light_only=%d\n",
            w->submitted+1,(start_ns-shell_profile.draw_ns)/1000,(read_ns-start_ns)/1000,(copy_ns-read_ns)/1000,(composed-copy_ns)/1000,light_only);
        profile_commit(w->surface,w->submitted+1);
    }
    w->frame=wl_surface_frame(w->surface);wl_callback_add_listener(w->frame,&shell_wl_frame_listener,w);
    w->frame_requested=milliseconds();
    if(w->compositor_version>=3)wl_surface_set_buffer_scale(w->surface,w->scale);
    wl_surface_attach(w->surface,b->buffer,0,0);
    if(w->compositor_version>=4)wl_surface_damage_buffer(w->surface,0,0,b->width,b->height);
    else wl_surface_damage(w->surface,0,0,w->width,w->height);
    b->busy=true;w->ready=false;wl_surface_commit(w->surface);w->submitted++;
    int rc=wl_display_flush(w->display);return rc>=0||errno==EAGAIN;
}
static void shell_wl_signal(int sig){
    if(sig==SIGRTMIN)shell_wl_apps=1;
    else if(sig==SIGUSR2)shell_wl_home=1;
    else shell_wl_toggle=1;
}
static bool shell_wl_paths(App*a){
    const char*runtime=getenv("XDG_RUNTIME_DIR");struct stat st;
    if(!runtime||runtime[0]!='/'||lstat(runtime,&st)<0||!S_ISDIR(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&0077)){
        fprintf(stderr,"mainline-shell: a private user-owned XDG_RUNTIME_DIR is required\n");return false;
    }
    if(snprintf(a->workdir,sizeof(a->workdir),"%s/mainline-shell",runtime)>=(int)sizeof(a->workdir)||!private_workdir(a->workdir))return false;
    const char*lib=getenv("MAINLINE_SHELL_LIBDIR");if(!lib||!*lib)lib="/usr/lib/mainline-shell";
    if(lib[0]!='/'){fprintf(stderr,"mainline-shell: MAINLINE_SHELL_LIBDIR must be absolute\n");return false;}
    if(!strcmp(a->filesystem_helper,"/opt/a22x-recovery/filesystem.py"))snprintf(a->filesystem_helper,sizeof(a->filesystem_helper),"%s/files.py",lib);
    if(!strcmp(a->terminal_helper,"/opt/a22x-recovery/terminal.py"))snprintf(a->terminal_helper,sizeof(a->terminal_helper),"%s/terminal.py",lib);
    if(snprintf(desktop_browser_helper,sizeof(desktop_browser_helper),"%s/browser.py",lib)>=(int)sizeof(desktop_browser_helper))return false;
    if(snprintf(desktop_theme_helper,sizeof(desktop_theme_helper),"%s/theme_store.py",lib)>=(int)sizeof(desktop_theme_helper))return false;
    if(!desktop_helper_path[0]){const char*helper=getenv("MAINLINE_SHELL_HELPER");if(helper&&*helper)copy(desktop_helper_path,sizeof(desktop_helper_path),helper);else snprintf(desktop_helper_path,sizeof(desktop_helper_path),"%s/desktop.py",lib);}
    if(desktop_helper_path[0]!='/'){fprintf(stderr,"mainline-shell: desktop helper path must be absolute\n");return false;}
    /* Runtime helpers only receive the unprivileged desktop adapters. */
    a->device=false;a->allow_power=false;a->fixture[0]=0;a->haptic_fd=-1;
    return true;
}
static void shell_wl_close(void){
    ShellWayland*w=&shell_wl;
    if(w->frame)wl_callback_destroy(w->frame);
    if(w->motion_probe)wl_callback_destroy(w->motion_probe);
    for(int n=0;n<MS_WL_BUFFERS;n++)shell_wl_buffer_free(&w->buffers[n]);
    for(int n=0;n<MS_WL_WINDOWS;n++)if(w->windows[n].handle)zwlr_foreign_toplevel_handle_v1_destroy(w->windows[n].handle);
    if(w->layer_surface)zwlr_layer_surface_v1_destroy(w->layer_surface);
    if(w->xdg_toplevel)xdg_toplevel_destroy(w->xdg_toplevel);
    if(w->xdg_surface)xdg_surface_destroy(w->xdg_surface);
    if(w->surface)wl_surface_destroy(w->surface);
    if(w->pointer)wl_pointer_destroy(w->pointer);
    if(w->keyboard)wl_keyboard_destroy(w->keyboard);
    if(w->touch)wl_touch_destroy(w->touch);
    if(w->seat)wl_seat_destroy(w->seat);
    if(w->toplevel_manager)zwlr_foreign_toplevel_manager_v1_destroy(w->toplevel_manager);
    if(w->layer_shell){if(w->layer_version>=3)zwlr_layer_shell_v1_destroy(w->layer_shell);else wl_proxy_destroy((struct wl_proxy*)w->layer_shell);}
    if(w->wm)xdg_wm_base_destroy(w->wm);
    if(w->shm)wl_shm_destroy(w->shm);
    profile_close();
    if(w->compositor)wl_compositor_destroy(w->compositor);
    for(int n=0;n<MS_WL_OUTPUTS;n++)if(w->outputs[n].handle)shell_wl_release_output(w->outputs[n].handle);
    if(w->registry)wl_registry_destroy(w->registry);
    if(w->display){wl_display_flush(w->display);wl_display_disconnect(w->display);}
    if(w->compose)xkb_compose_state_unref(w->compose);
    if(w->compose_table)xkb_compose_table_unref(w->compose_table);
    if(w->keys)xkb_state_unref(w->keys);
    if(w->keymap)xkb_keymap_unref(w->keymap);
    if(w->xkb)xkb_context_unref(w->xkb);
    if(w->pid_fd>=0){unlink(w->pid_path);close(w->pid_fd);}
}
static int wayland_run(App*a,bool layer,unsigned smoke_frames,const char*gpu_helper,const char*gpu_libs){
    if(geteuid()==0){fprintf(stderr,"mainline-shell: run the Wayland session as an ordinary user\n");return 2;}
    if(!shell_wl_paths(a))return 2;
    if(!desktop_initialize(a))return 1;
    if(!shell_wl_open(a,layer)){desktop_shutdown(a);shell_wl_close();return 1;}
    ShellWayland*w=&shell_wl;
    if(layer){
        signal(SIGUSR2,shell_wl_signal);signal(SIGRTMIN,shell_wl_signal);
        snprintf(w->pid_path,sizeof(w->pid_path),"%s/shell.pid",a->workdir);
        w->pid_fd=open(w->pid_path,O_CREAT|O_RDWR|O_CLOEXEC|O_NOFOLLOW,0600);
        struct stat st;
        if(w->pid_fd<0||fstat(w->pid_fd,&st)<0||!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||st.st_nlink!=1||flock(w->pid_fd,LOCK_EX|LOCK_NB)<0){
            fprintf(stderr,"mainline-shell: another shell owns this user runtime\n");if(w->pid_fd>=0){close(w->pid_fd);w->pid_fd=-1;}
            desktop_shutdown(a);shell_wl_close();return 1;
        }
        if(ftruncate(w->pid_fd,0)<0||dprintf(w->pid_fd,"%ld\n",(long)getpid())<0){desktop_shutdown(a);shell_wl_close();return 1;}
    }
    char gpu_path[PATH_LEN];const char*lib=getenv("MAINLINE_SHELL_LIBDIR");if(!lib||!*lib)lib="/usr/lib/mainline-shell";
    if(!gpu_helper){gpu_helper=getenv("MAINLINE_SHELL_GPU");if(!gpu_helper||!*gpu_helper){snprintf(gpu_path,sizeof(gpu_path),"%s/glass_gpu",lib);gpu_helper=gpu_path;}}
    desktop_gpu_helper=gpu_helper;desktop_gpu_libs=gpu_libs;
    if(desktop_gpu_available())desktop_gpu_apply(a);
    else fprintf(stderr,"mainline-shell: CPU material (GPU helper disabled or unavailable)\n");
    signal(SIGINT,on_signal);signal(SIGTERM,on_signal);signal(SIGUSR1,shell_wl_signal);
    a->screen=HOME;a->dirty=true;a->now=milliseconds();a->last_activity=a->now;
    a->tr.from=malloc((size_t)NW*NH*sizeof(uint32_t));a->tr.to=malloc((size_t)NW*NH*sizeof(uint32_t));a->animate=a->animation!=ANIM_OFF&&a->tr.from&&a->tr.to;
    notices.session=layer&&getenv("MAINLINE_SHELL_NOTIFICATIONS_SOCKET");
    controls_start(a,layer);
    accessible_start(a);
    desktop_motion_start();
    uint64_t began=a->now;int rc=0;
    while(a->running&&!w->closed&&!stop_signal){
        /* Discard input which finished without scheduling a repaint, such
         * as releasing Tab after its focus change was already submitted.
         * It must not be attributed to the next gesture or timer frame. */
        if(!a->dirty)shell_profile.input_ns=0;
        a->now=milliseconds();
        for(int events=0;events<16&&g_main_context_iteration(NULL,FALSE);events++){}
        if(smoke_frames&&a->now-began>20000u){fprintf(stderr,"mainline-shell: smoke timeout, submitted=%u callbacks=%u\n",w->submitted,w->callbacks);rc=1;break;}
        if(shell_wl_home){
            shell_wl_home=0;wayland_home_hide();tap_action(a,A_NAV_HOME);a->dirty=true;
        }
        if(shell_wl_apps){
            shell_wl_apps=0;wayland_home_hide();desktop_show(a,1);
        }
        if(shell_wl_toggle){
            shell_wl_toggle=0;
            if(w->layer_surface&&w->layer_version>=2){
                w->overlay=!w->overlay;zwlr_layer_surface_v1_set_layer(w->layer_surface,w->overlay?ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY:ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND);
                shell_wl_layer_keyboard(w->overlay);wl_surface_commit(w->surface);
            }
            tap_action(a,A_NAV_HOME);a->dirty=true;
        }
        web_poll(a);web_tick(a);
        if(web_frame_wanted(a)||web_animating(a))a->dirty=true;
        clipboard_tick(a);notices_tick(a);controls_tick(a);desktop_tick(a);poll_job(a);desktop_player_tick(a);photo_pump(a);terminal_pump(a);tick_inertia(a,a->now);
        if(w->repeat_at&&a->now>=w->repeat_at){shell_wl_key_text(w->repeat_key,true);w->repeat_at=a->now+(unsigned)(1000/(w->repeat_rate?w->repeat_rate:25));}
        if(a->nav_settle_end){if(a->now>=a->nav_settle_end)a->nav_settle_end=0;a->dirty=true;}
        if(a->kb_bubble_until){if(a->now>=a->kb_bubble_until){a->kb_bubble_until=0;a->kb_bubble_cp=0;}a->dirty=true;}
        if(a->toast_until&&a->now>=a->toast_until){a->toast_until=0;a->dirty=true;}
        if(a->pointer_down||a->kinetic.active||recents_animating(a))a->dirty=true;
        if(a->qs.visible&&a->qs.settle_at){qs_tick(a);a->dirty=true;}
        hold_tick(a);
        {int minute=(int)(time(NULL)/60);if(minute!=a->clock_minute){a->clock_minute=minute;a->dirty=true;}}
        if(smoke_frames&&w->submitted<smoke_frames)a->dirty=true;
        shell_wl_motion(a);
        if(w->configured&&w->ready&&!w->frame&&(a->dirty||gg_light_dirty)){
            bool light_only=gg_light_dirty&&!a->dirty&&gg_mode&&gg.ready&&gg_synced&&!a->tr.active&&!a->tr.armed;
            if(shell_profile.enabled)shell_profile.draw_ns=profile_now(CLOCK_MONOTONIC);
            if(!light_only){
                if(a->tr.armed)transition_start(a);
                if(!a->tr.active||!transition_frame(a,a->now))render(a);
                accessible_sync(a);
            }
            gg_light_dirty=false;
            if(!shell_wl_present(a,light_only)){rc=1;break;}
            if(a->tr.active)a->dirty=true;
        }
        if(smoke_frames&&w->callbacks>=smoke_frames)break;
        int timeout=a->pointer_down||a->kinetic.active||a->tr.active||a->tr.armed||w->repeat_at||recents_animating(a)?16:(a->job.pid||terminal_session_open(a)?40:100);
        if(!shell_wl_wait(timeout)){fprintf(stderr,"mainline-shell: Wayland connection ended: %s\n",strerror(errno));rc=1;break;}
    }
    if(smoke_frames)printf("{\"ok\":%s,\"backend\":\"%s\",\"submitted\":%u,\"frame_callbacks\":%u,\"buffer_releases\":%u,\"buffer_scale\":%d,\"windows\":%d,\"gpu\":%s}\n",
        !rc&&w->callbacks>=smoke_frames?"true":"false",w->layer_surface?"layer-shell":"xdg-shell",w->submitted,w->callbacks,w->released,w->scale,wayland_window_count(),gg.ready?"true":"false");
    desktop_motion_stop();
    accessible_stop();
    web_close(a);desktop_stop_child(a->web_pid);
    clipboard_stop();notices_disconnect();desktop_player_stop(a);photo_stop_decoder(a);controls_stop();gg_client_stop(false);desktop_shutdown(a);shell_wl_close();
    desktop_gpu_helper=NULL;desktop_gpu_libs=NULL;
    free(a->tr.from);free(a->tr.to);a->tr.from=a->tr.to=NULL;
    return rc;
}
#endif
