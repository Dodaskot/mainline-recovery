/* SPDX-License-Identifier: MIT
 * User-session policy for the shared Mainline Recovery renderer.
 * Included after the existing UI helpers; no recovery service is started here.
 */
#ifndef MAINLINE_DESKTOP_UI_H
#define MAINLINE_DESKTOP_UI_H

enum { D_APPS=49000,D_TASKS,D_SETTINGS,D_REFRESH,D_PREVIOUS,D_NEXT,D_BROWSER,
       D_MEDIA,D_NETWORK,D_BLUETOOTH,D_SOUND,D_LOCK,D_HOME,D_SYSTEM_SETTINGS,
       D_SEARCH,D_CLEAR_SEARCH,D_APP=50000,D_ACTIVATE=51000,D_CLOSE=52000 };
#include <glib.h>

#define DESKTOP_PAGE 8
#define DESKTOP_ICON_PX 72
typedef struct {
    char id[512],name[192],description[256];
    bool has_icon;
    uint8_t icon[DESKTOP_ICON_PX * DESKTOP_ICON_PX * 4];
} DesktopApp;
static struct {
    DesktopApp apps[DESKTOP_PAGE];
    int count,total,matched,app_page,view,page,task_count;
    char query[192];
    bool search_keyboard,catalog_pending,catalog_failed;
    uint64_t catalog_due;
    uint32_t task_ids[DESKTOP_PAGE];
    pid_t pid;bool catalog_job,hide_after,locker,config_failed;
    uint64_t checked_at,save_at,job_started;
    char config_path[PATH_LEN],result_path[PATH_LEN],os_name[192],last_config[1024];
} desktop_state;

/* GLib expands locale variants and respects LANGUAGE, LC_ALL, LC_MESSAGES and LANG. */
static unsigned desktop_session_language(void){
    const gchar *const *names=g_get_language_names();
    for(;*names;names++){
        if(!strcmp(*names,"C")||!strcmp(*names,"POSIX"))return 0;
        for(unsigned n=0;n<LANGUAGE_COUNT;n++)if(!strcmp(*names,language_codes[n]))return n;
    }
    return 0;
}
static char*desktop_read_json(const char*path){
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return NULL;
    struct stat st;if(fstat(fd,&st)<0||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||st.st_size<0||st.st_size>JSON_LIMIT){close(fd);return NULL;}
    char*data=calloc((size_t)st.st_size+1,1);if(!data){close(fd);return NULL;}
    size_t done=0;while(done<(size_t)st.st_size){ssize_t n=read(fd,data+done,(size_t)st.st_size-done);if(n<0&&errno==EINTR)continue;if(n<=0){free(data);close(fd);return NULL;}done+=(size_t)n;}
    close(fd);return data;
}
static void desktop_prefs_load(App*a){
    char*data=desktop_read_json(desktop_state.config_path);if(!data)return;
    JsonToken tokens[160];Json j;if(json_parse(&j,data,tokens,160)>0){
        char theme[64];jstring(&j,0,"theme",theme,sizeof(theme));if(theme[0])(void)theme_select(a,theme);
        unsigned value=(unsigned)json_uint(&j,json_get(&j,0,"effects"),ui_effects);if(value<FX_COUNT)ui_effects=value;
        value=(unsigned)json_uint(&j,json_get(&j,0,"language"),ui_language);if(value<LANGUAGE_COUNT)ui_language=value;
        char terminal[64];jstring(&j,0,"terminal_scheme",terminal,sizeof(terminal));if(terminal[0])(void)terminal_select(terminal);
        value=(unsigned)json_uint(&j,json_get(&j,0,"navigation"),a->nav_mode);if(value<=NAV_OFF)a->nav_mode=(int)value;
        value=(unsigned)json_uint(&j,json_get(&j,0,"animation"),a->animation);if(value<ANIMATION_COUNT){a->animation=value;a->animate=value!=ANIM_OFF&&a->tr.from&&a->tr.to;}
        static const char*keys[]={"glass_light","glass_height","glass_power","glass_dispersion"};
        for(int k=0;k<GLASS_SETTING_COUNT;k++)glass_setting_set(k,(int)json_uint(&j,json_get(&j,0,keys[k]),glass_setting(k)));
        glass_style_set((int)json_uint(&j,json_get(&j,0,"glass_style"),GLASS_REAL));
        glass_mirror_wanted=json_bool(&j,json_get(&j,0,"glass_mirror"),1);
        a->glass_gpu=json_bool(&j,json_get(&j,0,"glass_gpu"),true);
        a->glass_motion=json_bool(&j,json_get(&j,0,"glass_motion"),true);
    }free(data);
}
/* Keep only the selected wallpaper for the system locker. A compositor
 * screenshot could contain documents, notifications or other private windows. */
