/* SPDX-License-Identifier: MIT */
/* User-session system information. Read host data on entry or refresh. */
#ifndef MAINLINE_DESKTOP_SYSTEM_H
#define MAINLINE_DESKTOP_SYSTEM_H

static void desktop_system_row(App *a,const char *label,const char *value){
    if(!value||!*value||a->sys_row_count>=SYS_ROWS)return;
    SysRow *row=&a->sys_rows[a->sys_row_count++];
    copy(row->label,sizeof(row->label),label);
    copy(row->value,sizeof(row->value),value);
    const char *end;
    if(!g_utf8_validate(row->value,-1,&end))row->value[end-row->value]=0;
}

static void desktop_system_read(App *a){
    a->sys_row_count=0;
    char *distro=g_get_os_info(G_OS_INFO_KEY_PRETTY_NAME);
    desktop_system_row(a,"Operating system",distro?distro:desktop_state.os_name);
    g_free(distro);
    struct utsname kernel;
    if(uname(&kernel)==0){
        desktop_system_row(a,"Kernel",kernel.release);
        desktop_system_row(a,"Architecture",kernel.machine);
    }
    FILE *cpu=fopen("/proc/cpuinfo","re");
    char line[512];
    if(cpu){
        while(fgets(line,sizeof(line),cpu)){
            char *value=strchr(line,':');
            if(!value)continue;
            *value++=0;
            const char *field=g_strstrip(line);
            if(!strcmp(field,"model name")||!strcmp(field,"cpu model")){
                desktop_system_row(a,"Processor",g_strstrip(value));
                break;
            }
        }
        fclose(cpu);
    }
    long online=sysconf(_SC_NPROCESSORS_ONLN);
    if(online>0){
        snprintf(line,sizeof(line),"%ld",online);
        desktop_system_row(a,"Logical CPUs online",line);
    }
    FILE *memory=fopen("/proc/meminfo","re");
    if(memory){
        while(fgets(line,sizeof(line),memory)){
            unsigned long long kb;
            const char *label;
            if(sscanf(line,"MemTotal: %llu",&kb)==1)label="Memory";
            else if(sscanf(line,"MemAvailable: %llu",&kb)==1)label="Available memory";
            else continue;
            char size[48];human_bytes(kb*1024u,size,sizeof(size));
            desktop_system_row(a,label,size);
        }
        fclose(memory);
    }
    if(shell_wl.surface&&shell_wl.width>0&&shell_wl.height>0){
        snprintf(line,sizeof(line),"%d × %d  ·  %d×",shell_wl.width,shell_wl.height,shell_wl.scale);
        desktop_system_row(a,"Wayland surface",line);
    }
}

static void desktop_system_render(App *a){
    heading(a,"System information",NULL,true);
    int top=248,height=126;
    rounded(a,(Rect){28,top,664,(int)a->sys_row_count*height},26,PANEL);
    for(unsigned n=0;n<a->sys_row_count;n++){
        const SysRow *row=&a->sys_rows[n];
        int y=top+(int)n*height;
        if(n)line(a,52,y,668,y,1,LINE);
        text(a,52,y+14,0,MUTED,row->label);
        raw_text(true);ellipsis(a,52,y+58,616,1,TEXT,row->value);raw_text(false);
    }
    int buttons_y=top+(int)a->sys_row_count*height+30;
    button(a,(Rect){28,buttons_y,320,92},"Refresh",A_REFRESH,true,false,0);
    button(a,(Rect){372,buttons_y,320,92},"Storage",A_STORAGE,ui_free(a),false,0);
}

static bool desktop_system_action(App *a,int id){
    if(id==A_SYSTEM||(a->screen==SYSTEM&&id==A_REFRESH)){
        desktop_system_read(a);
        if(a->screen!=SYSTEM)screen(a,SYSTEM);
        a->dirty=true;
        return true;
    }
    if(a->screen!=SYSTEM)return false;
    if(id==A_STORAGE)return desktop_action(a,A_FILES);
    if(id==A_BACK){screen(a,came_from(a,POWER));return true;}
    return false;
}
#endif
