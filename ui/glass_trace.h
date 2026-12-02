/* SPDX-License-Identifier: MIT
 * Optional bounded frame evidence. No allocation or file writes occur per frame.
 * A completed framebuffer copy is not a page-flip/scanout-completion event.
 */
#ifndef A22X_GLASS_TRACE_H
#define A22X_GLASS_TRACE_H
#include "motion_sample.h"
#define GLASS_TRACE_ROWS 16384u
enum{GLASS_FRAME_CPU=1,GLASS_FRAME_GPU=2,GLASS_FRAME_WEB=3};
enum{GLASS_SOURCE_SETTINGS=0,GLASS_SOURCE_IIO=1,GLASS_SOURCE_SYSFS=2,GLASS_SOURCE_RAW_REPLAY=3,GLASS_SOURCE_LIGHT_SWEEP=4};
typedef struct{uint64_t cycle_begin_ns,begin_ns,end_ns,thread_cpu_ns;}GlassRenderStamp;
typedef struct{
    uint64_t run,number;uint32_t serial,kind,light_only,light_source;float az,el,power;
    MotionSampleStamp motion;GlassRenderStamp cpu;
    uint64_t submit_ns,reply_ns,enqueue_begin_ns,enqueue_ns,dequeue_ns;
    uint64_t gpu_ns;uint32_t gpu_timer_valid,upload_us,draw_wall_us,helper_cpu_us;
}GlassFrameStamp;
typedef struct{
    uint64_t wait_begin_ns,wait_end_ns,timestamp_ns;uint32_t sequence,clock_kind,valid;int error;
}GlassVblankStamp; /* clock_kind: 0 unknown, 1 CLOCK_MONOTONIC, 2 CLOCK_REALTIME */
typedef struct{GlassFrameStamp frame;GlassVblankStamp vblank;uint64_t copy_begin_ns,copy_end_ns,copy_thread_cpu_ns;}GlassTraceRow;
static struct{
    pthread_mutex_t lock;bool active;uint64_t run,until_ns,checked_ns,issued;
    size_t count,overflow;unsigned int hz,protocol;char theme[32],control[1024];GlassTraceRow*rows;
}glass_trace={.lock=PTHREAD_MUTEX_INITIALIZER};
static void present_sync(void);
static uint64_t glass_trace_clock(clockid_t id){struct timespec t;if(clock_gettime(id,&t))return 0;return (uint64_t)t.tv_sec*1000000000u+(uint64_t)t.tv_nsec;}
static uint64_t glass_trace_ns(void){return glass_trace_clock(CLOCK_MONOTONIC);}
/* Main thread only; the presenter only accesses active/rows while holding the lock. */
static bool glass_trace_active(void){return glass_trace.active;}
static const char*glass_trace_control(void){const char*p=getenv("A22X_RECOVERY_GLASS_TRACE_CONTROL");return p&&*p?p:"/run/a22x-recovery/glass-trace";}
static const char*glass_trace_source(uint32_t s){
    if(s==MOTION_SOURCE_ANDROID_GRAVITY)return "android-gravity";
    if(s==MOTION_SOURCE_SYSFS_PROCESSED)return "sysfs-processed";
    return s==GLASS_SOURCE_IIO?"iio-raw":s==GLASS_SOURCE_SYSFS?"sysfs-raw":s==GLASS_SOURCE_RAW_REPLAY?"synthetic-raw-imu":s==GLASS_SOURCE_LIGHT_SWEEP?"synthetic-light-bypass-imu":"settings";
}
static GlassFrameStamp glass_trace_freeze(uint32_t serial,uint32_t kind,bool light_only,float az,float el,float power,MotionSampleStamp motion,bool sweep,GlassRenderStamp cpu){
    GlassFrameStamp f={.serial=serial,.kind=kind,.light_only=light_only,.az=az,.el=el,.power=power,.motion=motion,.cpu=cpu};
    f.light_source=sweep?GLASS_SOURCE_LIGHT_SWEEP:(uint32_t)motion.source;
    if(sweep)memset(&f.motion,0,sizeof(f.motion));
    if(glass_trace.active){f.run=glass_trace.run;f.number=++glass_trace.issued;}
    return f;
}
static void glass_trace_completed(const GlassFrameStamp*f,const GlassVblankStamp*v,uint64_t begin,uint64_t end,uint64_t cpu){
    if(!f->run)return;
    pthread_mutex_lock(&glass_trace.lock);
    if(glass_trace.active&&f->run==glass_trace.run){
        if(glass_trace.count<GLASS_TRACE_ROWS){GlassTraceRow*r=&glass_trace.rows[glass_trace.count++];r->frame=*f;r->vblank=*v;r->copy_begin_ns=begin;r->copy_end_ns=end;r->copy_thread_cpu_ns=cpu;}
        else glass_trace.overflow++;
    }
    pthread_mutex_unlock(&glass_trace.lock);
}
static bool glass_trace_begin(unsigned int seconds,unsigned int hz,const char*theme,unsigned int protocol){
    if(!seconds||seconds>120u||glass_trace.active)return false;
    GlassTraceRow*rows=calloc(GLASS_TRACE_ROWS,sizeof(*rows));if(!rows)return false;
    uint64_t now=glass_trace_ns();
    pthread_mutex_lock(&glass_trace.lock);
    glass_trace.rows=rows;glass_trace.count=glass_trace.overflow=0;glass_trace.issued=0;glass_trace.run=now;glass_trace.until_ns=now+(uint64_t)seconds*1000000000u;
    glass_trace.hz=hz;glass_trace.protocol=protocol;snprintf(glass_trace.theme,sizeof(glass_trace.theme),"%s",theme);snprintf(glass_trace.control,sizeof(glass_trace.control),"%s",glass_trace_control());glass_trace.active=true;
    pthread_mutex_unlock(&glass_trace.lock);
    fprintf(stderr,"[recovery-ui:glass-trace] begin run=%llu seconds=%u rows=%u theme=%s hz=%u protocol=%08x\n",(unsigned long long)now,seconds,GLASS_TRACE_ROWS,theme,hz,protocol);return true;
}
static void glass_trace_finish(const char*reason){
    if(!glass_trace.active)return;
    /* The append callback runs before presenter.busy is cleared. Drain it before detaching RAM. */
    present_sync();pthread_mutex_lock(&glass_trace.lock);glass_trace.active=false;
    GlassTraceRow*rows=glass_trace.rows;size_t count=glass_trace.count,overflow=glass_trace.overflow;glass_trace.rows=NULL;
    uint64_t ended=glass_trace_ns(),issued=glass_trace.issued,run=glass_trace.run;pthread_mutex_unlock(&glass_trace.lock);
    char path[1120];snprintf(path,sizeof(path),"%s-%llu.csv",glass_trace.control,(unsigned long long)run);FILE*f=fopen(path,"wx");bool saved=f!=NULL;
    if(f){
        fputs("run,number,gpu_serial,frame_kind,light_only,light_source,imu_generation,imu_seq,imu_sample_ns,imu_observed_ns,imu_apply_ns,accel_x_raw,accel_y_raw,accel_z_raw,accel_scale,illuminance_raw,lux_scale,up_x,up_y,up_z,azimuth,elevation,power,cycle_begin_ns,cpu_begin_ns,cpu_end_ns,cpu_thread_ns,submit_ns,reply_ns,gpu_upload_us,gpu_draw_wall_us,helper_cpu_us,gpu_timer_valid,gpu_ns,enqueue_begin_ns,enqueue_ns,dequeue_ns,vblank_wait_begin_ns,vblank_wait_end_ns,vblank_valid,vblank_sequence,vblank_clock,vblank_timestamp_ns,vblank_errno,copy_begin_ns,copy_end_ns,copy_thread_ns\n",f);
        for(size_t i=0;i<count;i++){
            const GlassTraceRow*r=&rows[i];const GlassFrameStamp*s=&r->frame;const MotionSampleStamp*m=&s->motion;const GlassVblankStamp*v=&r->vblank;
            fprintf(f,"%llu,%llu,%u,%u,%u,%s,%llu,%llu,%llu,%llu,%llu,%d,%d,%d,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,",
                (unsigned long long)s->run,(unsigned long long)s->number,s->serial,s->kind,s->light_only,glass_trace_source(s->light_source),
                (unsigned long long)m->generation,(unsigned long long)m->seq,(unsigned long long)m->sample_ns,(unsigned long long)m->observed_ns,(unsigned long long)m->apply_ns,
                m->raw[0],m->raw[1],m->raw[2],(double)m->accel_scale,(double)m->lux_raw,(double)m->lux_scale,(double)m->up[0],(double)m->up[1],(double)m->up[2],(double)s->az,(double)s->el,(double)s->power);
            fprintf(f,"%llu,%llu,%llu,%llu,%llu,%llu,%u,%u,%u,%u,",
                (unsigned long long)s->cpu.cycle_begin_ns,(unsigned long long)s->cpu.begin_ns,(unsigned long long)s->cpu.end_ns,(unsigned long long)s->cpu.thread_cpu_ns,
                (unsigned long long)s->submit_ns,(unsigned long long)s->reply_ns,s->upload_us,s->draw_wall_us,s->helper_cpu_us,s->gpu_timer_valid);
            if(s->gpu_timer_valid)fprintf(f,"%llu",(unsigned long long)s->gpu_ns);
            fprintf(f,",%llu,%llu,%llu,%llu,%llu,%u,%u,%u,%llu,%d,%llu,%llu,%llu\n",
                (unsigned long long)s->enqueue_begin_ns,(unsigned long long)s->enqueue_ns,(unsigned long long)s->dequeue_ns,(unsigned long long)v->wait_begin_ns,(unsigned long long)v->wait_end_ns,
                v->valid,v->sequence,v->clock_kind,(unsigned long long)v->timestamp_ns,v->error,(unsigned long long)r->copy_begin_ns,(unsigned long long)r->copy_end_ns,(unsigned long long)r->copy_thread_cpu_ns);
        }
        if(ferror(f))saved=false;
        if(fclose(f))saved=false;
    }
    char meta[1130];snprintf(meta,sizeof(meta),"%s.json",path);FILE*j=fopen(meta,"wx");
    if(j){fprintf(j,"{\"schema\":1,\"run\":%llu,\"end_ns\":%llu,\"reason\":\"%s\",\"issued\":%llu,\"completed_copy_rows\":%zu,\"overflow\":%zu,\"not_completed_in_trace\":%llu,\"csv_saved\":%s,\"mode_hz\":%u,\"theme\":\"%s\",\"protocol\":%u,\"measurement\":\"DRM vblank before framebuffer copy and completed copy; not page-flip or proven scanout\"}\n",
        (unsigned long long)run,(unsigned long long)ended,reason,(unsigned long long)issued,count,overflow,(unsigned long long)(issued>count?issued-count:0),saved?"true":"false",glass_trace.hz,glass_trace.theme,glass_trace.protocol);fclose(j);}
    fprintf(stderr,"[recovery-ui:glass-trace] end run=%llu completed_copies=%zu issued=%llu overflow=%zu csv_saved=%d path=%s; scanout_completion_not_measured=1\n",(unsigned long long)run,count,(unsigned long long)issued,overflow,saved,path);free(rows);
}
static void glass_trace_tick(bool device,unsigned int hz,const char*theme,unsigned int protocol){
    if(!device)return;
    uint64_t now=glass_trace_ns();
    if(glass_trace.active&&now>=glass_trace.until_ns)glass_trace_finish("duration");
    if(now-glass_trace.checked_ns<1000000000u)return;
    glass_trace.checked_ns=now;int fd=open(glass_trace_control(),O_RDONLY|O_CLOEXEC|O_NONBLOCK|O_NOFOLLOW);if(fd<0)return;
    struct stat st;bool regular=fstat(fd,&st)==0&&S_ISREG(st.st_mode)&&st.st_size<64;char text[64]={0};ssize_t got=regular?read(fd,text,sizeof(text)-1):-1;close(fd);if(!regular||got<=0)return;
    unsigned int seconds=0;char extra;int n=sscanf(text,"%u %c",&seconds,&extra);(void)unlink(glass_trace_control());
    if(n!=1||seconds>120u)return;
    if(glass_trace.active){if(!seconds)glass_trace_finish("cancelled");return;}
    if(seconds)(void)glass_trace_begin(seconds,hz,theme,protocol);
}
#endif
