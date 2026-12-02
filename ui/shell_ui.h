/* SPDX-License-Identifier: MIT — the interface's shell after the owner's mock-ups (2026-11-22: the home
 * page of variant 01, the navigation of variant 02, the service lists of variant 03).
 *
 *  - Four tabs at the bottom: Overview, Systems, Files, Tools. Each keeps the page it was left on, and a
 *    tap on the tab in use goes back to its first page.
 *  - An operation at work folds into a compact indicator above the tabs ("Collapse" on its page); it
 *    goes on, and its result waits there when it ends while folded.
 *  - Home: installation and backup cards, the systems installed on the phone as
 *    systems_overview.py reads them, and compact tools.
 *  - Lists as full-width rows in one group, a hairline between them.
 *  Floating bars stand on the theme's backdrop, frosted once (canvas_blur), under the panel colour. */
#ifndef A22X_SHELL_UI_H
#define A22X_SHELL_UI_H

#define TAB_TOP 1446      /* the bar ends at 1540: the swipe home starts below it (NAV_BOTTOM is 1530) */
#define TAB_HEIGHT 94
#define TASK_HEIGHT 80
#define OVERVIEW_PATH "/run/a22x-recovery/systems-overview.json"
#define OVERVIEW_EVERY_MS 60000u
/* How long one reading may take (it holds storage shared for about 2 s on the phone); past this it is
   over even when it left no answer (a busy phone answers ok:false and the file stays as it was). */
#define OVERVIEW_RUN_MS 20000u

/* With the three buttons at the bottom (Navigation: Buttons) the tabs stand above them. */
#define W7_BAR_THIN 80     /* Windows 7's taskbar with no navigation under it (points) */
static bool w7_on(void);
/* With no navigation in Windows 7's look its taskbar is as thin as Windows 7's own, at the screen's edge
   (2026-11-29, the owner: «make the bottom bar thinner when the navigation is off, as Windows 7's»). */
/* The bar of tabs where a theme's reference has it (2026-11-30: Aurora's is higher and taller, AMOLED's larger; measured
   in the glass artifacts' match/GEOMETRY.uk.md). NULL: the common place. */
typedef struct{int x,y,w,h,label_dy;}TabBox;   /* LABEL_DY: the tabs' names lower by this much, as the reference has them */
static const TabBox*tab_own(const App*a){
    static const TabBox aurora={15,1419,687,103,-7},amoled={17,1443,687,101,-3},daylight={20,TAB_TOP,680,TAB_HEIGHT,2};
    if(a->nav_mode==NAV_BUTTONS||fx_aero())return NULL;
    if((ui_effects==FX_MAX||gg_readable())&&ui_theme->material==MATERIAL_AURORA)return &aurora;
    return ui_theme->material==MATERIAL_AMOLED?&amoled:(ui_theme->material==MATERIAL_DAYLIGHT?&daylight:NULL);
}
/* Windows 7's look (2026-11-29, the owner's mock-ups): its taskbar is the navigation too (Back, Start, Overview), as thin
   as Windows 7's at the screen's edge, whatever the navigation chosen. */
static int tab_top(const App*a){const TabBox*own=tab_own(a);return w7_on()?CH-W7_BAR_THIN:(a->nav_mode==NAV_BUTTONS?1418:(own?own->y:TAB_TOP));}
static int tab_height(const App*a){const TabBox*own=tab_own(a);return own?own->h:TAB_HEIGHT;}
static const char*const tab_label[TAB_COUNT]={"Overview","Systems","Files","Tools"};
#ifdef MAINLINE_SHELL
static const char*const desktop_tab_labels[TAB_COUNT]={"Home","Apps","Files","Settings"};
#define TAB_LABEL(t) (desktop_mode?desktop_tab_labels[(t)]:tab_label[(t)])
#else
#define TAB_LABEL(t) tab_label[(t)]
#endif
static const int tab_glyph[TAB_COUNT]={ICON_OVERVIEW,A_OS,A_FILES,ICON_TUNE};
static enum Screen tab_root(int t){static const enum Screen roots[TAB_COUNT]={HOME,OS_MENU,FILE_VOLUMES,TOOLS};return roots[t<0||t>=TAB_COUNT?0:t];}
static int tab_of_root(enum Screen s){for(int t=0;t<TAB_COUNT;t++)if(tab_root(t)==s)return t;return -1;}
/* The tab a page under the tabs belongs to, when it is not a tab's first page. */
static int tab_of_page(enum Screen s){return s==SYSTEMS||s==ANDROID_MENU?TAB_SYSTEMS:(s==FILE_BROWSER?TAB_FILES:-1);}
/* The pages the tabs stand under: each ends its content above them. */
static bool tab_page_fits(enum Screen s){
    switch(s){case HOME:case OS_MENU:case SYSTEMS:case ANDROID_MENU:case FILE_VOLUMES:case FILE_BROWSER:case TOOLS:return true;default:return false;}
}
/* A file asked for by another page (an image to install, a theme...): that page's flow, not a tab's. */
static bool shell_picking(const App*a){return files_picking(a)||source_pick(a)||a->rom_pick||a->zip_pick||a->samsung_pick||a->compat_pick;}
static bool w7_taskbar_page(const App*a);
static bool tab_bar_shown(const App*a){
    if(a->w7.on&&a->w7.desktop)return !a->locked;  /* Windows 7's desktop keeps its taskbar */
    if(w7_on())return !a->locked&&w7_taskbar_page(a);
    return !a->locked&&tab_page_fits(a->screen)&&!shell_picking(a)&&!a->source_sheet&&!a->qs.visible;
}
static bool task_shown(const App*a){
    if(a->locked||a->screen==SPLASH||a->screen==PROGRESS||a->screen==RESULT||a->screen==LOCKSCREEN)return false;
    /* Short work folded from its page shows too (2026-11-22): it went somewhere, and its result comes here. */
    return a->shell.result_waiting||(a->job.pid&&(job_long(a->job.kind)||(a->shell.collapsed&&!job_quiet(a->job.kind)&&!terminal_job(a->job.kind))));
}
/* Where a page's content ends: above the tabs and the indicator of an operation when they show. */
static int shell_bottom(const App*a){
    int bottom=tab_bar_shown(a)?tab_top(a)-14:1484;
    if(task_shown(a))bottom=(tab_bar_shown(a)?tab_top(a):(a->nav_mode==NAV_BUTTONS?1512:1560))-TASK_HEIGHT-24;
    return bottom;
}

/* --- frosted floating panels ------------------------------------------------------------------------------ */
static void shell_glass(App*a,Rect r,int radius){
    /* The floating bars are glass in every mode (they were before the effects); the maximum makes them the
       engine's frosted glass with its gloss and rims (2026-11-28). */
    if((ui_effects==FX_MAX||gg_readable())||fx_aero()){bool clip=a->clip_active;Rect saved=a->clip;a->clip_active=true;a->clip=(Rect){0,0,CW,CH};glass_surface(a,r,radius,false);a->clip_active=clip;a->clip=saved;return;}  /* clipped: the bar draws its own shadow */
    const uint32_t*frost=fx_frost(a);
    if(frost){frost_fill(a,r,radius,frost);veil(a,r,radius,PANEL,205);}
    else rounded(a,r,radius,PANEL);
    tile_outline(a,r,radius,nx(1)>1?nx(1):1,EDGE,140);
    if(ui_effects==FX_BALANCED)glass_edge(a,r,radius,2,0,0xffffffu,fx_light()?255u:60u,0);
}

/* --- the tabs ----------------------------------------------------------------------------------------------------- */
static void w7_taskbar(App*a);
static bool aero_taskbar_shown(const App*a){return tab_bar_shown(a)&&a->nav_mode!=NAV_BUTTONS;}
static bool tab_bar_shown_for_nav(const App*a){return tab_bar_shown(a);}
static void render_tab_bar(App*a){
    if(!tab_bar_shown(a))return;
    if(fx_aero()&&fx_light()){w7_taskbar(a);return;}  /* Windows 7's taskbar (aero_ui.h) */
    const TabBox*own=tab_own(a);Rect bar={own?own->x:20,tab_top(a),own?own->w:680,tab_height(a)};
    float_shadow(a,bar,44,90);
    shell_glass(a,bar,44);
    if(gg_mode)gg_root_material(bar,0u,gg_theme()->nav_body);
    int w=bar.w/TAB_COUNT,down=(bar.h-TAB_HEIGHT)/2;   /* what a taller bar holds stays in its middle */
    for(int t=0;t<TAB_COUNT;t++){
        Rect cell={bar.x+t*w,bar.y,w,bar.h};bool on=t==a->shell.tab;int cx=cell.x+w/2;
        Rect pill={cx-38,cell.y+12+down,76,42};
        if(on)rounded(a,pill,21,ORANGE_DARK);
        if(pressed(a,A_TAB+t))veil(a,pill,21,TEXT,36);
        icon(a,tab_glyph[t],cx-17,cell.y+16+down,34,on?ORANGE:MUTED);
        int glass_theme=home_glass_theme();static const int aurora_dx[TAB_COUNT]={10,6,6,0};
        TextFonts label_fonts=text_fonts_use((TextFonts){glass_theme==3?GLASS_FONT_SMALL_30_STRONG:(glass_theme?GLASS_FONT_SMALL_30_MEDIUM:-1),-1,glass_theme&&glass_theme!=2?-1:0,0,glass_theme==2?aurora_dx[t]:(glass_theme==1?1:0),0});
        centered(a,(Rect){cell.x+4,cell.y+60+down+(own?own->label_dy:0),w-8,30},0,on?TEXT:MUTED,TAB_LABEL(t));text_fonts=label_fonts;
        register_labeled_button(a,cell,A_TAB+t,true,0,tr(TAB_LABEL(t)));button_glyph(a,A_TAB+t,tab_glyph[t]);
    }
}
/* The trail of Back for a tab's page: Home, the tab's first page, then that page. */
static void tab_trail(App*a,int t,enum Screen page){
    a->nav_trail[0]=HOME;a->nav_depth=1;
    if(tab_root(t)!=HOME&&page!=tab_root(t)&&a->nav_depth<(int)(sizeof(a->nav_trail)/sizeof(a->nav_trail[0])))a->nav_trail[a->nav_depth++]=tab_root(t);
}
static void tab_open_root(App*a,int t){
    switch(t){
    case TAB_OVERVIEW:screen(a,HOME);break;
    case TAB_SYSTEMS:screen(a,OS_MENU);break;
    case TAB_FILES:tap_action(a,A_FILES);break;           /* the volumes, read again */
    case TAB_TOOLS:if(a->tools_known)screen(a,TOOLS);else tap_action(a,A_TOOLS);break;
    }
}
static void tab_go(App*a,int t){
    if(t<0||t>=TAB_COUNT)return;
    if(t==a->shell.tab){
        /* The tab in use: its first page (a list is left at its place). */
        if(a->screen!=tab_root(t)){tab_trail(a,t,tab_root(t));tab_open_root(a,t);}
        return;
    }
    if(tab_page_fits(a->screen))a->shell.tab_page[a->shell.tab]=(int)a->screen;
    a->shell.tab=t;
    enum Screen page=(enum Screen)a->shell.tab_page[t];
    /* the page kept must be one of this tab's (a page never kept reads as Home) */
    bool mine=tab_of_root(page)==t||tab_of_page(page)==t;
    if(!mine||!tab_page_fits(page)||page==tab_root(t)||(page==FILE_BROWSER&&current_volume(a)==NULL)){tab_trail(a,t,tab_root(t));tab_open_root(a,t);}
    else{tab_trail(a,t,page);screen(a,page);}
    haptic(a,1);
}
/* After every change of page: a tab's first page names the tab; a page under the tabs is the one its
   tab shows again. A file picked for another page leaves the tabs as they are. */
static void shell_screen_changed(App*a){
    if(shell_picking(a))return;
    int t=tab_of_root(a->screen);if(t<0)t=tab_of_page(a->screen);
    if(t>=0)a->shell.tab=t;
    if(tab_page_fits(a->screen)&&a->shell.tab>=0&&a->shell.tab<TAB_COUNT)a->shell.tab_page[a->shell.tab]=(int)a->screen;
}