static void desktop_lock_wallpaper(App *a){
    static char last_theme[64];
    static unsigned last_generation;
    if(!a->workdir[0]||(!strcmp(last_theme,ui_theme->code)&&last_generation==theme_files_generation))return;
    copy(last_theme,sizeof(last_theme),ui_theme->code);
    last_generation=theme_files_generation;
    char path[PATH_LEN],temporary[PATH_LEN];
    if(snprintf(path,sizeof(path),"%s/lock-wallpaper.png",a->workdir)>=(int)sizeof(path))return;
    if(!ui_theme->backdrop||!a->backdrop){unlink(path);return;}
    if(snprintf(temporary,sizeof(temporary),"%s.%ld",path,(long)getpid())>=(int)sizeof(temporary))return;
    /* Sample the same softened wallpaper surface and tint as the Recovery lockscreen. */
    enum { W=270, H=600 };
    uint32_t *frame=malloc(W*H*sizeof(*frame));
    if(!frame){unlink(path);return;}
    for(int y=0;y<H;y++)for(int x=0;x<W;x++)
        frame[y*W+x]=canvas_blend(a->backdrop[(size_t)(y*NH/H)*NW+x*NW/W],BG,120);
    bool ok=write_png(temporary,frame,W,H)&&chmod(temporary,0600)==0&&rename(temporary,path)==0;
    free(frame);
    if(!ok){unlink(temporary);unlink(path);}
}
static void desktop_prefs_save(App*a){
    if(!desktop_state.config_path[0])return;
    desktop_lock_wallpaper(a);
    char data[1024];int length=snprintf(data,sizeof(data),
        "{\"schema\":\"mainline.shell.settings.v1\",\"theme\":\"%s\",\"effects\":%u,\"language\":%u,\"navigation\":%d,\"animation\":%u,\"terminal_scheme\":\"%s\",\"glass_light\":%d,\"glass_height\":%d,\"glass_power\":%d,\"glass_dispersion\":%d,\"glass_style\":%d,\"glass_mirror\":%s,\"glass_motion\":%s,\"glass_gpu\":%s,\"notification_palette\":[%u,%u,%u],\"lock_palette\":[%u,%u,%u,%u,%u]}\n",
        ui_theme->code,ui_effects,ui_language,a->nav_mode,(unsigned)a->animation,ui_terminal->code,glass_setting(0),glass_setting(1),glass_setting(2),glass_setting(3),glass_light.style,glass_mirror_wanted?"true":"false",a->glass_motion?"true":"false",a->glass_gpu?"true":"false",ui_theme->panel,ui_theme->text,ui_theme->grad_top,ui_theme->bg,ui_theme->panel,ui_theme->text,ui_theme->accent,ui_theme->on_accent);
    if(length<0||(size_t)length>=sizeof(data)||!strcmp(data,desktop_state.last_config))return;
    char temporary[PATH_LEN];if(snprintf(temporary,sizeof(temporary),"%s.%ld.tmp",desktop_state.config_path,(long)getpid())>=(int)sizeof(temporary))return;
    int fd=open(temporary,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);bool ok=fd>=0;
    if(fd>=0){size_t done=0;while(done<(size_t)length){ssize_t n=write(fd,data+done,(size_t)length-done);if(n<0&&errno==EINTR)continue;if(n<=0){ok=false;break;}done+=(size_t)n;}if(fsync(fd)<0)ok=false;if(close(fd)<0)ok=false;}
    if(ok)ok=rename(temporary,desktop_state.config_path)==0;
    if(!ok){unlink(temporary);if(!desktop_state.config_failed){toast(a,"Settings could not be saved");desktop_state.config_failed=true;}}
    else{copy(desktop_state.last_config,sizeof(desktop_state.last_config),data);desktop_state.config_failed=false;}
}
static bool desktop_spawn(App*a,const char*operation,const char*value,const char*extra1,const char*extra2){
    if(desktop_state.pid){toast(a,"Please wait");return false;}
    if(!desktop_helper_path[0]){toast(a,"Desktop services are unavailable");return false;}
    if(snprintf(desktop_state.result_path,sizeof(desktop_state.result_path),"%s/desktop-%ld.json",a->workdir,(long)getpid())>=(int)sizeof(desktop_state.result_path))return false;
    unlink(desktop_state.result_path);
    pid_t pid=fork();if(pid<0){toast(a,"Could not start desktop service");return false;}
    if(pid==0){
        (void)close_range(3,~0u,0);unsetenv("A22X_RECOVERY_LOCK_FD");unsetenv("A22X_RECOVERY_LOCK_SHARED");unsetenv("A22X_LOCK_WAIT_UNTIL");
        int null=open("/dev/null",O_RDWR);if(null>=0){dup2(null,0);dup2(null,1);if(null>2)close(null);}
        char*args[12]={a->python,"-B",desktop_helper_path,"--output",desktop_state.result_path,(char*)operation,NULL};
        int n=6;if(!strcmp(operation,"catalog"))args[n++]="--icons";if(value)args[n++]=(char*)value;if(extra1)args[n++]=(char*)extra1;if(extra2)args[n++]=(char*)extra2;args[n]=NULL;
        execv(a->python,args);_exit(127);
    }
    desktop_state.pid=pid;desktop_state.catalog_job=!strcmp(operation,"catalog");desktop_state.job_started=milliseconds();
    desktop_state.hide_after=!strcmp(operation,"launch")||!strcmp(operation,"role")||!strcmp(operation,"open-file")||!strcmp(operation,"open-browser");a->dirty=true;return true;
}
static void desktop_request_catalog(App *a,int page,unsigned delay_ms){
    desktop_state.app_page=page;
    desktop_state.catalog_pending=true;
    desktop_state.catalog_failed=false;
    desktop_state.catalog_due=milliseconds()+delay_ms;
    desktop_state.count=0;
    if(a->pressed_action>=D_APP&&a->pressed_action<D_APP+DESKTOP_PAGE)cancel_pointer(a);
    a->button_count=0;
    a->focus=-1;
    a->dirty=true;
}
static void desktop_start_catalog(App *a){
    char query[sizeof(desktop_state.query)+8],page[40],limit[32];
    snprintf(query,sizeof(query),"--query=%s",desktop_state.query);
    snprintf(page,sizeof(page),"--page=%d",desktop_state.app_page);
    snprintf(limit,sizeof(limit),"--limit=%d",DESKTOP_PAGE);
    desktop_state.catalog_pending=false;
    desktop_state.catalog_failed=!desktop_spawn(a,"catalog",query,page,limit);
}
static void desktop_catalog_accept(App*a,const Json*j){
    /* A newer query or page was requested while this child was running. */
    if(desktop_state.catalog_pending)return;
    desktop_state.count=0;int list=json_get(j,0,"apps");
    if(list>=0&&j->tokens[list].type==J_ARRAY)for(int i=list+1;i<j->count&&j->tokens[i].start<j->tokens[list].end&&desktop_state.count<DESKTOP_PAGE;i=json_next(j,i)){
        DesktopApp*app=&desktop_state.apps[desktop_state.count];memset(app,0,sizeof(*app));
        jstring(j,i,"id",app->id,sizeof(app->id));jstring(j,i,"name",app->name,sizeof(app->name));jstring(j,i,"description",app->description,sizeof(app->description));
        int raster=json_get(j,i,"icon_rgba");
        if(raster>=0 && j->tokens[raster].type==J_STRING){
            JsonToken t=j->tokens[raster];
            int length=t.end-t.start;
            if(length==(int)((sizeof(app->icon)+2)/3*4)){
                int state=0; guint save=0;
                app->has_icon=g_base64_decode_step(j->text+t.start,(gsize)length,
                    app->icon,&state,&save)==sizeof(app->icon);
            }
        }
        if(app->id[0]&&app->name[0])desktop_state.count++;
    }
    jstring(j,0,"os",desktop_state.os_name,sizeof(desktop_state.os_name));int capabilities=json_get(j,0,"capabilities");desktop_state.locker=json_bool(j,json_get(j,capabilities,"external_locker"),0);
    desktop_state.total=(int)json_uint(j,json_get(j,0,"total"),desktop_state.count);
    desktop_state.matched=(int)json_uint(j,json_get(j,0,"matched"),desktop_state.count);
    desktop_state.app_page=(int)json_uint(j,json_get(j,0,"page"),0);
    a->dirty=true;
}
static bool desktop_config_parent(char*path){
    if(!path[0]||path[0]!='/')return false;
    size_t length=strlen(path);
    for(size_t n=1;n<=length;n++)if(path[n]=='/'||path[n]==0){
        char saved=path[n];path[n]=0;struct stat st;
        if(lstat(path,&st)<0){if(errno!=ENOENT||mkdir(path,0700)<0){path[n]=saved;return false;}if(lstat(path,&st)<0){path[n]=saved;return false;}}
        bool valid=S_ISDIR(st.st_mode);if(n==length)valid=valid&&st.st_uid==getuid()&&!(st.st_mode&0022);
        path[n]=saved;if(!valid)return false;
    }return true;
}
static bool desktop_initialize(App*a){
    const char*base=getenv("XDG_CONFIG_HOME"),*user_home=getenv("HOME");char directory[PATH_LEN],parent[PATH_LEN];
    if(base&&base[0]=='/'){if(snprintf(parent,sizeof(parent),"%s",base)>=(int)sizeof(parent))return false;}
    else{if(!user_home||user_home[0]!='/')return false;if(snprintf(parent,sizeof(parent),"%s/.config",user_home)>=(int)sizeof(parent))return false;}
    if(!desktop_config_parent(parent))return false;
    if(snprintf(directory,sizeof(directory),"%s/mainline-shell",parent)>=(int)sizeof(directory))return false;
    if(!private_workdir(directory))return false;
    if(snprintf(desktop_state.config_path,sizeof(desktop_state.config_path),"%s/settings.json",directory)>=(int)sizeof(desktop_state.config_path))return false;
    copy(desktop_state.os_name,sizeof(desktop_state.os_name),"Linux");
    a->device=false;a->allow_power=false;a->locked=false;
    a->bt.known=true;a->bt.available=false;a->sound_available=false;
    a->battery[0]=0; /* Battery detection is optional and must come from the host, never sample data. */
    if(snprintf(desktop_theme_dir,sizeof(desktop_theme_dir),"%s/themes",directory)>=(int)sizeof(desktop_theme_dir))return false;
    theme_folders[0]=NULL;theme_folders[1]=desktop_theme_dir;theme_files_scan();
    desktop_prefs_load(a);desktop_state.save_at=milliseconds();
    desktop_start_catalog(a);return true;
}
#include "desktop_display.h"

