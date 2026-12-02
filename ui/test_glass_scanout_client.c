/* Authenticated ASP1 channel and GG11 ancillary cleanup. Owned files and Unix
 * sockets only: no device, DRM or /run operations. */
#define _GNU_SOURCE
#include <dirent.h>
#include <sys/mman.h>
#include "glass_scanout_client.h"
static unsigned int checks,auth_cases,wire_cases;
#define CHECK(c) do{checks++;if(!(c)){fprintf(stderr,"SCANOUT-CLIENT-FAIL line%d: %s errno%d\n",__LINE__,#c,errno);exit(2);}}while(0)
static char root[96],record[128],socket_path[128],boot_path[128],procroot[128],stat_path[160];
static const char*boot="ff649e26-37fe-4062-a73a-5a849f715898";
static char start_value[32],actual_stat[4096];
static int listener;
static unsigned int openfds(void){
    DIR*d=opendir("/proc/self/fd");CHECK(d!=NULL);unsigned int n=0;struct dirent*e;
    while((e=readdir(d)))if(e->d_name[0]!='.')n++;
    closedir(d);return n;
}
static void write_text(const char*path,const char*text,mode_t mode){
    int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);CHECK(fd>=0);
    size_t n=strlen(text);CHECK(write(fd,text,n)==(ssize_t)n);CHECK(!fchmod(fd,mode));CHECK(!close(fd));
}
static void write_record(const char*value,pid_t pid,const char*start,mode_t mode){
    char text[1024];CHECK(snprintf(text,sizeof(text),"{\"schema\":\"a22x.display.service.v1\",\"boot_id\":\"%s\",\"pid\":%ld,\"process_start\":\"%s\"}",value,(long)pid,start)<(int)sizeof(text));
    write_text(record,text,mode);
}
static void drain(void){
    for(;;){int fd=accept4(listener,NULL,NULL,SOCK_CLOEXEC|SOCK_NONBLOCK);if(fd<0){CHECK(errno==EAGAIN||errno==EWOULDBLOCK);break;}CHECK(!close(fd));}
}
static void attempt(bool wanted,uid_t uid,const char*rp,const char*sp,const char*bp){
    unsigned int before=openfds();AspClient c;asp_init(&c,NULL);bool ok=asp_connect_paths(&c,rp,sp,procroot,bp,uid);CHECK(ok==wanted);
    if(ok){
        CHECK(c.fd>=0&&c.phase==ASP_IDLE);CHECK(fcntl(c.fd,F_GETFD)&FD_CLOEXEC);CHECK(fcntl(c.fd,F_GETFL)&O_NONBLOCK);
        uint8_t expected[16];CHECK(asp_uuid(boot,expected));CHECK(!memcmp(c.boot_uuid,expected,16));
        struct ucred peer;socklen_t len=sizeof(peer);CHECK(!getsockopt(c.fd,SOL_SOCKET,SO_PEERCRED,&peer,&len));CHECK(peer.pid==getpid()&&peer.uid==getuid());
        int original=c.fd;CHECK(!asp_connect_paths(&c,rp,sp,procroot,bp,uid));CHECK(c.fd==original);
        asp_close(&c);
    }else CHECK(c.fd==-1&&c.phase==ASP_IDLE);
    drain();CHECK(openfds()==before);auth_cases++;
}
static void init(void){
    strcpy(root,"/tmp/a22x-scanout-client-XXXXXX");CHECK(mkdtemp(root)!=NULL);
    CHECK(snprintf(record,sizeof(record),"%s/service.json",root)<(int)sizeof(record));CHECK(snprintf(socket_path,sizeof(socket_path),"%s/display.sock",root)<(int)sizeof(socket_path));
    CHECK(snprintf(boot_path,sizeof(boot_path),"%s/boot",root)<(int)sizeof(boot_path));CHECK(snprintf(procroot,sizeof(procroot),"%s/proc",root)<(int)sizeof(procroot));CHECK(!mkdir(procroot,0700));
    char pid_dir[160];CHECK(snprintf(pid_dir,sizeof(pid_dir),"%s/%ld",procroot,(long)getpid())<(int)sizeof(pid_dir));CHECK(!mkdir(pid_dir,0700));
    CHECK(snprintf(stat_path,sizeof(stat_path),"%s/stat",pid_dir)<(int)sizeof(stat_path));char actual[80];CHECK(snprintf(actual,sizeof(actual),"/proc/%ld/stat",(long)getpid())<(int)sizeof(actual));
    CHECK(asp_read_text(actual,actual_stat,sizeof(actual_stat),getuid(),false));char*at=strrchr(actual_stat,')');CHECK(at!=NULL);at++;
    for(unsigned int f=3;f<=22;f++){
        while(*at==' ')at++;
        char*end=at;while(*end&&*end!=' ')end++;CHECK(end>at);
        if(f==22){CHECK((size_t)(end-at)<sizeof(start_value));memcpy(start_value,at,(size_t)(end-at));start_value[end-at]=0;break;}at=end;
    }
    write_text(stat_path,actual_stat,0600);write_text(boot_path,boot,0600);write_record(boot,getpid(),start_value,0600);
    listener=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0);CHECK(listener>=0);struct sockaddr_un sa={.sun_family=AF_UNIX};CHECK(strlen(socket_path)<sizeof(sa.sun_path));strcpy(sa.sun_path,socket_path);
    CHECK(!bind(listener,(struct sockaddr*)&sa,sizeof(sa)));CHECK(!chmod(socket_path,0600));CHECK(!listen(listener,16));
}
static void auth(void){
    uid_t uid=getuid();attempt(true,uid,record,socket_path,boot_path);
    write_record("00000000-0000-0000-0000-000000000000",getpid(),start_value,0600);attempt(false,uid,record,socket_path,boot_path);write_record(boot,getpid(),start_value,0600);
    write_record(boot,1,start_value,0600);attempt(false,uid,record,socket_path,boot_path);
    write_record(boot,getpid(),"0",0600);attempt(false,uid,record,socket_path,boot_path);write_record(boot,getpid(),start_value,0600);
    write_record(boot,getpid(),start_value,0660);attempt(false,uid,record,socket_path,boot_path);write_record(boot,getpid(),start_value,0600);
    CHECK(!chmod(socket_path,0660));attempt(false,uid,record,socket_path,boot_path);CHECK(!chmod(socket_path,0600));
    attempt(false,uid+1,record,socket_path,boot_path);
    char link[160];CHECK(snprintf(link,sizeof(link),"%s/link",root)<(int)sizeof(link));CHECK(!symlink(record,link));attempt(false,uid,link,socket_path,boot_path);CHECK(!unlink(link));
    CHECK(!symlink(socket_path,link));attempt(false,uid,record,link,boot_path);CHECK(!unlink(link));
    CHECK(!symlink(boot_path,link));attempt(false,uid,record,socket_path,link);CHECK(!unlink(link));
    write_text(boot_path,"INVALID-UUID",0600);attempt(false,uid,record,socket_path,boot_path);write_text(boot_path,boot,0600);
    /* Valid owned record and stat for a different PID must still fail against
     * the real SO_PEERCRED of this listening process. */
    pid_t fake=getpid()+100000;char dir[160],path[180];CHECK(snprintf(dir,sizeof(dir),"%s/%ld",procroot,(long)fake)<(int)sizeof(dir));CHECK(!mkdir(dir,0700));
    CHECK(snprintf(path,sizeof(path),"%s/stat",dir)<(int)sizeof(path));write_text(path,actual_stat,0600);write_record(boot,fake,start_value,0600);
    CHECK(asp_process_start(procroot,fake,start_value));attempt(false,uid,record,socket_path,boot_path);CHECK(!unlink(path));CHECK(!rmdir(dir));write_record(boot,getpid(),start_value,0600);
    write_text(stat_path,"bad proc stat",0600);attempt(false,uid,record,socket_path,boot_path);write_text(stat_path,actual_stat,0600);
    write_text(record,"{broken",0600);attempt(false,uid,record,socket_path,boot_path);write_record(boot,getpid(),start_value,0600);
    char oversized[4200];memset(oversized,' ',sizeof(oversized)-1);oversized[sizeof(oversized)-1]=0;write_text(record,oversized,0600);attempt(false,uid,record,socket_path,boot_path);write_record(boot,getpid(),start_value,0600);
    write_record(boot,getpid(),start_value,0644);attempt(true,uid,record,socket_path,boot_path);
    AspClient c;asp_init(&c,NULL);c.phase=ASP_ACTIVE;CHECK(!asp_connect_paths(&c,record,socket_path,procroot,boot_path,uid));CHECK(c.fd==-1);
}
static void send_rights(int fd,const void*data,size_t n,int right,unsigned int count){
    int all[40];CHECK(count<=40);for(unsigned int i=0;i<count;i++)all[i]=right;
    union{struct cmsghdr align;unsigned char bytes[CMSG_SPACE(sizeof(all))];}control;memset(&control,0,sizeof(control));
    struct iovec iov={(void*)data,n};struct msghdr message={.msg_iov=&iov,.msg_iovlen=1};
    if(count){message.msg_control=control.bytes;message.msg_controllen=CMSG_SPACE(count*sizeof(int));struct cmsghdr*c=CMSG_FIRSTHDR(&message);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(count*sizeof(int));memcpy(CMSG_DATA(c),all,count*sizeof(int));}
    CHECK(sendmsg(fd,&message,MSG_NOSIGNAL)==(ssize_t)n);
}
static void wire(void){
    int fd=memfd_create("unexpected-right",MFD_CLOEXEC);CHECK(fd>=0);
    for(unsigned int kind=0;kind<8;kind++){
        int pair[2];CHECK(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));unsigned int before=openfds();
        union{Gg11Reply reply;unsigned char raw[sizeof(Gg11Reply)+1];}msg;memset(&msg,0,sizeof(msg));msg.reply.magic=GG11_MAGIC;msg.reply.op=GG11_DRAW;msg.reply.metrics.magic=GG_MAGIC;
        size_t bytes=sizeof(msg.reply);unsigned int count=0;
        if(kind==1)count=1;
        if(kind==2){bytes--;count=1;}
        if(kind==3){bytes++;count=1;}
        if(kind==4)count=40;
        if(kind==5)msg.reply.magic=0;
        if(kind==6)msg.reply.metrics.magic=0;
        if(kind==7)msg.reply.metrics.shared_fd_count=5;
        send_rights(pair[0],&msg,bytes,fd,count);Gg11Reply got;CHECK(gg11_receive(pair[1],&got,100)==(kind==0));CHECK(openfds()==before);CHECK(fcntl(fd,F_GETFD)>=0);CHECK(!close(pair[0]));CHECK(!close(pair[1]));wire_cases++;
    }
    int pair[2];CHECK(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));Gg11Reply r;CHECK(!gg11_receive(pair[1],&r,0));CHECK(!close(pair[0]));CHECK(!gg11_receive(pair[1],&r,100));CHECK(!close(pair[1]));CHECK(!close(fd));
}
static void cleanup(void){
    CHECK(!close(listener));CHECK(!unlink(socket_path));CHECK(!unlink(record));CHECK(!unlink(boot_path));CHECK(!unlink(stat_path));
    char*p=strrchr(stat_path,'/');CHECK(p!=NULL);*p=0;CHECK(!rmdir(stat_path));CHECK(!rmdir(procroot));CHECK(!rmdir(root));
}
int main(void){init();auth();wire();cleanup();printf("{\"pass\":true,\"checks\":%u,\"authentication_cases\":%u,\"wire_cases\":%u,\"real_so_peercred\":true,\"descriptor_counts_stable\":true,\"device_io\":false}\n",checks,auth_cases,wire_cases);return 0;}