/* --- the operation folded into its indicator ---------------------------------------------------------------- */
static const char*job_title(int kind){
    switch(kind){
    case J_BACKUP:case J_AD_BACKUP:case J_AD_MEDIA_BACKUP:case J_LD_BACKUP:case J_ID_BACKUP:case J_AD_MODEL_BACKUP:return "Backup";
    case J_VERIFY:case J_AD_VERIFY:case J_COPY_VERIFY:return "Checking a backup";
    case J_RESTORE:case J_AD_MEDIA_RESTORE:case J_AD_APP_RESTORE:case J_LD_RESTORE:case J_ID_RESTORE:case J_COPY_RESTORE:return "Restore";
    case J_IMAGES_DOWNLOAD:case J_UPDATES_FETCH:case J_APK_FETCH:return "Download";
    case J_SYS_IMPORT:return "Installing a system";
    case J_SYS_SWITCH:case J_SYS_RECOVER:return "Switching systems";
    case J_FLASH_WRITE:case J_FLASH_CHECK:return "Flashing a partition";
    case J_FLASH_STAGE:return "Unpacking the update";
    case J_INSTALL_EXECUTE:case J_SAMSUNG_INSTALL:case J_ZIP_RUN:case J_ROOT_INSTALL:case J_MODULE_INSTALL:case J_AD_FIRST_BOOT:return "Installation";
    case J_FS_COPY:case J_FS_COPY_TREE:return "Copying";
    case J_FS_FORMAT:case J_WIPE:case J_WIPE_CACHE:case J_WIPE_DALVIK:case J_ANDROID_RESET:return "Erasing";
    case J_FS_CHECK:case J_FS_RESIZE:return "Checking the filesystem";
    case J_ARCHIVE_PACK:return "Packing an archive";
    case J_ARCHIVE_UNPACK:case J_SAMSUNG_UNPACK:return "Unpacking";
    default:return "Operation";
    }
}
static unsigned int job_percent(const App*a,bool*known){
    *known=a->progress_total>0;if(!*known)return 0;
    uint64_t done=a->progress_done>a->progress_total?a->progress_total:a->progress_done;return (unsigned int)(done*100/a->progress_total);
}
static void render_task(App*a){
    if(!task_shown(a))return;
    int bottom=tab_bar_shown(a)?tab_top(a)-12:(a->nav_mode==NAV_BUTTONS?1508:1556);Rect r={20,bottom-TASK_HEIGHT,680,TASK_HEIGHT};
    /* the page under it is painted again first: a disabled button must not show through */
    float_shadow(a,r,40,90);
    shell_glass(a,r,40);
    if(pressed(a,A_JOB_OPEN))veil(a,r,40,TEXT,24);
    int cx=r.x+46,cy=r.y+r.h/2;
    if(a->shell.result_waiting){
        gradient(a,(Rect){cx-26,cy-26,52,52},26,a->successful?ORANGE:RED,a->successful?ORANGE:RED);
        icon(a,a->successful?ICON_CHECK:ICON_CLOSE,cx-16,cy-16,32,ON_ORANGE);
        ellipsis(a,r.x+92,r.y+14,500,1,TEXT,a->successful?"Operation finished":"Operation failed");
        ellipsis(a,r.x+92,r.y+48,500,0,MUTED,"Open the result");
    }else{
        bool known=false;unsigned int percent=job_percent(a,&known);const float top=-1.5707963f,turn=6.2831853f;
        vector_circle(a,cx,cy,24,5,LINE);
        if(known)vector_arc(a,cx,cy,24,5,top,turn*(float)percent/100.f,ORANGE);
        else vector_arc(a,cx,cy,24,5,top+turn*(float)(a->now%1600u)/1600.f,1.6f,ORANGE);
        ellipsis(a,r.x+92,r.y+14,500,1,TEXT,a->job_cancelled?"Cancelling...":job_title(a->job.kind));
        char line[200]="",left[64];
        const char*phase=a->progress_phase[0]?phase_label(a,a->progress_phase):"";
        if(known)snprintf(line,sizeof(line),"%u%%",percent);
        if(progress_left(a,left,sizeof(left))){if(line[0])append(line,sizeof(line),"  ·  ");append(line,sizeof(line),left);}
        else if(phase[0]){if(line[0])append(line,sizeof(line),"  ·  ");append(line,sizeof(line),phase);}
        raw_text(true);ellipsis(a,r.x+92,r.y+48,500,0,MUTED,line[0]?line:tr("Please wait"));raw_text(false);
    }
    icon(a,ICON_CHEVRON,r.x+r.w-56,cy-16,32,MUTED);
    register_button(a,r,A_JOB_OPEN,true,0);
}
/* The operation page's details, folded under one row (the owner's mock-ups: "expandable details"): what
   runs, its stage and part, when it started; the helper's own words where it gives them. */
static void render_job_details(App*a,int y){
    if(!a->job.pid||a->job_cancel_asked)return;
    /* above Collapse and Cancel, and above the note of a step that cannot be stopped */
    int limit=job_cancellable(a->job.kind)&&!a->job_cancelled?1340:1250,room=limit-y;if(room<72)return;
    Rect row={28,y,664,72};surface(a,row,24,PANEL,A_JOB_DETAILS);
    icon(a,ICON_TUNE,52,y+18,36,ORANGE);text(a,104,y+22,1,TEXT,a->shell.details?"Hide details":"Details");
    icon(a,ICON_CHEVRON,640,y+20,32,MUTED);register_button(a,row,A_JOB_DETAILS,true,0);
    if(!a->shell.details)return;
    int top=y+84,lines=0;if(room<84+3*40+24)return;
    rounded(a,(Rect){28,top,664,limit-top},24,PANEL2);
    char line[320];
    snprintf(line,sizeof(line),"%s: %s",tr("Operation"),tr(job_title(a->job.kind)));raw_text(true);ellipsis(a,52,top+18+lines*40,616,0,TEXT,line);raw_text(false);lines++;
    if(a->progress_phase[0]){snprintf(line,sizeof(line),"%s: %s",tr("Stage"),tr(phase_label(a,a->progress_phase)));raw_text(true);ellipsis(a,52,top+18+lines*40,616,0,TEXT,line);raw_text(false);lines++;}
    if(a->progress_part[0]&&top+18+lines*40<limit-40){snprintf(line,sizeof(line),"%s: %s",tr("Part"),a->progress_part);raw_text(true);ellipsis(a,52,top+18+lines*40,616,0,MUTED,line);raw_text(false);lines++;}
    if(a->job_started&&top+18+lines*40<limit-40){char clock[16],date[96];clock_text(a,clock,sizeof(clock),date,sizeof(date));
        uint64_t ago=a->now>a->job_started?(a->now-a->job_started)/60000u:0;snprintf(line,sizeof(line),T("Started %u min ago, helper %s"),(unsigned int)ago,job_name(a->job.kind));
        raw_text(true);ellipsis(a,52,top+18+lines*40,616,0,MUTED,line);raw_text(false);lines++;}
}
/* The page an operation folds back to: where it came from, when that is a page to stay on. */
static enum Screen job_return_page(const App*a){
    enum Screen back=a->result_return;
    if(nav_stays(back)&&back!=PROGRESS)return back;
    return HOME;
}
/* A result of an operation folded away does not take the page: it waits in the indicator (screen()). */
static bool shell_hold_result(App*a,enum Screen s){
    if(s!=RESULT||!a->shell.collapsed||a->screen==PROGRESS||a->screen==RESULT)return false;
    a->shell.result_waiting=true;a->shell.collapsed=false;
    toast(a,a->successful?"Operation finished":"Operation failed");a->toast_icon=a->successful?ICON_CHECK:ICON_CLOSE;
    a->dirty=true;return true;
}
static bool shell_action(App*a,int id){
    /* Back on an operation's page (the key, the arrow of the buttons, the edge swipe) folds it. */
    if(id==A_BACK&&a->screen==PROGRESS&&a->job.pid)id=A_JOB_COLLAPSE;
    if(id>=A_TAB&&id<A_TAB+TAB_COUNT){tab_go(a,id-A_TAB);return true;}
    if(id==A_JOB_OPEN){
        if(a->shell.result_waiting){a->shell.result_waiting=false;screen(a,RESULT);}
        else if(a->job.pid){a->shell.collapsed=false;screen(a,PROGRESS);}
        a->dirty=true;return true;
    }
    if(id==A_JOB_COLLAPSE){if(a->job.pid){a->shell.collapsed=true;screen(a,job_return_page(a));}return true;}
    if(id==A_JOB_DETAILS){a->shell.details=!a->shell.details;a->dirty=true;return true;}
    if(id==A_HOME_SYSTEM){tap_action(a,A_ANDROID);return true;}
    if(id==A_HOME_SYSTEM+1){tap_action(a,A_SYSTEMS);return true;}
    return false;
}

/* --- what is installed (systems_overview.py, read in the background) --------------------------------- */
/* Compare the retained inputs of installed_rows/list and the home count badge.
   Version/patch are kept from the answer but are deliberately not shown (the
   BOOT header need not describe the installed Android). Ignore timers, stats,
   string tails and unused slots; all retained order/active/action inputs count. */
static unsigned int overview_view_changes(const ShellState*old,const ShellState*now){
    unsigned int changed=old->ov_known!=now->ov_known?1u:0u;
    if(old->android_data!=now->android_data)changed|=2u;
    if(strcmp(old->boot_kind,now->boot_kind))changed|=4u;
    if(strcmp(old->boot_kernel,now->boot_kernel))changed|=8u;
    if(strcmp(old->boot_root,now->boot_root))changed|=16u;
    if(old->linux_count!=now->linux_count||old->linux_total!=now->linux_total)changed|=32u;
    for(int i=0;i<old->linux_count&&i<now->linux_count;i++){
        if(strcmp(old->linux_names[i],now->linux_names[i]))changed|=64u;
        if(old->linux_active[i]!=now->linux_active[i])changed|=128u;
    }
    return changed;
}
static void overview_parse(App*a,const char*text){
    static JsonToken tokens[256];Json j;
    if(json_parse(&j,text,tokens,256)<=0||json_bool(&j,json_get(&j,0,"ok"),0)!=1)return;
    bool measured=glass_trace_active(),dirty=a->dirty;uint64_t begin=measured?glass_trace_ns():0;
    ShellState*s=&a->shell;int an=json_get(&j,0,"android"),lx=json_get(&j,0,"linux");
    if(an<0||lx<0)return;
    ShellState old=*s;
    s->android_data=json_bool(&j,json_get(&j,an,"data"),0)==1;
    jstring(&j,an,"boot",s->boot_kind,sizeof(s->boot_kind));jstring(&j,an,"version",s->android_version,sizeof(s->android_version));
    jstring(&j,an,"patch",s->android_patch,sizeof(s->android_patch));jstring(&j,an,"kernel",s->boot_kernel,sizeof(s->boot_kernel));
    jstring(&j,an,"root",s->boot_root,sizeof(s->boot_root));
    s->linux_count=s->linux_total=0;int slots=json_get(&j,lx,"slots");
    /* The first ones are kept; the one that starts is kept in any case, in the last place if need be. */
    if(slots>=0)for(int i=slots+1;i<json_next(&j,slots);i=json_next(&j,i)){
        char name[sizeof(s->linux_names[0])];jstring(&j,i,"name",name,sizeof(name));if(!name[0])continue;
        bool active=json_bool(&j,json_get(&j,i,"active"),0)==1&&json_bool(&j,json_get(&j,lx,"boot"),0)==1;
        s->linux_total++;int at=s->linux_count<OVERVIEW_LINUX_MAX?s->linux_count++:(active?OVERVIEW_LINUX_MAX-1:-1);
        if(at>=0){copy(s->linux_names[at],sizeof(s->linux_names[0]),name);s->linux_active[at]=active;}
    }
    s->ov_known=true;unsigned int changed=overview_view_changes(&old,s);if(changed)a->dirty=true;
    if(measured){
        uint64_t end=glass_trace_ns();
        fprintf(stderr,"[recovery-ui:overview-poll] parse_begin_ns=%" PRIu64 " apply_ns=%" PRIu64
                " changed_mask=%u dirty_before=%u dirty_after=%u screen=%d"
                " linux_count=%d linux_total=%d last_submitted_serial=%u helper_pending=%u\n",
                begin,end,changed,(unsigned)dirty,(unsigned)a->dirty,(int)a->screen,
                s->linux_count,s->linux_total,gg.serial,(unsigned)gg.pending);
    }
}
/* Read again when a page that shows it is open and nothing runs: after a minute, or after any
   operation (one may have installed or removed a system). A busy phone keeps what was known. */
static void overview_tick(App*a){
    /* A reading that left no answer (busy) is over after OVERVIEW_RUN_MS: without this the page never
       read again after one busy answer (live 2026-11-22). */
    if(a->shell.ov_spawned&&a->now-a->shell.ov_at>=OVERVIEW_RUN_MS)a->shell.ov_spawned=false;
    if(!a->device||a->preview)return;
    struct stat st;
    if(stat(OVERVIEW_PATH,&st)==0&&(uint64_t)st.st_mtime*1000u+(uint64_t)(st.st_mtim.tv_nsec/1000000)!=a->shell.ov_mtime){
        a->shell.ov_mtime=(uint64_t)st.st_mtime*1000u+(uint64_t)(st.st_mtim.tv_nsec/1000000);a->shell.ov_spawned=false;
        char text[8192];FILE*f=fopen(OVERVIEW_PATH,"r");
        if(f){size_t n=fread(text,1,sizeof(text)-1,f);fclose(f);text[n]=0;overview_parse(a,text);}
    }
    bool shown=a->screen==HOME||a->screen==OS_MENU;
    if(!shown||a->job.pid||a->shell.ov_spawned)return;
    if(a->shell.ov_at&&a->now-a->shell.ov_at<OVERVIEW_EVERY_MS)return;
    char helper[PATH_LEN];if(!sibling_helper(a,"systems_overview.py",helper,sizeof(helper)))return;
    a->shell.ov_at=a->now?a->now:1;a->shell.ov_spawned=true;
    pid_t pid=fork();if(pid<0){a->shell.ov_spawned=false;return;}
    if(!pid){
        if(fork()==0){
            (void)setsid();(void)close_range(3,~0u,0);unsetenv("A22X_RECOVERY_LOCK_FD");
            int in=open("/dev/null",O_RDONLY|O_CLOEXEC),out=open(OVERVIEW_PATH ".tmp",O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);
            if(in>=0)dup2(in,0);
            if(out>=0)dup2(out,1);
            /* The answer replaces the last one only when it is whole (a busy phone answers ok:false). */
            pid_t run=fork();
            if(run==0){char*args[]={a->python,"-B",helper,"--device",NULL};execv(a->python,args);_exit(127);}
            int status=0;while(run>0&&waitpid(run,&status,0)<0&&errno==EINTR){}
            if(run>0&&WIFEXITED(status)&&WEXITSTATUS(status)==0)(void)rename(OVERVIEW_PATH ".tmp",OVERVIEW_PATH);else (void)unlink(OVERVIEW_PATH ".tmp");
            _exit(0);
        }
        _exit(0);
    }
    int status=0;while(waitpid(pid,&status,0)<0&&errno==EINTR){}
}
/* An operation ended: what is installed may have changed. */
static void overview_stale(App*a){a->shell.ov_at=0;}
/* Until when (CLOCK_MONOTONIC ms) a job started now waits for the storage lease a reading may hold:
   0 when none runs. A job that needs storage alone would otherwise fail OPERATION_BUSY whenever it
   starts during the ~2 s of a reading (live 2026-11-22: 2.1 s of every 60 s). */
static uint64_t overview_wait_until(const App*a){
    return a->shell.ov_spawned&&a->now-a->shell.ov_at<OVERVIEW_RUN_MS?a->shell.ov_at+OVERVIEW_RUN_MS:0;
}