static void desktop_tick(App*a){
    desktop_display_tick(a);
    if(desktop_state.pid){
        int status=0;pid_t done=waitpid(desktop_state.pid,&status,WNOHANG);
        if(done==desktop_state.pid){
            desktop_state.pid=0;char*data=desktop_read_json(desktop_state.result_path);bool success=false;
            JsonToken*tokens=calloc(32768,sizeof(*tokens));Json j;
            if(data&&tokens&&json_parse(&j,data,tokens,32768)>0){
                success=WIFEXITED(status)&&WEXITSTATUS(status)==0&&json_bool(&j,json_get(&j,0,"ok"),0);
                if(success&&desktop_state.catalog_job)desktop_catalog_accept(a,&j);
                if(!success){char message[384];jstring(&j,json_get(&j,0,"error"),"message",message,sizeof(message));toast(a,message[0]?message:"Desktop operation failed");}
            }else toast(a,"Desktop service did not return a result");
            if(desktop_state.catalog_job&&!desktop_state.catalog_pending)desktop_state.catalog_failed=!success;
            free(tokens);free(data);unlink(desktop_state.result_path);
            if(success&&desktop_state.hide_after)wayland_home_hide();
            a->dirty=true;
        }else if(done<0&&errno==ECHILD){desktop_state.pid=0;toast(a,"Desktop operation could not be verified");}
        else if(a->now>desktop_state.job_started+20000u){kill(desktop_state.pid,SIGTERM);desktop_state.job_started=a->now;toast(a,"Desktop service timed out");}
    }
    if(!desktop_state.pid&&desktop_state.catalog_pending&&a->now>=desktop_state.catalog_due)desktop_start_catalog(a);
    if(a->now-desktop_state.save_at>500){desktop_state.save_at=a->now;desktop_prefs_save(a);}
    int tasks=wayland_window_count();if(tasks!=desktop_state.task_count){desktop_state.task_count=tasks;if(desktop_state.view==2){cancel_pointer(a);a->button_count=0;a->dirty=true;}}
}
static bool desktop_wait_child(pid_t pid,unsigned milliseconds_limit){
    uint64_t deadline=milliseconds()+milliseconds_limit;
    for(;;){int status;pid_t done=waitpid(pid,&status,WNOHANG);
        if(done==pid||(done<0&&errno==ECHILD))return true;
        if(done<0&&errno!=EINTR)return false;
        if(milliseconds()>=deadline)return false;
        (void)poll(NULL,0,20);
    }
}
static void desktop_stop_child(pid_t pid){
    if(pid<=0||desktop_wait_child(pid,0))return;
    (void)kill(pid,SIGTERM);
    if(!desktop_wait_child(pid,2000)){(void)kill(pid,SIGKILL);(void)desktop_wait_child(pid,1000);}
}
static void desktop_shutdown(App*a){
    display_worker_close();
    if(desktop_display.pid)(void)desktop_wait_child(desktop_display.pid,6000);
    desktop_prefs_save(a);
    if(desktop_state.pid){desktop_stop_child(desktop_state.pid);desktop_state.pid=0;}
    /* A Start reply may still be in the job pipe, so drain it before looking up
       the session receipt. Files receive SIGTERM first to remove staged output. */
    bool terminal_used=a->terminal_known||a->terminal_session[0]||(a->job.pid&&terminal_job(a->job.kind));
    a->queued_action=0;a->terminal_paused=true;
    uint64_t deadline=milliseconds()+8000;
    while(a->job.pid&&milliseconds()<deadline){a->now=milliseconds();poll_job(a);if(a->job.pid)(void)poll(NULL,0,20);}
    if(a->job.pid){
        if(!a->job.reaped)(void)kill(a->job.pid,SIGTERM);
        deadline=milliseconds()+2000;
        while(a->job.pid&&milliseconds()<deadline){a->now=milliseconds();poll_job(a);if(a->job.pid)(void)poll(NULL,0,20);}
        if(a->job.pid&&!a->job.reaped)desktop_stop_child(a->job.pid);
    }
    if(terminal_used){
        pid_t pid=fork();
        if(pid==0){
            (void)close_range(3,~0u,0);int null=open("/dev/null",O_RDWR);
            if(null>=0){dup2(null,0);dup2(null,1);if(null>2)close(null);}
            char*args[]={a->python,"-B",a->terminal_helper,"--mode","desktop","shutdown",NULL};
            execv(a->python,args);_exit(127);
        }
        if(pid>0&&!desktop_wait_child(pid,8000))desktop_stop_child(pid);
    }
}
static void desktop_title(App*a,const char*title,const char*subtitle){
    text(a,28,112,3,TEXT,title);if(subtitle&&subtitle[0]){raw_text(true);ellipsis(a,30,192,660,0,MUTED,subtitle);raw_text(false);}
}
/* The shared material takes printed icons under the glass; titles are drawn after closing it. */
static void desktop_tile_surface(App *a,Rect box,int radius,int action){
    glass_inlay=glass_theme_profile()!=0;
    surface(a,box,radius,PANEL,action);
}
static void desktop_tile(App*a,Rect box,const char*title,const char*note,int glyph,int id){
    desktop_tile_surface(a,box,28,id);
    icon_chip(a,(Rect){box.x+20,box.y+18,60,60},24,ICON_FILL);
    if(id>=D_APP && id<D_APP+desktop_state.count && desktop_state.apps[id-D_APP].has_icon){
        fx_over(a,(Rect){box.x+26,box.y+24,48,48});
        canvas_rgba(a->pixels,canvas_bounds(a),nx(box.x+26),nx(box.y+24),
                    desktop_state.apps[id-D_APP].icon,DESKTOP_ICON_PX,DESKTOP_ICON_PX);
    }else icon(a,glyph,box.x+32,box.y+30,36,ORANGE);
    glass_close_inlay(a,box,(Rect){box.x+20,box.y+18,60,60});
    /* GIO already localized desktop entry names and descriptions. */
    bool entry=id>=D_APP&&id<D_APP+desktop_state.count;
    raw_text(entry);ellipsis(a,box.x+20,box.y+96,box.w-40,1,TEXT,title);if(note&&note[0])ellipsis(a,box.x+20,box.y+143,box.w-40,0,MUTED,note);raw_text(false);
    register_labeled_button(a,box,id,true,0,entry?title:tr(title));button_glyph(a,id,glyph);
}
static bool desktop_apps_visible(const App *a){
    return desktop_mode&&a->screen==HOME&&desktop_state.view==1&&!a->qs.visible;
}
static void desktop_search_append(App *a,uint32_t cp){
    char encoded[5];
    size_t length=strlen(desktop_state.query),size=utf8_encode(cp,encoded);
    if(cp<32||cp==127||!size||length+size>=sizeof(desktop_state.query))return;
    memcpy(desktop_state.query+length,encoded,size+1);
    desktop_request_catalog(a,0,120);
}
static void desktop_app_list(App *a){
    bool keyboard=desktop_state.search_keyboard;
    bool pending=desktop_state.catalog_pending||(desktop_state.pid&&desktop_state.catalog_job);
    char summary[96];
    if(pending||desktop_state.catalog_failed)summary[0]=0;
    else snprintf(summary,sizeof(summary),T("Applications: %d"),desktop_state.matched);
    desktop_title(a,"Applications",summary);

    Rect search={28,232,desktop_state.query[0]?544:664,84};
    desktop_tile_surface(a,search,24,D_SEARCH);
    icon(a,ICON_KEYBOARD,50,254,36,ORANGE);
    glass_close_inlay(a,search,(Rect){50,254,36,36});
    raw_text(desktop_state.query[0]!=0);
    ellipsis(a,104,255,search.w-96,1,desktop_state.query[0]?TEXT:MUTED,
             desktop_state.query[0]?desktop_state.query:"Search applications");
    raw_text(false);
    register_labeled_button(a,search,D_SEARCH,true,0,tr("Search applications"));
    if(desktop_state.query[0])button(a,(Rect){584,232,108,84},"Clear",D_CLEAR_SEARCH,true,false,0);

    for(int n=0;n<desktop_state.count;n++){
        DesktopApp *app=&desktop_state.apps[n];
        if(keyboard){
            Rect row={28+(n%2)*340,344+(n/2)*104,324,94};
            desktop_tile_surface(a,row,20,D_APP+n);
            int inset=16;
            if(app->has_icon){
                fx_over(a,(Rect){row.x+12,row.y+22,48,48});
                canvas_rgba(a->pixels,canvas_bounds(a),nx(row.x+12),nx(row.y+22),
                            app->icon,DESKTOP_ICON_PX,DESKTOP_ICON_PX);
                inset=72;
            }
            glass_close_inlay(a,row,(Rect){row.x+12,row.y+22,app->has_icon?48:0,48});
            raw_text(true);
            ellipsis(a,row.x+inset,row.y+13,row.w-inset-16,1,TEXT,app->name);
            ellipsis(a,row.x+inset,row.y+57,row.w-inset-16,0,MUTED,app->description);
            raw_text(false);
            register_labeled_button(a,row,D_APP+n,true,0,app->name);
        }else{
            desktop_tile(a,(Rect){28+(n%2)*340,344+(n/2)*226,324,208},
                         app->name,app->description,A_OS,D_APP+n);
        }
    }
    if(!desktop_state.count){
        const char *empty=pending?"Loading applications...":
            desktop_state.catalog_failed?"Application catalog unavailable":
            desktop_state.query[0]?"No matching applications":"No desktop applications found";
        centered(a,(Rect){28,430,664,96},1,MUTED,empty);
    }
    int pages=desktop_state.matched?(desktop_state.matched-1)/DESKTOP_PAGE+1:1;
    int y=keyboard?802:1304;
    bool ready=!pending&&!desktop_state.catalog_failed;
    button(a,(Rect){28,y,204,86},"Previous",D_PREVIOUS,ready&&desktop_state.app_page>0,false,0);
    char page[40];
    if(ready)snprintf(page,sizeof(page),"%d / %d",desktop_state.app_page+1,pages);
    else copy(page,sizeof(page),pending?"…":"Refresh");
    button(a,(Rect){250,y,220,86},page,D_REFRESH,!pending,false,0);
    button(a,(Rect){488,y,204,86},"Next",D_NEXT,ready&&desktop_state.app_page+1<pages,false,0);
    if(keyboard)render_keyboard(a);
}
static void desktop_home(App*a){
    a->home_scroll=0;
    if(desktop_state.view==4){notices_render(a);return;}
    if(desktop_state.view==1){desktop_app_list(a);return;}
    if(desktop_state.view==2){
        desktop_title(a,"Running applications",tr(wayland_has_window_management()?"Select a window to return to it":"Window management is unavailable in this session"));
        int count=wayland_window_count(),pages=(count+DESKTOP_PAGE-1)/DESKTOP_PAGE;if(pages<1)pages=1;if(desktop_state.page>=pages)desktop_state.page=pages-1;
        memset(desktop_state.task_ids,0,sizeof(desktop_state.task_ids));
        for(int n=0;n<DESKTOP_PAGE;n++){int index=desktop_state.page*DESKTOP_PAGE+n;if(index>=count)break;desktop_state.task_ids[n]=wayland_window_id(index);
            int y=270+n*124;Rect row={28,y,664,112};desktop_tile_surface(a,row,24,D_ACTIVATE+n);icon(a,A_OS,48,y+35,40,ORANGE);
            glass_close_inlay(a,row,(Rect){48,y+35,40,40});
            raw_text(true);ellipsis(a,108,y+22,468,1,TEXT,wayland_window_title(index));ellipsis(a,108,y+66,468,0,MUTED,wayland_window_app_id(index));raw_text(false);
            register_labeled_button(a,(Rect){28,y,552,112},D_ACTIVATE+n,true,0,wayland_window_title(index));button(a,(Rect){592,y+16,82,80},"×",D_CLOSE+n,true,false,0);}
        if(!count)centered(a,(Rect){28,430,664,96},1,MUTED,"No application windows");
        button(a,(Rect){28,1304,320,86},"Previous",D_PREVIOUS,desktop_state.page>0,false,0);button(a,(Rect){372,1304,320,86},"Next",D_NEXT,desktop_state.page+1<pages,false,0);return;
    }
    desktop_title(a,"Home",desktop_state.os_name);
    char clock[24],date[128];clock_text(a,clock,sizeof(clock),date,sizeof(date));
    Rect clock_box={28,272,664,204};desktop_tile_surface(a,clock_box,32,D_HOME);
    glass_close_inlay(a,clock_box,(Rect){0});text(a,56,310,3,TEXT,clock);raw_text(true);ellipsis(a,58,402,602,0,MUTED,date);raw_text(false);
    char apps[64],tasks[64];snprintf(apps,sizeof(apps),T("Installed: %d"),desktop_state.total);snprintf(tasks,sizeof(tasks),T("Windows: %d"),wayland_window_count());
    desktop_tile(a,(Rect){28,510,324,216},"Applications",apps,A_OS,D_APPS);
    desktop_tile(a,(Rect){368,510,324,216},"Running apps",tasks,ICON_OVERVIEW,D_TASKS);
    desktop_tile(a,(Rect){28,752,324,216},"Files","Home and mounted storage",A_FILES,A_FILES);
    desktop_tile(a,(Rect){368,752,324,216},"Terminal","Current user session",ICON_LINUX,A_TERMINAL);
    desktop_tile(a,(Rect){28,994,324,216},"Browser","Web pages and tabs",ICON_BROWSER,D_BROWSER);
    desktop_tile(a,(Rect){368,994,324,216},"Settings","Appearance and system",ICON_TUNE,D_SETTINGS);
    button(a,(Rect){28,1250,324,100},"Player",D_MEDIA,true,false,0);
    button(a,(Rect){368,1250,324,100},"Themes and glass",A_THEME,true,false,0);
}
static void desktop_tools(App*a){
    a->tools_scroll=0;desktop_title(a,"Settings","Mainline Shell");
    button(a,(Rect){364,110,172,80},"Display",A_DISPLAY,true,false,0);
    button(a,(Rect){552,110,140,80},"Power",A_POWER,true,false,0);
    const char*labels[]={"Theme","Glass","Animations","Language","Terminal colors","System settings"};
    const int actions[]={A_THEME,A_GLASS,A_ANIMATIONS,A_LANGUAGE,A_TERMINAL_THEME,D_SYSTEM_SETTINGS};
    const int glyphs[]={ICON_THEME,ICON_SUN,ICON_EXPAND,ICON_LANGUAGE,ICON_TERM_COLORS,ICON_TUNE};
    for(int n=0;n<6;n++){int y=270+n*122;Rect row={28,y,664,106};desktop_tile_surface(a,row,24,actions[n]);icon(a,glyphs[n],50,y+30,44,ORANGE);
        glass_close_inlay(a,row,(Rect){50,y+30,44,44});text(a,116,y+37,1,TEXT,labels[n]);icon(a,ICON_CHEVRON,640,y+37,30,MUTED);register_labeled_button(a,row,actions[n],true,0,tr(labels[n]));}
    text(a,30,1020,0,MUTED,"Navigation");const char*names[]={"Gestures","Buttons","Hidden"};
    for(int n=0;n<3;n++)button(a,(Rect){28+n*226,1060,212,80},names[n],A_NAV_MODE+n,true,a->nav_mode==(unsigned)n,0);
    button(a,(Rect){28,1152,320,78},"Network",D_NETWORK,true,false,0);button(a,(Rect){372,1152,320,78},"Bluetooth",D_BLUETOOTH,true,false,0);
    button(a,(Rect){28,1242,320,78},"Sound",D_SOUND,true,false,0);button(a,(Rect){372,1242,320,78},"Lock session",D_LOCK,desktop_state.locker,false,0);
    desktop_rotation_button(a);
}
static void desktop_show(App*a,int view){
    if(view==1&&(desktop_state.query[0]||desktop_state.app_page)){
        desktop_state.query[0]=0;
        desktop_request_catalog(a,0,0);
    }
    desktop_state.search_keyboard=false;
    desktop_state.view=view;desktop_state.page=0;a->qs.visible=false;a->home_scroll=0;cancel_pointer(a);screen(a,HOME);a->shell.tab=view==1?TAB_SYSTEMS:TAB_OVERVIEW;a->dirty=true;
}
static bool desktop_action(App*a,int id){
    if(id==D_TRASH_RESTORE){
        if(a->screen==FILE_BROWSER&&ui_free(a)&&a->fs_restore_batch[0]){
            FileRequest q=file_request(a,J_FS_TRASH_RESTORE);
            copy(q.sha256,sizeof(q.sha256),a->fs_restore_batch);start_files_request(a,&q);
        }
        return true;
    }
    if(id==A_FS_SEL_DELETE&&(!a->fs_can_trash||a->screen!=FILE_BROWSER||!a->fs_select))return true;
    if(id==D_SUSPEND){desktop_suspend(a);return true;}
    if(id==D_ROTATION){desktop_rotation_switch(a);return true;}
    if(id==D_COPY_TEXT||id==D_PASTE_TEXT){clipboard_start(a,id==D_PASTE_TEXT);return true;}
    if(id>=A_NAV_MODE&&id<A_NAV_MODE+3){a->nav_mode=(unsigned)(id-A_NAV_MODE);a->dirty=true;return true;}
    if(!desktop_mode)return false;
    if(desktop_display_action(a,id)||notices_action(a,id)||desktop_radio_action(a,id)||desktop_power_action(a,id)||desktop_system_action(a,id))return true;
    if(id==A_TAB+TAB_OVERVIEW||id==A_NAV_HOME||id==D_HOME){desktop_show(a,0);return true;}
    if(id==D_APPS||id==A_TAB+TAB_SYSTEMS){desktop_show(a,1);return true;}
    if(id==D_TASKS||id==A_NAV_TERMINAL){desktop_show(a,2);return true;}
    if(id==D_SETTINGS||id==A_TOOLS||id==A_QS_GEAR||id==A_TAB+TAB_TOOLS){a->qs.visible=false;screen(a,TOOLS);return true;}
    if(id==A_FILES||id==A_TAB+TAB_FILES){a->qs.visible=false;if(a->fs_dirty||a->fs_new_file){screen(a,FILE_EDIT);return true;}action_run(a,A_FILES);return true;}
    if(desktop_apps_visible(a)){
        if(id==D_SEARCH){desktop_state.search_keyboard=!desktop_state.search_keyboard;a->dirty=true;return true;}
        if(id==D_CLEAR_SEARCH){desktop_state.query[0]=0;desktop_request_catalog(a,0,0);return true;}
        if(id==D_REFRESH){desktop_request_catalog(a,desktop_state.app_page,0);return true;}
        if(id==D_PREVIOUS||id==D_NEXT){
            int page=desktop_state.app_page+(id==D_NEXT?1:-1);
            if(page>=0&&page*DESKTOP_PAGE<desktop_state.matched)desktop_request_catalog(a,page,0);
            return true;
        }
        if(id==A_BACK&&desktop_state.search_keyboard){desktop_state.search_keyboard=false;a->dirty=true;return true;}
        if(id==A_KB_BACKSPACE){
            size_t length=strlen(desktop_state.query);
            if(length){desktop_state.query[utf8_previous(desktop_state.query,length)]=0;desktop_request_catalog(a,0,120);}
            return true;
        }
        if(desktop_state.search_keyboard){
            if(id>=A_KB_KEY&&id<A_KB_KEY+a->keyboard_count){desktop_search_append(a,a->keyboard_keys[id-A_KB_KEY]);return true;}
            switch(id){
            case A_KB_SPACE:desktop_search_append(a,' ');return true;
            case A_KB_ENTER:desktop_state.search_keyboard=false;a->dirty=true;return true;
            case A_KB_SHIFT:a->kb_shift=!a->kb_shift;a->dirty=true;return true;
            case A_KB_LANG:a->kb_uk=!a->kb_uk;a->dirty=true;return true;
            case A_KB_SYMBOLS:a->kb_symbols=!a->kb_symbols;a->dirty=true;return true;
            }
        }
    }
    if(id==D_PREVIOUS||id==D_NEXT){desktop_state.page+=id==D_NEXT?1:-1;if(desktop_state.page<0)desktop_state.page=0;cancel_pointer(a);a->dirty=true;return true;}
    if(id>=D_APP&&id<D_APP+desktop_state.count){(void)desktop_spawn(a,"launch",desktop_state.apps[id-D_APP].id,NULL,NULL);return true;}
    if(id>=D_ACTIVATE&&id<D_ACTIVATE+DESKTOP_PAGE){if(!wayland_window_activate_id(desktop_state.task_ids[id-D_ACTIVATE]))toast(a,"This window is no longer available");return true;}
    if(id>=D_CLOSE&&id<D_CLOSE+DESKTOP_PAGE){if(!wayland_window_close_id(desktop_state.task_ids[id-D_CLOSE]))toast(a,"This window is no longer available");a->dirty=true;return true;}
    if(id==A_PLAYER||id==D_MEDIA){a->qs.visible=false;a->page_scroll=0;screen(a,PLAYER);return true;}
    if(id==A_PL_OUTPUT){(void)desktop_spawn(a,"role","sound",NULL,NULL);return true;}
    if((id>=A_PL_TAB && id<=A_PL_CLOSE_PIP)||(id>=A_PL_ITEM && id<A_PL_ITEM+MEDIA_QUEUE_MAX)||
       (id>=A_PL_REMOVE && id<A_PL_REMOVE+MEDIA_QUEUE_MAX)||id==A_PH_TAB||id==A_FS_PLAY||id==A_FS_ENQUEUE)return false;
    if(id==D_BROWSER||id==A_BROWSER||id==A_QS_BROWSER||id==A_HOME_CATALOG){
        a->qs.visible=false;a->page_scroll=0;screen(a,WEB_BROWSER);return true;
    }
    if(a->screen==WEB_BROWSER){
        if(id==D_SYSTEM_BROWSER){
            a->web_menu=false;
            if(web_blank(a->web_url))(void)desktop_spawn(a,"role","browser",NULL,NULL);
            else (void)desktop_spawn(a,"open-browser","--",a->web_url,NULL);
            return true;
        }
        if(id==A_WEB_OPEN_FILES||id==A_WEB_FILE_SHOW)return desktop_download_open(a,NULL);
        if(id==A_WEB_FILE_OPEN&&a->web_file_sheet>=0&&a->web_file_sheet<a->web_file_count)
            return desktop_download_open(a,a->web_files[a->web_file_sheet].name);
        if(id==A_WEB_CLEAR_DATA&&a->web_fd<0&&!web_open_page(a)){toast(a,"Web engine unavailable");return true;}
        if(id!=A_WEB_CATALOG&&id!=A_WEB_SHORTCUT+4&&id!=A_WEB_FLOAT&&web_action(a,id))return true;
    }
    const char*role=id==A_QS_MEDIA_OPEN?"media":(id==D_SOUND||id==A_QS_SOUND?"sound":(id==D_SYSTEM_SETTINGS?"settings":NULL));
    if(role){a->qs.visible=false;(void)desktop_spawn(a,"role",role,NULL,NULL);return true;}
    if(id==D_LOCK){(void)desktop_spawn(a,"lock",NULL,NULL,NULL);return true;}
    if(id==A_FS_MOUNT_RO||id==A_FS_MOUNT_RW||id==A_FS_UNMOUNT){
        FileVolume*v=current_volume(a);
        if(v&&!strcmp(v->mount_owner,"udisks2")&&
           (id==A_FS_UNMOUNT?v->mounted:(!v->mounted&&v->mountable&&(id==A_FS_MOUNT_RO||v->write_supported))))return false;
        toast(a,"Select a removable volume with this access mode");return true;
    }
    if(id==A_QS_TERMINAL){a->qs.visible=false;action_run(a,A_TERMINAL);return true;}
    if(id==A_BACK&&a->screen==HOME&&desktop_state.view){desktop_show(a,0);return true;}
    if(id==A_GLASS_GPU){
        if(desktop_gpu_available()){
            a->glass_gpu=!gg.ready;
            desktop_gpu_apply(a);
            desktop_prefs_save(a);
        }
        return true;
    }
    if(id==A_GLASS_MOTION){
        if(desktop_motion_present()){a->glass_motion=!a->glass_motion;a->dirty=true;}
        return true;
    }
    if(id==A_GLASS_RESET){for(int k=0;k<GLASS_SETTING_COUNT;k++)glass_setting_set(k,glass_ranges[k].initial);glass_style_set(GLASS_REAL);glass_mirror_wanted=true;a->glass_motion=true;a->dirty=true;return true;}
    if(id>=A_FS_ENTRY&&id<A_FS_ENTRY+a->file_count){
        if(a->fs_select)return false;
        FileEntry*e=&a->files[id-A_FS_ENTRY];
        if(!strcmp(e->type,"symlink")){tap_action(a,A_FS_ENTRY_MENU+id-A_FS_ENTRY);return true;}
        return false;
    }
    if((id>=A_PH_ITEM&&id<A_PH_ITEM+PHOTO_ITEMS)||(id>=A_PH_REMOVE&&id<A_PH_REMOVE+PHOTO_ITEMS))return false;
    if((id>=A_FS_VOLUME_ITEM&&id<A_FS_VOLUME_ITEM+MAX_VOLUMES)||(id>=A_FS_ENTRY_MENU&&id<A_FS_ENTRY_MENU+FILE_BATCH)||(id>=A_KB_KEY&&id<A_KB_KEY+128))return false;
    if((id>=A_THEME_REMOVE&&id<A_THEME_REMOVE+THEME_FILE_MAX)||(id>=A_TE_COLOR&&id<A_TE_COLOR+EDITOR_ROLES)||(id>=A_THEME_ITEM&&id<A_THEME_ITEM+THEME_COUNT+THEME_FILE_MAX)||(id>=A_LANGUAGE_ITEM&&id<A_LANGUAGE_ITEM+LANGUAGE_COUNT)||
       (id>=A_TERMINAL_THEME_ITEM&&id<A_TERMINAL_THEME_ITEM+TERMINAL_SCHEME_COUNT+THEME_FILE_MAX)||(id>=A_ANIMATION_ITEM&&id<A_ANIMATION_ITEM+ANIMATION_COUNT)||
       (id>=A_NAV_MODE&&id<A_NAV_MODE+3)||(id>=A_EFFECTS&&id<A_EFFECTS+FX_COUNT)||
       (id>=A_GLASS_DOWN&&id<A_GLASS_DOWN+GLASS_SETTING_COUNT)||(id>=A_GLASS_UP&&id<A_GLASS_UP+GLASS_SETTING_COUNT)||(id>=A_GLASS_STYLE&&id<A_GLASS_STYLE+GLASS_STYLE_COUNT))return false;
    switch(id){
    case A_BACK:case A_DONE:case A_NAV_BACK:case A_MENU_CLOSE:case A_FILES:case A_TERMINAL:
    case A_THEME_EDIT:case A_THEME_ADD:case A_TERMINAL_ADD:case A_THEME_USE:case A_THEME_CANCEL_PICK:
    case A_THEME_PHOTO:case A_TE_NAME:case A_TE_COLORS_TAB:case A_TE_TILES_TAB:case A_TE_LAYOUT:case A_TE_PAGE:case A_TE_SAVE:
    case A_PH_TAP:case A_PH_BACK:case A_PH_PREV:case A_PH_NEXT:case A_PH_ROTATE:case A_PH_INFO:
    case A_PH_QUEUE:case A_PH_FULL:case A_PH_ZOOM:case A_PH_SLIDE:case A_PH_VIEW:case A_PH_BACKGROUND:
    case A_THEME:case A_HOME_THEME:case A_GLASS:case A_GLASS_MIRROR:case A_ANIMATIONS:case A_LANGUAGE:case A_TERMINAL_THEME:
    case A_FS_PREV:case A_FS_NEXT:case A_FS_OPEN:case A_FS_UP:case A_FS_VOLUME:case A_FS_REFRESH:
    case A_FS_READ:case A_FS_EDIT:case A_FS_NEW_FILE:case A_FS_MKDIR:case A_FS_RENAME:case A_FS_COPY:case A_FS_DELETE:case A_FS_PROMPT_NEXT:case A_FS_CONFIRM:
    case A_FS_SAVE_AS:case A_FS_SAVE:case A_FS_CANCEL_EDIT:case A_FS_DISCARD:case A_FS_DEST_NEXT:case A_FS_CONFIRM_PREV:case A_FS_CONFIRM_NEXT:
    case A_FS_CARET:case A_FS_LEFT:case A_FS_RIGHT:case A_FS_UP_LINE:case A_FS_DOWN_LINE:case A_FS_PAGE_UP:case A_FS_PAGE_DOWN:
    case A_FS_CHMOD:case A_FS_CHOWN:case A_FS_RESOLVE:case A_FS_FOLLOW:
    case A_FS_SEL_DELETE:case A_FS_SEL_CANCEL:case A_FS_SEL_ALL:case A_FS_SEL_ARCHIVE:case A_FS_EXTRACT:case A_FS_ARCHIVE_KINDS:
    case A_FS_QUERY:case A_FS_FILTER_TYPE:case A_FS_FILTER_DATE:case A_FS_FILTER_SORT:case A_FS_FILTER_RESET:
    case A_KB_SHIFT:case A_KB_LANG:case A_KB_SYMBOLS:case A_KB_BACKSPACE:case A_KB_SPACE:case A_KB_ENTER:
    case A_TERM_REFRESH:case A_TERM_START:case A_TERM_CLOSE:case A_TERM_LIVE:case A_TERM_TAB:case A_TERM_ESCAPE:case A_TERM_INTERRUPT:case A_TERM_EOF:case A_TERM_LEFT:case A_TERM_UP:case A_TERM_DOWN:case A_TERM_RIGHT:
    case A_JOB_OPEN:case A_JOB_COLLAPSE:case A_JOB_DETAILS:return false;
    default:toast(a,"This function is not available in the desktop session");return true;
    }
}
#endif
