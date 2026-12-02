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
static void await_catalog(App *a){
    uint64_t deadline=milliseconds()+10000;
    do{
        a->now=milliseconds();
        desktop_tick(a);
        assert(a->now<deadline);
        if(desktop_state.catalog_pending||desktop_state.pid)(void)poll(NULL,0,10);
    }while(desktop_state.catalog_pending||desktop_state.pid);
    assert(!desktop_state.catalog_failed);
}
static void launcher_test(App *a,const char *runtime,const char *helper){
    copy(a->workdir,sizeof(a->workdir),runtime);
    copy(desktop_helper_path,sizeof(desktop_helper_path),helper);
    shell_wl.app=a;
    shell_wl.xkb=xkb_context_new(XKB_CONTEXT_NO_FLAGS);assert(shell_wl.xkb);
    struct xkb_rule_names rules={.layout="us"};
    shell_wl.keymap=xkb_keymap_new_from_names(shell_wl.xkb,&rules,XKB_KEYMAP_COMPILE_NO_FLAGS);
    assert(shell_wl.keymap);
    shell_wl.keys=xkb_state_new(shell_wl.keymap);assert(shell_wl.keys);
    desktop_show(a,1);
    desktop_request_catalog(a,0,0);
    await_catalog(a);
    assert(desktop_state.total==523&&desktop_state.count==8);
    shell_wl_key_text(KEY_X,true);
    await_catalog(a);
    assert(!desktop_state.count&&!strcmp(desktop_state.query,"x"));
    shell_wl_key_text(KEY_BACKSPACE,true);
    desktop_start_catalog(a); /* The unfiltered reply races the next input. */
    shell_wl_key_text(KEY_N,true);
    assert(test_press(a,D_SEARCH,50)&&desktop_state.search_keyboard);
    render(a);
    int letter=0;
    for(int i=0;i<a->keyboard_count;i++)if(a->keyboard_keys[i]=='o')letter=A_KB_KEY+i;
    assert(letter&&test_press(a,letter,50)&&!strcmp(desktop_state.query,"no"));
    await_catalog(a);
    assert(desktop_state.matched==11&&desktop_state.count==8);
    assert(test_press(a,D_NEXT,50));
    await_catalog(a);
    assert(desktop_state.app_page==1&&desktop_state.count==3);
    assert(!strcmp(desktop_state.apps[0].id,"org.test.Note08.desktop"));
    assert(test_press(a,D_APP,50)&&desktop_state.pid);
    await_catalog(a);
    xkb_state_unref(shell_wl.keys);xkb_keymap_unref(shell_wl.keymap);xkb_context_unref(shell_wl.xkb);
}
static void photo_theme_test(App*a){
    a->preview=false;
    assert(shell_wl_paths(a)&&desktop_initialize(a));
    await_catalog(a);
    tap_action(a,A_FILES);
    assert(await_job(a)&&a->screen==FILE_VOLUMES);
    int home=-1;
    for(int i=0;i<a->volume_count;i++)if(!strcmp(a->volumes[i].id,"home"))home=i;
    assert(home>=0);
    tap_action(a,A_FS_VOLUME_ITEM+home);
    assert(await_job(a)&&a->screen==FILE_BROWSER);
    int picture=-1;
    for(int i=0;i<a->file_count;i++)if(!strcmp(a->files[i].name,"sample.ppm"))picture=i;
    assert(picture>=0&&a->files[picture].inode);
    tap_action(a,A_FS_ENTRY+picture);
    assert(a->screen==PHOTO_VIEW);
    test_photo_wait(a);
    assert(!a->ph.error[0]&&a->ph.pixels&&a->ph.w==2&&a->ph.h==1);
    assert((a->ph.pixels[0]&0xffffffu)==0xff0000u&&(a->ph.pixels[1]&0xffffffu)==0x0000ffu);
    tap_action(a,A_PH_ROTATE);tap_action(a,A_PH_ZOOM);
    assert(a->ph.rot==1&&a->ph.zoom>1.f);
    tap_action(a,A_PH_BACKGROUND);
    assert(a->job.pid&&await_job(a));
    assert(a->screen==HOME&&!strcmp(ui_theme->code,"custom-1"));
    desktop_prefs_save(a);
    theme_apply(a,0);theme_reload(a);desktop_prefs_load(a);
    assert(!strcmp(ui_theme->code,"custom-1"));
    tap_action(a,A_THEME);tap_action(a,A_THEME_ADD);
    assert(await_job(a)&&a->screen==FILE_VOLUMES);
    tap_action(a,A_FS_VOLUME_ITEM+home);
    assert(await_job(a)&&a->screen==FILE_BROWSER);
    int theme=-1;
    for(int i=0;i<a->file_count;i++)if(!strcmp(a->files[i].name,"sample.a22xtheme"))theme=i;
    assert(theme>=0);
    tap_action(a,A_FS_ENTRY+theme);
    assert(a->job.pid&&await_job(a)&&a->screen==THEME&&!strcmp(ui_theme->code,"sample"));
    tap_action(a,A_THEME_EDIT);
    assert(a->screen==THEME_EDITOR);
    bool bento=ui_theme->bento;
    tap_action(a,A_TE_LAYOUT);tap_action(a,A_TE_SAVE);
    assert(a->job.pid&&await_job(a)&&a->screen==THEME&&ui_theme->bento!=bento);
    int file=-1;
    for(unsigned i=0;i<theme_file_count;i++)if(!strcmp(theme_files[i].header.code,"sample"))file=(int)i;
    assert(file>=0);
    tap_action(a,A_THEME_REMOVE+file);tap_action(a,A_THEME_REMOVE+file);
    assert(a->job.pid&&await_job(a)&&!theme_select(a,"sample")&&theme_select(a,"custom-1"));
    puts("PASS import -> edit -> save -> remove through the shared theme UI");
    puts("PASS Files -> pinned PPM -> decoded pixels -> rotate/zoom -> wallpaper -> XDG reload");
}