/* --- full-width rows ------------------------------------------------------------------------------------------- */
/* One group of rows: a panel, then rows of ROW high with a hairline between them. */
#define LIST_ROW 96
static void w7_group_frame(App*a,Rect r);static void w7_divider(App*a,int x,int y,int w,int h);static void w7_button_face(App*a,Rect r,bool lit,bool down,bool enabled);
/* The rows' height where a page asks for roomier ones: the Systems tab's are as tall as Files' rows (2026-11-30, a
   tester, #8: «the list under the Systems page is very dense compared to other pages»); the overview keeps its own. */
static int list_row_h=LIST_ROW;
/* The home page's measures that a theme may have its own (2026-11-30, the owner: the three themes one to one with their
   references; the references' buttons are not where one layout can have them: measured in the glass artifacts'
   match/GEOMETRY.uk.md). Points of the canvas. */
typedef struct{int card_x,card2_x,card_w,tile_x,tile_step,tile_w,list_x,list_w;
    /* down the page: the state card's shift; before each of the four groups, its head and the room under its buttons;
       the install cards' least height, the pair cards' height; the systems' rows as buttons of their own (ROW_H, 0: one
       card of LIST_ROW rows) and the gap between them; the two rows of tools and the gap between them */
    int stats_dy,gap[4],head[4],pad[4],install_h,pair_h,row_h[2],row_gap,tile_h[2],tile_gap;
    /* its strings lower by this much, measured against the theme's reference (the glass artifacts' match/fit_text.py):
       the page's title and the date under it, each group's head (with its icon and link), the install cards' text,
       the second line of a pair card's note (a wider pitch), the two systems' rows, the two rows of tools' names */
    int t_title,t_date,t_head[4],t_install,t_pair_line,t_row[2],t_tile[2],t_stat,t_status;}HomeProfile;   /* T_STAT: the state card's three names; T_STATUS: its word for the temperature */
/* The concepts use larger card captions and tool labels than their status and
   navigation text. These are canonical public-font styles, limited to glass. */
enum{HOME_FONT_INSTALL,HOME_FONT_PAIR,HOME_FONT_TOOL,HOME_FONT_MODEL};
static int home_glass_theme(void){return glass_theme_profile();}
static TextFonts home_text_fonts(int role){
    TextFonts f={-1,-1,0,0,0,0};int t=home_glass_theme();if(!t)return f;
    if(role==HOME_FONT_MODEL){f.small=t==1?GLASS_FONT_SMALL_32:(t==2?GLASS_FONT_SMALL_31_MEDIUM:GLASS_FONT_SMALL_32_STRONG);f.small_dy=t==2?-2:0;return f;}
    if(role==HOME_FONT_TOOL){f.small=t==1?GLASS_FONT_SMALL_33:(t==2?GLASS_FONT_TOOL_31_HALF:GLASS_FONT_SMALL_32_MEDIUM);f.small_dy=t==3?-1:0;f.small_dx=t==3?0:3;return f;}
    f.title=t==2?GLASS_FONT_TITLE_40_HALF:GLASS_FONT_TITLE_41;
    if(role==HOME_FONT_INSTALL){f.small=t==2?GLASS_FONT_SMALL_31:GLASS_FONT_SMALL_31_HALF;f.small_dy=t==1?1:(t==2?-1:0);f.title_dy=t==2?0:-2;f.small_dx=f.title_dx=t==3?-5:0;}
    else{f.small=t==2?GLASS_FONT_SMALL_31_HALF:GLASS_FONT_NOTE_32_LIGHT;f.small_dy=t==3?0:-1;f.title_dy=t==1?-3:(t==2?-1:-2);f.small_dx=f.title_dx=t==1?6:(t==2?2:0);}
    return f;
}
static const HomeProfile*home_profile(void){
#define HOME_DOWN 0,{14,14,14,14},{52,52,52,52},{14,14,14,14},172,112,{0,0},0,{122,122},12
    static const HomeProfile own={28,368,324,28,170,154,28,664,HOME_DOWN,0,0,{0,0,0,0},0,0,{0,0},{0,0},0,0},
        amoled={25,367,330,25,171,159,25,672,HOME_DOWN,0,0,{0,0,0,0},2,2,{-1,-3},{0,-1},0,0},
        daylight={20,363,331,22,172,158,21,677,HOME_DOWN,0,0,{0,0,0,0},2,3,{0,0},{3,4},0,0};
    /* Aurora's reference: its lower half has measures of its own (the systems two buttons, lower tools) */
    static const HomeProfile aurora={28,368,324,28,170,154,28,664,-2,{16,26,20,27},{49,36,49,47},{14,8,7,8},174,117,{87,82},5,{117,119},12,
        -4,-2,{-2,-7,-6,-4},-4,0,{0,0},{0,0},1,-3};
#undef HOME_DOWN
    if((ui_effects==FX_MAX||gg_readable())&&!fx_aero()&&ui_theme->material==MATERIAL_AURORA)return &aurora;
    return ui_theme->material==MATERIAL_AMOLED?&amoled:(ui_theme->material==MATERIAL_DAYLIGHT?&daylight:&own);
}
/* Set while the home page lists the systems with a profile whose rows are buttons of their own. */
static const HomeProfile*list_own_rows;
static enum { LIST_ALL, LIST_ART, LIST_LABELS } list_pass;
static void list_group(App*a,int y,int rows){
    const HomeProfile*hp=home_profile();
    if(list_own_rows||list_pass==LIST_LABELS)return;
    if(w7_on()){
        w7_group_frame(a,(Rect){24,y,672,rows*list_row_h});
        return;
    }
    if(list_pass==LIST_ART)glass_inlay=true;
    rounded(a,(Rect){hp->list_x,y,hp->list_w,rows*list_row_h},28,PANEL);
}
static void list_row(App*a,int y,int index,int rows,int glyph,int tone,const char*title,const char*sub,const char*badge,int action,bool enabled,bool raw){
    const HomeProfile*hp=home_profile();Rect r={hp->list_x,y+index*list_row_h,hp->list_w,list_row_h};
    Rect pane={hp->list_x,y,hp->list_w,rows*list_row_h};
    if(list_own_rows&&index<2){
        /* a row that is a button of its own: its glass, what it holds centred in its own height */
        r.y=y+(index?list_own_rows->row_h[0]+list_own_rows->row_gap:0);r.h=list_own_rows->row_h[index];
        pane=r;
        if(list_pass!=LIST_LABELS){
            if(list_pass==LIST_ART)glass_inlay=true;
            rounded(a,r,28,PANEL);
        }
        if(list_pass!=LIST_LABELS&&pressed(a,action))veil(a,r,28,TEXT,20);
        Rect whole=r;r.y+=(r.h-LIST_ROW)/2;r.h=LIST_ROW;rows=index+1;  /* no line under it */
        if(action&&list_pass!=LIST_ART)register_button(a,whole,action,enabled,0);
    }else
    if(list_pass!=LIST_LABELS&&pressed(a,action)){if(w7_on())aero_select(a,(Rect){r.x+2,r.y+2,r.w-4,r.h-4},3,true);else{int radius=(index==0||index==rows-1)?28:0;veil(a,r,radius,TEXT,20);}}
    /* a taller row: what it holds keeps the 96-point layout, centred; the touch and the line take the whole row */
    Rect whole_row=r;if(r.h>LIST_ROW&&!(list_own_rows&&index<2)){r.y+=(r.h-LIST_ROW)/2;r.h=LIST_ROW;}
    if(list_pass!=LIST_LABELS){
        uint32_t fill=tone<0?ICON_FILL:ui_theme->tile_fill[tone],ink=tone<0?ORANGE:ui_theme->tile_ink[tone];
        if(!w7_icon_box(a,glyph,(Rect){r.x+20,r.y+20,56,56},enabled)){icon_chip(a,(Rect){r.x+20,r.y+20,56,56},18,fill);icon(a,glyph,r.x+32,r.y+32,32,enabled?ink:MUTED);}
        if(list_pass==LIST_ART){
            Rect chip={r.x+20,r.y+20,56,56};
            if(list_own_rows)glass_close_inlay(a,pane,chip);
            else glass_inlay_art(a,pane,chip);
            return;
        }
    }
    /* The title ends before the badge: a fixed width let a long badge ("Запускається") cover the end
       of a long name ("Debian GNU/Linux 13 (trixie)", 2026-11-22, the owner's photo). */
    int glass_theme=a->screen==HOME?home_glass_theme():0;
    TextFonts badge_style={glass_theme==3?GLASS_FONT_SMALL_30_STRONG:-1,-1,glass_theme?-1:0,0,glass_theme==1?-6:(glass_theme==2?7:0),0};
    TextFonts badge_measure=text_fonts_use(badge_style);
    int badge_w=badge&&badge[0]?text_width(badge,0)+32:0,width=500;text_fonts=badge_measure;
    if(badge_w)width=(r.w-60-badge_w)-96-16;
    raw_text(raw);
    int dx=glass_theme==1?7:(glass_theme?4:0);width-=dx;
    TextFonts system_fonts=text_fonts_use((TextFonts){-1,glass_theme?GLASS_FONT_SYSTEM_39:-1,glass_theme==2?-3:0,0,0,0});
    int nudge_was=text_nudge;if(a->screen==HOME&&index<2)text_nudge+=home_profile()->t_row[index];
    ellipsis(a,r.x+96+dx,r.y+(sub&&sub[0]?16:30),width,1,enabled?TEXT:MUTED,title);
    if(sub&&sub[0])ellipsis(a,r.x+96+dx,r.y+56,width,0,MUTED,sub);
    raw_text(false);text_nudge=nudge_was;text_fonts=system_fonts;
    /* the system that starts carries a play sign (2026-11-27, the owner's mock-ups) */
    bool starts=badge_w&&(!strcmp(badge,"Starts")||!strcmp(badge,tr("Starts")));if(starts)badge_w+=26;
    if(badge_w){TextFonts old_badge=text_fonts_use(badge_style);Rect b={r.x+r.w-60-badge_w,r.y+30,badge_w,36};if(w7_on())w7_button_face(a,b,true,false,true);else rounded(a,b,18,ORANGE_DARK);
        if(starts){icon(a,ICON_PLAY,b.x+10,b.y+7,22,ORANGE);Rect rest={b.x+26,b.y,b.w-26,b.h};centered(a,rest,0,ORANGE,badge);}else centered(a,b,0,ORANGE,badge);text_fonts=old_badge;}
    if(action)icon(a,ICON_CHEVRON,r.x+r.w-48,r.y+32,32,MUTED);
    if(index<rows-1)rectangle(a,(Rect){whole_row.x+96,whole_row.y+whole_row.h-1,whole_row.w-116,1},LINE);
    if(action&&!(list_own_rows&&index<2))register_button(a,whole_row,action,enabled,0);
}

/* --- the installed systems (home, Systems tab) ----------------------------------------------------------- */
static int installed_rows(const App*a){
    const ShellState*s=&a->shell;if(!s->ov_known)return 1;
    int rows=(s->android_data||!strcmp(s->boot_kind,"android"))?1:0;rows+=s->linux_count;
    return rows?rows:1;
}
/* The systems there, in at most MAX_ROWS rows. ASIDE (the home page, 2026-11-28, the owner): those that do
   not fit are counted beside the group's head ("+1") instead of a row of their own, and the one that starts
   is among those shown. */
static int installed_total(const App*a){const ShellState*s=&a->shell;return((s->android_data||!strcmp(s->boot_kind,"android"))?1:0)+(s->linux_total>s->linux_count?s->linux_total:s->linux_count);}
static int draw_installed_list(App*a,int y,int max_rows,bool aside){
    const ShellState*s=&a->shell;bool free_ui=ui_free(a);
    int rows=installed_rows(a);if(rows>max_rows)rows=max_rows;
    int order[OVERVIEW_LINUX_MAX],count=0;
    for(int pass=0;pass<2;pass++)for(int i=0;i<s->linux_count;i++)if(!aside?pass==0:(pass==0)==s->linux_active[i])order[count++]=i;
    list_group(a,y,rows);
    if(!s->ov_known){list_row(a,y,0,1,ICON_PHONE,-1,a->device?"Reading the phone...":"Android  ·  Linux","",NULL,0,true,false);return rows*list_row_h;}
    int n=0;
    if(s->android_data||!strcmp(s->boot_kind,"android")){
        char title[64],sub[200]="";
        /* BOOT's header names an Android version, but it is the BOOT's, not the system's (on the owner's
           phone: 12 in the header of a KernelSU BOOT under LineageOS 20, Android 13): not shown as the system's. */
        copy(title,sizeof(title),"Android");
        /* root first (it decides what Android can do), then the kernel; the data's absence only when so */
        if(s->boot_root[0]){static const struct{const char*code,*name;}roots[]={{"magisk","Magisk"},{"kernelsu","KernelSU"},{"apatch","APatch"}};
            for(size_t k=0;k<sizeof(roots)/sizeof(roots[0]);k++)if(strstr(s->boot_root,roots[k].code))copy(sub,sizeof(sub),roots[k].name);}
        if(!strcmp(s->boot_kind,"android")&&s->boot_kernel[0]){if(sub[0])append(sub,sizeof(sub),"  ·  ");append(sub,sizeof(sub),s->boot_kernel);}
        if(!s->android_data){if(sub[0])append(sub,sizeof(sub),"  ·  ");append(sub,sizeof(sub),tr("no data on userdata"));}
        else if(!sub[0])copy(sub,sizeof(sub),tr("Data on userdata"));
        bool starts=!strcmp(s->boot_kind,"android");
        raw_text(true);char badge[32];copy(badge,sizeof(badge),starts?tr("Starts"):"");raw_text(false);
        list_row(a,y,n,rows,ICON_ANDROID,2,title,sub,badge,A_HOME_SYSTEM,free_ui,true);n++;
    }
    for(int k=0;k<count&&n<rows;k++,n++){
        int i=order[k];bool last=!aside&&n==rows-1&&s->linux_count-k>1;char title[120],badge[32];
        if(last)snprintf(title,sizeof(title),T("+%d more"),s->linux_total-k);else copy(title,sizeof(title),s->linux_names[i]);
        copy(badge,sizeof(badge),s->linux_active[i]&&!last?tr("Starts"):"");
        list_row(a,y,n,rows,ICON_LINUX_SYSTEM,3,title,last?"":tr("Linux on userdata"),badge,A_HOME_SYSTEM+1,free_ui,true);
    }
    /* Linux in BOOT while userdata is not mounted: its systems cannot be listed, but one is there
       (2026-11-22, live: the page said "No system installed" right after Fedora was installed). */
    if(!n&&!strcmp(s->boot_kind,"linux")){
        raw_text(true);char badge[32];copy(badge,sizeof(badge),tr("Starts"));raw_text(false);
        list_row(a,y,0,1,ICON_LINUX_SYSTEM,3,"Linux",tr("In BOOT; mount userdata to see its systems"),badge,A_HOME_SYSTEM+1,free_ui,true);n++;
    }
    if(!n)list_row(a,y,0,1,A_OS,-1,"No system installed","Install Android or Linux",NULL,A_OS,free_ui,false);
    return rows*list_row_h;
}
static int render_installed_list(App*a,int y,int max_rows,bool aside){
    if(!home_glass_theme())return draw_installed_list(a,y,max_rows,aside);
    /* A shared glass plate gets both system icons on its backing before
       the transparent surface is drawn. Titles and controls follow it. */
    list_pass=LIST_ART;
    draw_installed_list(a,y,max_rows,aside);
    glass_inlay=false;
    if(!gg_mode)fx_flush(a);
    list_pass=LIST_LABELS;
    int height=draw_installed_list(a,y,max_rows,aside);
    list_pass=LIST_ALL;
    return height;
}
static int render_installed(App*a,int y,int max_rows){return render_installed_list(a,y,max_rows,false);}

