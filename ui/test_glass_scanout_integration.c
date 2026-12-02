/* Production UI hand/take/snapshot/presenter integration on a real host GPU.
 * The ASP1 provider is an owned socket peer; no KMS or physical display writes. */
#define main recovery_ui_program_main
#include "recovery_ui.c"
#undef main
#include <linux/udmabuf.h>
#include <stdatomic.h>
static _Atomic unsigned int checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"integration check line %d: %s errno=%d\n",__LINE__,#x,errno);abort();}}while(0)
static AspPacket peer_get(int fd){
    struct pollfd p={fd,POLLIN,0};CHECK(poll(&p,1,1000)==1);
    AspPacket m;GgWireRights rights;CHECK(gg_wire_receive(fd,&m,sizeof(m),&rights)==1);CHECK(!rights.count);return m;
}
static void peer_send(int fd,AspPacket*m){CHECK(gg_wire_send(fd,m,sizeof(*m),NULL,0));}
static void copy_rgb(uint32_t*out,const uint32_t*in,size_t stride){for(int y=0;y<NH;y++)for(int x=0;x<NW;x++)out[(size_t)y*NW+x]=in[(size_t)y*stride+x]&0xffffffu;}
static void expect_rgb(const uint32_t*a,const uint32_t*b,size_t stride){for(int y=0;y<NH;y++)for(int x=0;x<NW;x++)CHECK(a[(size_t)y*NW+x]==(b[(size_t)y*stride+x]&0xffffffu));}
typedef struct{int peer,mem[3],fd[3];size_t bytes;uint64_t cookie;AspPacket submitted[3];}Pool;
static Pool bind_pool(void){
    Pool p;memset(&p,0,sizeof(p));int pair[2];CHECK(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));p.peer=pair[1];
    gg_scanout_init();CHECK(scanout.client.phase==ASP_IDLE);scanout.client.fd=pair[0];CHECK(asp_hello(&scanout.client));CHECK(peer_get(p.peer).op==ASP_HELLO);
    p.bytes=((size_t)GG_STRIDE*4*2408+65535u)&~(size_t)65535u;
    int ud=open("/dev/udmabuf",O_RDWR|O_CLOEXEC);CHECK(ud>=0);
    for(unsigned int i=0;i<3;i++){
        p.mem[i]=memfd_create("scanout-integration-pool",MFD_ALLOW_SEALING|MFD_CLOEXEC);CHECK(p.mem[i]>=0);
        CHECK(!ftruncate(p.mem[i],(off_t)p.bytes));CHECK(!fcntl(p.mem[i],F_ADD_SEALS,F_SEAL_SHRINK));
        struct udmabuf_create u={.memfd=(uint32_t)p.mem[i],.flags=UDMABUF_FLAGS_CLOEXEC,.size=p.bytes};p.fd[i]=ioctl(ud,UDMABUF_CREATE,&u);CHECK(p.fd[i]>=0);
    }close(ud);
    AspPacket offer=asp_packet(ASP_POOL,scanout.client.boot_uuid);offer.slot=3;offer.epoch=351;offer.lease=1;offer.width=1080;offer.height=2408;
    offer.pitch=GG_STRIDE*4;offer.fourcc=ASP_XR24;offer.viewport_y=4;offer.canvas_height=2400;offer.allocation_bytes=p.bytes;offer.crtc_id=41;offer.flags=ASP_LINEAR|ASP_CLAMP|ASP_MONOTONIC;
    CHECK(gg_wire_send(p.peer,&offer,sizeof(offer),p.fd,3));CHECK(gg_scanout_pump(1000));CHECK(scanout.client.phase==ASP_HAVE_POOL);
    Gg11Bind bind={.magic=GG11_MAGIC,.op=GG11_BIND,.count=3,.flags=offer.flags,.epoch=offer.epoch,.allocation_bytes=p.bytes,
        .width=offer.width,.height=offer.height,.pitch=offer.pitch,.fourcc=offer.fourcc,.viewport_y=4,.canvas_height=2400};Gg11Reply reply;
    CHECK(gg_wire_send(gg.sock,&bind,sizeof(bind),scanout.client.pool_fd,3));CHECK(gg11_receive(gg.sock,&reply,2000));CHECK(gg_scanout_control_reply(&reply,GG11_BIND,351));scanout.bound=true;
    present_sync();CHECK(asp_ready(&scanout.client));CHECK(peer_get(p.peer).op==ASP_READY);
    AspPacket ready=asp_packet(ASP_READY,scanout.client.boot_uuid);ready.epoch=351;asp_layout_copy(&ready,&offer);peer_send(p.peer,&ready);CHECK(gg_scanout_pump(1000));CHECK(scanout.client.phase==ASP_ACTIVE);
    return p;
}
static unsigned int submit(App*a,Pool*p){
    uint64_t sync=gg.cpu.sync_calls;CHECK(gg_hand(a,GG_OUT));CHECK(gg.pending_external&&gg.pending_out==NULL);unsigned int index=gg.pending_target;
    CHECK(gg_take(2000));CHECK(gg.last_external);CHECK(gg.cpu.sync_calls==sync);CHECK(scanout.client.slots[index].state==ASP_QUEUED);
    AspPacket m=peer_get(p->peer);CHECK(m.op==ASP_SUBMIT&&m.slot==index&&m.observed_ns>0);p->submitted[index]=m;
    AspPacket accepted=asp_packet(ASP_ACCEPTED,scanout.client.boot_uuid);accepted.epoch=351;accepted.slot=index;accepted.lease=m.lease;accepted.serial=m.serial;accepted.cookie=++p->cookie;peer_send(p->peer,&accepted);CHECK(gg_scanout_pump(1000));
    CHECK(scanout.client.slots[index].state==ASP_QUEUED);return index;
}
static void flip(Pool*p,unsigned int index){
    int old=scanout.client.front;AspSlot before=old>=0?scanout.client.slots[old]:(AspSlot){0};
    AspSlot slot=scanout.client.slots[index];AspPacket m=asp_packet(ASP_FLIPPED,scanout.client.boot_uuid);m.epoch=351;m.slot=index;m.lease=slot.lease;m.serial=slot.serial;
    m.cookie=slot.cookie;m.kernel_ns=m.observed_ns=gg_wire_ns();m.sequence=m.cookie;m.crtc_id=41;m.flags=ASP_MONOTONIC|ASP_TS_VALID;peer_send(p->peer,&m);
    if(old>=0){m.op=ASP_RELEASE;m.slot=(unsigned int)old;m.lease=before.lease+1;m.serial=before.serial;peer_send(p->peer,&m);}
    CHECK(gg_scanout_pump(1000));CHECK(scanout.client.front==(int)index&&scanout.client.slots[index].state==ASP_FRONT);
    if(old>=0)CHECK(scanout.client.slots[old].state==ASP_FREE&&scanout.client.slots[old].lease==before.lease+1);
}
typedef struct{Pool*p;uint32_t*map;size_t words;bool no_early_write;}Restore;
static void*restore_peer(void*arg){
    Restore*r=arg;AspPacket q=peer_get(r->p->peer);CHECK(q.op==ASP_QUIESCE&&q.epoch==351);
    usleep(20000);r->no_early_write=true;
    for(size_t i=0;i<r->words;i++)if(r->map[i]!=0xa5a5a5a5u)r->no_early_write=false;
    AspPacket m=asp_packet(ASP_RESTORED,scanout.client.boot_uuid);m.epoch=351;m.cookie=999;m.kernel_ns=m.observed_ns=gg_wire_ns();m.sequence=999;m.crtc_id=41;m.flags=ASP_MONOTONIC|ASP_TS_VALID;peer_send(r->p->peer,&m);return NULL;
}
typedef struct{int listener;int fds[3];size_t bytes;uint8_t boot[16];bool error;}BootstrapPeer;
static void*bootstrap_peer(void*arg){
    BootstrapPeer*b=arg;int fd=accept4(b->listener,NULL,NULL,SOCK_CLOEXEC);CHECK(fd>=0);AspPacket hello=peer_get(fd);CHECK(hello.op==ASP_HELLO);
    if(b->error){AspPacket error=asp_packet(ASP_ERROR,b->boot);error.status=EBUSY;peer_send(fd,&error);close(fd);return NULL;}
    AspPacket offer=asp_packet(ASP_POOL,b->boot);offer.slot=3;offer.epoch=881;offer.lease=1;offer.width=1080;offer.height=2408;
    offer.pitch=GG_STRIDE*4;offer.fourcc=ASP_XR24;offer.viewport_y=4;offer.canvas_height=2400;offer.allocation_bytes=b->bytes;offer.crtc_id=41;offer.flags=ASP_LINEAR|ASP_CLAMP|ASP_MONOTONIC;
    CHECK(gg_wire_send(fd,&offer,sizeof(offer),b->fds,3));AspPacket q=peer_get(fd);CHECK(q.op==ASP_QUIESCE&&q.epoch==881); /* never READY/SUBMIT */
    AspPacket restored=asp_packet(ASP_RESTORED,b->boot);restored.epoch=881;restored.cookie=555;restored.kernel_ns=restored.observed_ns=gg_wire_ns();restored.sequence=55;restored.crtc_id=41;restored.flags=ASP_MONOTONIC|ASP_TS_VALID;
    peer_send(fd,&restored);close(fd);return NULL;
}
static void owned_text(const char*path,const char*text){
    int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);CHECK(fd>=0);CHECK(write(fd,text,strlen(text))==(ssize_t)strlen(text));CHECK(!close(fd));
}
static void inherited_marker_test(void){
    char temp[]="/tmp/scanout-restart-XXXXXX";CHECK(mkdtemp(temp));char owner[512],record[512],sock[512],bootpath[512],proc[512],procdir[512],statpath[512];
    snprintf(owner,sizeof(owner),"%s/owner",temp);snprintf(record,sizeof(record),"%s/record",temp);snprintf(sock,sizeof(sock),"%s/socket",temp);snprintf(bootpath,sizeof(bootpath),"%s/boot",temp);snprintf(proc,sizeof(proc),"%s/proc",temp);
    CHECK(!mkdir(proc,0700));snprintf(procdir,sizeof(procdir),"%s/%ld",proc,(long)getpid());CHECK(!mkdir(procdir,0700));snprintf(statpath,sizeof(statpath),"%s/stat",procdir);
    const char*boot="11111111-2222-3333-4444-555555555555";owned_text(bootpath,"11111111-2222-3333-4444-555555555555\n");char text[1024];
    int used=snprintf(text,sizeof(text),"%ld (owned fixture) S",(long)getpid());for(int f=4;f<=22;f++)used+=snprintf(text+used,sizeof(text)-(size_t)used," %s",f==22?"555":"0");snprintf(text+used,sizeof(text)-(size_t)used,"\n");owned_text(statpath,text);
    snprintf(text,sizeof(text),"{\"schema\":\"a22x.display.service.v1\",\"boot_id\":\"%s\",\"pid\":%ld,\"process_start\":\"555\"}",boot,(long)getpid());owned_text(record,text);
    BootstrapPeer peer={.bytes=GG_STRIDE*4*2408};CHECK(asp_uuid(boot,peer.boot));peer.listener=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);CHECK(peer.listener>=0);
    struct sockaddr_un address={.sun_family=AF_UNIX};CHECK(strlen(sock)<sizeof(address.sun_path));memcpy(address.sun_path,sock,strlen(sock)+1);CHECK(!bind(peer.listener,(struct sockaddr*)&address,sizeof(address)));CHECK(!chmod(sock,0600));CHECK(!listen(peer.listener,2));
    for(unsigned int i=0;i<3;i++){peer.fds[i]=memfd_create("bootstrap-owned-pool",MFD_CLOEXEC);CHECK(peer.fds[i]>=0);CHECK(!ftruncate(peer.fds[i],(off_t)peer.bytes));}
    AspOwner previous={0};CHECK(asp_owner_create(&previous,owner,peer.boot,701,getuid(),getpid(),"555"));
    /* A newly restarted UI has no old AspClient, but must retain the marker on
     * authenticated EBUSY/pre-POOL failure and deny even its initial CPU copy. */
    memset(&scanout,0,sizeof(scanout));peer.error=true;pthread_t thread;CHECK(!pthread_create(&thread,NULL,bootstrap_peer,&peer));
    CHECK(!gg_scanout_bootstrap_paths(owner,record,sock,proc,bootpath,getuid()));CHECK(!pthread_join(thread,NULL));
    CHECK(scanout.bootstrap_blocked&&access(owner,F_OK)==0&&!gg_scanout_copy_gate());asp_destroy(&scanout.client);
    /* Simulate another clean process after the provider completes recovery.
     * A fresh authenticated no-draw epoch supplies the missing restore proof. */
    memset(&scanout,0,sizeof(scanout));peer.error=false;CHECK(!pthread_create(&thread,NULL,bootstrap_peer,&peer));
    CHECK(gg_scanout_bootstrap_paths(owner,record,sock,proc,bootpath,getuid()));CHECK(!pthread_join(thread,NULL));
    CHECK(!scanout.bootstrap_blocked&&access(owner,F_OK)!=0&&scanout.client.phase==ASP_IDLE&&gg_scanout_copy_gate());
    /* The same boot is insufficient: a replacement provider could capture an
     * external FB as its own baseline. Reject PID/start mismatch before HELLO. */
    for(unsigned int changed=0;changed<2;changed++){
        AspOwner inherited={0};CHECK(asp_owner_create(&inherited,owner,peer.boot,710+changed,getuid(),changed?getpid():getpid()+1,changed?"556":"555"));
        memset(&scanout,0,sizeof(scanout));
        CHECK(!gg_scanout_bootstrap_paths(owner,record,sock,proc,bootpath,getuid()));
        CHECK(scanout.bootstrap_blocked&&access(owner,F_OK)==0&&!gg_scanout_cpu_allowed());
        int rejected=accept4(peer.listener,NULL,NULL,SOCK_CLOEXEC);CHECK(rejected>=0);
        uint8_t unexpected;CHECK(recv(rejected,&unexpected,sizeof(unexpected),MSG_DONTWAIT)==0);close(rejected);
        asp_destroy(&scanout.client);CHECK(asp_owner_clear(&inherited));
    }
    memset(&scanout,0,sizeof(scanout));
    /* Marker filesystem failures cannot be converted into a write permission. */
    uint8_t different[16];memcpy(different,peer.boot,16);different[0]^=1;
    AspOwner first={0},loaded={0};CHECK(asp_owner_create(&first,owner,peer.boot,702,getuid(),getpid(),"555"));CHECK(asp_owner_load(&loaded,owner,peer.boot,getuid())==1);
    CHECK(!asp_owner_create(&previous,owner,peer.boot,703,getuid(),getpid(),"555"));CHECK(!chmod(owner,0644));CHECK(asp_owner_load(&loaded,owner,peer.boot,getuid())==-1);CHECK(!chmod(owner,0600));
    CHECK(asp_owner_load(&loaded,owner,different,getuid())==2);CHECK(asp_owner_clear(&loaded));
    CHECK(asp_owner_create(&first,owner,peer.boot,704,getuid(),getpid(),"555")==false); /* first still holds the old inode: no implicit replace */
    memset(&first,0,sizeof(first));CHECK(asp_owner_create(&first,owner,peer.boot,704,getuid(),getpid(),"555"));char other[512];snprintf(other,sizeof(other),"%s/old",temp);CHECK(!rename(owner,other));owned_text(owner,"replacement\n");CHECK(!asp_owner_clear(&first));CHECK(access(owner,F_OK)==0);CHECK(!unlink(other));CHECK(!unlink(owner));
    for(unsigned int i=0;i<3;i++)close(peer.fds[i]);
    close(peer.listener);CHECK(!unlink(sock));CHECK(!unlink(record));CHECK(!unlink(bootpath));CHECK(!unlink(statpath));CHECK(!rmdir(procdir));CHECK(!rmdir(proc));CHECK(!rmdir(temp));
}
static void failed_clear_gate_test(void){
    for(unsigned int branch=0;branch<2;branch++){
        char temp[]="/tmp/scanout-clear-XXXXXX",path[512],old[512];CHECK(mkdtemp(temp));snprintf(path,sizeof(path),"%s/owner",temp);snprintf(old,sizeof(old),"%s/old",temp);
        memset(&scanout,0,sizeof(scanout));gg_scanout_init();scanout.bootstrap_blocked=true;
        CHECK(asp_owner_create(&scanout.owner,path,scanout.client.boot_uuid,351,getuid(),getpid(),"555"));CHECK(!rename(path,old));owned_text(path,"a different inode\n");
        int pair[2];CHECK(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));Pool pool={.peer=pair[1]};
        AspClient*c=&scanout.client;c->fd=pair[0];c->epoch=351;c->phase=ASP_ACTIVE;c->metadata.crtc_id=41;c->metadata.flags=ASP_LINEAR|ASP_CLAMP|ASP_MONOTONIC;
        uint32_t map[16];for(unsigned int i=0;i<16;i++)map[i]=0xa5a5a5a5u;
        Restore restore={.p=&pool,.map=map,.words=16};pthread_t thread;CHECK(!pthread_create(&thread,NULL,restore_peer,&restore));
        /* First exercise failed DRAW reply; second exercise failed UNBIND.
         * Both helper-stop paths receive RESTORED but fail marker unlink. */
        gg.ready=gg.scanout_protocol=true;gg.sock=gg.mem=-1;gg.pid=0;gg.pending=branch==0;scanout.bound=branch==1;
        CHECK(!gg_scanout_copy_gate());CHECK(!pthread_join(thread,NULL));CHECK(c->phase==ASP_DONE&&c->restore_confirmed&&scanout.bootstrap_blocked);
        CHECK(!gg_scanout_cpu_allowed()&&access(path,F_OK)==0&&restore.no_early_write);
        asp_destroy(c);close(pool.peer);CHECK(!unlink(path));CHECK(!unlink(old));CHECK(!rmdir(temp));
    }
    memset(&scanout,0,sizeof(scanout));gg_scanout_init();gg.failed=false;
}
/* A foreground-only icon would still pass COPY/external parity. Verify that
   visible HOME cards retain opaque ink below a transmissive front and captions
   on that front, using the same two buffers sent to the helper. */
