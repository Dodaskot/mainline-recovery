/* SPDX-License-Identifier: MIT
 * The dedicated session owns the Freedesktop notification service.
 * Its private packet socket carries UTF-8 snapshots for this renderer.
 */
#ifndef MAINLINE_DESKTOP_NOTIFICATIONS_H
#define MAINLINE_DESKTOP_NOTIFICATIONS_H

enum { NOTICE_PAGE_SIZE=4, NOTICE_ACTION_COUNT=6, NOTICE_DND=D_NOTIFICATIONS+1,
       NOTICE_CLEAR, NOTICE_PREVIOUS, NOTICE_NEXT, NOTICE_REMOVE, NOTICE_LIST,
       NOTICE_ROW=52600, NOTICE_INVOKE=52620 };
typedef struct {
    uint32_t id, revision;
    char app[385], summary[769], body[3073], time[64], actions[NOTICE_ACTION_COUNT][257];
    int action_count;
} DesktopNotice;
static struct {
    DesktopNotice rows[NOTICE_PAGE_SIZE];
    int fd, count, page, total;
    uint32_t selected;
    uint64_t retry_at;
    bool session, ready, dnd;
} notices = {.fd=-1};

static void notices_disconnect(void){
    if(notices.fd>=0)close(notices.fd);
    notices.fd=-1;notices.ready=false;notices.count=0;notices.selected=0;
}

static void notices_tick(App *a){
    if(a->screen!=HOME||desktop_state.view!=4||!notices.session){
        if(notices.fd>=0)notices_disconnect();
        return;
    }
    if(notices.fd<0){
        if(a->now<notices.retry_at)return;
        notices.retry_at=a->now+1000;
        const char *path=getenv("MAINLINE_SHELL_NOTIFICATIONS_SOCKET");
        struct sockaddr_un addr={.sun_family=AF_UNIX};
        if(!path||!path[0]||strlen(path)>=sizeof(addr.sun_path))return;
        copy(addr.sun_path,sizeof(addr.sun_path),path);
        int fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0);
        if(fd<0)return;
        if(connect(fd,(struct sockaddr *)&addr,sizeof(addr))<0){close(fd);return;}
        notices.fd=fd;
    }
    char packet[65536];
    ssize_t n=recv(notices.fd,packet,sizeof(packet)-1,MSG_DONTWAIT|MSG_TRUNC);
    if(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR))return;
    if(n<=0||(size_t)n>=sizeof(packet)){notices_disconnect();a->dirty=true;return;}
    packet[n]=0;
    JsonToken tokens[320]; Json j;
    if(json_parse(&j,packet,tokens,320)<1)return;
    int rows=json_get(&j,0,"rows");
    if(rows<0||j.tokens[rows].type!=J_ARRAY)return;
    notices.dnd=json_bool(&j,json_get(&j,0,"dnd"),false);
    notices.total=(int)json_uint(&j,json_get(&j,0,"total"),0);
    notices.page=(int)json_uint(&j,json_get(&j,0,"page"),0);
    notices.count=0;notices.ready=true;
    bool selection_present=false;
    for(int i=rows+1;i<j.count&&j.tokens[i].start<j.tokens[rows].end&&notices.count<NOTICE_PAGE_SIZE;i=json_next(&j,i)){
        DesktopNotice *row=&notices.rows[notices.count++];
        memset(row,0,sizeof(*row));
        row->id=(uint32_t)json_uint(&j,json_get(&j,i,"id"),0);
        row->revision=(uint32_t)json_uint(&j,json_get(&j,i,"revision"),0);
        jstring(&j,i,"app",row->app,sizeof(row->app));
        jstring(&j,i,"body",row->body,sizeof(row->body));
        jstring(&j,i,"summary",row->summary,sizeof(row->summary));
        jstring(&j,i,"time",row->time,sizeof(row->time));
        int actions=json_get(&j,i,"actions");
        if(actions>=0&&j.tokens[actions].type==J_ARRAY){
            for(int k=actions+1;k<j.count&&j.tokens[k].start<j.tokens[actions].end&&row->action_count<NOTICE_ACTION_COUNT;k=json_next(&j,k)){
                if(j.tokens[k].type==J_ARRAY&&k+2<j.count&&j.tokens[k+2].type==J_STRING)
                    json_string(&j,k+2,row->actions[row->action_count++],sizeof(row->actions[0]));
            }
        }
        if(row->id==notices.selected)selection_present=true;
    }
    if(!selection_present)notices.selected=0;
    cancel_pointer(a);a->button_count=0;a->dirty=true;
}