/* --- home -------------------------------------------------------------------------------------------------------- */
/* The cards of the home page share one layout (tile_text_layout): their titles in one size in every theme
   and language (2026-11-27, the owner: "Backup" and "Restore" were too large beside the cards above them;
   the larger font had stayed where a title fitted it), and room for a second line where a translation
   needs it. */
#define HOME_CARD_W 324
/* The small tiles of tools: a label too wide for one line (2026-11-27: the Spanish «Almacenamiento» ran out of its
   tile) takes two, and every tile of the grid then has the smaller icon, so the grid stays even. */
#define TOOL_LABEL_INSET 8
static bool home_tools_compact(const char*const*labels,int n,int w){
    TextFonts old=text_fonts_use(home_text_fonts(HOME_FONT_TOOL));bool compact=false;
    for(int i=0;i<n;i++)if(text_width(labels[i],0)>w-2*TOOL_LABEL_INSET){compact=true;break;}
    text_fonts=old;return compact;
}
static void home_tool(App*a,Rect r,int tone,int action,int glyph,const char*label,bool enabled,bool compact){
    TextFonts old_fonts=text_fonts_use(home_text_fonts(HOME_FONT_TOOL));
    glass_inlay=home_glass_theme()!=0;
    if(w7_on()){if(pressed(a,action))aero_select(a,(Rect){r.x+3,r.y+3,r.w-6,r.h-6},3,true);}  /* a cell of the group's frame */
    else{fx_tone=tone;surface(a,r,24,PANEL,action);fx_tone=-1;}  /* a pane of glass in the tile's tone */
    uint32_t fill=tone<0?ICON_FILL:ui_theme->tile_fill[tone],ink=tone<0?ORANGE:ui_theme->tile_ink[tone];
    /* the icon and the label as one block in the middle of the tile, whatever its height */
    int top=r.y+(r.h>108?(r.h-108)/2:0);
    if(!compact&&r.h<108){
        /* a tile lower than the block (the page is full: a task's row, many systems): a smaller icon and the block
           still in its middle. The label of the common block ended at the tile's very edge, on its glass's rim
           (2026-11-30: 6 pixels from it on the phone's home page with a task). */
        int t2=r.y+(r.h-84)/2;
        if(!w7_icon_box(a,glyph,(Rect){r.x+r.w/2-22,t2,44,44},enabled)){icon_chip(a,(Rect){r.x+r.w/2-22,t2,44,44},15,fill);icon(a,glyph,r.x+r.w/2-14,t2+8,28,enabled?ink:MUTED);}
        glass_close_inlay(a,r,(Rect){r.x+r.w/2-22,t2,44,44});
        centered(a,(Rect){r.x+4,t2+52,r.w-8,30},0,enabled?TEXT:MUTED,label);
    }else if(!compact){
        /* Native-vector icons have their own geometry; the text block below
           retains its measured baseline. Only the three home glass profiles use
           these sizes. Other pages, compact layouts and themes keep their metrics. */
        int gt=a->screen==HOME&&a->shell.tab==TAB_OVERVIEW?home_glass_theme():0;
        int cs=gt==2?54:(gt?56:52),dx=gt==2&&glyph==A_POWER?3:(gt==1||gt==2?1:0);
        int iy=gt==1?9:(gt==2?10:(gt==3?6:12));
        int gs=gt?(glyph==ICON_LINUX?34:(glyph==ICON_MUSIC||glyph==ICON_USB||glyph==A_POWER?35:36)):32;
        Rect chip={r.x+r.w/2-cs/2+dx,top+iy,cs,cs};
        if(!w7_icon_box(a,glyph,chip,enabled)){icon_chip(a,chip,18,fill);icon(a,glyph,chip.x+(cs-gs)/2,chip.y+(cs-gs)/2,gs,enabled?ink:MUTED);}
        glass_close_inlay(a,r,chip);
        centered(a,(Rect){r.x+4,top+70,r.w-8,30},0,enabled?TEXT:MUTED,label);
    }else{
        /* the icon 40 from the top 8; under it two lines 25 apart, a single one in their middle. A single line on a
           tile no higher than the block: the icon and the line as one block in the tile's middle, so the line keeps
           off the glass's rim */
        int width=r.w-2*TOOL_LABEL_INSET+4,lines=text_block_lines(a,width,0,label,2);bool low=lines==1&&r.h<=108;
        int iy=low?r.y+(r.h-74)/2:top+8,ly=low?iy+46:top+52+(lines==1?12:0);
        if(!w7_icon_box(a,glyph,(Rect){r.x+r.w/2-20,iy,40,40},enabled)){icon_chip(a,(Rect){r.x+r.w/2-20,iy,40,40},14,fill);icon(a,glyph,r.x+r.w/2-13,iy+7,26,enabled?ink:MUTED);}
        glass_close_inlay(a,r,(Rect){r.x+r.w/2-20,iy,40,40});
        text_block_spaced(a,r.x+TOOL_LABEL_INSET-2,ly,width,0,25,enabled?TEXT:MUTED,label,2,1,true);
    }
    text_fonts=old_fonts;register_button(a,r,action,enabled,0);button_glyph(a,action,glyph);
}
/* --- home: the phone's state, the mascots and the sections (2026-11-27, the owner's mock-ups) -------------- */
/* A filled ellipse (a disc when W equals H), ALPHA of 255 opaque. */
static void blob(App*a,int x,int y,int w,int h,uint32_t c,unsigned int alpha){veil(a,(Rect){x,y,w,h},(w<h?w:h)/2,c,alpha);}
/* The mascots of the install cards: Android's head and Linux's penguin, in the card's own colours. */
static void mascot_android(App*a,int x,int y,int s,uint32_t c,uint32_t cut){
    bool clip=a->clip_active;Rect saved=a->clip,top={x,y,s,s*60/100};
    if(clip){int x1=saved.x+saved.w<top.x+top.w?saved.x+saved.w:top.x+top.w,y1=saved.y+saved.h<top.y+top.h?saved.y+saved.h:top.y+top.h;
        top.x=top.x>saved.x?top.x:saved.x;top.y=top.y>saved.y?top.y:saved.y;top.w=x1-top.x;top.h=y1-top.y;}
    a->clip_active=true;a->clip=top;
    if(top.w>0&&top.h>0)blob(a,x+s*4/100,y+s*14/100,s*92/100,s*92/100,c,255);
    a->clip_active=clip;a->clip=saved;
    vector_line(a,x+s*30/100,y+s*24/100,x+s*20/100,y+s*6/100,s*5/100+1,c);vector_line(a,x+s*70/100,y+s*24/100,x+s*80/100,y+s*6/100,s*5/100+1,c);
    blob(a,x+s*26/100,y+s*36/100,s*11/100,s*11/100,cut,255);blob(a,x+s*63/100,y+s*36/100,s*11/100,s*11/100,cut,255);
}
/* Linux's penguin (2026-11-28, the owner): the Tux glyph of the owner's reference (tux_data.h) in Tux's own
   colours, a black body, a white belly and eyes, a yellow beak and feet. On a dark theme a light contour sets
   the black body off the card. X and Y are points; the glyph is TUX_W x TUX_H panel pixels. */
#define TUX_BLACK 0x1a1b1fu
#define TUX_WHITE 0xf7f7f5u
#define TUX_YELLOW 0xf6b21bu
static void mascot_tux(App*a,int x,int y,uint32_t contour,bool outlined){
    Bounds b=canvas_bounds(a);int px=nx(x),py=nx(y);
    if(outlined)canvas_mask(a->pixels,b,px,py,TUX_W,TUX_H,tux_outline,contour);
    canvas_mask(a->pixels,b,px,py,TUX_W,TUX_H,tux_white,TUX_WHITE);
    canvas_mask(a->pixels,b,px,py,TUX_W,TUX_H,tux_yellow,TUX_YELLOW);
    canvas_mask(a->pixels,b,px,py,TUX_W,TUX_H,tux_ink,TUX_BLACK);
}
/* The colours of a card of TONE: its fill, the ink of its icon, and the icon's tile. Graphite keeps its
   quiet panels; the other themes colour each card as the mock-ups did. */
typedef struct{uint32_t top,bottom,ink,tile,glyph;bool tinted;int index;}CardTone;
static CardTone card_tone(int tone){
    CardTone t;uint32_t fill=ui_theme->tile_fill[tone],ink=ui_theme->tile_ink[tone];t.index=tone;
    if(!ui_theme->bento){t.top=t.bottom=PANEL;t.ink=ORANGE;t.tile=ICON_FILL;t.glyph=ORANGE;t.tinted=false;return t;}
    t.tinted=true;t.top=fill;t.bottom=mix_rgb(fill,BG,70);t.ink=ink;
    /* a light ink (a dark theme) gives a mid-tone tile, a dark ink (a light theme) a tile of its own colour */
    t.tile=luma(ink)>150?mix_rgb(ink,fill,120):ink;t.glyph=0xffffffu;return t;
}
static void card_back(App*a,Rect r,int radius,int action,const CardTone*t){
    if(!t->tinted){surface(a,r,radius,PANEL,action);return;}
    if(ui_effects==FX_OFF){gradient(a,r,radius,t->top,t->bottom);if(pressed(a,action))veil(a,r,radius,0,22);
        tile_outline(a,r,radius,nx(theme_style_value(ui_theme->tile_style,29,7,0)),EDGE,255);return;}
    /* coloured glass: the card's tone over what lies behind; in the maximum liquid glass, which enlarges what it holds */
    bool max=(ui_effects==FX_MAX||gg_readable()),light=fx_light();
    if(max||fx_aero()){int was=fx_tone;fx_glow=t->ink;fx_tone=t->index;liquid_glass(a,r,radius,true,t->top,t->bottom,light?136u:168u);fx_glow=0u;fx_tone=was;}
    else{
        fx_over(a,r);
        canvas_rounded(a->pixels,canvas_bounds(a),nx(r.x),nx(r.y),nx(r.x+r.w),nx(r.y+r.h),(float)radius*1.5f,t->top,t->bottom,228u);
        glass_edge(a,r,radius,2,0,0xffffffu,light?255u:70u,light?60u:0u);
        if(light)glass_edge(a,r,radius,2,0,EDGE,0,90u);
    }
    if(pressed(a,action)){unsigned int v=press_level(a,26u),o=max?press_level(a,170u):0u;
        if(!fx_press(r,0u,v,o)){veil(a,r,radius,0,v);if(o)tile_outline(a,r,radius,2,ORANGE,o);}}
}
/* Disabled install/backup cards have the same hit-state and visual state. Keep their shape and labels,
   but remove the active colour and reduce the reflected key light in both rendering paths. */