static void check_home_inlays(const App*a){
    unsigned int printed_cards=0,system_plates=0;
    for(int i=0;i<gg_count;i++){
        const GgPane*p=&gg.panes[i];
        if(p->kind==GG_ROOT)continue;
        if(p->kind!=GG_INLAID_BUTTON)continue;
        int x0=(int)p->box[0],x1=(int)p->box[2],y0=(int)p->box[1],y1=(int)p->box[3];
        if(x0<p->clip[0]||y0<p->clip[1]||x1>p->clip[2]||y1>p->clip[3])continue;
        unsigned int ink=0,front=0;
        for(int y=y0;y<y1;y++)for(int x=x0;x<x1;x++){
            unsigned int coverage=gg.under[(size_t)y*GG_STRIDE+x]>>24;
            unsigned int clear=a->pixels[(size_t)y*NW+x]>>24;
            if(coverage>192&&clear==255)ink++;
            if(!clear&&!coverage)front++;
        }
        CHECK(ink>80&&front>30);
        if(x1-x0>NW*3/4)system_plates++;
        printed_cards++;
    }
    CHECK(printed_cards>=4);
    CHECK(system_plates==(!strcmp(ui_theme->code,"aurora")?2u:1u));
}
/* A high-contrast inscription covering the scene must change only the pixels
 * of its glyphs. The same geometry painted as artwork must appear in optics. */
