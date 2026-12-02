/* SPDX-License-Identifier: MIT
 * Real shared UI policy regressions, without connecting a display or device.
 * --terminal parses responses captured from an isolated real desktop PTY.
 */
#define main recovery_main_for_desktop_policy_test
#include "recovery_ui.c"
#undef main

static int terminal_response(App *a,int argc,char **argv){
    if(argc!=7)return 2;
    terminal_reset_view(a); /* The actual UI initializes its model when opening Terminal. */
    int kind=!strcmp(argv[2],"status")?J_TERM_STATUS:!strcmp(argv[2],"read")?J_TERM_READ:
        !strcmp(argv[2],"write")?J_TERM_WRITE:!strcmp(argv[2],"resize")?J_TERM_RESIZE:
        !strcmp(argv[2],"stop")?J_TERM_STOP:J_NONE;
    if(!kind)return 2;
    char *data=desktop_read_json(argv[3]);if(!data)return 2;
    JsonToken *tokens=calloc(32768,sizeof(*tokens));Json j;bool ok=false;
    if(tokens&&json_parse(&j,data,tokens,32768)>0){
        if(strcmp(argv[4],"-"))copy(a->terminal_session,sizeof(a->terminal_session),argv[4]);
        a->terminal_read_after=a->terminal_seq=strtoull(argv[5],NULL,10);
        ok=terminal_common(a,&j,kind);
        if(ok&&kind==J_TERM_READ)ok=terminal_accept_output(a,&j);
        if(ok&&strcmp(argv[6],"-")&&strcmp(a->terminal_state,argv[6]))ok=false;
    }
    free(tokens);free(data);
    if(ok)puts("{\"ok\":true,\"c_ui_terminal_contract\":true}");
    return ok?0:1;
}
int main(int argc,char **argv){
    App *a=calloc(1,sizeof(*a));assert(a);initialize(a);desktop_mode=true;
    a->preview=true;a->device=false;a->allow_power=false;a->animate=false;
    if(argc>1&&!strcmp(argv[1],"--terminal")){
        int result=terminal_response(a,argc,argv);free(a->pixels);free(a);return result;
    }
    assert(argc==2&&private_workdir(argv[1]));
    const struct {int action;enum Screen screen;int view;} departures[]={
        {A_NAV_HOME,HOME,0},{D_APPS,HOME,1},{D_TASKS,HOME,2},{A_NAV_TERMINAL,HOME,2},
        {D_SETTINGS,TOOLS,-1},{A_TAB+TAB_OVERVIEW,HOME,0},{A_TAB+TAB_SYSTEMS,HOME,1},{A_TAB+TAB_TOOLS,TOOLS,-1}};
    const int returns[]={A_FILES,A_TAB+TAB_FILES};unsigned cases=0;
    for(unsigned new_file=0;new_file<2;new_file++)for(unsigned leave=0;leave<sizeof(departures)/sizeof(*departures);leave++)
        for(unsigned back=0;back<sizeof(returns)/sizeof(*returns);back++){
            a->screen=FILE_EDIT;a->fs_dirty=!new_file;a->fs_new_file=new_file;
            const char *content=new_file?"":"keep unsaved text \xd2\x91";
            copy(a->fs_text,sizeof(a->fs_text),content);copy(a->fs_file,sizeof(a->fs_file),"/not-on-disk.txt");
            a->fs_length=a->fs_cursor=strlen(content);a->fs_scroll=11;a->qs.visible=false;
            tap_action(a,departures[leave].action);assert(a->screen==departures[leave].screen);
            if(departures[leave].view>=0)assert(desktop_state.view==departures[leave].view);
            tap_action(a,returns[back]);
            assert(a->screen==FILE_EDIT&&a->fs_dirty==!new_file&&a->fs_new_file==new_file);
            assert(!strcmp(a->fs_text,content)&&!strcmp(a->fs_file,"/not-on-disk.txt"));
            assert(a->fs_length==strlen(content)&&a->fs_cursor==strlen(content)&&a->fs_scroll==11);
            assert(!a->job.pid&&!desktop_state.pid);cases++;
        }
    a->fs_dirty=a->fs_new_file=false;
    a->screen=FILE_BROWSER;a->file_count=1;a->fs_select=false;
    copy(a->files[0].name,sizeof(a->files[0].name),"not-on-disk.txt");
    copy(a->files[0].path,sizeof(a->files[0].path),"/not-on-disk.txt");
    copy(a->files[0].type,sizeof(a->files[0].type),"file");
    a->pointer_down=true;a->pressed_action=A_FS_ENTRY;a->pressed_at=1000;
    a->hold_felt_at=0;a->now=1001+FS_LONG_MS;a->scroll_moved=a->scroll_stop_tap=false;
    hold_tick(a);
    assert(a->screen==FILE_INFO&&!a->fs_select&&!strcmp(a->fs_selected.path,"/not-on-disk.txt")&&!a->job.pid);
    cancel_pointer(a);
    memset(a->fs_selected.token,'a',64);a->fs_selected.token[64]=0;
    const int entry_operations[]={J_FS_RENAME,J_FS_COPY,J_FS_DELETE};
    for(unsigned n=0;n<sizeof(entry_operations)/sizeof(*entry_operations);n++){
        FileRequest request=file_request(a,entry_operations[n]);
        assert(!strcmp(request.entry_token,a->fs_selected.token));
    }
    desktop_mode=false;
    assert(!file_request(a,J_FS_RENAME).entry_token[0]); /* Recovery contract is unchanged. */
    desktop_mode=true;
    assert(snprintf(desktop_state.config_path,sizeof(desktop_state.config_path),"%s/settings.json",argv[1])<(int)sizeof(desktop_state.config_path));
    assert(theme_select(a,themes[2].code));ui_terminal=&terminal_schemes[3];ui_language=2;
    ui_effects=FX_COUNT-1;a->nav_mode=NAV_BUTTONS;a->animation=ANIM_OFF;
    glass_setting_set(0,glass_ranges[0].initial);glass_mirror_wanted=false;
    desktop_prefs_save(a);assert(!desktop_state.config_failed);
    struct stat saved;assert(stat(desktop_state.config_path,&saved)==0&&S_ISREG(saved.st_mode)&&!(saved.st_mode&0077));
    assert(theme_select(a,themes[0].code));ui_terminal=&terminal_schemes[0];ui_language=0;
    ui_effects=0;a->nav_mode=NAV_GESTURES;glass_mirror_wanted=true;
    desktop_prefs_load(a);
    assert(ui_theme==&themes[2]&&ui_terminal==&terminal_schemes[3]&&ui_language==2);
    assert(ui_effects==FX_COUNT-1&&a->nav_mode==NAV_BUTTONS&&!glass_mirror_wanted);
    /* Explicit safe policy: unsupported recovery actions never start a helper. */
    const int maintenance[]={A_BACKUP,A_RESTORE,A_REBOOT,A_FS_MOUNT_RW,A_FS_FORMAT_EXT4,A_USB_FILES};
    for(unsigned n=0;n<sizeof(maintenance)/sizeof(*maintenance);n++){
        assert(desktop_action(a,maintenance[n]));assert(!a->job.pid&&!desktop_state.pid&&!a->allow_power);
    }
    char *forbidden[]={"/usr/bin/python3","/not-a-desktop-helper",NULL};
    assert(!launch_job(a,J_WIPE,forbidden)&&!a->job.pid&&!strcmp(a->status,"SHELL_CAPABILITY_UNAVAILABLE"));
    assert(unlink(desktop_state.config_path)==0);
    free(a->theme_image);free(a->backdrop);free(a->pixels);free(a);
    printf("{\"ok\":true,\"navigation_cases\":%u,\"checks\":[\"dirty_editor_resume\",\"new_empty_file_resume\",\"private_xdg_preferences\",\"terminal_palette_persistence\",\"recovery_actions_unavailable\",\"recovery_job_gate\",\"selected_entry_identity\",\"desktop_file_long_press_info\"]}\n",cases);
    return 0;
}