static CardTone home_card_tone(int tone,bool enabled){
    CardTone t=card_tone(tone);if(enabled)return t;
    t.top=mix_rgb(t.top,PANEL,170);t.bottom=mix_rgb(t.bottom,PANEL,170);
    t.ink=t.glyph=MUTED;t.tile=mix_rgb(t.tile,PANEL,170);return t;
}
static void home_card_back(App*a,Rect r,int radius,int action,const CardTone*t,bool enabled){
    card_back(a,r,radius,action,t);if(enabled)return;
    if(gg_mode&&gg_count>0){GgPane*p=&gg.panes[gg_count-1];
        if(p->box[0]==(float)nx(r.x)&&p->box[1]==(float)nx(r.y)&&p->box[2]==(float)nx(r.x+r.w)&&p->box[3]==(float)nx(r.y+r.h)){
            for(int k=0;k<3;k++){float neutral=(float)((PANEL>>(16-8*k))&255u)/255.f;
                p->tint[k]=p->tint[k]*.34f+neutral*.66f;p->glow[k]=p->glow[k]*.34f+neutral*.66f;}
            p->band*=.45f;p->rim*=.55f;p->hot*=.40f;return;}}
    veil(a,r,radius,PANEL,60u);
}
/* A section's head: its icon and name, and on the right where it leads (ACTION). */
/* Where a section's head ends: its link and its count go after it. */
static int home_section_end(const char*title){
    if(w7_on()){char buf[192];const char*shown=w7_header_text(title,tr(title),buf,sizeof(buf));bool raw=ui_raw;raw_text(true);int w=text_width(shown?shown:tr(title),1);raw_text(raw);return 76+w;}
    return 74+text_width(title,0);
}
static void home_section(App*a,int y,int glyph,const char*title,const char*link,int action){
    int glass_theme=home_glass_theme();int dy=(glass_theme==1&&!strcmp(title,"BACKUP AND RESTORE"))||(glass_theme==3&&!strcmp(title,"TOOLS"))?-2:0;
    TextFonts old_fonts=text_fonts_use((TextFonts){glass_theme==3?GLASS_FONT_SMALL_30_STRONG:-1,-1,dy,0,glass_theme==2?5:0,0});
    if(w7_on()){
        /* Windows 7's group header (the owner's mock-ups, 2026-11-29): the theme's icon, the name in the groups'
           blue and in sentence case, a light line after it fading toward the right */
        if(!w7_icon_box(a,glyph,(Rect){32,y-9,36,36},true))icon(a,glyph,34,y-7,32,W7_GROUP_INK);
        char buf[192];const char*shown=w7_header_text(title,tr(title),buf,sizeof(buf));bool raw=ui_raw;
        raw_text(true);text(a,76,y-7,1,W7_GROUP_INK,shown?shown:tr(title));raw_text(raw);
        int from=home_section_end(title)+16,to=link?692-text_width(tr(link),0)-56-16:690;
        Bounds b=canvas_bounds(a);int x0=nx(from),x1=nx(to),ly=nx(y+10);
        for(int x=x0;x<x1;x++){unsigned int k=(unsigned int)(255-(x-x0)*200/(x1-x0>1?x1-x0:1));canvas_rect(a->pixels,b,x,ly,x+1,ly+2,0xb7cbe3u,k);}
    }else{icon(a,glyph,34,y-4,30,ORANGE);text(a,74,y,0,ORANGE,title);}
    if(!link){text_fonts=old_fonts;return;}
    if(glass_theme==3)text_fonts.small_dx=6;else if(glass_theme==2)text_fonts.small_dx=4;else if(glass_theme==1)text_fonts.small_dx=1;
    raw_text(false);const char*shown=tr(link);int w=text_width(shown,0)+56;Rect r={692-w,y-14,w,52};
    if(pressed(a,action))veil(a,r,26,TEXT,30);
    raw_text(true);text(a,r.x+16,y,0,ORANGE,shown);raw_text(false);icon(a,ICON_CHEVRON,r.x+w-38,y+1,22,ORANGE);
    text_fonts=old_fonts;register_button(a,r,action,true,0);
}
/* The phone's state, read straight from the kernel's files every two seconds (no helper, no job). */
static void home_stats_scan(App*a){
    HomeStats*s=&a->shell.stats;s->scanned=true;
    DIR*d=opendir("/sys/class/thermal");struct dirent*e;
    while(d&&(e=readdir(d))&&s->zone_count<4){
        if(strncmp(e->d_name,"thermal_zone",12))continue;
        char path[96],type[40]={0};snprintf(path,sizeof(path),"/sys/class/thermal/%.40s/type",e->d_name);
        FILE*f=fopen(path,"r");if(!f)continue;if(!fgets(type,sizeof(type),f))type[0]=0;fclose(f);type[strcspn(type,"\n")]=0;
        if(!strcmp(type,"soc-thermal")||!strcmp(type,"cpu-big-thermal")||!strcmp(type,"cpu-little-thermal"))
            snprintf(s->zones[s->zone_count++],sizeof(s->zones[0]),"/sys/class/thermal/%.40s/temp",e->d_name);
    }
    if(d)closedir(d);
    d=opendir("/sys/devices/system/cpu/cpufreq");
    while(d&&(e=readdir(d))&&s->policy_count<4)if(!strncmp(e->d_name,"policy",6))snprintf(s->policies[s->policy_count++],sizeof(s->policies[0]),"/sys/devices/system/cpu/cpufreq/%.20s",e->d_name);
    if(d)closedir(d);
}
static int home_mem_percent(const HomeStats*s){return s->mem_known&&s->mem_total_kb?(int)(((s->mem_total_kb-s->mem_avail_kb)*100+s->mem_total_kb/2)/s->mem_total_kb):0;}
static void home_stats_sample(App*a){
    HomeStats*s=&a->shell.stats;s->at=a->now?a->now:1;
    if(a->preview||!a->device){s->cpu_known=s->mem_known=s->temp_known=true;s->cpu_percent=8;s->cur_khz=2000000;s->max_khz=2203000;
        s->mem_total_kb=3565158;s->mem_avail_kb=3565158-838860;s->temp_mc=32000;s->shown_cpu=8;s->shown_mem=home_mem_percent(s);return;}
    if(!s->scanned)home_stats_scan(a);
    FILE*f=fopen("/proc/stat","r");unsigned long long v[8]={0};
    if(f){if(fscanf(f,"cpu %llu %llu %llu %llu %llu %llu %llu %llu",&v[0],&v[1],&v[2],&v[3],&v[4],&v[5],&v[6],&v[7])==8){
            unsigned long long idle=v[3]+v[4],total=v[0]+v[1]+v[2]+v[3]+v[4]+v[5]+v[6]+v[7];
            if(s->total&&total>s->total&&idle>=s->idle){unsigned long long busy=(total-s->total)-(idle-s->idle<=total-s->total?idle-s->idle:total-s->total);
                s->cpu_percent=(int)((busy*100ULL+(total-s->total)/2)/(total-s->total));s->cpu_known=true;}
            s->idle=idle;s->total=total;}
        fclose(f);}
    unsigned int cur=0,most=0;
    for(int n=0;n<s->policy_count;n++){char path[96];
        snprintf(path,sizeof(path),"%s/scaling_cur_freq",s->policies[n]);long c=sysfs_number(path,-1);if(c>0&&(unsigned long)c>cur)cur=(unsigned int)c;
        snprintf(path,sizeof(path),"%s/cpuinfo_max_freq",s->policies[n]);long m=sysfs_number(path,-1);if(m>0&&(unsigned long)m>most)most=(unsigned int)m;}
    s->cur_khz=cur;s->max_khz=most;
    f=fopen("/proc/meminfo","r");
    if(f){char line[128];uint64_t total=0,avail=0;
        while(fgets(line,sizeof(line),f)){unsigned long long k;if(sscanf(line,"MemTotal: %llu",&k)==1)total=k;else if(sscanf(line,"MemAvailable: %llu",&k)==1)avail=k;}
        fclose(f);if(total&&avail<=total){s->mem_total_kb=total;s->mem_avail_kb=avail;s->mem_known=true;}}
    long warmest=-1000000000L;for(int n=0;n<s->zone_count;n++){long t=sysfs_number(s->zones[n],-1000000000L);if(t>warmest)warmest=t;}
    if(warmest>-40000&&warmest<200000){s->temp_mc=(int)warmest;s->temp_known=true;}
}
/* While the home page shows on a lit panel, every two seconds; a change draws it again. */
/* The meters follow a reading: at once, or with the effects at maximum over a few frames (a change of state
   moves smoothly). Returns whether they still move. */
static bool home_meters_ease(App*a){
    HomeStats*s=&a->shell.stats;int target[2]={s->cpu_percent,home_mem_percent(s)},*shown[2]={&s->shown_cpu,&s->shown_mem};bool moving=false;
    for(int k=0;k<2;k++){int d=target[k]-*shown[k];if(!d)continue;
        if((ui_effects!=FX_MAX&&!gg_readable())){*shown[k]=target[k];continue;}
        int step=d/4;if(!step)step=d>0?1:-1;*shown[k]+=step;moving=true;}
    return moving;
}
static void home_stats_changed(App*a){
    if(gg_mode&&gg.ready&&home_glass_theme())a->home_stats_dirty=true;else a->dirty=true;
}
static void home_stats_tick(App*a){
    if(a->screen!=HOME||a->locked||(a->display_blank_known&&a->display_blanked)||a->soft_blanked)return;
    if(home_meters_ease(a))home_stats_changed(a);
    if(a->shell.stats.at&&a->now-a->shell.stats.at<2000)return;
    HomeStats before=a->shell.stats;home_stats_sample(a);
    const HomeStats*s=&a->shell.stats;
    if(s->cpu_percent!=before.cpu_percent||s->cur_khz/100000!=before.cur_khz/100000||s->mem_avail_kb/52429!=before.mem_avail_kb/52429||
       s->temp_mc/1000!=before.temp_mc/1000||s->cpu_known!=before.cpu_known||s->temp_known!=before.temp_known)home_stats_changed(a);
}
static void home_decimal(char*out,size_t n,double value){snprintf(out,n,"%.1f",value);if(ui_language)for(char*p=out;*p;p++)if(*p=='.')*p=',';}
static const char*home_gib(void){const char*code=language_codes[ui_language<LANGUAGE_COUNT?ui_language:0];return !strcmp(code,"uk")?"ГіБ":!strcmp(code,"fr")?"Gio":"GiB";}
static void home_meter(App*a,int x,int y,int w,int percent,uint32_t color){
    if(percent<0)percent=0;
    if(percent>100)percent=100;
    if(fx_aero()&&fx_light()){
        /* Windows 7's progress bar: a grey gutter, the green of its fill (sampled from its picture), each in two parts */
        Rect g={x,y-2,w,12};aero_gloss_fill(a,g,3,500,0xfbfbfbu,0xdededeu,0xbebebeu,0xdededeu,255u);glass_edge(a,g,3,1,0,0xb2b2b2u,255u,255u);
        int k=(w-4)*percent/100;
        if(k>0){Rect f={x+2,y,k<4?4:k,8};
            bool green=color!=RED;  /* Windows 7's green; red stays red (a load too high) */uint32_t t0=green?0xccffccu:mix_rgb(color,0xffffffu,170),t1=green?0xa1efafu:mix_rgb(color,0xffffffu,110),b0=green?0x06b424u:color,b1=green?0x1bdf32u:mix_rgb(color,0xffffffu,40);
            aero_gloss_fill(a,f,2,500,t0,t1,b0,b1,255u);}
        return;
    }
    rounded(a,(Rect){x,y,w,8},4,ui_theme->bento||ui_effects!=FX_OFF?mix_rgb(PANEL,TEXT,40):PANEL2);
    int k=w*percent/100;if(k>0)rounded(a,(Rect){x,y,k<8?8:k,8},4,color);
}
/* A reading: the number large, its unit beside it smaller (2026-11-28, the owner: the numbers stand out). */
static void home_reading(App*a,int x,int y,const char*number,const char*unit){
    raw_text(true);text(a,x,y,2,TEXT,number);if(unit&&unit[0])text(a,x+text_width(number,2)+6,y+7,1,MUTED,unit);  /* on the number's baseline */raw_text(false);
}
#define HOME_STATS_H 156  /* 6 more than the readings need: the meters lie on the flat of the glass, off its bevel (2026-11-28) */
#define HOME_GROUP_X 16
#define HOME_GROUP_W 688
#define HOME_GROUP_R 40
/* Only the foreground changes with a reading. The pane, its UNDER and its hitbox are invariant. */
static void home_stats_content(App*a,int y){
    const HomeStats*s=&a->shell.stats;int col=HOME_GROUP_W/3;
    char number[16],detail[64],a1[16],a2[16];
    /* the processor: its load, the fastest cluster's clock against the highest */
    {int x=HOME_GROUP_X;uint32_t ink=ui_theme->bento?ui_theme->tile_ink[1]:ORANGE;icon(a,ICON_CPU,x+18,y+16,34,ink);text(a,x+62+(home_glass_theme()==2?2:0),y+20+home_profile()->t_stat,0,MUTED,"CPU");
     if(s->cpu_known)snprintf(number,sizeof(number),"%d",s->cpu_percent);else copy(number,sizeof(number),"--");home_reading(a,x+20+(home_glass_theme()==2?5:0),y+54,number,"%");
     if(s->max_khz){home_decimal(a1,sizeof(a1),s->cur_khz/1e6);home_decimal(a2,sizeof(a2),s->max_khz/1e6);snprintf(detail,sizeof(detail),"%s / %s %s",a1,a2,tr("GHz"));raw_text(true);TextFonts detail_fonts=text_fonts_use((TextFonts){-1,-1,home_glass_theme()==2?-3:0,0,home_glass_theme()==2?7:0,0});ellipsis(a,x+20,y+102,col-30,0,MUTED,detail);text_fonts=detail_fonts;raw_text(false);}
     home_meter(a,x+20,y+HOME_STATS_H-24,col-40,s->cpu_known?s->shown_cpu:0,s->cpu_percent>=85?RED:ink);}
    /* the memory in use */
    {int x=HOME_GROUP_X+col;uint32_t ink=ui_theme->bento?ui_theme->tile_ink[4]:ORANGE;icon(a,ICON_RAM,x+18,y+16,34,ink);text(a,x+62+(home_glass_theme()==2?2:0),y+20+home_profile()->t_stat,0,MUTED,"RAM");
     int used=s->mem_known&&s->mem_total_kb?(int)(((s->mem_total_kb-s->mem_avail_kb)*100+s->mem_total_kb/2)/s->mem_total_kb):0;
     if(s->mem_known)snprintf(number,sizeof(number),"%d",used);else copy(number,sizeof(number),"--");home_reading(a,x+20+(home_glass_theme()==2?5:0),y+54,number,"%");
     if(s->mem_known){home_decimal(a1,sizeof(a1),(double)(s->mem_total_kb-s->mem_avail_kb)/1048576.0);home_decimal(a2,sizeof(a2),(double)s->mem_total_kb/1048576.0);
         snprintf(detail,sizeof(detail),"%s / %s %s",a1,a2,home_gib());raw_text(true);TextFonts detail_fonts=text_fonts_use((TextFonts){-1,-1,home_glass_theme()==2?-3:0,0,home_glass_theme()==2?7:0,0});ellipsis(a,x+20,y+102,col-30,0,MUTED,detail);text_fonts=detail_fonts;raw_text(false);}
     home_meter(a,x+20,y+HOME_STATS_H-24,col-40,s->mem_known?s->shown_mem:0,used>=90?RED:ink);}
    /* the chip's temperature, the warmest of its zones, and what that means */
    {int x=HOME_GROUP_X+2*col;int c=s->temp_known?(s->temp_mc+500)/1000:0;uint32_t state=c>=70?RED:(c>=50?ORANGE:GREEN);
     icon(a,ICON_THERMO,x+18,y+16,34,s->temp_known?state:MUTED);text(a,x+62+(home_glass_theme()==3?2:0),y+20+home_profile()->t_stat,0,MUTED,"SoC");
     if(s->temp_known)snprintf(number,sizeof(number),"%d",c);else copy(number,sizeof(number),"--");home_reading(a,x+20+(home_glass_theme()==3?2:0),y+54,number,"°C");
     if(s->temp_known){int glass_theme=home_glass_theme();TextFonts word_fonts=text_fonts_use((TextFonts){glass_theme==1?GLASS_FONT_SMALL_31:-1,-1,glass_theme==1?-2:(glass_theme?-1:0),0,glass_theme==1?1:(glass_theme==2?3:(glass_theme==3?4:0)),0});const char*word=c>=70?"Hot":(c>=50?"Warm":"Normal");int w=text_width(word,0)+60;if(w>col-34)w=col-34;Rect pill={x+18,y+HOME_STATS_H-46,w,34};
         veil(a,pill,17,state,fx_light()?60u:46u);icon(a,ICON_LEAF,pill.x+12,pill.y+6,22,state);ellipsis(a,pill.x+42,pill.y+5+home_profile()->t_status,w-52,0,state,word);text_fonts=word_fonts;}}
}
/* The live readings used to redraw every icon and card of Home several times after each sample.
   Keep only this card's unpainted FRAME and redraw its foreground. No GPU pane is added and UNDER is never written:
   a helper still drawing the preceding light frame may safely read it. The complete render is always available.
   A candidate is accepted only if the rest of that full render left every cached pixel untouched and added no
   overlapping glass pane. This also catches focus, cursor, shade and other overlays without guessing their bounds. */
