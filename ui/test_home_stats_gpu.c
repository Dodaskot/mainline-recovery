/* Offline integration tests of the production UI's retained stats foreground.
 * No phone/backend actions. Optional argv[1]: the real host GPU helper. */
static int test_dma_ioctl(int fd,unsigned long request,void*arg);
#define GG_CPU_IOCTL(fd,request,arg) test_dma_ioctl((fd),(request),(arg))
#define main recovery_ui_program_main
#include "recovery_ui.c"
#undef main

/* Only these deliberately allocated regular-file descriptors use the fault injector. Real GPU DMA calls pass through. */
static struct {bool active,require_idle;int fd[GG_SLOTS],fail_fd;uint64_t fail_flags;unsigned int idle_ends,failures;}dma_fake;
static int test_dma_ioctl(int fd,unsigned long request,void*arg){
    if(dma_fake.active)for(unsigned int i=0;i<GG_SLOTS;i++)if(fd==dma_fake.fd[i]){
        assert(request==DMA_BUF_IOCTL_SYNC);uint64_t flags=((struct dma_buf_sync*)arg)->flags;
        if(dma_fake.require_idle&&(flags&DMA_BUF_SYNC_END)&&(flags&DMA_BUF_SYNC_READ)){
            pthread_mutex_lock(&presenter.lock);assert(!presenter.pending&&!presenter.busy);pthread_mutex_unlock(&presenter.lock);dma_fake.idle_ends++;}
        if(fd==dma_fake.fail_fd&&flags==dma_fake.fail_flags){dma_fake.failures++;errno=EIO;return -1;}return 0;
    }
    return ioctl(fd,request,arg);
}
static void fake_dma_descriptors(unsigned int count){
    memset(&dma_fake,0,sizeof(dma_fake));dma_fake.active=true;dma_fake.fail_fd=-1;gg_cpu_init(&gg.cpu);gg.cpu.count=count;
    for(unsigned int i=0;i<GG_SLOTS;i++){dma_fake.fd[i]=-1;if(i<count){gg.cpu.fd[i]=memfd_create("fake-dma",MFD_CLOEXEC);assert(gg.cpu.fd[i]>=0);dma_fake.fd[i]=gg.cpu.fd[i];}}
}
typedef struct {double partial_wall,partial_cpu,partial_dma_cpu,full_wall,full_cpu,full_dma_cpu;}GpuSample;
static GpuSample gpu_samples[3][12];
static unsigned int gpu_shared_slots[3];
typedef struct { double full_wall,full_cpu,stats_wall,stats_cpu; } Sample;
static Sample samples[3][72];
static unsigned int comparisons,gpu_comparisons,guards;
static uint64_t clock_ns(clockid_t id){struct timespec t;assert(!clock_gettime(id,&t));return (uint64_t)t.tv_sec*1000000000u+(uint64_t)t.tv_nsec;}
static App*new_home(const char*theme,const char*language){
    App*a=calloc(1,sizeof(*a));assert(a);initialize(a);a->preview=true;a->device=false;a->render_native=true;
    assert(theme_select(a,theme));ui_effects=FX_MAX;
    for(unsigned int n=0;n<LANGUAGE_COUNT;n++)if(!strcmp(language_codes[n],language))ui_language=n;
    assert(preview(a,"home"));a->now=2000000;
    a->shell.stats=(HomeStats){.at=a->now,.scanned=true,.cpu_known=true,.mem_known=true,.temp_known=true,
        .cpu_percent=8,.shown_cpu=8,.shown_mem=25,.temp_mc=38000,.cur_khz=800000,.max_khz=2400000,
        .mem_total_kb=4u*1024u*1024u,.mem_avail_kb=3u*1024u*1024u};
    return a;
}
static void drop_home(App*a){home_stats_cache_free();free(a->pixels);free(a);}
static void set_reading(App*a,int n){
    HomeStats*s=&a->shell.stats;
    s->cpu_percent=(n*29)%101;s->shown_cpu=(n*13)%101;s->shown_mem=(n*17)%101;
    s->temp_mc=31000+(n%7)*10000;s->cur_khz=(unsigned int)(n%9)*300000u;
    s->mem_avail_kb=(s->mem_total_kb*(unsigned int)((n*19)%101))/100u;
    s->cpu_known=n%8!=3;s->mem_known=n%9!=4;s->temp_known=n%10!=5;
    s->max_khz=n%11?2400000u:0u;
    home_stats_changed(a);
}
static void fake_gpu_start(void){
    assert(!gg.ready);gg.ready=gg.panel=true;gg.pid=0;gg.sock=gg.mem=-1;
    for(int i=0;i<2;i++){gg.unders[i]=calloc(GG_STRIDE*NH,sizeof(uint32_t));assert(gg.unders[i]);}
    gg.under=gg.unders[0];gg.under_sent=1;
}
static void fake_gpu_stop(void){
    free(gg.unders[0]);free(gg.unders[1]);gg.unders[0]=gg.unders[1]=NULL;gg.under=NULL;gg_client_stop(false);
}
static void assert_equal(const void*left,const void*right,size_t bytes,const char*what,const char*theme,int step){
    if(memcmp(left,right,bytes)){const unsigned char*a=left,*b=right;size_t count=0,first=0;
        for(size_t i=0;i<bytes;i++)if(a[i]!=b[i]){if(!count)first=i;count++;}
        fprintf(stderr,"%s %s step=%d: %zu differing bytes of %zu, first=%zu (%u/%u)\n",theme,what,step,count,bytes,first,a[first],b[first]);abort();}
}
static void inputs_equivalent(const char*theme,const char*language,int theme_index,int iterations){
    App*a=new_home(theme,language);fake_gpu_start();render(a);gg.under_sent=gg.under==gg.unders[1];gg_synced=true;
    assert(home_stats_cache.valid&&gg_count>0&&a->button_count>0);
    const size_t frame_bytes=(size_t)NW*NH*sizeof(uint32_t),under_bytes=GG_STRIDE*NH*sizeof(uint32_t);
    uint32_t*frame=malloc(frame_bytes),*under=malloc(under_bytes);assert(frame&&under);
    GgPane panes[GG_PANES];Button*buttons=malloc(sizeof(a->buttons));assert(buttons);
    for(int n=0;n<iterations;n++){
        int pane_count=gg_count,button_count=a->button_count;
        memcpy(panes,gg.panes,(size_t)pane_count*sizeof(GgPane));memcpy(buttons,a->buttons,(size_t)button_count*sizeof(Button));
        memcpy(under,gg.under,under_bytes);set_reading(a,n);assert(a->home_stats_dirty&&!a->dirty);
        TextFonts fonts=text_fonts;Rect clip=a->clip;bool clipped=a->clip_active;int nudge=text_nudge;
        uint64_t wall=clock_ns(CLOCK_MONOTONIC),cpu=clock_ns(CLOCK_THREAD_CPUTIME_ID);
        assert(home_stats_redraw(a));
        double stats_cpu=(clock_ns(CLOCK_THREAD_CPUTIME_ID)-cpu)/1000.,stats_wall=(clock_ns(CLOCK_MONOTONIC)-wall)/1000.;
        assert(!a->home_stats_dirty&&!a->dirty&&!gg_synced&&home_stats_cache.valid);
        assert(!memcmp(&fonts,&text_fonts,sizeof(fonts))&&!memcmp(&clip,&a->clip,sizeof(clip))&&clipped==a->clip_active&&nudge==text_nudge);
        assert(gg_count==pane_count&&a->button_count==button_count);
        assert_equal(under,gg.under,under_bytes,"UNDER unchanged by stats",theme,n);
        assert_equal(panes,gg.panes,(size_t)pane_count*sizeof(GgPane),"panes unchanged",theme,n);
        assert_equal(buttons,a->buttons,(size_t)button_count*sizeof(Button),"buttons unchanged",theme,n);
        memcpy(frame,a->pixels,frame_bytes);
        /* The independent ordinary render resets the metadata and constructs every layer anew. */
        wall=clock_ns(CLOCK_MONOTONIC);cpu=clock_ns(CLOCK_THREAD_CPUTIME_ID);render(a);
        double full_cpu=(clock_ns(CLOCK_THREAD_CPUTIME_ID)-cpu)/1000.,full_wall=(clock_ns(CLOCK_MONOTONIC)-wall)/1000.;
        assert(gg_count==pane_count&&a->button_count==button_count);
        assert_equal(frame,a->pixels,frame_bytes,"FRAME partial/full",theme,n);
        assert_equal(under,gg.under,under_bytes,"UNDER partial/full",theme,n);
        assert_equal(panes,gg.panes,(size_t)pane_count*sizeof(GgPane),"panes partial/full",theme,n);
        assert_equal(buttons,a->buttons,(size_t)button_count*sizeof(Button),"buttons partial/full",theme,n);
        gg.under_sent=gg.under==gg.unders[1];gg_synced=true;comparisons++;
        if(theme_index>=0)samples[theme_index][n]=(Sample){full_wall,full_cpu,stats_wall,stats_cpu};
    }
    /* A new reading retains the old scheduling; another UI change always wins. */
    set_reading(a,2);assert(home_stats_can_redraw(a));
#define REJECT(field,value) do{__typeof__(a->field) old=a->field;a->field=(value);assert(!home_stats_can_redraw(a));a->field=old;guards++;}while(0)
    REJECT(dirty,true);REJECT(pointer_down,true);REJECT(qs.visible,true);REJECT(locked,true);REJECT(soft_blanked,true);
    REJECT(tr.active,true);REJECT(tr.armed,true);REJECT(recents_capturing,true);REJECT(home_scroll,a->home_scroll+1);REJECT(screen,TOOLS);
#undef REJECT
    bool mode=gg_mode;gg_mode=false;assert(!home_stats_can_redraw(a));gg_mode=mode;guards++;
    unsigned int lang=ui_language;ui_language=(lang+1)%LANGUAGE_COUNT;assert(!home_stats_can_redraw(a));ui_language=lang;guards++;
    /* The real focus decoration is drawn after the page, so this card is no longer cacheable. */
    for(int i=0;i<a->button_count;i++)if(a->buttons[i].r.y==home_stats_cache.y&&a->buttons[i].r.h==HOME_STATS_H){a->focus=i;break;}
    assert(a->focus>=0);render(a);assert(!home_stats_cache.valid);guards++;
    a->focus=-1;render(a);assert(home_stats_cache.valid);
    a->mouse_shown=true;a->mouse_x=HOME_GROUP_X+HOME_GROUP_W/2;a->mouse_y=home_stats_cache.y+60;render(a);
    assert(!home_stats_cache.valid);guards++;
    a->mouse_shown=false;a->home_stats_dirty=true;a->screen=TOOLS;render(a);
    assert(!home_stats_cache.valid&&!home_stats_cache.pixels&&!a->home_stats_dirty);guards++;
    free(frame);free(under);free(buttons);fake_gpu_stop();drop_home(a);
}
static void gpu_equivalent(const char*helper,const char*theme,int theme_index){
    gg.failed=false;App*a=new_home(theme,"uk");assert(gg_client_start(helper,NULL,-1));gg.panel=true;gpu_shared_slots[theme_index]=gg.cpu.count;
    uint32_t*out=malloc(GG_STRIDE*NH*sizeof(uint32_t));assert(out);
    render(a);assert(gg_client_frame(a,GG_UPLOAD_FRAME|GG_UPLOAD_UNDER|GG_NEW_PANES|GG_OUT));gg_synced=true;
    for(int n=0;n<12;n++){
        glass_live_set(fmodf(315.f+n*43.f,360.f),15.f+(n%5)*15.f,.6f+(n%4)*.25f);
        uint64_t wall=clock_ns(CLOCK_MONOTONIC),cpu=clock_ns(CLOCK_THREAD_CPUTIME_ID),dma=gg.cpu.sync_cpu_ns;
        set_reading(a,n);assert(home_stats_redraw(a));
        assert(gg_client_frame(a,GG_UPLOAD_FRAME|GG_OUT));
        GpuSample*t=&gpu_samples[theme_index][n];t->partial_cpu=(clock_ns(CLOCK_THREAD_CPUTIME_ID)-cpu)/1000.;t->partial_wall=(clock_ns(CLOCK_MONOTONIC)-wall)/1000.;t->partial_dma_cpu=(gg.cpu.sync_cpu_ns-dma)/1000.;
        memcpy(out,gg.out,GG_STRIDE*NH*sizeof(uint32_t));
        wall=clock_ns(CLOCK_MONOTONIC);cpu=clock_ns(CLOCK_THREAD_CPUTIME_ID);dma=gg.cpu.sync_cpu_ns;
        render(a);assert(gg_client_frame(a,GG_UPLOAD_FRAME|GG_UPLOAD_UNDER|GG_NEW_PANES|GG_OUT));gg_synced=true;
        t->full_cpu=(clock_ns(CLOCK_THREAD_CPUTIME_ID)-cpu)/1000.;t->full_wall=(clock_ns(CLOCK_MONOTONIC)-wall)/1000.;t->full_dma_cpu=(gg.cpu.sync_cpu_ns-dma)/1000.;
        /* Only defined pixels, not the GPU buffer's padding bytes. */
        for(int y=0;y<NH;y++)assert_equal(out+(size_t)y*GG_STRIDE,gg.out+(size_t)y*GG_STRIDE,(size_t)NW*sizeof(uint32_t),"GPU OUT partial/full",theme,n);
        gpu_comparisons++;
    }
    free(out);gg_client_stop(false);drop_home(a);
}
static void easing_and_scheduling(void){
    App*a=new_home("aurora","uk");fake_gpu_start();render(a);gg_synced=true;
    HomeStats*s=&a->shell.stats;s->cpu_percent=100;s->shown_cpu=0;s->shown_mem=0;s->mem_avail_kb=0;
    int steps=0;
    while((s->shown_cpu<100||s->shown_mem<100)&&steps<50){
        int cpu=s->shown_cpu,mem=s->shown_mem;
        home_stats_tick(a);assert(!a->dirty&&a->home_stats_dirty&&s->shown_cpu>cpu&&s->shown_mem>mem);
        assert(home_stats_redraw(a));gg_synced=true;steps++;
    }
    assert(steps>1&&steps<50&&s->shown_cpu==100&&s->shown_mem==100);guards++;
    s->cpu_percent=0;s->mem_avail_kb=s->mem_total_kb;steps=0;
    while((s->shown_cpu>0||s->shown_mem>0)&&steps<50){
        int cpu=s->shown_cpu,mem=s->shown_mem;
        home_stats_tick(a);assert(!a->dirty&&a->home_stats_dirty&&s->shown_cpu<cpu&&s->shown_mem<mem);
        assert(home_stats_redraw(a));gg_synced=true;steps++;
    }
    assert(steps>1&&steps<50&&!s->shown_cpu&&!s->shown_mem);guards++;
    home_stats_tick(a);assert(!a->dirty&&!a->home_stats_dirty);guards++;
    for(int moving=0;moving<2;moving++)for(int busy=0;busy<2;busy++)for(int hz=60;hz<=90;hz+=30)for(int drm=0;drm<2;drm++){
        a->glass_light_at=moving?a->now:0;a->job.pid=busy?731:0;a->job.kind=J_BACKUP;a->display_hz=(unsigned int)hz;
        a->dirty=true;a->home_stats_dirty=false;int before=loop_poll_timeout(a,false,false,a->now-5,drm);
        a->dirty=false;a->home_stats_dirty=true;assert(before==loop_poll_timeout(a,false,false,a->now-5,drm));guards++;
    }
    a->job.pid=0;a->home_stats_dirty=false;gg.ready=false;s->cpu_percent=100;
    home_stats_tick(a);assert(a->dirty&&!a->home_stats_dirty);guards++;
    fake_gpu_stop();drop_home(a);
}
typedef struct{void*mapping;size_t size;bool still_mapped;}Reader;
static void*finish_reader(void*arg){
    Reader*r=arg;usleep(20000);unsigned char residency=0;r->still_mapped=!mincore(r->mapping,r->size,&residency);
    pthread_mutex_lock(&presenter.lock);presenter.busy=false;pthread_cond_broadcast(&presenter.idle);pthread_mutex_unlock(&presenter.lock);return NULL;
}
static void helper_error_falls_back(void){
    int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));size_t size=(size_t)sysconf(_SC_PAGESIZE);
    void*mapping=mmap(NULL,size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(mapping!=MAP_FAILED);
    gg=(GgClient){.sock=pair[0],.mem=-1,.sh=mapping,.size=size,.ready=true,.pending=true,.pending_serial=731};
    fake_dma_descriptors(GG_SLOTS);gg.cpu.access[2]=DMA_BUF_SYNC_READ;dma_fake.require_idle=true;
    GgReply error={.magic=GG_MAGIC,.serial=731,.status=-3};copy(error.note,sizeof(error.note),"injected render error");
    assert(send(pair[1],&error,sizeof(error),MSG_NOSIGNAL)==sizeof(error));
    presenter.started=presenter.busy=true;presenter.pending=false;Reader reader={mapping,size,false};pthread_t thread;
    assert(!pthread_create(&thread,NULL,finish_reader,&reader));assert(!gg_take(2000));assert(!pthread_join(thread,NULL));
    presenter.started=false;assert(dma_fake.idle_ends==1);for(unsigned int i=0;i<GG_SLOTS;i++)assert(fcntl(dma_fake.fd[i],F_GETFD)==-1&&errno==EBADF);dma_fake.active=false;assert(reader.still_mapped&&!gg.ready&&gg.failed&&!gg.sh&&gg.sock<0&&!home_stats_cache.pixels);close(pair[1]);
    App*a=new_home("aurora","uk");render(a);assert(!gg_mode&&a->button_count>10&&!a->dirty);drop_home(a);guards++;
}
static void dma_failure_sends_no_frame(void){
    for(int on_end=0;on_end<2;on_end++){
        App*a=new_home("aurora","uk");int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));size_t size=GG_STRIDE*NH*sizeof(uint32_t);
        void*mapping=mmap(NULL,size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(mapping!=MAP_FAILED);
        gg=(GgClient){.sock=pair[0],.mem=-1,.sh=mapping,.frame=mapping,.size=size,.ready=true};fake_dma_descriptors(1);
        dma_fake.fail_fd=gg.cpu.fd[0];dma_fake.fail_flags=(on_end?DMA_BUF_SYNC_END:DMA_BUF_SYNC_START)|DMA_BUF_SYNC_WRITE;
        assert(!gg_hand(a,GG_UPLOAD_FRAME));assert(!gg.ready&&gg.failed&&!gg.sh&&dma_fake.failures);
        /* Stopping the broken helper is permitted; no frame naming unflushed input may have been sent. */
        GgMsg m;assert(recv(pair[1],&m,sizeof(m),0)==sizeof(m)&&m.flags==GG_QUIT);
        assert(recv(pair[1],&m,sizeof(m),MSG_DONTWAIT)==0);close(pair[1]);dma_fake.active=false;drop_home(a);guards++;
    }
}
static double gpu_median(const GpuSample*s,int field){
    double v[12];for(int i=0;i<12;i++){v[i]=field==0?s[i].partial_wall:field==1?s[i].partial_cpu:field==2?s[i].partial_dma_cpu:field==3?s[i].full_wall:field==4?s[i].full_cpu:s[i].full_dma_cpu;}
    for(int i=1;i<12;i++){double x=v[i];int j=i-1;while(j>=0&&v[j]>x){v[j+1]=v[j];j--;}v[j+1]=x;}return (v[5]+v[6])*.5;
}
static double percentile(const Sample*s,int field,int percent){
    double v[72];for(int i=0;i<72;i++)v[i]=field==0?s[i].full_wall:field==1?s[i].full_cpu:field==2?s[i].stats_wall:s[i].stats_cpu;
    for(int i=1;i<72;i++){double x=v[i];int j=i-1;while(j>=0&&v[j]>x){v[j+1]=v[j];j--;}v[j+1]=x;}
    return v[percent*71/100];
}
int main(int argc,char**argv){
    if(argc>2)return 2;
    const char*themes[]={"daylight","aurora","amoled"};
    for(int i=0;i<3;i++)inputs_equivalent(themes[i],"uk",i,72);
    for(int i=0;i<3;i++){inputs_equivalent(themes[i],"de",-1,12);inputs_equivalent(themes[i],"es",-1,12);}
    easing_and_scheduling();
    if(argc==2)for(int i=0;i<3;i++)gpu_equivalent(argv[1],themes[i],i);
    helper_error_falls_back();dma_failure_sends_no_frame();
    printf("{\"ok\":true,\"device_io\":false,\"input_equivalence_frames\":%u,\"gpu_out_equivalence_frames\":%u,\"guard_cases\":%u,\"cache_bytes\":%zu,\"cpu_render_microseconds\":{",comparisons,gpu_comparisons,guards,(size_t)nx(HOME_GROUP_W)*nx(HOME_STATS_H)*sizeof(uint32_t)*2);
    for(int i=0;i<3;i++)printf("%s\"%s\":{\"full_wall_p50\":%.3f,\"full_cpu_p50\":%.3f,\"stats_wall_p50\":%.3f,\"stats_cpu_p50\":%.3f,\"full_wall_p95\":%.3f,\"stats_wall_p95\":%.3f}",i?",":"",themes[i],percentile(samples[i],0,50),percentile(samples[i],1,50),percentile(samples[i],2,50),percentile(samples[i],3,50),percentile(samples[i],0,95),percentile(samples[i],2,95));
    printf("},\"gpu_frame_microseconds\":{");
    for(int i=0;i<3;i++)printf("%s\"%s\":{\"shared_fds\":%u,\"partial_wall_p50\":%.3f,\"partial_ui_cpu_p50\":%.3f,\"partial_dma_cpu_p50\":%.3f,\"full_wall_p50\":%.3f,\"full_ui_cpu_p50\":%.3f,\"full_dma_cpu_p50\":%.3f}",i?",":"",themes[i],gpu_shared_slots[i],gpu_median(gpu_samples[i],0),gpu_median(gpu_samples[i],1),gpu_median(gpu_samples[i],2),gpu_median(gpu_samples[i],3),gpu_median(gpu_samples[i],4),gpu_median(gpu_samples[i],5));
    puts("},\"qualification\":\"isolated CPU rendering and whole UI submission/receive CPU including DMA sync; exact GPU output equivalence; no panel throughput claim\"}");return 0;
}
