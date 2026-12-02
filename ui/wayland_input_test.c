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
int main(void){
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
    assert(shell_wl_present(a)&&a->dirty); /* no loss of a rendered-but-not-committed frame */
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