static void check_reflected_text(App *a,const uint32_t *baseline){
    size_t bytes=(size_t)NW*NH*sizeof(uint32_t);
    uint32_t *page=malloc(bytes);CHECK(page!=NULL);
    for(int art=0;art<=1;art++){
        render(a);
        memcpy(page,a->pixels,bytes);
        if(art)optical_canvas=NULL;
        for(int y=10;y<CH-36;y+=66)text(a,30,y,1,0xef19bd,"TEXT   TEXT   TEXT   TEXT   TEXT   TEXT");
        CHECK(gg_client_frame(a,GG_UPLOAD_FRAME|GG_UPLOAD_UNDER|GG_NEW_PANES|GG_OUT));
        unsigned local=0,other=0;
        for(int y=0;y<NH;y++)for(int x=0;x<NW;x++){
            size_t i=(size_t)y*NW+x;
            if(baseline[i]==(gg.out[(size_t)y*GG_STRIDE+x]&0xffffffu))continue;
            if(page[i]==a->pixels[i])other++;else local++;
        }
        CHECK(local>100);
        if(art)CHECK(other>100);else CHECK(other==0);
        fprintf(stderr,"[glass-test] inscription_art=%d local=%u elsewhere=%u\n",art,local,other);
    }
    free(page);
}
int main(int argc,char**argv){
    unsetenv("A22X_GLASS_SCANOUT_TRACE");CHECK(argc==2||argc==3);const char*theme=argc==3?argv[2]:"aurora";App*a=calloc(1,sizeof(*a));CHECK(a);initialize(a);a->preview=true;a->device=false;a->render_native=true;
    CHECK(theme_select(a,theme));ui_effects=FX_MAX;CHECK(preview(a,"home"));glass_live_set(315,45,1);
    uint32_t*baseline=malloc((size_t)NW*NH*4);CHECK(baseline);gg_start_scanout_protocol=false;
    CHECK(gg_client_start(argv[1],NULL,-1));render(a);CHECK(gg_client_frame(a,GG_UPLOAD_FRAME|GG_UPLOAD_UNDER|GG_NEW_PANES|GG_OUT));copy_rgb(baseline,gg.out,GG_STRIDE);if(!strcmp(theme,"aurora"))check_reflected_text(a,baseline);gg_client_stop(false);
    gg.failed=false;gg_start_scanout_protocol=true;CHECK(gg_client_start(argv[1],NULL,-1));CHECK(gg.cpu.count==GG_SLOTS);gg.panel=true;render(a);if(home_glass_theme())check_home_inlays(a);
    CHECK(gg_client_frame(a,GG_UPLOAD_FRAME|GG_UPLOAD_UNDER|GG_NEW_PANES|GG_OUT));gg_synced=true;CHECK(!gg.last_external);expect_rgb(baseline,gg.out,GG_STRIDE);
    Pool pool=bind_pool();unsigned int first=submit(a,&pool),second=submit(a,&pool);CHECK(first!=second);CHECK(!asp_can_claim(&scanout.client));
    flip(&pool,first);CHECK(scanout.client.slots[second].state==ASP_QUEUED);flip(&pool,second);
    unsigned int third=submit(a,&pool);CHECK(third!=second);flip(&pool,third);
    unsigned int fourth=submit(a,&pool);CHECK(fourth==first&&scanout.client.slots[fourth].lease==2);
    int front=scanout.client.front;uint64_t serial=scanout.client.next_serial;const uint32_t*snapshot=frame_shown(a);expect_rgb(baseline,snapshot,NW);
    CHECK(scanout.client.front==front&&scanout.client.next_serial==serial&&scanout.client.slots[fourth].state==ASP_QUEUED);
    uint32_t*metadata=malloc((size_t)NW*NH*4);CHECK(metadata);memcpy(metadata,a->pixels,(size_t)NW*NH*4);uint32_t before_shot=gg.serial;
    take_screenshot(a); /* real button/chord path; preview owns no output file */
    CHECK(gg.serial==before_shot+1&&!gg.last_external&&scanout.client.front==front&&scanout.client.next_serial==serial);
    CHECK(!memcmp(metadata,a->pixels,(size_t)NW*NH*4));free(metadata);expect_rgb(baseline,gg.dense,NW);
    AspPacket unexpected;GgWireRights rights;CHECK(gg_wire_receive(pool.peer,&unexpected,sizeof(unexpected),&rights)==0);
    flip(&pool,fourth);
    Display d={.drm=-1,.fd=-1,.vy=4,.vw=NW,.vh=NH};d.v.xres=NW;d.v.yres=2408;d.v.bits_per_pixel=32;
    d.v.red=(struct fb_bitfield){16,8,0};d.v.green=(struct fb_bitfield){8,8,0};d.v.blue=(struct fb_bitfield){0,8,0};d.f.line_length=NW*4;d.length=(size_t)NW*2408*4;
    d.map=malloc(d.length);CHECK(d.map);memset(d.map,0xa5,d.length);a->display_blank_known=a->display_blanked=true;
    Restore restore={.p=&pool,.map=(uint32_t*)d.map,.words=d.length/4};pthread_t thread;CHECK(!pthread_create(&thread,NULL,restore_peer,&restore));
    CHECK(present_async(a,&d));present_sync();CHECK(!pthread_join(thread,NULL));CHECK(restore.no_early_write);CHECK(scanout.client.phase==ASP_IDLE&&!scanout.bound);
    for(unsigned int y=0;y<2408;y++){unsigned int row=y<4?0:y>=2404?2399:y-4;CHECK(!memcmp(d.map+(size_t)y*d.f.line_length,a->pixels+(size_t)row*NW,NW*4));}
    /* Explicit CPU reads happen only after the matched RESTORED proof above.
     * No FRONT or QUEUED allocation is mapped/read by this test or by the UI. */
    uint64_t external_pixels=0;
    for(unsigned int i=0;i<3;i++){
        struct dma_buf_sync sync={.flags=DMA_BUF_SYNC_START|DMA_BUF_SYNC_READ};CHECK(!ioctl(pool.fd[i],DMA_BUF_IOCTL_SYNC,&sync));
        uint32_t*external=mmap(NULL,pool.bytes,PROT_READ,MAP_SHARED,pool.mem[i],0);CHECK(external!=MAP_FAILED);
        for(unsigned int y=0;y<2408;y++){unsigned int row=y<4?0:y>=2404?2399:y-4;for(unsigned int x=0;x<NW;x++){
            CHECK((external[(size_t)y*GG_STRIDE+x]&0xffffffu)==baseline[(size_t)row*NW+x]);external_pixels++;
        }}
        CHECK(!munmap(external,pool.bytes));sync.flags=DMA_BUF_SYNC_END|DMA_BUF_SYNC_READ;CHECK(!ioctl(pool.fd[i],DMA_BUF_IOCTL_SYNC,&sync));
    }
    present_stop();gg_client_stop(false);close(pool.peer);for(unsigned int i=0;i<3;i++){close(pool.fd[i]);close(pool.mem[i]);}
    /* No timer/error/EOF is accepted as evidence of physical restore. Every
     * production CPU entrypoint must refuse a write for this quarantined epoch. */
    scanout.client.phase=ASP_FAULT;scanout.client.epoch=777;scanout.client.fd=-1;memset(d.map,0xa5,d.length);
    CHECK(!present(a,&d));CHECK(!present_async(a,&d));CHECK(!present_web_slot(a,&d));CHECK(!present_web_ring(a,&d,false));
    for(size_t i=0;i<d.length;i++)CHECK(d.map[i]==0xa5);
    asp_destroy(&scanout.client);
    free(d.map);free(baseline);free(a->pixels);free(a);
    if(!strcmp(theme,"aurora")){inherited_marker_test();failed_clear_gate_test();}
    printf("{\"passed\":true,\"theme\":\"%s\",\"external_rgb_pixels_after_restored\":%"PRIu64",\"checks\":%u,\"real_gpu\":true,\"physical_panel\":false,\"gg10_gg11_copy_exact\":true,\"external_no_cpu_sync\":true,\"snapshot_separate_copy\":true,\"matching_release_before_reuse\":true,\"restore_before_cpu_write\":true,\"uncertain_restore_blocks_all_cpu_paths\":true,\"restart_marker_proof\":%s}\n",theme,external_pixels,(unsigned int)checks,!strcmp(theme,"aurora")?"true":"null");return 0;
}
