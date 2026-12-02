/* SPDX-License-Identifier: MIT
 * Authenticated ASP1 connection and GG11 packet transport. No device writes.
 * Production callers use the fixed /run and /proc paths, uid 0. Tests supply
 * owned fixture paths and their own uid, without changing production policy.
 */
#ifndef A22X_GLASS_SCANOUT_CLIENT_H
#define A22X_GLASS_SCANOUT_CLIENT_H
#include <limits.h>
#include <inttypes.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/un.h>
#include "json_min.h"
#include "glass_scanout_ui.h"
static inline bool asp_read_text(const char*path,char*out,size_t size,uid_t uid,bool owned){
    int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return false;
    struct stat st;bool ok=fstat(fd,&st)==0&&S_ISREG(st.st_mode)&&(!owned||(st.st_uid==uid&&!(st.st_mode&022)));
    ssize_t n=-1;if(ok){do{n=read(fd,out,size-1);}while(n<0&&errno==EINTR);}
    char extra;ssize_t tail=n>=0?read(fd,&extra,1):-1;close(fd);
    if(!ok||n<=0||(size_t)n>=size-1||tail!=0)return false;
    out[n]=0;return true;
}
static inline bool asp_uuid(const char*s,uint8_t out[16]){
    static const int dash[]={8,13,18,23};if(strlen(s)!=36)return false;
    for(unsigned int k=0;k<4;k++)if(s[dash[k]]!='-')return false;
    unsigned int n=0;int high=-1;
    for(unsigned int i=0;i<36;i++){
        if(i==8||i==13||i==18||i==23)continue;
        int v=s[i]>='0'&&s[i]<='9'?s[i]-'0':s[i]>='a'&&s[i]<='f'?s[i]-'a'+10:-1;if(v<0)return false;
        if(high<0)high=v;else{out[n++]=(uint8_t)(high*16+v);high=-1;}
    }
    return n==16;
}
static inline bool asp_process_start(const char*procroot,pid_t pid,const char*expected){
    char path[512],text[4096];if(snprintf(path,sizeof(path),"%s/%ld/stat",procroot,(long)pid)>=(int)sizeof(path))return false;
    if(!asp_read_text(path,text,sizeof(text),0,false))return false;
    char*at=strrchr(text,')');if(!at)return false;at++;
    for(unsigned int field=3;field<=22;field++){
        while(*at==' '||*at=='\t')at++;
        char*end=at;while(*end&&*end!=' '&&*end!='\n'&&*end!='\t')end++;
        if(end==at)return false;
        if(field==22)return strlen(expected)==(size_t)(end-at)&&!memcmp(at,expected,(size_t)(end-at));
        at=end;
    }
    return false;
}
static inline bool asp_record(const char*path,const char*boot,uid_t uid,pid_t*pid,char start[32]){
    char text[4096],schema[64],record_boot[64];JsonToken ts[64];Json j;
    if(!asp_read_text(path,text,sizeof(text),uid,true)||json_parse(&j,text,ts,64)<=0||ts[0].type!=J_OBJECT)return false;
    if(json_string(&j,json_get(&j,0,"schema"),schema,sizeof(schema))<0||strcmp(schema,"a22x.display.service.v1")||
       json_string(&j,json_get(&j,0,"boot_id"),record_boot,sizeof(record_boot))<0||strcmp(record_boot,boot)||
       json_string(&j,json_get(&j,0,"process_start"),start,32)<0)return false;
    if(!start[0])return false;
    for(const char*p=start;*p;p++)if(*p<'0'||*p>'9')return false;
    uint64_t id=json_uint(&j,json_get(&j,0,"pid"),0);if(id<=1||id>INT_MAX)return false;
    *pid=(pid_t)id;return true;
}
static inline bool asp_connect_paths(AspClient*c,const char*record,const char*socket_path,const char*procroot,const char*boot_path,uid_t uid){
    if(c->phase!=ASP_IDLE||c->fd>=0)return false;
    char boot[64],start[32],again[32];uint8_t uuid[16];pid_t pid,verify;struct stat st;
    if(!asp_read_text(boot_path,boot,sizeof(boot),uid,false))return false;
    boot[strcspn(boot,"\r\n")]=0;
    if(!asp_uuid(boot,uuid)||!asp_record(record,boot,uid,&pid,start)||!asp_process_start(procroot,pid,start)||
       lstat(socket_path,&st)||!S_ISSOCK(st.st_mode)||st.st_uid!=uid||(st.st_mode&0777)!=0600)return false;
    struct sockaddr_un address={.sun_family=AF_UNIX};size_t length=strlen(socket_path);
    if(length>=sizeof(address.sun_path))return false;
    memcpy(address.sun_path,socket_path,length+1);
    int fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0);if(fd<0)return false;
    if(connect(fd,(struct sockaddr*)&address,(socklen_t)(offsetof(struct sockaddr_un,sun_path)+length+1))){close(fd);return false;}
    struct ucred peer;socklen_t peer_size=sizeof(peer);
    bool ok=getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peer,&peer_size)==0&&peer_size==sizeof(peer)&&peer.uid==uid&&peer.pid==pid&&
        asp_record(record,boot,uid,&verify,again)&&verify==pid&&!strcmp(start,again)&&asp_process_start(procroot,pid,start);
    if(!ok){close(fd);return false;}
    memcpy(c->boot_uuid,uuid,16);c->fd=fd;c->provider_pid=pid;memcpy(c->provider_start,start,strlen(start)+1);return true;
}
/* A process death must not erase the fact that another epoch may still own
 * scanout. This boot-scoped marker is created before READY and removed only by
 * the runtime after a matched RESTORED event (or a genuinely different boot). */