typedef struct{
    App*owner;const Theme*theme;uint32_t*canvas,*pixels;size_t capacity,count;
    int x0,y0,x1,y1,y,panes,buttons,all_panes,all_buttons;unsigned int language;
    Rect clip;bool clip_active,candidate,valid,raw,nested;int nudge,tone;uint32_t glow;
    TextFonts fonts;int64_t scroll;pid_t helper;
}HomeStatsCache;
static HomeStatsCache home_stats_cache;
static void home_stats_cache_free(void){free(home_stats_cache.pixels);memset(&home_stats_cache,0,sizeof(home_stats_cache));}
static void home_stats_frame_begin(App*a){
    a->home_stats_dirty=false;home_stats_cache.valid=home_stats_cache.candidate=false;
    if(!gg_mode||!home_glass_theme()||a->screen!=HOME||a->locked||a->soft_blanked)home_stats_cache_free();
}
static void home_stats_keep(App*a,int y){
    HomeStatsCache*c=&home_stats_cache;
    if(!gg_mode||!home_glass_theme()||a->screen!=HOME||a->locked||a->qs.visible||a->recents_capturing||fx_pane_set)return;
    Bounds b=canvas_bounds(a);int x0=nx(HOME_GROUP_X),y0=nx(y),x1=nx(HOME_GROUP_X+HOME_GROUP_W),y1=nx(y+HOME_STATS_H);
    if(x0<b.x0||y0<b.y0||x1>b.x1||y1>b.y1)return;  /* partially scrolled cards use the full render */
    size_t count=(size_t)(x1-x0)*(size_t)(y1-y0);
    if(count>c->capacity){uint32_t*p=realloc(c->pixels,count*2*sizeof(*p));if(!p)return;c->pixels=p;c->capacity=count;}
    c->owner=a;c->theme=ui_theme;c->canvas=a->pixels;c->count=count;c->language=ui_language;c->helper=gg.pid;
    c->x0=x0;c->y0=y0;c->x1=x1;c->y1=y1;c->y=y;c->clip=a->clip;c->clip_active=a->clip_active;c->scroll=a->home_scroll;
    c->panes=gg_count;c->buttons=a->button_count;c->fonts=text_fonts;c->nudge=text_nudge;c->raw=ui_raw;
    c->nested=fx_nested;c->tone=fx_tone;c->glow=fx_glow;
    for(int row=y0;row<y1;row++)memcpy(c->pixels+(size_t)(row-y0)*(x1-x0),a->pixels+(size_t)row*NW+x0,(size_t)(x1-x0)*sizeof(uint32_t));
    c->candidate=true;
}
static void home_stats_keep_content(App*a){
    HomeStatsCache*c=&home_stats_cache;
    if(!c->candidate)return;
    if(gg_count!=c->panes||a->button_count!=c->buttons||fx_pane_set){c->candidate=false;return;}
    for(int y=c->y0;y<c->y1;y++)memcpy(c->pixels+c->count+(size_t)(y-c->y0)*(c->x1-c->x0),a->pixels+(size_t)y*NW+c->x0,(size_t)(c->x1-c->x0)*sizeof(uint32_t));
}
static void home_stats_frame_end(App*a){
    HomeStatsCache*c=&home_stats_cache;
    if(!c->candidate||c->owner!=a)return;
    c->candidate=false;
    for(int k=c->panes;k<gg_count;k++){const GgPane*p=&gg.panes[k];
        if(fmaxf(p->box[0],p->clip[0])<c->x1&&fminf(p->box[2],p->clip[2])>c->x0&&
           fmaxf(p->box[1],p->clip[1])<c->y1&&fminf(p->box[3],p->clip[3])>c->y0)return;}
    for(int y=c->y0;y<c->y1;y++)if(memcmp(c->pixels+c->count+(size_t)(y-c->y0)*(c->x1-c->x0),
        a->pixels+(size_t)y*NW+c->x0,(size_t)(c->x1-c->x0)*sizeof(uint32_t)))return;
    c->all_panes=gg_count;c->all_buttons=a->button_count;c->valid=true;
}
static bool home_stats_can_redraw(const App*a){
    const HomeStatsCache*c=&home_stats_cache;
    return a->home_stats_dirty&&!a->dirty&&c->valid&&c->owner==a&&c->canvas==a->pixels&&c->theme==ui_theme&&
        c->language==ui_language&&c->helper==gg.pid&&a->screen==HOME&&home_glass_theme()&&
        gg.ready&&gg_mode&&gg_synced&&gg.panel&&!fx_pane_set&&c->all_panes==gg_count&&c->all_buttons==a->button_count&&
        !a->locked&&!a->soft_blanked&&!(a->display_blank_known&&a->display_blanked)&&!a->qs.visible&&
        !a->tr.active&&!a->tr.armed&&!a->recents_capturing&&!a->pointer_down&&a->home_scroll==c->scroll;
}
static bool home_stats_paint(App*a){
    HomeStatsCache*c=&home_stats_cache;
    bool clipped=a->clip_active,raw=ui_raw,nested=fx_nested;Rect clip=a->clip;
    TextFonts fonts=text_fonts;int nudge=text_nudge,tone=fx_tone;uint32_t glow=fx_glow;
    a->clip_active=c->clip_active;a->clip=c->clip;text_fonts=c->fonts;text_nudge=c->nudge;ui_raw=c->raw;
    fx_nested=c->nested;fx_tone=c->tone;fx_glow=c->glow;
    for(int y=c->y0;y<c->y1;y++)memcpy(a->pixels+(size_t)y*NW+c->x0,c->pixels+(size_t)(y-c->y0)*(c->x1-c->x0),(size_t)(c->x1-c->x0)*sizeof(uint32_t));
    home_stats_content(a,c->y);
    a->clip_active=clipped;a->clip=clip;text_fonts=fonts;text_nudge=nudge;ui_raw=raw;fx_nested=nested;fx_tone=tone;fx_glow=glow;
    if(gg_count!=c->all_panes||a->button_count!=c->all_buttons||fx_pane_set){c->valid=false;return false;}
    return true;
}
/* Clock and battery are foreground, like the Home readings. Keep the whole
   status row: narrower labels move the battery, Wi-Fi and preview badge. The
   source is the normal painter, never a cached picture of the indicators. */
typedef struct{
    HomeStatsCache strip;
    bool device,preview,text_glow;
    char date[96];  /* the exact subtitle passed by render_home_shell to heading/home_top */
}HomeStatusCache;
static HomeStatusCache home_status_cache;
static void home_status_cache_free(void){free(home_status_cache.strip.pixels);memset(&home_status_cache,0,sizeof(home_status_cache));}
static void home_status_frame_begin(App*a){
    a->home_status_dirty=false;home_status_cache.strip.valid=home_status_cache.strip.candidate=false;
    if(!gg_mode||!home_glass_theme()||a->screen!=HOME||a->locked||a->soft_blanked)home_status_cache_free();
}
static void home_status_changed(App*a){
    if(a->screen==HOME&&gg_mode&&gg.ready&&home_glass_theme())a->home_status_dirty=true;else a->dirty=true;
}
static void home_status_keep(App*a,const char*date){
    HomeStatusCache*s=&home_status_cache;HomeStatsCache*c=&s->strip;
    if(!gg_mode||!home_glass_theme()||a->screen!=HOME||a->locked||a->qs.visible||a->recents_capturing||fx_pane_set||!date||!date[0])return;
    Bounds b=canvas_bounds(a);int x0=0,y0=0,x1=NW,y1=nx(STATUS_ZONE_Y);
    if(x0<b.x0||y0<b.y0||x1>b.x1||y1>b.y1)return;
    size_t count=(size_t)(x1-x0)*(size_t)(y1-y0);
    if(count>c->capacity){uint32_t*p=realloc(c->pixels,count*2*sizeof(*p));if(!p)return;c->pixels=p;c->capacity=count;}
    c->owner=a;c->theme=ui_theme;c->canvas=a->pixels;c->count=count;c->language=ui_language;c->helper=gg.pid;
    c->x0=x0;c->y0=y0;c->x1=x1;c->y1=y1;c->clip=a->clip;c->clip_active=a->clip_active;c->scroll=a->home_scroll;
    c->panes=gg_count;c->buttons=a->button_count;c->fonts=text_fonts;c->nudge=text_nudge;c->raw=ui_raw;
    c->nested=fx_nested;c->tone=fx_tone;c->glow=fx_glow;
    s->device=a->device;s->preview=a->preview;s->text_glow=aero_text_glow;copy(s->date,sizeof(s->date),date);
    for(int row=y0;row<y1;row++)memcpy(c->pixels+(size_t)(row-y0)*(x1-x0),a->pixels+(size_t)row*NW+x0,(size_t)(x1-x0)*sizeof(uint32_t));
    c->candidate=true;
}
static void home_status_keep_content(App*a){
    HomeStatsCache*c=&home_status_cache.strip;
    if(!c->candidate)return;
    if(gg_count!=c->panes||a->button_count!=c->buttons||fx_pane_set){c->candidate=false;return;}
    for(int y=c->y0;y<c->y1;y++)memcpy(c->pixels+c->count+(size_t)(y-c->y0)*(c->x1-c->x0),a->pixels+(size_t)y*NW+c->x0,(size_t)(c->x1-c->x0)*sizeof(uint32_t));
}
static void home_status_frame_end(App*a){
    HomeStatsCache*c=&home_status_cache.strip;
    if(!c->candidate||c->owner!=a)return;
    c->candidate=false;
    for(int k=c->panes;k<gg_count;k++){const GgPane*p=&gg.panes[k];
        if(fmaxf(p->box[0],p->clip[0])<c->x1&&fminf(p->box[2],p->clip[2])>c->x0&&
           fmaxf(p->box[1],p->clip[1])<c->y1&&fminf(p->box[3],p->clip[3])>c->y0)return;}
    for(int y=c->y0;y<c->y1;y++)if(memcmp(c->pixels+c->count+(size_t)(y-c->y0)*(c->x1-c->x0),
        a->pixels+(size_t)y*NW+c->x0,(size_t)(c->x1-c->x0)*sizeof(uint32_t)))return;
    c->all_panes=gg_count;c->all_buttons=a->button_count;c->valid=true;
}
static bool home_status_same_date(const App*a){
    char now[16],date[96];bool raw=ui_raw;ui_raw=home_status_cache.strip.raw;
    clock_text(a,now,sizeof(now),date,sizeof(date));ui_raw=raw;
    return !strcmp(date,home_status_cache.date);
}
static bool home_status_can_redraw(const App*a){
    const HomeStatusCache*s=&home_status_cache;const HomeStatsCache*c=&s->strip;
    return a->home_status_dirty&&!a->dirty&&c->valid&&c->owner==a&&c->canvas==a->pixels&&c->theme==ui_theme&&
        c->language==ui_language&&c->helper==gg.pid&&a->screen==HOME&&home_glass_theme()&&
        gg.ready&&gg_mode&&gg_synced&&gg.panel&&!fx_pane_set&&c->all_panes==gg_count&&c->all_buttons==a->button_count&&
        !a->locked&&!a->soft_blanked&&!(a->display_blank_known&&a->display_blanked)&&!a->qs.visible&&
        !a->tr.active&&!a->tr.armed&&!a->recents_capturing&&!a->pointer_down&&a->home_scroll==c->scroll&&
        a->device==s->device&&a->preview==s->preview&&home_status_same_date(a);
}
/* Raw painters leave dirty and synchronization flags alone. The coordinator
   validates every requested strip before either is touched, and commits once. */