static void native_player_test(App *a) {
    a->preview=false;
    assert(shell_wl_paths(a)&&desktop_initialize(a));await_catalog(a);
    tap_action(a,A_FILES);assert(await_job(a)&&a->screen==FILE_VOLUMES);
    int home=-1;
    for(int i=0;i<a->volume_count;i++)if(!strcmp(a->volumes[i].id,"home"))home=i;
    assert(home>=0);
    tap_action(a,A_FS_VOLUME_ITEM+home);
    assert(await_job(a)&&a->screen==FILE_BROWSER);
    int movie=-1;
    for(int i=0;i<a->file_count;i++)if(!strcmp(a->files[i].name,"demo.mkv"))movie=i;
    assert(movie>=0&&a->files[movie].inode);
    tap_action(a,A_FS_ENTRY+movie);
    assert(a->screen==PLAYER&&a->mu.count==1&&desktop_player_pid>0);
    uint64_t deadline=milliseconds()+10000;
    while(!a->mu.frame_seq&&milliseconds()<deadline){
        a->now=milliseconds();desktop_player_tick(a);
        if(a->mu.video)media_frame_size(a,96,64);
        (void)poll(NULL,0,10);
    }
    assert(a->mu.local.playing&&a->mu.video&&a->mu.frame_seq&&a->mu.shm);
    assert(a->mu.local.duration_ms>=5000);
    assert(player_blit(a,0,0,96,64,(Rect){0,0,96,64}));
    assert(a->media.source==MEDIA_LOCAL);
    tap_action(a,A_PL_PLAY);
    deadline=milliseconds()+2000;
    while(a->mu.local.playing&&milliseconds()<deadline){a->now=milliseconds();desktop_player_tick(a);(void)poll(NULL,0,10);}
    assert(!a->mu.local.playing);
    tap_action(a,A_PL_FULL);assert(a->mu.full);
    tap_action(a,A_PL_EXIT_FULL);assert(!a->mu.full);
    char original[PATH_LEN],replacement[PATH_LEN];
    assert(snprintf(original,sizeof(original),"%s/demo.mkv",a->volumes[home].mountpoint)<(int)sizeof(original));
    assert(snprintf(replacement,sizeof(replacement),"%s/replacement",a->volumes[home].mountpoint)<(int)sizeof(replacement));
    assert(rename(replacement,original)==0);
    tap_action(a,A_PL_ITEM);
    assert(!strcmp(a->mu.error,tr("This file cannot be opened")));
    desktop_player_stop(a);assert(!desktop_player_pid&&a->mu.player_fd<0&&!a->mu.shm);
    puts("PASS Files -> checked FD -> FFmpeg video -> shared Player frame, pause, fullscreen, stale file refusal and decoder shutdown");
}
static void mpris_card_test(App *a){
    char snapshot[]="{\"media\":{\"token\":\"test-track\",\"title\":\"Quiet\",\"subtitle\":\"Artist\","
                    "\"duration\":30000,\"position\":2000,\"unit_rate\":true,\"playing\":true,"
                    "\"pause\":true,\"seek\":true,\"previous\":false,\"next\":true}}";
    Json j;
    JsonToken tokens[40];
    assert(json_parse(&j,snapshot,tokens,40)>0);
    a->now=1000;
    desktop_media_accept(a,&j);
    assert(a->media.source==MEDIA_MPRIS&&!strcmp(a->media.title,"Quiet")&&a->media.playing);
    int pair[2];
    assert(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair)==0);
    controls.fd=pair[0];
    a->button_count=0;
    qs_media_card(a,300,true);
    assert(test_button(a,A_QS_MEDIA_SEEK)->enabled&&test_button(a,A_QS_MEDIA_PLAY)->enabled);
    assert(!test_button(a,A_QS_MEDIA_PREV)->enabled&&!test_button(a,A_QS_MEDIA_OPEN)->enabled);
    char request[128]={0};
    desktop_shade_tap(a,A_QS_MEDIA_PLAY);
    assert(recv(pair[1],request,sizeof(request)-1,MSG_DONTWAIT)>0&&!strcmp(request,"media pause test-track"));
    a->qs.slider=QS_SLIDER_SEEK;
    qs_slide(a,364,true);
    memset(request,0,sizeof(request));
    assert(recv(pair[1],request,sizeof(request)-1,MSG_DONTWAIT)>0&&!strcmp(request,"media seek test-track 15000"));
    a->qs.visible=true;a->qs.press=A_QS_MEDIA_NEXT;a->pointer_down=true;
    assert(json_parse(&j,"{}",tokens,40)>0);
    desktop_media_accept(a,&j);
    assert(a->media.source==MEDIA_MPRIS);
    a->pointer_down=false;a->qs.visible=false;a->qs.press=0;a->qs.slider=QS_SLIDER_NONE;
    desktop_media_accept(a,&j);
    assert(!media_card_shown(a)&&!desktop_media_allowed(a,A_QS_MEDIA_PLAY));
    close(pair[0]);close(pair[1]);controls.fd=-1;controls.requests=0;
}
static void clipboard_test(App*a,const char*operation){
    a->screen=FILE_EDIT;
    bool paste=strcmp(operation,"copy")!=0;
    const char*before=paste?"ab":"З оболонки\n";
    copy(a->fs_text,sizeof(a->fs_text),before);
    a->fs_length=strlen(before);a->fs_cursor=1;
    tap_action(a,paste?D_PASTE_TEXT:D_COPY_TEXT);
    assert(clipboard.pid);
    if(!strcmp(operation,"leave"))screen(a,HOME);
    uint64_t deadline=milliseconds()+6000;
    while(clipboard.pid&&milliseconds()<deadline){clipboard_tick(a);usleep(2000);}
    assert(!clipboard.pid);
    if(!strcmp(operation,"paste"))assert(a->fs_dirty&&!strcmp(a->fs_text,"aІнший клієнт\nb"));
    if(!strcmp(operation,"leave")||!strcmp(operation,"oversize"))assert(!a->fs_dirty&&!strcmp(a->fs_text,"ab"));
}
int main(int argc,char **argv){
    App *a=calloc(1,sizeof(*a));assert(a);initialize(a);desktop_mode=true;
    a->preview=true;a->device=false;a->allow_power=false;a->animate=false;
    if(argc==3&&!strcmp(argv[1],"--clipboard")){clipboard_test(a,argv[2]);free(a->pixels);free(a);return 0;}
    if(argc==2&&!strcmp(argv[1],"--photo-theme")){photo_theme_test(a);free(a->ph.pixels);free(a->pixels);free(a);return 0;}
    if(argc==2&&!strcmp(argv[1],"--player")){
        native_player_test(a);free(a->pixels);free(a);return 0;
    }
    if(argc==4&&!strcmp(argv[1],"--launcher")){
        launcher_test(a,argv[2],argv[3]);free(a->pixels);free(a);return 0;
    }
    if(argc>1&&!strcmp(argv[1],"--terminal")){
        int result=terminal_response(a,argc,argv);free(a->pixels);free(a);return result;
    }
    assert(argc==2&&private_workdir(argv[1]));
    mpris_card_test(a);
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