typedef struct {bool held;dev_t dev;ino_t ino;uid_t uid;uint64_t epoch;pid_t provider_pid;char provider_start[32],path[512];uint8_t boot[16];}AspOwner;
static inline void asp_boot_hex(const uint8_t boot[16],char out[33]){
    static const char hex[]="0123456789abcdef";for(unsigned int i=0;i<16;i++){out[i*2]=hex[boot[i]>>4];out[i*2+1]=hex[boot[i]&15];}out[32]=0;
}
/* 0 absent, 1 this boot, 2 a previous boot, -1 malformed/untrusted/unreadable. */
static inline int asp_owner_load(AspOwner*o,const char*path,const uint8_t boot[16],uid_t uid){
    memset(o,0,sizeof(*o));if(strlen(path)>=sizeof(o->path))return -1;
    int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return errno==ENOENT?0:-1;
    struct stat st;char text[256]={0};bool ok=fstat(fd,&st)==0&&S_ISREG(st.st_mode)&&st.st_nlink==1&&st.st_uid==uid&&(st.st_mode&0777)==0600&&st.st_size>0&&st.st_size<(off_t)sizeof(text);
    ssize_t n=-1;if(ok){do{n=read(fd,text,sizeof(text)-1);}while(n<0&&errno==EINTR);ok=n==st.st_size;}close(fd);
    if(!ok)return -1;
    char hex[33]={0},canonical[256],current[33],start[32]={0};uint64_t epoch=0;long pid=0,provider=0;
    if(sscanf(text,"ASP1 boot=%32[0-9a-f] epoch=%"SCNu64" pid=%ld provider=%ld start=%31[0-9]",hex,&epoch,&pid,&provider,start)!=5||strlen(hex)!=32||!epoch||pid<=1||pid>INT_MAX||provider<=1||provider>INT_MAX||!start[0])return -1;
    snprintf(canonical,sizeof(canonical),"ASP1 boot=%s epoch=%"PRIu64" pid=%ld provider=%ld start=%s\n",hex,epoch,pid,provider,start);if(strcmp(text,canonical))return -1;
    o->held=true;o->dev=st.st_dev;o->ino=st.st_ino;o->uid=uid;o->epoch=epoch;o->provider_pid=(pid_t)provider;memcpy(o->provider_start,start,strlen(start)+1);memcpy(o->boot,boot,16);memcpy(o->path,path,strlen(path)+1);
    asp_boot_hex(boot,current);return strcmp(hex,current)?2:1;
}
static inline bool asp_owner_create(AspOwner*o,const char*path,const uint8_t boot[16],uint64_t epoch,uid_t uid,pid_t provider,const char*start){
    if(o->held||!epoch||strlen(path)>=sizeof(o->path)||provider<=1||!start||!start[0]||strlen(start)>=sizeof(o->provider_start))return false;
    for(const char*p=start;*p;p++)if(*p<'0'||*p>'9')return false;
    int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);if(fd<0)return false;
    struct stat st;bool ok=fstat(fd,&st)==0&&S_ISREG(st.st_mode)&&st.st_nlink==1&&st.st_uid==uid&&(st.st_mode&0777)==0600;
    if(ok){o->held=true;o->dev=st.st_dev;o->ino=st.st_ino;o->uid=uid;o->epoch=epoch;o->provider_pid=provider;memcpy(o->provider_start,start,strlen(start)+1);memcpy(o->boot,boot,16);memcpy(o->path,path,strlen(path)+1);}
    char hex[33],text[256];asp_boot_hex(boot,hex);int length=snprintf(text,sizeof(text),"ASP1 boot=%s epoch=%"PRIu64" pid=%ld provider=%ld start=%s\n",hex,epoch,(long)getpid(),(long)provider,start);
    size_t sent=0;while(ok&&sent<(size_t)length){ssize_t n=write(fd,text+sent,(size_t)length-sent);if(n<0&&errno==EINTR)continue;if(n<=0){ok=false;break;}sent+=(size_t)n;}
    if(ok)ok=fsync(fd)==0;
    if(close(fd))ok=false;
    return ok;
}
static inline bool asp_owner_clear(AspOwner*o){
    if(!o->held)return false;
    struct stat st;if(lstat(o->path,&st)){if(errno!=ENOENT)return false;o->held=false;return true;}
    if(!S_ISREG(st.st_mode)||st.st_nlink!=1||st.st_uid!=o->uid||st.st_dev!=o->dev||st.st_ino!=o->ino||(st.st_mode&0777)!=0600||unlink(o->path))return false;
    o->held=false;return true;
}
static inline bool gg11_receive(int fd,Gg11Reply*r,int timeout_ms){
    uint64_t deadline=gg_wire_ns()+(uint64_t)(timeout_ms>0?timeout_ms:0)*1000000u;
    for(;;){
        GgWireRights rights;int n=gg_wire_receive(fd,r,sizeof(*r),&rights);
        if(n<0)return false;
        if(n){bool ok=!rights.count&&r->magic==GG11_MAGIC&&r->metrics.magic==GG_MAGIC&&!r->metrics.shared_fd_count;
            gg_wire_rights_close(&rights);r->metrics.note[sizeof(r->metrics.note)-1]=0;return ok;}
        uint64_t now=gg_wire_ns();if(now>=deadline){errno=ETIMEDOUT;return false;}
        struct pollfd p={fd,POLLIN,0};int ms=(int)((deadline-now+999999u)/1000000u),rc=poll(&p,1,ms);
        if(rc<0&&errno==EINTR)continue;
        if(rc<=0)return false;
    }
}
#endif
