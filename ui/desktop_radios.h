/* SPDX-License-Identifier: MIT — user-session backends for the existing radio pages. */
#ifndef MAINLINE_DESKTOP_RADIOS_H
#define MAINLINE_DESKTOP_RADIOS_H
static struct {
    int page;
    char wlan[128], bt_adapter[128], hidden_wlan[128], selected[65], active[65], pair_token[33];
} desktop_radios;

static int desktop_radio_page(const App *a){
    if(a->screen==BT_PAGE)return 2;
    if(a->screen==WIFI||(a->screen==FILE_PROMPT&&(a->fs_prompt_kind==J_WIFI_SSID||a->fs_prompt_kind==J_WIFI_PASS)))return 1;
    return 0;
}
static bool desktop_radio_visible(const App*a){return desktop_radio_page(a)!=0;}
static void desktop_radio_tick(App *a){
    int page=desktop_radio_page(a);
    if(page!=desktop_radios.page&&controls_send(a,page==1?"radio-page wifi":page==2?"radio-page bluetooth":"radio-page home")){
        desktop_radios.page=page;controls.read_at=a->now;
        if(page!=2){a->bt.pairing_kind=0;a->mu.device_sheet=false;}
    }
}
static void desktop_radio_accept(App *a,const Json *j){
    int obj=json_get(j,0,"radio_page");
    if(!control_object(j,obj)||a->pointer_down)return;
    char page[16],error[256];jstring(j,obj,"page",page,sizeof(page));jstring(j,obj,"error",error,sizeof(error));
    int rows=json_get(j,obj,"rows");
    if(!strcmp(page,"wifi")&&desktop_radio_page(a)==1){
        jstring(j,obj,"adapter",desktop_radios.wlan,sizeof(desktop_radios.wlan));
        jstring(j,obj,"address",a->wifi_address,sizeof(a->wifi_address));
        copy(a->wifi_error,sizeof(a->wifi_error),error);
        wifi_read_network_list(a,j,rows);
        desktop_radios.active[0]=0;
        for(unsigned n=0;n<a->wifi_count;n++)
            if(a->wifi_nets[n].connected)copy(desktop_radios.active,sizeof(desktop_radios.active),a->wifi_nets[n].target);
    }else if(!strcmp(page,"bluetooth")&&a->screen==BT_PAGE){
        /* An open action sheet follows the selected address across refreshes. */
        char selected[18]="";
        if(a->mu.device_sheet&&a->mu.device_index>=0&&(unsigned)a->mu.device_index<a->bt.count)
            copy(selected,sizeof(selected),a->bt.devices[a->mu.device_index].address);
        char adapter[128];jstring(j,obj,"adapter",adapter,sizeof(adapter));
        if(strcmp(adapter,desktop_radios.bt_adapter))selected[0]=0;
        copy(desktop_radios.bt_adapter,sizeof(desktop_radios.bt_adapter),adapter);
        a->mu.device_sheet=false;a->bt.count=0;a->bt.scanning=json_bool(j,json_get(j,obj,"scanning"),false);
        if(rows>=0)for(int i=rows+1;i<json_next(j,rows)&&a->bt.count<BT_DEVICES_MAX;i=json_next(j,i)){
            BtDevice *d=&a->bt.devices[a->bt.count];memset(d,0,sizeof(*d));
            jstring(j,i,"address",d->address,sizeof(d->address));jstring(j,i,"name",d->name,sizeof(d->name));
            jstring(j,i,"kind",d->kind,sizeof(d->kind));d->paired=json_bool(j,json_get(j,i,"paired"),false);
            d->connected=json_bool(j,json_get(j,i,"connected"),false);unsigned battery=json_uint(j,json_get(j,i,"battery"),101);
            d->battery=battery<=100?(int)battery:-1;
            if(!d->address[0])continue;
            if(selected[0]&&!strcmp(selected,d->address)){a->mu.device_sheet=true;a->mu.device_index=(int)a->bt.count;}
            a->bt.count++;
        }
        int prompt=json_get(j,obj,"prompt");
        a->bt.pairing_kind=(int)json_uint(j,json_get(j,prompt,"kind"),0);
        jstring(j,prompt,"name",a->bt.pairing_name,sizeof(a->bt.pairing_name));
        jstring(j,prompt,"code",a->bt.pairing_passkey,sizeof(a->bt.pairing_passkey));
        jstring(j,prompt,"token",desktop_radios.pair_token,sizeof(desktop_radios.pair_token));
        if(!a->bt.available)copy(a->bt.reason,sizeof(a->bt.reason),"No Bluetooth adapter");
        else if(error[0])toast(a,error);
    }
}
static void radio_hex(char *output,const char *input,size_t size){
    static const char digits[]="0123456789abcdef";
    size_t i=0;
    for(;input[i]&&i*2+2<size;i++){
        unsigned ch=(unsigned char)input[i];
        output[i*2]=digits[ch>>4];output[i*2+1]=digits[ch&15];
    }
    output[i*2]=0;
}
static bool desktop_wifi_request(App *a,int kind){
    if(kind==J_WIFI_SCAN)return controls_send(a,a->wifi_on?"wlan scan":"wifi on");
    char command[512];
    if(kind==J_WIFI_CONNECT){
        char secret[sizeof(a->wifi_edit_password)*2+1],ssid[sizeof(a->wifi_edit_ssid)*2+1];
        radio_hex(secret,a->wifi_edit_password,sizeof(secret));
        if(a->wifi_edit_fixed)
            snprintf(command,sizeof(command),"wlan join %s %s",desktop_radios.selected,secret[0]?secret:"-");
        else{
            radio_hex(ssid,a->wifi_edit_ssid,sizeof(ssid));
            snprintf(command,sizeof(command),"wlan hidden %s %s %s",desktop_radios.hidden_wlan,ssid,secret[0]?secret:"-");
        }
        explicit_bzero(secret,sizeof(secret));explicit_bzero(a->wifi_edit_password,sizeof(a->wifi_edit_password));
    }else if(kind==J_WIFI_DISCONNECT||kind==J_WIFI_FORGET)
        snprintf(command,sizeof(command),"wlan %s %s",kind==J_WIFI_DISCONNECT?"disconnect":"forget",desktop_radios.active);
    else return false;
    bool ok=controls_send(a,command);explicit_bzero(command,sizeof(command));return ok;
}
static void desktop_bt_command(App*a,const char*verb,const char*value){
    char request[256];snprintf(request,sizeof(request),"bluez %s %s %s",verb,desktop_radios.bt_adapter,value?value:"");
    (void)controls_send(a,request);
}
static bool desktop_radio_action(App *a,int id){
    if(id==A_WIFI||id==D_NETWORK||id==A_QS_WIFI||id==A_BLUETOOTH||id==D_BLUETOOTH||id==A_QS_BT){
        bool wifi=id==A_WIFI||id==D_NETWORK||id==A_QS_WIFI;
        a->qs.visible=false;a->page_scroll=0;a->wifi_page=0;a->wifi_count=0;a->wifi_error[0]=0;a->mu.device_sheet=false;
        screen(a,wifi?WIFI:BT_PAGE);desktop_radio_tick(a);return true;
    }
    if(desktop_radio_page(a)==1){
        if(a->screen==WIFI&&id==A_BACK){screen(a,came_from(a,TOOLS));return true;}
        if(id>=A_WIFI_NET&&id<A_WIFI_NET+(int)a->wifi_count)
            copy(desktop_radios.selected,sizeof(desktop_radios.selected),a->wifi_nets[id-A_WIFI_NET].target);
        if(id==A_WIFI_HIDDEN)copy(desktop_radios.hidden_wlan,sizeof(desktop_radios.hidden_wlan),desktop_radios.wlan);
        return wifi_action(a,id);
    }
    if(a->screen!=BT_PAGE)return false;
    if(id==A_BACK){if(a->mu.device_sheet)a->mu.device_sheet=false;else screen(a,came_from(a,TOOLS));a->dirty=true;return true;}
    if(id==A_BT_TOGGLE){char msg[192];snprintf(msg,sizeof(msg),"bluetooth %s %s",a->bt.powered?"off":"on",desktop_radios.bt_adapter);controls_send(a,msg);return true;}
    if(id==A_BT_SCAN){desktop_bt_command(a,a->bt.scanning?"stop":"scan",NULL);return true;}
    if(id>=A_BT_DEVICE&&id<A_BT_DEVICE+(int)a->bt.count){
        a->mu.device_index=id-A_BT_DEVICE;a->mu.device_sheet=true;a->dirty=true;return true;
    }
    if(id>=A_BT_DISCONNECT&&id<A_BT_DISCONNECT+(int)a->bt.count){
        desktop_bt_command(a,"disconnect",a->bt.devices[id-A_BT_DISCONNECT].address);a->mu.device_sheet=false;return true;
    }
    if(id==A_BT_CONNECT||id==A_BT_FORGET){
        if(a->mu.device_sheet&&a->mu.device_index>=0&&(unsigned)a->mu.device_index<a->bt.count){
            const BtDevice*d=&a->bt.devices[a->mu.device_index];
            desktop_bt_command(a,id==A_BT_FORGET?"remove":d->paired?"connect":"pair",d->address);
        }
        a->mu.device_sheet=false;return true;
    }
    if(id==A_BT_SHEET_CLOSE){a->mu.device_sheet=false;a->dirty=true;return true;}
    if(id==A_BT_PAIR_YES||id==A_BT_PAIR_NO){
        char answer[48];snprintf(answer,sizeof(answer),"%s %s",desktop_radios.pair_token,id==A_BT_PAIR_YES?"yes":"no");
        desktop_bt_command(a,"answer",answer);a->bt.pairing_kind=0;return true;
    }
    return false;
}
#endif
