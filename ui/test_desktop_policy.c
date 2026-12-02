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
static void save_as_test(App *a){
    a->preview=false;
    assert(shell_wl_paths(a)&&desktop_initialize(a));await_catalog(a);
    tap_action(a,A_FILES);assert(await_job(a)&&a->screen==FILE_VOLUMES);
    int root=-1,home=-1;
    for(int i=0;i<a->volume_count;i++){
        if(!strcmp(a->volumes[i].id,"root"))root=i;
        if(!strcmp(a->volumes[i].id,"home"))home=i;
    }
    assert(root>=0&&home>=0);
    assert(!strcmp(volume_type_label(&a->volumes[root]),"Filesystem"));
    assert(!strcmp(volume_type_label(&a->volumes[home]),"Filesystem"));
    assert(!a->volumes[root].mountable&&!a->volumes[home].mountable);
    assert(test_press(a,A_FS_VOLUME_ITEM+home,50)&&await_job(a));
    int row=workflow_find_entry(a,"source.txt");
    assert(row>=0&&test_press(a,A_FS_ENTRY+row,50)&&await_job(a)&&a->screen==FILE_TEXT);
    const char *edited="Копія з редактора\n";
    assert(test_press(a,A_FS_EDIT,50)&&workflow_type(a,edited,true));
    size_t cursor=a->fs_cursor;
    assert(test_press(a,A_FS_SAVE_AS,50)&&a->screen==FILE_PROMPT);
    render(a);
    const Button *review=test_button(a,A_FS_PROMPT_NEXT);
    assert(review&&!accessible_protected(a));
    assert(!strcmp(accessible_label(a,(int)(review-a->buttons)),tr("Review")));
    assert(test_press(a,A_BACK,50)&&a->screen==FILE_EDIT&&a->fs_cursor==cursor);
    assert(test_press(a,A_FS_SAVE_AS,50)&&workflow_type(a,"/collision.txt",true));
    assert(test_press(a,A_FS_PROMPT_NEXT,50)&&test_press(a,A_FS_CONFIRM,2000)&&await_job(a));
    assert(!a->successful&&a->screen==RESULT&&a->result_return==FILE_EDIT);
    assert(test_press(a,A_DONE,50)&&a->fs_dirty&&!strcmp(a->fs_text,edited)&&!strcmp(a->fs_file,"/source.txt"));
    assert(test_press(a,A_FS_SAVE_AS,50)&&workflow_type(a,"/source-folder/копія.txt",true));
    assert(test_press(a,A_FS_PROMPT_NEXT,50)&&test_press(a,A_FS_CONFIRM,2000)&&await_job(a));
    assert(a->successful&&a->screen==FILE_TEXT&&!a->fs_dirty&&!strcmp(a->fs_text,edited));
    assert(!strcmp(a->fs_path,"/source-folder")&&!strcmp(a->fs_file,"/source-folder/копія.txt"));
    assert(test_press(a,A_FS_EDIT,50)&&workflow_type(a,"оновлено\n",true));
    assert(test_press(a,A_FS_SAVE,50)&&test_press(a,A_FS_CONFIRM,2000)&&await_job(a));
    assert(a->successful&&a->screen==FILE_TEXT&&!strcmp(a->fs_text,"оновлено\n"));
    /* Reopen the private source through the read-only Linux filesystem volume. */
    tap_action(a,A_FILES);assert(await_job(a)&&a->screen==FILE_VOLUMES);
    tap_action(a,A_FS_VOLUME_ITEM+root);assert(await_job(a)&&a->screen==FILE_BROWSER);
    char path[PATH_LEN];copy(path,sizeof(path),getenv("HOME"));
    char *rest=NULL;
    for(char *name=strtok_r(path,"/",&rest);name;name=strtok_r(NULL,"/",&rest)){
        row=workflow_find_entry(a,name);
        assert(row>=0&&test_press(a,A_FS_ENTRY+row,50)&&await_job(a)&&a->screen==FILE_BROWSER);
    }
    row=workflow_find_entry(a,"source.txt");
    assert(row>=0&&test_press(a,A_FS_ENTRY+row,50)&&await_job(a)&&a->screen==FILE_TEXT);
    assert(!strcmp(a->fs_text,"original\n")&&test_press(a,A_FS_EDIT,50));
    assert(workflow_type(a,"з іншого тому\n",true)&&!test_press(a,A_FS_SAVE,50));
    assert(test_press(a,A_FS_SAVE_AS,50)&&a->fs_destination_index==home);
    assert(workflow_type(a,"/read-only-copy.txt",true)&&test_press(a,A_FS_PROMPT_NEXT,50));
    assert(test_press(a,A_FS_CONFIRM,2000)&&await_job(a)&&a->successful&&a->screen==FILE_TEXT);
    assert(!strcmp(a->volume_id,"home")&&!strcmp(a->fs_text,"з іншого тому\n"));
    desktop_shutdown(a);
    puts("PASS editor Save as cancel, collision, nonoverwriting write, checked readback, later Save and read-only source");
}