static DesktopNotice *notice_detail(void){
    for(int i=0;i<notices.count;i++)if(notices.rows[i].id==notices.selected)return &notices.rows[i];
    return NULL;
}

static void notices_render(App *a){
    DesktopNotice *row=notice_detail();
    if(row){
        desktop_title(a,"Notification",row->time);
        raw_text(true);
        ellipsis(a,32,280,656,1,ORANGE,row->app);
        wrapped(a,32,360,656,2,TEXT,row->summary,3);
        wrapped(a,32,560,656,1,TEXT,row->body,12);
        for(int i=0;i<row->action_count;i++)
            button(a,(Rect){28+(i%2)*344,1030+(i/2)*78,320,70},row->actions[i],NOTICE_INVOKE+i,true,false,0);
        raw_text(false);
        button(a,(Rect){28,1310,320,84},"History",NOTICE_LIST,true,false,0);
        button(a,(Rect){372,1310,320,84},"Remove",NOTICE_REMOVE,true,false,0);
        return;
    }
    desktop_title(a,"Notifications",notices.ready?NULL:"Notification history requires the dedicated session service");
    if(!notices.ready)return;
    button(a,(Rect){28,230,392,84},notices.dnd?"Do not disturb: on":"Do not disturb: off",NOTICE_DND,true,notices.dnd,0);
    button(a,(Rect){444,230,248,84},"Clear history",NOTICE_CLEAR,notices.total>0,false,0);
    for(int i=0;i<notices.count;i++){
        row=&notices.rows[i];int y=348+i*216;
        Rect box={28,y,664,198};desktop_tile_surface(a,box,24,NOTICE_ROW+i);
        glass_close_inlay(a,box,(Rect){0});
        raw_text(true);
        ellipsis(a,52,y+16,388,0,ORANGE,row->app);
        ellipsis(a,460,y+16,208,0,MUTED,row->time);
        ellipsis(a,52,y+56,616,1,TEXT,row->summary);
        wrapped(a,52,y+112,616,0,MUTED,row->body,2);
        raw_text(false);register_button(a,box,NOTICE_ROW+i,true,0);
    }
    if(!notices.total)text(a,40,380,1,MUTED,"No notifications");
    button(a,(Rect){28,1270,320,84},"Previous",NOTICE_PREVIOUS,notices.page>0,false,0);
    button(a,(Rect){372,1270,320,84},"Next",NOTICE_NEXT,(notices.page+1)*NOTICE_PAGE_SIZE<notices.total,false,0);
}

static bool notices_action(App *a,int id){
    if(id==D_NOTIFICATIONS){desktop_show(a,4);return true;}
    if(a->screen!=HOME||desktop_state.view!=4)return false;
    if(id==NOTICE_LIST||(id==A_BACK&&notices.selected)){notices.selected=0;a->dirty=true;return true;}
    if(id>=NOTICE_ROW&&id<NOTICE_ROW+notices.count){notices.selected=notices.rows[id-NOTICE_ROW].id;a->dirty=true;return true;}
    if(!notices.ready)return false;
    char command[96];
    if(id==NOTICE_DND)snprintf(command,sizeof(command),"dnd %d",!notices.dnd);
    else if(id==NOTICE_CLEAR)copy(command,sizeof(command),"clear");
    else if(id==NOTICE_PREVIOUS||id==NOTICE_NEXT)
        snprintf(command,sizeof(command),"page %d",notices.page+(id==NOTICE_NEXT?1:-1));
    else if(id==NOTICE_REMOVE)snprintf(command,sizeof(command),"remove %u",notices.selected);
    else if(id>=NOTICE_INVOKE&&id<NOTICE_INVOKE+NOTICE_ACTION_COUNT){
        DesktopNotice *row=notice_detail();if(!row)return true;
        snprintf(command,sizeof(command),"action %u %d %u",row->id,id-NOTICE_INVOKE,row->revision);
    }else return false;
    if(send(notices.fd,command,strlen(command),MSG_NOSIGNAL|MSG_DONTWAIT)<0)
        toast(a,"Notification service is unavailable");
    return true;
}
#endif