static bool home_status_paint(App*a){
    HomeStatusCache*s=&home_status_cache;HomeStatsCache*c=&s->strip;
    bool clipped=a->clip_active,raw=ui_raw,nested=fx_nested,text_glow=aero_text_glow;Rect clip=a->clip;
    TextFonts fonts=text_fonts;int nudge=text_nudge,tone=fx_tone;uint32_t glow=fx_glow;
    a->clip_active=c->clip_active;a->clip=c->clip;text_fonts=c->fonts;text_nudge=c->nudge;ui_raw=c->raw;
    fx_nested=c->nested;fx_tone=c->tone;fx_glow=c->glow;aero_text_glow=s->text_glow;
    for(int y=c->y0;y<c->y1;y++)memcpy(a->pixels+(size_t)y*NW+c->x0,c->pixels+(size_t)(y-c->y0)*(c->x1-c->x0),(size_t)(c->x1-c->x0)*sizeof(uint32_t));
    status_row(a);
    a->clip_active=clipped;a->clip=clip;text_fonts=fonts;text_nudge=nudge;ui_raw=raw;fx_nested=nested;fx_tone=tone;fx_glow=glow;aero_text_glow=text_glow;
    if(gg_count!=c->all_panes||a->button_count!=c->all_buttons||fx_pane_set){c->valid=false;return false;}
    return true;
}
static bool home_foreground_can_redraw(const App*a){
    return (a->home_stats_dirty||a->home_status_dirty)&&(ui_effects==FX_MAX||gg_readable())&&
        (!a->home_stats_dirty||home_stats_can_redraw(a))&&(!a->home_status_dirty||home_status_can_redraw(a))&&
        home_status_same_date(a);
}
static bool home_foreground_redraw(App*a){
    if(!home_foreground_can_redraw(a))return false;
    bool stats=a->home_stats_dirty,status=a->home_status_dirty;
    if(status&&!home_status_paint(a))return false;
    if(stats&&!home_stats_paint(a))return false;
    /* A midnight between preflight and painting also changes the heading date
       and version chip. Reject before submitting any partial result. */
    if(!home_status_same_date(a)){home_status_cache.strip.valid=false;return false;}
    /* The presenter can continue a lighting interval across this upload:
       only the fresh readings / clock switch immediately on their native rows. */
    if(stats)home_ink[0]=(GgInkBand){home_ink[0].version+1,home_stats_cache.y0,home_stats_cache.y1};
    if(status)home_ink[1]=(GgInkBand){home_ink[1].version+1,home_status_cache.strip.y0,home_status_cache.strip.y1};
    a->home_stats_dirty=a->home_status_dirty=false;gg_synced=false;return true;
}
/* Preserve the existing stats differential harness's entry point. Production
   dispatch uses the unified path, and this adapter cannot bypass its guards. */
static bool __attribute__((unused)) home_stats_redraw(App*a){return home_foreground_redraw(a);}

static void home_stats_card(App*a,int y){
    if(!a->shell.stats.at)home_stats_sample(a);
    Rect card={HOME_GROUP_X,y,HOME_GROUP_W,HOME_STATS_H};surface(a,card,HOME_GROUP_R-6,PANEL,A_SYSTEM);
    if(gg_mode){const GgTheme*th=gg_theme();gg_root_material(card,th->stats_tint,th->stats_body);}
    register_button(a,card,A_SYSTEM,ui_free(a),0);
    int col=HOME_GROUP_W/3;
    for(int k=1;k<3;k++)rectangle(a,(Rect){HOME_GROUP_X+k*col,y+24,1,HOME_STATS_H-48},LINE);
    home_stats_keep(a,y);home_stats_content(a,y);home_stats_keep_content(a);
}
/* The top of the home page: the flashlight and About phone as round buttons by the title, the phone's
   model under them, and the recovery's version by the date. */
static void home_round(App*a,int x,int y,int glyph,int action,bool on){
    int side=56;
    if(a->w7.framed){side=44;x+=x>600?4:18;y=106;}  /* under Windows 7's caption buttons */
    Rect r={x,y,side,side};uint32_t fill=on?ORANGE:(ui_theme->bento?mix_rgb(PANEL,TEXT,24):PANEL);
    rounded(a,r,28,fill);if(pressed(a,action))veil(a,r,28,TEXT,30);
    tile_outline(a,r,28,nx(theme_style_value(ui_theme->tile_style,29,7,0)),EDGE,255);
    icon(a,glyph,x+(side-30)/2,y+(side-30)/2,30,on?ON_ORANGE:ORANGE);register_button(a,(Rect){x-6,y-6,side+12,side+12},action,action==A_TORCH||ui_free(a),0);button_glyph(a,action,glyph);
}
static void home_top(App*a,const char*date){
    home_round(a,636,84,ICON_INFO,A_SYSTEM,false);
    if(torch_ready(a))home_round(a,568,84,ICON_TORCH,A_TORCH,a->torch_on);
    const char*name=a->sys_model[0]?a->sys_model:"About phone";int width=text_width(name,0)+88,x=692-width,y=152;Rect r={x,y,width,48};
    surface(a,r,24,PANEL,A_SYSTEM);icon(a,ICON_PHONE,x+14,y+10,28,ORANGE);
    TextFonts model_fonts=text_fonts_use(home_text_fonts(HOME_FONT_MODEL));
    if(home_glass_theme())ellipsis(a,x+48,y+10,width-80,0,TEXT,name);else text(a,x+50,y+10,0,TEXT,name);
    text_fonts=model_fonts;icon(a,ICON_CHEVRON,x+width-32,y+13,22,MUTED);
    register_button(a,(Rect){x,y-12,width,72},A_SYSTEM,ui_free(a),0);
    /* "1.1.0-beta36": the part that changes between builds */
    if(a->sys_version[0]){char tag[24];const char*dash=strchr(a->sys_version,'-');copy(tag,sizeof(tag),dash?dash+1:a->sys_version);char*end=strchr(tag,'-');if(end)*end=0;
        int dw=text_width(date,0),tw=text_width(tag,0)+24,px=34+dw+14;
        if(px+tw<x-12){Rect p={px,160,tw,32};aero_glow(a,p.x+6,p.y,p.w-12,p.h);veil(a,p,16,ORANGE,40);raw_text(true);TextFonts version_fonts=text_fonts_use((TextFonts){-1,-1,home_glass_theme()==2?-3:0,0,0,0});centered(a,p,0,ORANGE,tag);text_fonts=version_fonts;raw_text(false);}}
}
/* The two cards of installing: the icon, the system's mascot, the title over the note, and an arrow. */
static bool w7_icon_known(int id);
static void home_install_card(App*a,Rect r,int tone,int action,int glyph,bool android,const char*title,const char*note,bool raw_note,const TileText*l){
    if(w7_on()){
        /* Windows 7's look: one half of the group's frame (the owner's mock-ups, 2026-11-29); pressed, the selection */
        if(pressed(a,action))aero_select(a,(Rect){r.x+2,r.y+2,r.w-4,r.h-4},3,true);
        if(!w7_icon_box(a,glyph,(Rect){r.x+20,r.y+18,l->box,l->box},true)){int g=l->box*5/8;icon(a,glyph,r.x+20+(l->box-g)/2,r.y+18+(l->box-g)/2,g,W7_GROUP_INK);}
        tile_text(a,r,l,0x10243eu,0x4e5d6eu,title,note,raw_note);
        Rect go={r.x+r.w-56,r.y+r.h-56,40,40};w7_button_face(a,go,false,false,true);icon(a,ICON_CHEVRON,go.x+9,go.y+9,22,0x1e395bu);
        register_button(a,r,action,ui_free(a),0);button_glyph(a,action,glyph);return;
    }
    bool enabled=ui_free(a);CardTone t=home_card_tone(tone,enabled);int radius=theme_style_value(ui_theme->tile_style,16,127,30);
    glass_inlay=home_glass_theme()!=0;
    home_card_back(a,r,radius,action,&t,enabled);
    if(!w7_icon_box(a,glyph,(Rect){r.x+20,r.y+18,l->box,l->box},enabled)){gradient(a,(Rect){r.x+20,r.y+18,l->box,l->box},l->box*3/10,t.tile,t.tile);int g=l->box*5/8;icon(a,glyph,r.x+20+(l->box-g)/2,r.y+18+(l->box-g)/2,g,t.glyph);}
    /* the mascot keeps to the icon's band, clear of a title as long as the card is wide; none beside a theme's own
       icon of the card (Windows 7's look: one picture a card, 2026-11-29) */
    if(w7_icon_known(glyph)){}
    else if(android){int s=l->box+4;mascot_android(a,r.x+r.w-s-22,r.y+16,s,enabled?(t.tinted?mix_rgb(t.ink,t.top,40):ORANGE):MUTED,t.top);}
    else{bool light=fx_light();int w=TUX_W*2/3;
        mascot_tux(a,r.x+r.w-w-22,r.y+8,mix_rgb(0xffffffu,t.top,90),!light);}  /* the contour a little of the card's tone */
    Rect go={r.x+r.w-58,r.y+r.h-58,40,40};
    bool inlaid=glass_inlay;
    if(inlaid){
        veil(a,go,20,TEXT,t.tinted?36:22);icon(a,ICON_CHEVRON,go.x+9,go.y+9,22,enabled?TEXT:MUTED);
        glass_inlay_art(a,r,go);
        glass_close_inlay(a,r,(Rect){r.x,r.y,r.w,18+l->box+4});
    }
    TextFonts old_fonts=text_fonts_use(home_text_fonts(HOME_FONT_INSTALL));
    tile_text(a,r,l,enabled?TEXT:MUTED,enabled&&t.tinted?mix_rgb(TEXT,t.top,40):MUTED,title,note,raw_note);
    text_fonts=old_fonts;
    if(!inlaid){veil(a,go,20,TEXT,t.tinted?36:22);icon(a,ICON_CHEVRON,go.x+9,go.y+9,22,enabled?TEXT:MUTED);}
    register_button(a,r,action,enabled,0);button_glyph(a,action,glyph);
}
/* Backup and Restore: smaller, the icon beside the text. */
#define HOME_PAIR_H 112
static void home_pair_card(App*a,Rect r,int tone,int action,const char*title,const char*note,int title_lines,int note_lines,int block){
    bool enabled=ui_free(a),seven=w7_on();CardTone t=seven?card_tone(tone):home_card_tone(tone,enabled);int radius=theme_style_value(ui_theme->tile_style,16,127,30);
    if(seven){if(pressed(a,action))aero_select(a,(Rect){r.x+2,r.y+2,r.w-4,r.h-4},3,true);t.tinted=false;}
    else{glass_inlay=home_glass_theme()!=0;home_card_back(a,r,radius,action,&t,enabled);}
    Rect tile={r.x+18,r.y+(r.h-60)/2,60,60};if(!w7_icon_box(a,action,tile,seven||enabled)){gradient(a,tile,18,t.tile,t.tile);icon(a,action,tile.x+14,tile.y+14,32,t.glyph);}
    glass_close_inlay(a,r,tile);
    TextFonts old_fonts=text_fonts_use(home_text_fonts(HOME_FONT_PAIR));
    int x=r.x+94,w=r.w-94-16,y=r.y+(r.h-block)/2;
    int lines=text_block_lines(a,w,1,title,title_lines);text_block(a,x,y+(title_lines-lines)*font_line[1],w,1,(enabled||seven)?TEXT:MUTED,title,lines,0);
    text_block_spaced(a,x,y+title_lines*font_line[1]+2,w,0,26+home_profile()->t_pair_line,(enabled||seven)&&t.tinted?mix_rgb(TEXT,t.top,40):MUTED,note,note_lines,0,true);
    text_fonts=old_fonts;register_button(a,r,action,enabled,0);button_glyph(a,action,action);
}
/* A group of the home page (2026-11-28, the owner): its head and its tiles on one glass container; the
   tiles inside stay buttons of their own, drawn as layers on that glass (fx_nested). */