static void archive_ui_test(App*a){
    a->preview=false;
    assert(shell_wl_paths(a)&&desktop_initialize(a));await_catalog(a);
    tap_action(a,A_FILES);assert(await_job(a)&&a->screen==FILE_VOLUMES);
    int home=-1;
    for(int i=0;i<a->volume_count;i++)if(!strcmp(a->volumes[i].id,"home"))home=i;
    assert(home>=0);tap_action(a,A_FS_VOLUME_ITEM+home);assert(await_job(a)&&a->screen==FILE_BROWSER);
    int folder=workflow_find_entry(a,"source-folder");assert(folder>=0);
    Button*row=test_button(a,A_FS_ENTRY+folder);assert(row);
    uint64_t start=milliseconds();int x=row->r.x+20,y=row->r.y+20;
    pointer(a,true,x,y,start);a->now=start+FS_LONG_MS+1;hold_tick(a);pointer(a,false,x,y,a->now+20);
    assert(a->fs_select&&sel_total(a)==1);
    int file=-1;for(int i=0;i<a->file_count;i++)if(!strcmp(a->files[i].name,"sample.ppm"))file=i;
    assert(file>=0&&test_press(a,A_FS_ENTRY+file,50)&&sel_total(a)==2);
    assert(test_press(a,A_FS_SEL_ARCHIVE,50)&&a->screen==FILE_PROMPT);
    copy(a->fs_prompt,sizeof(a->fs_prompt),"/published");
    tap_action(a,A_FS_PROMPT_NEXT);assert(a->screen==FILE_CONFIRM&&test_press(a,A_FS_CONFIRM,2000));
    assert(await_job(a)&&a->successful&&a->screen==FILE_BROWSER);
    int archive=workflow_find_entry(a,"published.tar.zst");assert(archive>=0);
    assert(test_press(a,A_FS_ENTRY_MENU+archive,50)&&await_job(a)&&a->screen==FILE_INFO);
    assert(test_press(a,A_FS_EXTRACT,50)&&test_press(a,A_FS_CONFIRM,2000));
    assert(await_job(a)&&a->successful&&a->screen==FILE_BROWSER);
    char content[PATH_LEN];snprintf(content,sizeof(content),"%s/published/source-folder/inside.txt",getenv("HOME"));
    assert(access(content,R_OK)==0);
    folder=workflow_find_entry(a,"source-folder");assert(folder>=0);
    files_long_press(a,folder);assert(a->fs_select&&a->fs_can_trash);
    assert(test_press(a,A_FS_SEL_DELETE,50)&&await_job(a)&&a->screen==FILE_CONFIRM&&a->fs_delete_known);
    assert(test_press(a,A_FS_CONFIRM,3000)&&await_job(a)&&a->successful&&a->fs_restore_batch[0]);
    assert(workflow_find_entry(a,"source-folder")<0&&test_press(a,D_TRASH_RESTORE,50));
    assert(await_job(a)&&a->successful&&workflow_find_entry(a,"source-folder")>=0&&!a->fs_restore_batch[0]);
    puts("PASS Files selection, Move to Trash review, hold, restore from Trash and directory readback");
    desktop_shutdown(a);
    puts("PASS shared Files selection, confirmed archive creation, extraction and published folder");
}
static void browser_fallback_test(App *a,const char *helper){
    a->preview=false;
    assert(shell_wl_paths(a));
    copy(desktop_browser_helper,sizeof(desktop_browser_helper),helper);
    screen(a,WEB_BROWSER);
    assert(test_press(a,A_WEB_ADDRESS,50)&&a->web_mode==1);
    const char *url="https://example.test/a?x=1&y=two";
    copy(a->web_entry,sizeof(a->web_entry),url);
    render(a);a->now+=WEB_KB_MS+1;
    assert(test_press(a,A_KB_ENTER,50)&&a->web_pid);
    uint64_t deadline=milliseconds()+8000;
    while(a->web_pid||a->web_fd>=0){
        web_poll(a);assert(milliseconds()<deadline);poll(NULL,0,10);
    }
    if(strcmp(a->web_url,url)||strcmp(a->web_note,"The system denied browser sandbox setup"))
        fprintf(stderr,"Browser fixture returned url=%s note=%s\n",a->web_url,a->web_note);
    assert(!strcmp(a->web_url,url)&&!strcmp(a->web_note,"The system denied browser sandbox setup"));
    assert(test_press(a,D_SYSTEM_BROWSER,50)&&desktop_state.pid);
    await_catalog(a);
    pid_t failed=fork();assert(failed>=0);
    if(!failed)_exit(1);
    a->web_pid=failed;
    deadline=milliseconds()+8000;
    while(a->web_pid){web_poll(a);assert(milliseconds()<deadline);poll(NULL,0,10);}
    assert(!strcmp(a->web_note,"Browser engine stopped"));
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
    int folder=-1;
    for(int i=0;i<a->file_count;i++)if(!strcmp(a->files[i].name,"source-folder"))folder=i;
    assert(folder>=0&&a->fs_copy_directories);
    tap_action(a,A_FS_ENTRY_MENU+folder);
    assert(await_job(a)&&a->screen==FILE_INFO);
    tap_action(a,A_FS_COPY);
    assert(a->screen==FILE_PROMPT&&a->fs_prompt_kind==J_FS_COPY_TREE);
    copy(a->fs_prompt,sizeof(a->fs_prompt),"/copied-folder");a->prompt_cursor=strlen(a->fs_prompt);
    tap_action(a,A_FS_PROMPT_NEXT);
    assert(a->screen==FILE_CONFIRM&&test_press(a,A_FS_CONFIRM,2000)&&await_job(a));
    assert(a->successful&&a->screen==FILE_BROWSER);
    char copied[PATH_LEN];snprintf(copied,sizeof(copied),"%s/copied-folder/inside.txt",getenv("HOME"));
    assert(access(copied,R_OK)==0);
    puts("PASS Files menu -> copy folder -> review -> hold to confirm -> published tree");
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
    const char *photos[]={"sample.webp","sample.tiff"};
    for(size_t n=0;n<sizeof(photos)/sizeof(photos[0]);n++){
        int index=0;
        while(index<a->file_count&&strcmp(a->files[index].name,photos[n]))index++;
        assert(index<a->file_count&&a->files[index].inode);
        tap_action(a,A_FS_ENTRY+index);
        assert(a->screen==PHOTO_VIEW&&desktop_player_pid>0);
        uint64_t until=milliseconds()+8000;
        while(!a->ph.shown[0]&&!a->ph.error[0]&&milliseconds()<until){
            a->now=milliseconds();desktop_player_tick(a);photo_pump(a);poll(NULL,0,10);
        }
        assert(!a->ph.error[0]&&a->ph.shown[0]&&a->ph.pixels&&a->ph.w==2&&a->ph.h==1);
        assert(a->ph.pixels[0]==0xff0000u&&a->ph.pixels[1]==0x0000ffu);
        tap_action(a,A_PH_QUEUE);
        assert(a->ph.queue_count==(int)n+1&&a->ph.queue[n].inode==a->files[index].inode);
        tap_action(a,A_PH_BACK);assert(a->screen==FILE_BROWSER);
    }
    puts("PASS Files -> checked WebP and TIFF descriptors -> native FFmpeg -> exact red and blue pixels -> photo queue");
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
    const char *check=getenv("MAINLINE_SHELL_TEST_MPRIS_PROBE");
    assert(check);
    pid_t probe=fork();assert(probe>=0);
    if(!probe){(void)close_range(3,~0u,0);execl(a->python,a->python,"-B",check,(char *)NULL);_exit(127);}
    int status;
    deadline=milliseconds()+12000;
    while(waitpid(probe,&status,WNOHANG)==0){
        assert(milliseconds()<deadline);
        a->now=milliseconds();desktop_player_tick(a);(void)poll(NULL,0,10);
    }
    assert(WIFEXITED(status)&&WEXITSTATUS(status)==0);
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
static void radio_wait(App*a,int expected){
    uint64_t deadline=milliseconds()+10000;
    for(;;){
        a->now=milliseconds();controls_tick(a);
        bool ready=false;
        switch(expected){
        case 1: ready=a->wifi_count&&a->wifi_nets[0].supported;break;
        case 2: ready=a->wifi_count&&a->wifi_nets[0].connected;break;
        case 3: ready=a->bt.count&&!strcmp(a->bt.devices[0].address,"09:02:03:04:05:06");break;
        case 4: ready=a->bt.pairing_kind==1;break;
        case 5: ready=a->bt.count&&a->bt.devices[0].paired;break;
        case 6: ready=a->bt.count&&a->bt.devices[0].connected;break;
        }
        if(ready)return;
        assert(milliseconds()<deadline);
        if(!controls.requests)controls.read_at=0;
        (void)poll(NULL,0,50);
    }
}
static void radio_ui_test(App*a){
    a->preview=false;
    controls_start(a,false);assert(controls.fd>=0);
    tap_action(a,D_NETWORK);assert(a->screen==WIFI);radio_wait(a,1);
    assert(test_press(a,A_WIFI_NET,50)&&a->screen==FILE_PROMPT&&a->fs_prompt_kind==J_WIFI_PASS);
    copy(a->fs_prompt,sizeof(a->fs_prompt),"discarded");
    tap_action(a,A_NAV_HOME);
    assert(a->screen==HOME&&!a->fs_prompt[0]&&!a->wifi_edit_password[0]);
    controls_tick(a);
    tap_action(a,D_NETWORK);radio_wait(a,1);
    assert(test_press(a,A_WIFI_NET,50)&&a->screen==FILE_PROMPT);
    copy(a->fs_prompt,sizeof(a->fs_prompt),"test-key-only");
    tap_action(a,A_FS_PROMPT_NEXT);assert(a->screen==WIFI&&!a->wifi_edit_password[0]&&!a->wifi_password_file[0]);
    radio_wait(a,2);
    tap_action(a,D_BLUETOOTH);assert(a->screen==BT_PAGE);radio_wait(a,3);
    assert(test_press(a,A_BT_DEVICE,50)&&a->mu.device_sheet);
    assert(test_press(a,A_BT_CONNECT,50));radio_wait(a,4);
    assert(!strcmp(a->bt.pairing_passkey,"348512"));
    assert(test_press(a,A_BT_PAIR_YES,50));radio_wait(a,5);
    assert(test_press(a,A_BT_DEVICE,50)&&test_press(a,A_BT_CONNECT,50));radio_wait(a,6);
    assert(!a->job.pid&&!a->allow_power);
    controls_stop();
    puts("PASS shared C Wi-Fi and Bluetooth pages, Wi-Fi prompt, BlueZ comparison and connect via the private system bus");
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
static void desktop_typography_test(App *a)
{
    assert(!desktop_system_text("Програми • Applications"));
    const char *arabic="مكتبة";
    assert(desktop_system_text(arabic)&&desktop_system_text("Cafe\xcc\x81"));
    DesktopText *item=desktop_single_line(arabic,1,-1);
    assert(item->measured>0&&item->lines==1&&pango_layout_get_unknown_glyphs_count(item->layout)==0);
    PangoLayoutLine *line=pango_layout_get_line_readonly(item->layout,0);
    assert(line&&line->resolved_dir==PANGO_DIRECTION_RTL);
    cairo_surface_t *before=item->mask;
    assert(!before);
    desktop_paint_layout(a,20,20,0xffffffu,item);
    assert(item->mask&&cairo_surface_status(item->mask)==CAIRO_STATUS_SUCCESS);
    unsigned ink=0;
    for(int y=20;y<20+item->spacing;y++)
        for(int x=20;x<20+item->measured;x++)if(a->pixels[(size_t)y*NW+x])ink++;
    assert(ink>30);
    assert(desktop_single_line(arabic,1,-1)==item);
    const char *mixed="English العربية Café 中國 English العربية";
    DesktopText *wrapped_text=desktop_layout(mixed,0,100,2,nx(28),false);
    assert(wrapped_text->lines==2&&pango_layout_is_ellipsized(wrapped_text->layout));
    a->screen=HOME;a->focus=-1;a->button_count=0;shell_wl.app=a;
    register_button(a,(Rect){20,20,80,40},D_TASKS,false,0);
    register_button(a,(Rect){140,20,80,40},D_SETTINGS,true,0);
    register_button(a,(Rect){240,20,80,40},D_APPS,true,0);
    shell_wl_key_text(KEY_TAB,true);assert(a->focus==1);
    shell_wl_key_text(KEY_TAB,true);assert(a->focus==2);
    a->hw_mods=HW_SHIFT;shell_wl_key_text(KEY_TAB,true);assert(a->focus==1);a->hw_mods=0;
    desktop_focus_ring(a);
    assert((a->pixels[(size_t)nx(24)*NW+nx(165)]&0xffffffu)==0xffffffu);
    shell_wl_key_text(KEY_SPACE,true);shell_wl_key_text(KEY_SPACE,false);
    assert(a->screen==TOOLS);
    a->screen=FILE_EDIT;
    copy(a->fs_text,sizeof(a->fs_text),"مرحبا بالعالم\nCafe\xcc\x81");
    a->fs_length=a->fs_cursor=strlen(a->fs_text);
    Rect box=text_box(a),content=text_content(box);
    text_layout(a,false,content.w);
    assert(a->desktop_editor&&a->text_row_count==2);
    int caret=desktop_editor_x(a,0);
    assert(caret>content.w/2&&desktop_editor_position(a,a->fs_text,0,caret)==0);
    text_viewport(a,box,false,true);
    erase_character(a);
    assert(!strcmp(a->fs_text,"مرحبا بالعالم\nCaf")&&a->fs_cursor==strlen(a->fs_text));
    copy(a->fs_text,sizeof(a->fs_text),"Latin");
    text_layout(a,false,content.w);
    assert(!a->desktop_editor);
    puts("PASS system fonts, bidi, wrapped ellipsis, editor RTL hit testing, grapheme deletion, Tab and Space");
}
static const GgPane *desktop_pane_at(Rect r){
    for(int i=0;i<gg_count;i++){
        const GgPane *p=&gg.panes[i];
        if(p->box[0]==nx(r.x)&&p->box[1]==nx(r.y)&&p->box[2]==nx(r.x+r.w)&&p->box[3]==nx(r.y+r.h))
            return p;
    }
    return NULL;
}

static const GgPane *desktop_action_pane(App *a,int action){
    const Button *b=test_button(a,action);
    assert(b&&b->enabled);
    return desktop_pane_at(b->r);
}
static void desktop_inner_glass_test(App *a){
    assert(preview(a,"files"));render(a);
    Rect volume=test_button(a,A_FS_VOLUME_ITEM)->r;
    volume.y+=3;volume.h-=10;
    assert(desktop_pane_at(volume)&&desktop_pane_at(volume)->kind==GG_INLAID_BUTTON);
    assert(preview(a,"file-browser"));render(a);
    assert(desktop_action_pane(a,A_FS_ENTRY)->kind==GG_INLAID_BUTTON);
    assert(desktop_action_pane(a,A_FS_ENTRY_MENU)->kind==GG_INLAID_BUTTON);
    assert(preview(a,"file-select"));render(a);
    assert(desktop_action_pane(a,A_FS_ENTRY)->kind==GG_INLAID_BUTTON);
    a->fs_select=false;
    assert(preview(a,"quick-settings"));a->mu.count=2;render(a);
    assert(desktop_action_pane(a,A_QS_MEDIA_OPEN)->kind==GG_INLAID_BUTTON);
    const int transport[]={A_QS_MEDIA_PREV,A_QS_MEDIA_PLAY,A_QS_MEDIA_NEXT};
    for(size_t i=0;i<sizeof(transport)/sizeof(*transport);i++){
        Rect r=test_button(a,transport[i])->r;
        r.x+=6;r.y+=6;r.w-=12;r.h-=12;
        assert(desktop_pane_at(r)&&desktop_pane_at(r)->kind==GG_INLAID_BUTTON);
    }
    assert(!glass_inlay);
    assert(gg_client_frame(a,GG_UPLOAD_FRAME|GG_UPLOAD_UNDER|GG_NEW_PANES|GG_OUT));
    a->qs.visible=false;
}

static void desktop_glass_test(App *a,const char *helper){
    const char *profiles[]={"daylight","aurora","amoled"};
    const int home[]={D_APPS,D_TASKS,A_FILES,A_TERMINAL,D_BROWSER,D_SETTINGS,D_MEDIA,A_THEME};
    desktop_state.count=1;desktop_state.total=1;desktop_state.matched=1;
    DesktopApp *entry=&desktop_state.apps[0];
    copy(entry->name,sizeof(entry->name),"Test launcher");
    entry->has_icon=true;
    for(int i=0;i<DESKTOP_ICON_PX*DESKTOP_ICON_PX;i++){
        entry->icon[i*4]=180;entry->icon[i*4+1]=60;entry->icon[i*4+2]=36;entry->icon[i*4+3]=255;
    }
    assert(gg_client_start(helper,NULL,-1));
    glass_style_set(GLASS_REAL);
    for(size_t t=0;t<sizeof(profiles)/sizeof(*profiles);t++){
        assert(theme_select(a,profiles[t]));
        for(unsigned effects=FX_BALANCED;effects<=FX_MAX;effects++){
            ui_effects=effects;
            a->screen=HOME;desktop_state.view=0;render(a);
            const GgPane *reference=desktop_action_pane(a,D_MEDIA);
            assert(reference&&reference->kind==GG_INLAID_BUTTON);
            for(size_t i=0;i<sizeof(home)/sizeof(*home);i++){
                const GgPane *pane=desktop_action_pane(a,home[i]);
                assert(pane&&pane->kind==reference->kind&&pane->body==reference->body);
            }
            assert(gg_client_frame(a,GG_UPLOAD_FRAME|GG_UPLOAD_UNDER|GG_NEW_PANES|GG_OUT));
            for(int keyboard=0;keyboard<=1;keyboard++){
                desktop_state.view=1;desktop_state.search_keyboard=keyboard;render(a);
                const GgPane *pane=desktop_action_pane(a,D_APP);
                assert(pane&&pane->kind==GG_INLAID_BUTTON);
                assert(desktop_action_pane(a,D_SEARCH)->kind==GG_INLAID_BUTTON);
                if(effects==FX_MAX){
                    const Rect box=test_button(a,D_APP)->r;
                    int x=nx(box.x+(keyboard?24:40)),y=nx(box.y+(keyboard?34:38));
                    assert((gg.under[(size_t)y*GG_STRIDE+x]>>24)>192);
                    assert((a->pixels[(size_t)y*NW+x]>>24)==255);
                }
                assert(gg_client_frame(a,GG_UPLOAD_FRAME|GG_UPLOAD_UNDER|GG_NEW_PANES|GG_OUT));
            }
            desktop_state.search_keyboard=false;
            a->screen=TOOLS;render(a);assert(desktop_action_pane(a,A_GLASS)->kind==GG_INLAID_BUTTON);
            assert(gg_client_frame(a,GG_UPLOAD_FRAME|GG_UPLOAD_UNDER|GG_NEW_PANES|GG_OUT));
            desktop_inner_glass_test(a);
        }
    }
    ui_effects=FX_OFF;a->screen=HOME;desktop_state.view=0;render(a);
    assert(!gg_mode&&!gg_count&&!glass_inlay);
    gg_client_stop(false);
    puts("PASS desktop glass across three profiles, Balanced and Maximum, icon underlay and effects off");
}

int main(int argc,char **argv){
    App *a=calloc(1,sizeof(*a));assert(a);initialize(a);desktop_mode=true;
    a->preview=true;a->device=false;a->allow_power=false;a->animate=false;
    if(argc==3&&!strcmp(argv[1],"--glass")){desktop_glass_test(a,argv[2]);free(a->pixels);free(a);return 0;}
    if(argc==3&&!strcmp(argv[1],"--browser-fallback")){browser_fallback_test(a,argv[2]);free(a->pixels);free(a);return 0;}
    if(argc==2&&!strcmp(argv[1],"--save-as")){save_as_test(a);free(a->pixels);free(a);return 0;}
    if(argc==2&&!strcmp(argv[1],"--archives")){archive_ui_test(a);free(a->pixels);free(a);return 0;}
    if(argc==2&&!strcmp(argv[1],"--typography")){desktop_typography_test(a);free(a->pixels);free(a);return 0;}
    if(argc==2&&!strcmp(argv[1],"--radios")){radio_ui_test(a);free(a->pixels);free(a);return 0;}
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
    assert(a->screen==FILE_BROWSER&&a->fs_select&&sel_total(a)==1&&!a->job.pid);
    cancel_pointer(a);
    tap_action(a,A_FS_SEL_CANCEL);tap_action(a,A_FS_ENTRY_MENU);
    assert(a->screen==FILE_INFO&&!strcmp(a->fs_selected.path,"/not-on-disk.txt"));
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
    glass_setting_set(0,glass_ranges[0].initial);glass_mirror_wanted=false;a->glass_motion=false;
    desktop_prefs_save(a);assert(!desktop_state.config_failed);
    struct stat saved;assert(stat(desktop_state.config_path,&saved)==0&&S_ISREG(saved.st_mode)&&!(saved.st_mode&0077));
    assert(theme_select(a,themes[0].code));ui_terminal=&terminal_schemes[0];ui_language=0;
    ui_effects=0;a->nav_mode=NAV_GESTURES;glass_mirror_wanted=true;a->glass_motion=true;
    desktop_prefs_load(a);
    assert(ui_theme==&themes[2]&&ui_terminal==&terminal_schemes[3]&&ui_language==2);
    assert(ui_effects==FX_COUNT-1&&a->nav_mode==NAV_BUTTONS&&!glass_mirror_wanted&&!a->glass_motion);
    /* Explicit safe policy: unsupported recovery actions never start a helper. */
    const int maintenance[]={A_BACKUP,A_RESTORE,A_REBOOT,A_FS_MOUNT_RW,A_FS_FORMAT_EXT4,A_USB_FILES};
    for(unsigned n=0;n<sizeof(maintenance)/sizeof(*maintenance);n++){
        assert(desktop_action(a,maintenance[n]));assert(!a->job.pid&&!desktop_state.pid&&!a->allow_power);
    }
    char *forbidden[]={"/usr/bin/python3","/not-a-desktop-helper",NULL};
    assert(!launch_job(a,J_WIPE,forbidden)&&!a->job.pid&&!strcmp(a->status,"SHELL_CAPABILITY_UNAVAILABLE"));
    assert(unlink(desktop_state.config_path)==0);
    free(a->theme_image);free(a->backdrop);free(a->pixels);free(a);
    printf("{\"ok\":true,\"navigation_cases\":%u,\"checks\":[\"dirty_editor_resume\",\"new_empty_file_resume\",\"private_xdg_preferences\",\"terminal_palette_persistence\",\"recovery_actions_unavailable\",\"recovery_job_gate\",\"selected_entry_identity\",\"desktop_file_long_press_selection\"]}\n",cases);
    return 0;
}
