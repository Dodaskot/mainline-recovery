/* SPDX-License-Identifier: MIT
 * Regressions at the Wayland adapter boundary: no compositor or device opens.
 */
#define main recovery_main_for_wayland_test
#include "recovery_ui.c"
#undef main
static void test_touch_button(App*a){
    cancel_pointer(a);a->pointer_requires_release=false;a->screen=HOME;a->qs.visible=false;
    a->button_count=1;a->buttons[0]=(Button){.r={120,500,240,100},.action=A_LANGUAGE,.enabled=true};
    shell_wl.touch_id=-1;shell_wl.touch_count=0;shell_wl.touch_blocked=false;
}
static void test_padded_composition(void){
    const size_t stride=NW+11;
    uint32_t *padded=malloc(stride*NH*sizeof(*padded)), *dense=malloc((size_t)NW*NH*sizeof(*dense));
    assert(padded&&dense);
    for(int y=0;y<NH;y++)for(size_t x=0;x<stride;x++){
        padded[y*stride+x] = x<NW ? (uint32_t)(y*NW+x) : 0xbaadbaad;
        if(x<NW)dense[(size_t)y*NW+x]=padded[y*stride+x];
    }
    const int sizes[][6]={{NW,NH,0,0,NW,NH},{540,1200,0,0,540,1200},{1280,720,478,0,324,720},{800,820,170,10,360,800}};
    for(size_t n=0;n<sizeof(sizes)/sizeof(sizes[0]);n++){
        const int *d=sizes[n];size_t bytes=(size_t)d[0]*d[1]*sizeof(uint32_t);
        uint32_t *expected=malloc(bytes),*out=malloc(bytes);assert(expected&&out);
        assert(compose_native_from(dense,expected,d[0],d[1],d[2],d[3],d[4],d[5]));
        assert(compose_native_stride(padded,stride,out,d[0],d[1],d[2],d[3],d[4],d[5]));
        assert(!memcmp(expected,out,bytes));free(expected);free(out);
    }
    free(padded);free(dense);
}
static void test_motion_outputs(void){
    ShellWayland w={0};
    ShellWlOutput *first=&w.outputs[0],*second=&w.outputs[1];
    first->name=1;first->entered=true;
    copy(first->connector,sizeof(first->connector),"WL-1");
    assert(shell_wl_motion_output(&w)==first);
    second->name=2;
    assert(!shell_wl_motion_output(&w));
    copy(first->connector,sizeof(first->connector),"eDP-1");
    assert(shell_wl_motion_output(&w)==first);
    second->entered=true;
    assert(!shell_wl_motion_output(&w));
    first->entered=false;first->name=0;
    copy(second->connector,sizeof(second->connector),"HDMI-A-1");
    assert(!shell_wl_motion_output(&w));
}

int main(void){
    test_motion_outputs();
    test_padded_composition();
    App*a=calloc(1,sizeof(*a));assert(a);initialize(a);desktop_mode=true;
    shell_wl.app=a;shell_wl.width=540;shell_wl.height=1200;
    assert(shell_wl_size(540,1200));int x,y;
    assert(shell_wl_position(180.,412.5,&x,&y)&&x==240&&y==550);
    assert(shell_wl_size(1200,540));assert(shell_wl.vx>0&&shell_wl.vy==0);
    assert(!shell_wl_position(0,200,&x,&y));
    assert(!shell_wl_size(9000,540));assert(shell_wl_size(540,1200));
    test_touch_button(a);
    shell_wl_touch_down(NULL,NULL,0,0,NULL,7,wl_fixed_from_double(180),wl_fixed_from_double(412.5));
    assert(a->pointer_down&&shell_wl.touch_id==7);
    shell_wl_touch_up(NULL,NULL,0,0,7);assert(a->screen==LANGUAGE&&!a->pointer_down);
    test_touch_button(a);
    shell_wl_touch_down(NULL,NULL,0,0,NULL,8,wl_fixed_from_double(180),wl_fixed_from_double(412.5));
    shell_wl_touch_down(NULL,NULL,0,0,NULL,9,wl_fixed_from_double(220),wl_fixed_from_double(450));
    assert(shell_wl.touch_blocked&&!a->pointer_down&&a->pressed_action==0);
    shell_wl_touch_up(NULL,NULL,0,0,8);assert(shell_wl.touch_count==1&&a->screen==HOME);
    shell_wl_touch_up(NULL,NULL,0,0,9);assert(!shell_wl.touch_count&&!shell_wl.touch_blocked&&a->screen==HOME);
    test_touch_button(a);
    shell_wl_touch_down(NULL,NULL,0,0,NULL,10,wl_fixed_from_double(180),wl_fixed_from_double(412.5));
    shell_wl_touch_cancel(NULL,NULL);assert(!a->pointer_down&&!a->pointer_requires_release&&!shell_wl.touch_count);
    shell_wl.configured=shell_wl.ready=true;a->dirty=false;
    for(int n=0;n<MS_WL_BUFFERS;n++)shell_wl.buffers[n].busy=true;
    assert(shell_wl_present(a,false)&&a->dirty); /* no loss of a rendered-but-not-committed frame */
    for(int n=0;n<MS_WL_BUFFERS;n++)shell_wl.buffers[n].busy=false;
    shell_wl.repeat_at=123; shell_wl_keyboard_repeat(NULL,NULL,0,500);assert(!shell_wl.repeat_at);
    shell_wl.windows[0].handle=(void*)1;shell_wl.windows[0].id=14;
    shell_wl.windows[1].handle=(void*)2;shell_wl.windows[1].id=15;
    assert(wayland_window_count()==2&&wayland_window_id(0)==14&&wayland_window_id(1)==15);
    memset(&shell_wl.windows[0],0,sizeof(shell_wl.windows[0]));
    assert(wayland_window_id(0)==15&&!wayland_window_activate_id(14)&&!wayland_window_close_id(14));
    memset(shell_wl.windows,0,sizeof(shell_wl.windows));
    desktop_action(a,A_NAV_MODE+NAV_BUTTONS);assert(a->nav_mode==NAV_BUTTONS);
    desktop_state.view=1;tap_action(a,A_NAV_HOME);assert(a->screen==HOME&&desktop_state.view==0);
    tap_action(a,A_NAV_TERMINAL);assert(a->screen==HOME&&desktop_state.view==2);
    tap_action(a,A_NAV_BACK);assert(a->screen==HOME&&desktop_state.view==0);
    a->fs_dirty=true;a->fs_new_file=false;a->screen=HOME;a->qs.visible=true;shell_wl.closed=false;
    shell_wl_toplevel_close(NULL,NULL);assert(!shell_wl.closed&&a->screen==FILE_EDIT&&!a->qs.visible&&a->fs_dirty);
    a->fs_dirty=false;a->fs_new_file=true;a->screen=TOOLS;
    shell_wl_toplevel_close(NULL,NULL);assert(!shell_wl.closed&&a->screen==FILE_EDIT&&a->fs_new_file);
    a->fs_new_file=false;shell_wl_toplevel_close(NULL,NULL);assert(shell_wl.closed);
    free(a->pixels);free(a);
    puts("{\"ok\":true,\"checks\":[\"aspect_mapping\",\"resize_limits\",\"touch_tap\",\"multitouch_cancel\",\"touch_cancel\",\"busy_buffers_retain_redraw\",\"repeat_disabled\",\"stable_window_ids\",\"navigation_mode\",\"dirty_window_close\",\"desktop_navigation_tap\"]}");
    return 0;
}