#define HOME_HEAD 52
#define HOME_GROUP_PAD 14
/* A group's head is HOME_HEAD high, its title 20 down; a profile's shorter head keeps the title in its middle. */
static int home_group_head=HOME_HEAD;
static int home_group_dy;   /* the head's line (its icon, title and link) lower by this much: HomeProfile.t_head */
static void home_group(App*a,int y,int h,int glyph,const char*title,const char*link,int action){
    if(w7_on()){home_section(a,y+20,glyph,title,link,action);return;}  /* the frame: the tiles' own (render_home_shell) */
    rounded(a,(Rect){HOME_GROUP_X,y,HOME_GROUP_W,h},HOME_GROUP_R,PANEL);
    home_section(a,y+20-(HOME_HEAD-home_group_head)/2+home_group_dy,glyph,title,link,action);
}
static void render_home_shell(App*a){
    char now[16],date[96];clock_text(a,now,sizeof(now),date,sizeof(date));
    {const HomeProfile*first=home_profile();heading_title_dy=first->t_title;heading_sub_dy=first->t_date;heading(a,"Mainline Recovery",date,false);heading_title_dy=heading_sub_dy=0;}
    home_top(a,date);
    bool plan=a->aplan_valid;char ready[160]="";
    if(plan){snprintf(ready,sizeof(ready),T("Ready from the Android app: %s"),a->aplan_name);}
    /* 2026-11-22, the owner: installing comes first, in two cards, Linux and Android; Backup and Restore
       below them. A plan from the Android app shows on the Android card. 2026-11-27, the owner's mock-ups:
       the phone's state on top, the systems' mascots, Backup and Restore smaller, icons by the sections.
       2026-11-28: each group on a glass container; every installed system listed, the page scrolling when
       they do not fit; the tools 10 % lower. */
    static const char*const titles[2]={"Install Linux","Install Android"};
    const char*const notes[2]={"Debian, Ubuntu and more",plan?ready:"Samsung, GSI or a ROM"};
    const bool raws[2]={false,plan};
    const HomeProfile*hp=home_profile();
    TextFonts install_fonts=text_fonts_use(home_text_fonts(HOME_FONT_INSTALL));
    TileText cards=tile_text_layout_inset(a,titles,notes,raws,2,hp->card_w,400,18,60,1,46);
    int install_h=18+60+8+tile_text_height(&cards)+TILE_TEXT_BOTTOM;if(install_h<hp->install_h)install_h=hp->install_h;
    cards=tile_text_layout_inset(a,titles,notes,raws,2,hp->card_w,install_h,18,60,1,46);
    text_fonts=install_fonts;
    /* the tools' tiles 10 % lower than beta36 drew them on the phone (136 points): still a full finger */
    /* The page stays still (2026-11-28, the owner): two systems at most, the others counted beside the group's
       head; where room is short (an operation's indicator, a note of two lines) the tools' tiles and the gaps
       give way first, then a system's row, then the card of the phone's state. */
    Rect view=home_viewport(a);
    int rows=installed_rows(a);if(rows>2)rows=2;
    /* the profile's measures; where the page is short of room they give way as before (the tools' tiles, the gaps, a
       system's row, the state card), every gap and both rows of tiles by the same amount */
    int tile_less=0,gap_less=0;bool stats=true,own_rows=hp->row_h[0]>0;
    #define HOME_GAP(n) (hp->gap[n]-gap_less<8?(hp->gap[n]<8?hp->gap[n]:8):hp->gap[n]-gap_less)
    #define HOME_LIST_H(n) (own_rows?hp->row_h[0]+((n)>1?hp->row_gap+hp->row_h[1]:0):(n)*LIST_ROW)
    for(;;){
        int need=6+hp->stats_dy+(stats?HOME_STATS_H+HOME_GAP(0):0)+(hp->head[0]+install_h+hp->pad[0]+HOME_GAP(1))+(hp->head[1]+hp->pair_h+hp->pad[1]+HOME_GAP(2))
                +(hp->head[2]+HOME_LIST_H(rows)+hp->pad[2]+HOME_GAP(3))+(hp->head[3]+hp->tile_h[0]+hp->tile_h[1]-2*tile_less+hp->tile_gap+hp->pad[3]);
        if(need<=view.h)break;
        int least=hp->tile_h[0]<hp->tile_h[1]?hp->tile_h[0]:hp->tile_h[1];
        if(least-tile_less>100){int over=(need-view.h+1)/2,room=least-tile_less-100;tile_less+=over<room?over:room;continue;}
        if(gap_less<6){gap_less++;continue;}
        if(rows>1){rows--;continue;}
        if(stats){stats=false;continue;}
        break;
    }
    int hidden=a->shell.ov_known?installed_total(a)-rows:0;
    a->home_scroll=(int64_t)scroll_clamp((double)a->home_scroll,(double)home_max_scroll(a));
    bool clip=a->clip_active;Rect saved=a->clip;a->clip_active=true;a->clip=view;
    int y=view.y+6+hp->stats_dy-(int)a->home_scroll;
    if(stats){home_stats_card(a,y);y+=HOME_STATS_H+HOME_GAP(0);}
    int h=hp->head[0]+install_h+hp->pad[0];
    home_group_head=hp->head[0];home_group_dy=hp->t_head[0];home_group(a,y,h,ICON_INSTALL,"INSTALL OR CHANGE",NULL,0);fx_nested=true;
    if(w7_on()){w7_group_frame(a,(Rect){24,y+hp->head[0]-4,672,install_h+8});w7_divider(a,360,y+hp->head[0]+10,1,install_h-20);}
    text_nudge=hp->t_install;
    home_install_card(a,(Rect){hp->card_x,y+hp->head[0],hp->card_w,install_h},0,A_SYSTEMS,ICON_INSTALL_LINUX,false,titles[0],notes[0],raws[0],&cards);
    home_install_card(a,(Rect){hp->card2_x,y+hp->head[0],hp->card_w,install_h},3,A_ANDROID,ICON_INSTALL_ANDROID,true,titles[1],notes[1],raws[1],&cards);
    text_nudge=0;
    fx_nested=false;y+=h+HOME_GAP(1);
    h=hp->head[1]+hp->pair_h+hp->pad[1];
    home_group_head=hp->head[1];home_group_dy=hp->t_head[1];home_group(a,y,h,ICON_SHIELD,"BACKUP AND RESTORE",NULL,0);fx_nested=true;
    if(w7_on()){w7_group_frame(a,(Rect){24,y+hp->head[1]-4,672,hp->pair_h+8});w7_divider(a,360,y+hp->head[1]+10,1,hp->pair_h-20);}
    {TextFonts pair_fonts=text_fonts_use(home_text_fonts(HOME_FONT_PAIR));
     static const char*const pt[2]={"Backup","Restore"},*const pn[2]={"Save a system snapshot","Return to a saved state"};
     int width=hp->card_w-94-16,tl=1,nl=1;
     for(int i=0;i<2;i++){int tt=text_block_lines(a,width,1,pt[i],2),n=text_block_lines(a,width,0,pn[i],2);if(tt>tl)tl=tt;if(n>nl)nl=n;}
     while(tl*font_line[1]+2+nl*26>hp->pair_h-16&&nl>1)nl--;
     int block=tl*font_line[1]+2+nl*26;
     home_pair_card(a,(Rect){hp->card_x,y+hp->head[1],hp->card_w,hp->pair_h},1,A_BACKUP,pt[0],pn[0],tl,nl,block);
     home_pair_card(a,(Rect){hp->card2_x,y+hp->head[1],hp->card_w,hp->pair_h},2,A_RESTORE,pt[1],pn[1],tl,nl,block);text_fonts=pair_fonts;}
    fx_nested=false;y+=h+HOME_GAP(2);
    h=hp->head[2]+HOME_LIST_H(rows)+hp->pad[2];
    home_group_head=hp->head[2];home_group_dy=hp->t_head[2];home_group(a,y,h,A_OS,"INSTALLED SYSTEMS","Manage systems",A_TAB+TAB_SYSTEMS);
    if(hidden>0){
        /* the systems not listed: "+2" beside the head, which opens the Systems tab like the link */
        char more[12];snprintf(more,sizeof(more),"+%d",hidden);int w=text_width(more,0)+28;Rect pill={home_section_end("INSTALLED SYSTEMS")+14,y+20-(HOME_HEAD-hp->head[2])/2-6+hp->t_head[2],w,36};
        if(pressed(a,A_TAB+TAB_SYSTEMS))veil(a,pill,18,TEXT,30);
        rounded(a,pill,18,ORANGE_DARK);raw_text(true);TextFonts count_fonts=text_fonts_use((TextFonts){-1,-1,0,0,home_glass_theme()==2?5:0,0});centered(a,pill,0,ORANGE,more);text_fonts=count_fonts;raw_text(false);
        register_button(a,(Rect){pill.x-8,pill.y-8,pill.w+16,pill.h+16},A_TAB+TAB_SYSTEMS,true,0);
    }
    fx_nested=true;
    list_own_rows=own_rows?hp:NULL;render_installed_list(a,y+hp->head[2],rows,true);list_own_rows=NULL;
    fx_nested=false;y+=h+HOME_GAP(3);
    int tile_h[2]={hp->tile_h[0]-tile_less,hp->tile_h[1]-tile_less};
    h=hp->head[3]+tile_h[0]+tile_h[1]+hp->tile_gap+hp->pad[3];
    home_group_head=hp->head[3];home_group_dy=hp->t_head[3];home_group(a,y,h,ICON_OVERVIEW,"TOOLS","All tools",A_TAB+TAB_TOOLS);fx_nested=true;
    if(w7_on()){int th=tile_h[0]+tile_h[1]+hp->tile_gap;w7_group_frame(a,(Rect){24,y+hp->head[3]-4,672,th+8});
        for(int k=1;k<4;k++)w7_divider(a,28+k*170-8,y+hp->head[3]+8,1,th-16);
        w7_divider(a,36,y+hp->head[3]+tile_h[0]+6,648,1);}
    bool free_ui=ui_free(a),joined=a->wifi_connected&&a->wifi_ssid[0];
    static const int glyphs[8]={ICON_WIFI,ICON_LINUX,ICON_BROWSER,ICON_MUSIC,ICON_BLUETOOTH,A_VERIFY,ICON_USB,A_POWER};
    static const int actions[8]={A_WIFI,A_TERMINAL,A_HOME_CATALOG,A_PLAYER,A_BLUETOOTH,A_VERIFY,A_USB_FILES,A_POWER};
    static const char*const labels[8]={"Wi-Fi","Terminal","Browser","Player","Bluetooth","Verify","USB files","Power"};
    bool compact=home_tools_compact(labels,8,hp->tile_w);
    for(int i=0;i<8;i++){
        Rect r={hp->tile_x+(i%4)*hp->tile_step,y+hp->head[3]+(i/4)*(tile_h[0]+hp->tile_gap),hp->tile_w,tile_h[i/4]};
        /* the player, Bluetooth and the browser work beside an operation; the others wait for it */
        bool enabled=actions[i]==A_PLAYER||actions[i]==A_BLUETOOTH||actions[i]==A_HOME_CATALOG?true:free_ui;
        text_nudge=hp->t_tile[i/4];home_tool(a,r,i%6,actions[i],glyphs[i],labels[i],enabled,compact);text_nudge=0;
        if(i==0&&joined){
            /* Connection state stays authoritative. Only the indicator geometry
               follows the two concepts that actually show a connected network. */
            int gt=home_glass_theme();
            if(gt==2)vector_circle(a,r.x+r.w-26,r.y+23,7,7,GREEN);
            else if(gt==3)vector_circle(a,r.x+r.w-28,r.y+23,7,7,GREEN);
            else vector_circle(a,r.x+r.w-30,r.y+28,6,6,GREEN);
        }
    }
    fx_nested=false;y+=h;home_group_head=HOME_HEAD;home_group_dy=0;
    #undef HOME_GAP
    #undef HOME_LIST_H
    /* the height the page took, for its scrolling; a bar shows where it is when it scrolls */
    {int64_t content=y+(int)a->home_scroll-view.y;if(content!=a->home_content){a->home_content=content;if(a->home_scroll>home_max_scroll(a)){a->home_scroll=home_max_scroll(a);a->dirty=true;}}}
    a->clip_active=clip;a->clip=saved;
    if(home_max_scroll(a)>0)scroll_indicator(a,(Rect){710,view.y,4,view.h},a->home_scroll,a->home_content,ORANGE);
    render_automount_banner(a);
}

/* --- the Tools tab: its utilities above the settings ------------------------------------------------------- */
static int render_tools_utilities(App*a,int y,bool free_ui){
    text(a,40,y,0,ORANGE,"UTILITIES");y+=40;
    static const int glyphs[8]={ICON_LINUX,ICON_WIFI,ICON_BROWSER,ICON_USB,A_STORAGE,A_POWER,ICON_DIAGNOSTICS,ICON_BLUETOOTH};
    static const int actions[8]={A_TERMINAL,A_WIFI,A_HOME_CATALOG,A_USB_FILES,A_STORAGE,A_POWER,A_TOOLS_EXPORT,A_BLUETOOTH};
    static const char*const labels[8]={"Terminal","Wi-Fi","Browser","USB files","Storage","Power","Diagnostics","Bluetooth"};
    bool compact=home_tools_compact(labels,8,154);
    /* Windows 7's look: the cells of one white frame, hairlines between them (as the Overview's, 2026-11-29) */
    if(w7_on()){w7_group_frame(a,(Rect){24,y-4,672,2*120-12+8+8});
        for(int k=1;k<4;k++)w7_divider(a,28+k*170-8,y+8,1,2*120-12-16+8);
        w7_divider(a,36,y+114,648,1);}
    for(int i=0;i<8;i++)home_tool(a,(Rect){28+(i%4)*170,y+(i/4)*120,154,108},(i+2)%6,actions[i],glyphs[i],labels[i],actions[i]==A_BLUETOOTH||actions[i]==A_HOME_CATALOG?true:free_ui,compact);
    return y+2*120+20;
}

/* --- the Systems tab ------------------------------------------------------------------------------------------- */
static void render_systems_tab(App*a){
    heading(a,"Systems","What is installed, and what to install or change.",true);
    a->page_scroll=(int64_t)scroll_clamp((double)a->page_scroll,(double)page_max_scroll(a));int y=242-(int)a->page_scroll;
    a->clip_active=true;a->clip=page_viewport(a);bool free_ui=ui_free(a);
    y=render_aplan_card(a,y);
    list_row_h=116;
    text(a,40,y,0,ORANGE,"INSTALLED");y+=40;
    y+=render_installed(a,y,8)+30;
    int lists_y=y,lists_end=y;
    bool inlaid_lists=home_glass_theme()!=0;
    for(int pass=0;pass<(inlaid_lists?2:1);pass++){
        y=lists_y;list_pass=inlaid_lists?(pass?LIST_LABELS:LIST_ART):LIST_ALL;
        if(list_pass!=LIST_ART)text(a,40,y,0,ORANGE,"INSTALL OR CHANGE");
        y+=40;
        list_group(a,y,4);
        list_row(a,y,0,4,ICON_LINUX,3,"Linux","Distributions from the internet or a file; switch systems",NULL,A_SYSTEMS,free_ui,false);
        list_row(a,y,1,4,ICON_PHONE,2,"Android","Samsung firmware, ROMs and GSIs, root and modules",NULL,A_ANDROID,free_ui,false);
        list_row(a,y,2,4,ICON_FLASH,4,"Flash a partition","BOOT, DTBO, vbmeta and other images",NULL,A_FLASH,free_ui,false);
        list_row(a,y,3,4,ICON_PHONE,1,ad_l("Switch Android","Перемкнути Android","Android wechseln"),
                 ad_l("Save it, install another, bring the data back","Зберегти, встановити інший, повернути дані","Sichern, ein anderes installieren, Daten zurückholen"),NULL,A_SWITCH,free_ui,false);
        if(list_pass==LIST_ART){glass_inlay=false;if(!gg_mode)fx_flush(a);}
        y+=4*list_row_h+24;
        if(list_pass!=LIST_ART)text(a,40,y,0,ORANGE,"MAINTENANCE");
        y+=40;
        list_group(a,y,1);
        list_row(a,y,0,1,ICON_TRASH,5,"Wipe","Cache, or a whole volume before an installation",NULL,A_WIPE,free_ui,false);
        if(list_pass==LIST_ART){glass_inlay=false;if(!gg_mode)fx_flush(a);}
        lists_end=y+list_row_h+24;
    }
    list_pass=LIST_ALL;y=lists_end;list_row_h=LIST_ROW;
    a->page_content=y+(int)a->page_scroll-230;a->clip_active=false;
    scroll_indicator(a,(Rect){698,230,5,page_height(a)},a->page_scroll,a->page_content,ORANGE);
    if(a->source_sheet)render_source_sheet(a);
}
#endif
