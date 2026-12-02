/* SPDX-License-Identifier: MIT */
/* The worker owns an unconfirmed scale until Keep, timeout, or socket EOF. */
#ifndef MAINLINE_DESKTOP_DISPLAY_H
#define MAINLINE_DESKTOP_DISPLAY_H

enum { D_DISPLAY_PREV=52620, D_DISPLAY_NEXT, D_DISPLAY_SMALLER, D_DISPLAY_LARGER,
       D_DISPLAY_KEEP, D_DISPLAY_REVERT, D_DISPLAY_PREV_MODE, D_DISPLAY_NEXT_MODE,
       D_DISPLAY_APPLY_MODE, D_DISPLAY_PREFERRED };
static struct {
    int fd;
    pid_t pid;
    bool start, busy, can_mode, can_prefer, preferred;
    unsigned count, index, output, scale, seconds, mode_count;
    char name[128],model[192],mode[96],choice[96],mode_current[64],mode_pick[64],logical[80],notice[256],description[1024];
} desktop_display={.fd=-1};

static void display_worker_close(void){
    if(desktop_display.fd>=0)close(desktop_display.fd);
    desktop_display.fd=-1;
    desktop_display.busy=false;
}
static void display_worker_start(App *a){
    const char *lib=getenv("MAINLINE_SHELL_LIBDIR");
    char path[PATH_LEN];
    if(snprintf(path,sizeof(path),"%s/display_settings.py",lib?lib:"/usr/lib/mainline-shell")>=(int)sizeof(path))return;
    int pair[2];
    if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair)<0)return;
    pid_t pid=fork();
    if(pid==0){
        if(dup2(pair[1],STDIN_FILENO)<0)_exit(126);
        (void)close_range(3,~0u,0);
        execl(a->python,a->python,"-B",path,"--socket",(char*)NULL);
        _exit(127);
    }
    close(pair[1]);
    if(pid<0){close(pair[0]);return;}
    desktop_display.fd=pair[0];desktop_display.pid=pid;
}
static void desktop_display_tick(App *a){
    if(a->screen!=DISPLAY_SETTINGS){display_worker_close();desktop_display.start=false;}
    if(desktop_display.pid&&waitpid(desktop_display.pid,NULL,WNOHANG)==desktop_display.pid)
        desktop_display.pid=0;
    if(a->screen!=DISPLAY_SETTINGS)return;
    if(desktop_display.start&&!desktop_display.pid){
        desktop_display.start=false;
        display_worker_start(a);
        if(desktop_display.fd<0){copy(desktop_display.notice,sizeof(desktop_display.notice),"Display service unavailable");a->dirty=true;}
    }
    if(desktop_display.fd<0)return;
    char bytes[4096];
    ssize_t n=recv(desktop_display.fd,bytes,sizeof(bytes)-1,MSG_DONTWAIT|MSG_TRUNC);
    if(n<0&&(errno==EAGAIN||errno==EINTR))return;
    desktop_display.busy=false;a->dirty=true;
    if(n<=0||n>=(ssize_t)sizeof(bytes)){
        desktop_display.count=desktop_display.seconds=0;display_worker_close();
        copy(desktop_display.notice,sizeof(desktop_display.notice),"Display service disconnected");return;
    }
    bytes[n]=0;
    Json j;JsonToken tokens[64];if(json_parse(&j,bytes,tokens,sizeof(tokens)/sizeof(tokens[0]))<=0)return;
    desktop_display.count=json_uint(&j,json_get(&j,0,"count"),0);
    desktop_display.index=json_uint(&j,json_get(&j,0,"index"),0);
    desktop_display.output=json_uint(&j,json_get(&j,0,"id"),0);
    desktop_display.scale=json_uint(&j,json_get(&j,0,"scale_units"),0);
    desktop_display.seconds=json_uint(&j,json_get(&j,0,"seconds"),0);
    desktop_display.mode_count=json_uint(&j,json_get(&j,0,"mode_count"),0);
    desktop_display.can_mode=json_bool(&j,json_get(&j,0,"can_mode"),false);
    desktop_display.can_prefer=json_bool(&j,json_get(&j,0,"can_prefer"),false);
    desktop_display.preferred=json_bool(&j,json_get(&j,0,"preferred"),false);
    jstring(&j,0,"mode_current",desktop_display.mode_current,sizeof(desktop_display.mode_current));
    jstring(&j,0,"mode_pick",desktop_display.mode_pick,sizeof(desktop_display.mode_pick));
    jstring(&j,0,"choice",desktop_display.choice,sizeof(desktop_display.choice));
    jstring(&j,0,"name",desktop_display.name,sizeof(desktop_display.name));
    jstring(&j,0,"model",desktop_display.model,sizeof(desktop_display.model));
    jstring(&j,0,"mode",desktop_display.mode,sizeof(desktop_display.mode));
    jstring(&j,0,"logical",desktop_display.logical,sizeof(desktop_display.logical));
    jstring(&j,0,"notice",desktop_display.notice,sizeof(desktop_display.notice));
    if(desktop_display.count)
        snprintf(desktop_display.description,sizeof(desktop_display.description),"%s %u/%u. %s %s. %s. %s %s. %s %.2f%%. %s",
                 tr("Output"),desktop_display.index,desktop_display.count,desktop_display.name,desktop_display.model,
                 desktop_display.mode,tr("Logical size"),desktop_display.logical,tr("Scale"),desktop_display.scale/100.,desktop_display.notice);
    if(desktop_display.count&&desktop_display.choice[0]){
        append(desktop_display.description,sizeof(desktop_display.description),"  ");
        append(desktop_display.description,sizeof(desktop_display.description),desktop_display.choice);
    }
    if(!desktop_display.count)copy(desktop_display.description,sizeof(desktop_display.description),desktop_display.notice);
}
static bool desktop_display_action(App *a,int id){
    if(id==A_DISPLAY){
        if(a->screen!=DISPLAY_SETTINGS){
            desktop_display.count=desktop_display.seconds=0;
            desktop_display.notice[0]=desktop_display.description[0]=0;
            desktop_display.start=true;screen(a,DISPLAY_SETTINGS);
        }
        return true;
    }
    if(a->screen!=DISPLAY_SETTINGS)return false;
    if(id==A_BACK){display_worker_close();screen(a,TOOLS);return true;}
    static const char *commands[]={"prev","next","smaller","larger","keep","revert","prev-mode","next-mode","set-mode","preferred"};
    if(id<D_DISPLAY_PREV||id>D_DISPLAY_PREFERRED)return false;
    if(desktop_display.busy||desktop_display.fd<0)return true;
    char request[192];
    int n=snprintf(request,sizeof(request),"%s %u %u %s %s",commands[id-D_DISPLAY_PREV],desktop_display.output,
                   desktop_display.scale,desktop_display.mode_current,desktop_display.mode_pick);
    if(send(desktop_display.fd,request,n,MSG_NOSIGNAL|MSG_DONTWAIT)==n)desktop_display.busy=true;
    a->dirty=true;return true;
}
static void desktop_display_render(App *a){
    heading(a,"Display settings",NULL,true);
    if(!desktop_display.count){
        text(a,36,314,1,TEXT,desktop_display.notice[0]?"Display unavailable":"Reading active displays…");
        if(desktop_display.notice[0])wrapped(a,36,394,640,0,MUTED,desktop_display.notice,3);
        return;
    }
    char s[192];
    snprintf(s,sizeof(s),"%s %u / %u",tr("Output"),desktop_display.index,desktop_display.count);
    text(a,36,246,0,MUTED,s);
    raw_text(true);ellipsis(a,36,300,648,2,TEXT,desktop_display.name);
    ellipsis(a,36,386,648,1,MUTED,desktop_display.model);raw_text(false);
    bool ready=!desktop_display.busy&&!desktop_display.seconds;
    if(desktop_display.count>1){
        button(a,(Rect){28,462,320,74},"Previous output",D_DISPLAY_PREV,ready,false,0);
        button(a,(Rect){372,462,320,74},"Next output",D_DISPLAY_NEXT,ready,false,0);
    }
    text(a,36,562,0,MUTED,"Current resolution");text(a,36,612,1,TEXT,desktop_display.mode);
    snprintf(s,sizeof(s),"%s  %s",tr("Logical size"),desktop_display.logical);
    text(a,36,679,0,MUTED,s);
    if(desktop_display.mode_count){
        text(a,36,753,0,MUTED,desktop_display.preferred?"Supported mode · preferred":"Supported mode");
        text(a,36,807,1,TEXT,desktop_display.choice);
        button(a,(Rect){28,878,210,74},"Previous mode",D_DISPLAY_PREV_MODE,ready&&desktop_display.can_mode&&desktop_display.mode_count>1,false,0);
        button(a,(Rect){256,878,210,74},"Next mode",D_DISPLAY_NEXT_MODE,ready&&desktop_display.can_mode&&desktop_display.mode_count>1,false,0);
        button(a,(Rect){482,878,210,74},"Apply mode",D_DISPLAY_APPLY_MODE,ready&&desktop_display.can_mode,false,0);
        button(a,(Rect){28,966,664,72},"Use preferred mode",D_DISPLAY_PREFERRED,ready&&desktop_display.can_prefer,false,0);
    }else wrapped(a,36,780,648,1,MUTED,"This compositor does not advertise switchable modes.",3);
    snprintf(s,sizeof(s),"%s  %.2f%%",tr("Scale"),desktop_display.scale/100.);
    text(a,36,1060,1,TEXT,s);
    button(a,(Rect){28,1138,320,76},"Smaller scale",D_DISPLAY_SMALLER,ready&&desktop_display.scale>5000,false,0);
    button(a,(Rect){372,1138,320,76},"Larger scale",D_DISPLAY_LARGER,ready&&desktop_display.scale<40000,false,0);
    if(desktop_display.seconds){
        snprintf(s,sizeof(s),"%s %u s",tr("Reverting in"),desktop_display.seconds);
        text(a,36,1240,1,TEXT,s);
        button(a,(Rect){28,1310,320,78},"Revert",D_DISPLAY_REVERT,!desktop_display.busy,false,0);
        button(a,(Rect){372,1310,320,78},"Keep change",D_DISPLAY_KEEP,!desktop_display.busy,false,0);
    }else if(desktop_display.notice[0])wrapped(a,36,1240,648,0,MUTED,desktop_display.notice,3);
}
#endif
