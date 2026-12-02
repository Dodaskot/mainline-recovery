/* SPDX-License-Identifier: MIT — the glass's light turned by how the phone is held (2026-11-28, the owner: «the light's
 * angle changing with how the phone is held, and the light sensor, to simulate the light and where it is»).
 *
 * The light of the glass (its direction and height are settings) stays where it is in the room: when the phone is
 * tilted, the light turns in the phone's own frame exactly as "up" does there, and "up" is what the accelerometer
 * shows while the phone is held still. The settings' light is the light of a phone that lies flat, its screen up: so
 * the light is the settings' light turned by the turn from straight out of the screen to "up" as it is now. (At
 * first the rest position was a slow average of how the phone was held; the owner, the same day: «the movement is
 * calibrated wrongly, the phone lies flat»: after it had been tilted, a phone laid flat showed the light elsewhere
 * for half a minute.) A large tilt turns the light less and less, MOTION_MOST_DEG at most: glass that swings makes
 * one dizzy. The turn about the vertical cannot be told from gravity and is left out. The light sensor makes the
 * light a little stronger in a bright room and weaker in a dark one.
 *
 * The sensors are the kernel's IIO devices (/sys/bus/iio/devices): the first with in_accel_x_raw, the first with
 * in_illuminance_raw; the accelerometer's mount matrix turns its axes into the phone's (x to the right of the screen,
 * y to its top, z out of it). A thread reads them only while the light is wanted (the maximum's glass, the setting
 * on, the screen lit), smooths what it reads (a hand trembles, and glass that trembles looks broken) and wakes the
 * interface only when the light would move: a phone that lies on a table costs no frame.
 *
 * The light moves with every frame of the screen, 90 times a second at 90 Hz and 60 at 60 (the owner, the same day:
 * «the light updated 90 times, as the refresh rate is, and 60 when it is 60»): the accelerometer is read through its
 * IIO buffer, a hundred samples a second in one cheap read each (three reads of its values through sysfs take 3 ms),
 * and the interface draws a frame for each change it hears of, as fast as the page shown can be drawn. Where the
 * buffer cannot be had, the values are read eleven times a second and the light moves in those steps.
 * A22X_RECOVERY_SENSORS names a folder with accel/ and light/ for the slow-path tests.
 * For a bounded 100 Hz raw test, put the absolute CSV path in /run/a22x-recovery/imu-replay.
 * Its columns are t_us,accel_x_raw,accel_y_raw,accel_z_raw,illuminance_raw; t_us starts at zero
 * and increases by 10000. The real mount matrix/scales and the IIO filter are retained. Removing
 * the marker cancels it; completion/cancellation returns to IIO. Nothing is injected by default. */
#ifndef A22X_MOTION_UI_H
#define A22X_MOTION_UI_H
#include <sys/eventfd.h>
#include <poll.h>
#include "motion_sample.h"

#define MOTION_EVERY_US 90000          /* between two readings through sysfs */
#define MOTION_SMOOTH .35f             /* how much of such a reading is taken: about a fifth of a second */
#define MOTION_RATE 100                /* the buffer's samples a second: no fewer than the screen's frames */
#define MOTION_SETTLE_S .09f           /* over how long the buffer's samples are smoothed */
#define MOTION_MOST_DEG 42.f           /* the light is turned by this much at most, however far the phone is tilted */
#define MOTION_NEWS_DEG 1.5f           /* the interface hears of a turn this large, read through sysfs */
#define MOTION_NEWS_FINE_DEG .3f       /* and of one this small from the buffer: its noise at rest, smoothed, is a tenth of it */
/* A turn smaller than that is told too, once the phone is still: where it is held then, smoothed over MOTION_CALM_S
   (CALM; the quick smoothing's noise is as large as such a turn, and told four times a second it made the light tremble
   3.7 times a second on a phone lying still, measured). So the light comes to rest where the phone is held, whichever
   way it was turned there, and not anywhere within the news' width of it (2026-11-30, the owner's goal: «no
   hysteresis»). The light's strength is told as before, in steps of 0.05 (the light sensor in a dark room steps by
   more than half of that). */
#define MOTION_REST_DEG .05f
#define MOTION_CALM_S .5f
#define MOTION_STILL_DEG .15f          /* the quick and the slow smoothing agree this closely: the phone is still */
#define MOTION_REST_MS 250u

typedef struct{
    bool found,light_found,started;char accel[PATH_LEN],light[PATH_LEN];float mount[9],lux_scale,accel_scale;
    int buffer;bool big_endian;  /* the accelerometer's buffer, open while it is read; its samples' byte order */
    pthread_t thread;pthread_mutex_t lock;int wake;  /* wake: an eventfd, readable when the thread has news */
    /* under the lock */
    bool on,quit;float up[3],lux;MotionSampleStamp sample;
    bool trace_retired;FILE*apply_trace; /* replay only; written/closed while holding lock */
}Motion;
static Motion motion={.buffer=-1,.wake=-1,.lock=PTHREAD_MUTEX_INITIALIZER,.mount={1,0,0,0,1,0,0,0,1},.lux_scale=1.f,.up={0,0,1},.lux=-1.f};
static MotionSampleStamp motion_applied;static unsigned int motion_applied_light_stamp;
/* A direct light/settings override is not an IMU sample merely because one was applied earlier. */
static MotionSampleStamp motion_frame_source(void){return motion_applied_light_stamp==glass_live.stamp?motion_applied:(MotionSampleStamp){0};}
static uint64_t motion_ns(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000000000u+(uint64_t)t.tv_nsec;}

/* Whether the file NAME of FOLDER is there to be read. A sensor is known by its files, not by reading them: while its
   buffer runs its values cannot be read through sysfs (EBUSY), and an interface that was killed leaves the buffer
   running (2026-11-28, on the phone: after a restart of the interface «No motion sensor found»). */
static bool motion_has(const char*folder,const char*name){
    char path[PATH_LEN+64];snprintf(path,sizeof(path),"%s/%s",folder,name);
    return access(path,R_OK)==0;
}
static bool motion_number(const char*folder,const char*name,double*out){
    char path[PATH_LEN+64];snprintf(path,sizeof(path),"%s/%s",folder,name);
    FILE*f=fopen(path,"r");if(!f)return false;
    int got=fscanf(f,"%lf",out);fclose(f);return got==1;
}
/* The sensors' folders, the accelerometer's mount matrix and the light sensor's scale. */
static void motion_find(void){
    motion.found=motion.light_found=false;motion.accel[0]=motion.light[0]=0;
    static const float identity[9]={1,0,0,0,1,0,0,0,1};memcpy(motion.mount,identity,sizeof(identity));motion.lux_scale=1.f;motion.accel_scale=0.f;
    const char*named=getenv("A22X_RECOVERY_SENSORS");double v;
    for(int n=0;n<16;n++){
        char folder[PATH_LEN];
        if(named){if(n>1)break;snprintf(folder,sizeof(folder),"%s/%s",named,n?"light":"accel");}
        else snprintf(folder,sizeof(folder),"/sys/bus/iio/devices/iio:device%d",n);
        if(!motion.found&&motion_has(folder,"in_accel_x_raw")&&motion_has(folder,"in_accel_y_raw")&&motion_has(folder,"in_accel_z_raw")){copy(motion.accel,sizeof(motion.accel),folder);motion.found=true;}
        if(!motion.light_found&&motion_has(folder,"in_illuminance_raw")){copy(motion.light,sizeof(motion.light),folder);motion.light_found=true;}
    }
    if(motion.found){
        /* "-1, 0, 0; 0, 1, 0; 0, 0, -1": the rows of the matrix from the sensor's axes to the phone's */
        static const char*const names[]={"mount_matrix","in_mount_matrix","in_accel_mount_matrix"};
        for(size_t k=0;k<sizeof(names)/sizeof(names[0]);k++){
            char path[PATH_LEN+64],text[160]={0};snprintf(path,sizeof(path),"%s/%s",motion.accel,names[k]);
            FILE*f=fopen(path,"r");if(!f)continue;
            size_t got=fread(text,1,sizeof(text)-1,f);fclose(f);text[got]=0;
            float m[9];int count=0;char*at=text;
            while(count<9&&*at){char*end;float value=strtof(at,&end);if(end==at){at++;continue;}m[count++]=value;at=end;}
            if(count==9){memcpy(motion.mount,m,sizeof(m));break;}
        }
    }
    if(motion.found&&motion_number(motion.accel,"in_accel_scale",&v)&&isfinite(v)&&v>0)motion.accel_scale=(float)v;
    if(motion.light_found&&motion_number(motion.light,"in_illuminance_scale",&v)&&v>0)motion.lux_scale=(float)v;
}
static inline void motion_unit(float*v){float l=sqrtf(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);if(l>1e-6f){v[0]/=l;v[1]/=l;v[2]/=l;}else{v[0]=v[1]=0.f;v[2]=1.f;}}
static inline float motion_angle(const float*a,const float*b){
    /* atan2 keeps the small rest threshold meaningful; acos(dot) rounds small turns to zero. */
    float x=a[1]*b[2]-a[2]*b[1],y=a[2]*b[0]-a[0]*b[2],z=a[0]*b[1]-a[1]*b[0];
    return atan2f(sqrtf(x*x+y*y+z*z),a[0]*b[0]+a[1]*b[1]+a[2]*b[2])*57.29578f;
}
/* The light for a phone held so that "up" is UP (x to the right of the screen, y to its top, z out of it), the
   settings' light (AZIMUTH clockwise from the screen's top, HEIGHT above the panel, degrees) being that of a phone
   lying flat: the light turned as up is turned from straight out of the screen; a small tilt turns it as far, a
   large one less and less, MOTION_MOST_DEG at most. */
static void motion_light(const float*up,float azimuth,float height,float*az_out,float*el_out){
    float a=azimuth*.01745329f,e=height*.01745329f;
    float L[3]={sinf(a)*cosf(e),cosf(a)*cosf(e),sinf(e)};
    /* the turn from (0, 0, 1) to up: about (0, 0, 1) x up */
    float k[3]={-up[1],up[0],0.f},s=sqrtf(k[0]*k[0]+k[1]*k[1]),c=up[2];
    if(s>1e-4f){
        float most=MOTION_MOST_DEG*.01745329f,turn=most*tanhf(atan2f(s,c)/most);
        float st=sinf(turn),ct=cosf(turn);
        k[0]/=s;k[1]/=s;
        float cross[3]={k[1]*L[2]-k[2]*L[1],k[2]*L[0]-k[0]*L[2],k[0]*L[1]-k[1]*L[0]},along=k[0]*L[0]+k[1]*L[1]+k[2]*L[2];
        float R[3];for(int i=0;i<3;i++)R[i]=L[i]*ct+cross[i]*st+k[i]*along*(1.f-ct);
        memcpy(L,R,sizeof(L));
    }
    float az=atan2f(L[0],L[1])*57.29578f;if(az<0.f)az+=360.f;
    *az_out=az;*el_out=asinf(L[2]>1.f?1.f:(L[2]<-1.f?-1.f:L[2]))*57.29578f;
}
/* How much stronger or weaker the room's light makes the glass's: 0.8 in the dark, 1.25 in daylight. */
static float motion_power(float lux){
    if(lux<0.f)return 1.f;
    float t=log10f(1.f+lux)/3.6f;if(t>1.f)t=1.f;
    return .8f+.45f*t;
}
static bool motion_write(const char*name,const char*value){
    char path[PATH_LEN+96];snprintf(path,sizeof(path),"%s/%s",motion.accel,name);
    int fd=open(path,O_WRONLY|O_CLOEXEC);if(fd<0)return false;
    ssize_t n=write(fd,value,strlen(value));close(fd);return n==(ssize_t)strlen(value);
}
/* The accelerometer's buffer: its three values alone, MOTION_RATE times a second, each sample handed over at once. */
static void motion_buffer_stop(void){
    if(motion.buffer<0)return;
    close(motion.buffer);motion.buffer=-1;
    motion_write("buffer/enable","0");
    motion_write("scan_elements/in_accel_x_en","0");motion_write("scan_elements/in_accel_y_en","0");motion_write("scan_elements/in_accel_z_en","0");
}
static bool motion_buffer_start(void){
    if(motion.buffer>=0)return true;
    if(getenv("A22X_RECOVERY_SENSORS"))return false;  /* a test's folder has no buffer */
    /* 16-bit samples of either byte order are understood; the three values come first in a sample */
    char path[PATH_LEN+96],type[32]={0};snprintf(path,sizeof(path),"%s/scan_elements/in_accel_x_type",motion.accel);
    FILE*f=fopen(path,"r");if(!f)return false;
    if(!fgets(type,sizeof(type),f))type[0]=0;
    fclose(f);
    if(strncmp(type,"be:s16/16>>0",12)&&strncmp(type,"le:s16/16>>0",12))return false;
    motion.big_endian=type[0]=='b';
    motion_write("buffer/enable","0");
    motion_write("scan_elements/in_temp_en","0");motion_write("scan_elements/in_timestamp_en","0");
    if(!motion_write("scan_elements/in_accel_x_en","1")||!motion_write("scan_elements/in_accel_y_en","1")||!motion_write("scan_elements/in_accel_z_en","1"))return false;
    char rate[16];snprintf(rate,sizeof(rate),"%d",MOTION_RATE);motion_write("sampling_frequency",rate);
    motion_write("buffer/length","64");motion_write("buffer/watermark","1");
    if(!motion_write("buffer/enable","1")){motion_buffer_stop();return false;}
    const char*name=strrchr(motion.accel,'/');snprintf(path,sizeof(path),"/dev/%s",name?name+1:motion.accel);
    motion.buffer=open(path,O_RDONLY|O_NONBLOCK|O_CLOEXEC);
    if(motion.buffer<0){motion_write("buffer/enable","0");return false;}
    return true;
}
/* A reading of the accelerometer into "up", in the phone's axes, a unit vector. */
static void motion_axes(float x,float y,float z,float*s){
    const float*m=motion.mount;
    s[0]=m[0]*x+m[1]*y+m[2]*z;s[1]=m[3]*x+m[4]*y+m[5]*z;s[2]=m[6]*x+m[7]*y+m[8]*z;
    motion_unit(s);
}
/* IIO and the opt-in replay share these exact mount, smoothing, rest and publication steps.
   The replay contains sensor counts, never a prefiltered orientation or a light direction. */
typedef struct{
    float up[3],calm[3],told_up[3],lux,lux_raw,told_power;
    bool first,told,light_seen;uint64_t light_at,told_at;
    MotionSampleStamp last,told_sample;
}MotionFilter;
static void motion_filter_reset(MotionFilter*f){
    memset(f,0,sizeof(*f));f->up[2]=f->calm[2]=f->told_up[2]=1.f;f->first=true;f->lux=f->lux_raw=f->told_power=-1.f;
}
static void motion_filter_vector(MotionFilter*f,const float s[3],float take,float slow,const MotionSampleStamp*sample){
    if(f->first){memcpy(f->up,s,sizeof(f->up));memcpy(f->calm,s,sizeof(f->up));f->first=false;}
    else{for(int i=0;i<3;i++){f->up[i]+=(s[i]-f->up[i])*take;f->calm[i]+=(s[i]-f->calm[i])*slow;}motion_unit(f->up);motion_unit(f->calm);}
    f->last=*sample;memcpy(f->last.up,f->up,sizeof(f->up));
}
static void motion_filter_sample(MotionFilter*f,float x,float y,float z,bool buffered,const MotionSampleStamp*sample){
    float s[3];motion_axes(x,y,z,s);
    float take=buffered?1.f-expf(-1.f/((float)MOTION_RATE*MOTION_SETTLE_S)):MOTION_SMOOTH;
    float slow=buffered?1.f-expf(-1.f/((float)MOTION_RATE*MOTION_CALM_S)):MOTION_SMOOTH*.3f;
    motion_filter_vector(f,s,take,slow,sample);
}
/* Production ALS cadence and smoothing also apply to replay raw light counts. */
static bool motion_filter_lux(MotionFilter*f,float raw,uint64_t now){
    if(!isfinite(raw)||raw<0.f||(f->light_seen&&now-f->light_at<1000u))return false;
    f->light_at=now;f->light_seen=true;f->lux_raw=raw;float seen=raw*motion.lux_scale;
    f->lux=f->lux<0.f?seen:f->lux+(seen-f->lux)*.3f;return true;
}
static bool motion_filter_news(MotionFilter*f,float news,uint64_t now,bool*at_rest){
    float power=motion_power(f->lux);
    bool rest=f->told&&now-f->told_at>=MOTION_REST_MS&&motion_angle(f->up,f->calm)<MOTION_STILL_DEG&&motion_angle(f->calm,f->told_up)>MOTION_REST_DEG;
    if(at_rest)*at_rest=rest;
    if(f->first||(f->told&&!rest&&motion_angle(f->up,f->told_up)<=news&&fabsf(power-f->told_power)<.05f))return false;
    if(rest&&motion_angle(f->up,f->told_up)<=news)memcpy(f->up,f->calm,sizeof(f->up));
    memcpy(f->told_up,f->up,sizeof(f->up));f->told_power=power;f->told=true;f->told_at=now;
    f->told_sample=f->last;memcpy(f->told_sample.up,f->up,sizeof(f->up));return true;
}
static bool motion_publish(MotionFilter*f,float news,uint64_t now,bool*at_rest){
    if(!motion_filter_news(f,news,now,at_rest))return false;
    pthread_mutex_lock(&motion.lock);memcpy(motion.up,f->up,sizeof(f->up));motion.lux=f->lux;motion.sample=f->told_sample;pthread_mutex_unlock(&motion.lock);
    uint64_t one=1;if(motion.wake>=0&&write(motion.wake,&one,sizeof(one))<0){}return true;
}

#define MOTION_REPLAY_MAX 12000u       /* at most 120 seconds, exactly 100 Hz */
#define MOTION_REPLAY_STEP_NS 10000000u
#define MOTION_REPLAY_LATE_NS 50000000u /* a stalled producer invalidates the run; do not hide it by a catch-up burst */
typedef struct{int16_t raw[3];float light_raw;}MotionRawSample;
typedef struct{
    MotionRawSample*samples;size_t count,next;uint64_t generation,start_ns,max_jitter_ns;
    bool active;struct stat control_stat;char control[PATH_LEN],input[PATH_LEN],raw_path[PATH_LEN+80],apply_path[PATH_LEN+80];
    FILE*trace;
}MotionReplay;
static const char*motion_control_path(void){const char*p=getenv("A22X_RECOVERY_IMU_CONTROL");return p&&*p?p:"/run/a22x-recovery/imu-replay";}
static bool motion_same_control(const MotionReplay*r){
    struct stat s;return lstat(r->control,&s)==0&&S_ISREG(s.st_mode)&&s.st_dev==r->control_stat.st_dev&&s.st_ino==r->control_stat.st_ino
        &&s.st_size==r->control_stat.st_size&&s.st_mtim.tv_sec==r->control_stat.st_mtim.tv_sec&&s.st_mtim.tv_nsec==r->control_stat.st_mtim.tv_nsec;
}
/* Regular files only: an accidental FIFO must never stop the sensor thread. */
static FILE*motion_regular(const char*path,size_t limit,struct stat*st){
    int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return NULL;
    struct stat s;if(fstat(fd,&s)||!S_ISREG(s.st_mode)||s.st_size<0||(uint64_t)s.st_size>limit){close(fd);return NULL;}
    FILE*f=fdopen(fd,"r");if(!f){close(fd);return NULL;}if(st)*st=s;return f;
}
static bool motion_replay_load(MotionReplay*r){
    FILE*f=motion_regular(r->input,2u*1024u*1024u,NULL);if(!f)return false;
    char line[256];bool ok=fgets(line,sizeof(line),f)!=NULL;
    if(ok){line[strcspn(line,"\r\n")]=0;ok=!strcmp(line,"t_us,accel_x_raw,accel_y_raw,accel_z_raw,illuminance_raw");}
    if(ok){r->samples=calloc(MOTION_REPLAY_MAX,sizeof(*r->samples));ok=r->samples!=NULL;}
    while(ok&&fgets(line,sizeof(line),f)){
        unsigned long long t;long x,y,z;double light;char extra;
        if(r->count>=MOTION_REPLAY_MAX||sscanf(line,"%llu,%ld,%ld,%ld,%lf %c",&t,&x,&y,&z,&light,&extra)!=5
           ||t!=(unsigned long long)r->count*10000u||x<-32768||x>32767||y<-32768||y>32767||z<-32768||z>32767
           ||(!x&&!y&&!z)||!isfinite(light)||(light<0.0&&light!=-1.0)||light>1e9){ok=false;break;}
        MotionRawSample*s=&r->samples[r->count++];s->raw[0]=(int16_t)x;s->raw[1]=(int16_t)y;s->raw[2]=(int16_t)z;s->light_raw=(float)light;
    }
    if(ferror(f)||r->count<2)ok=false;
    fclose(f);
    if(!ok){free(r->samples);r->samples=NULL;r->count=0;}return ok;
}
static FILE*motion_trace_open(const char*path){
    int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);if(fd<0)return NULL;
    FILE*f=fdopen(fd,"w");if(!f)close(fd);return f;
}
static void motion_replay_finish(MotionReplay*r,const char*why){
    if(!r->active)return;
    pthread_mutex_lock(&motion.lock);
    /* The final publication can still be queued on the UI eventfd. Keep the
       descriptor with that generation until it is consumed or superseded. */
    motion.trace_retired=true;
    pthread_mutex_unlock(&motion.lock);
    if(r->trace)fclose(r->trace);
    if(motion_same_control(r))unlink(r->control);
    fprintf(stderr,"[recovery-ui:imu] replay end generation=%llu reason=%s delivered=%zu/%zu max_jitter_ns=%llu; returning to sensor source\n",
        (unsigned long long)r->generation,why,r->next,r->count,(unsigned long long)r->max_jitter_ns);
    free(r->samples);r->samples=NULL;r->trace=NULL;r->active=false;
}
static bool motion_replay_begin(MotionReplay*r){
    memset(r,0,sizeof(*r));copy(r->control,sizeof(r->control),motion_control_path());
    FILE*c=motion_regular(r->control,PATH_LEN+2,&r->control_stat);if(!c)return false;
    bool ok=fgets(r->input,sizeof(r->input),c)!=NULL;char tail[2];if(fgets(tail,sizeof(tail),c))ok=false;fclose(c);
    r->input[strcspn(r->input,"\r\n")]=0;ok=ok&&r->input[0]=='/'&&motion_replay_load(r);
    if(!ok){if(motion_same_control(r))unlink(r->control);fprintf(stderr,"[recovery-ui:imu] rejected raw replay: regular CSV, fixed 100 Hz, int16 axes, 2..12000 samples required\n");return false;}
    r->generation=motion_ns();r->start_ns=r->generation+MOTION_REPLAY_STEP_NS;
    snprintf(r->raw_path,sizeof(r->raw_path),"%s.raw-%llu.csv",r->input,(unsigned long long)r->generation);
    snprintf(r->apply_path,sizeof(r->apply_path),"%s.apply-%llu.csv",r->input,(unsigned long long)r->generation);
    r->trace=motion_trace_open(r->raw_path);FILE*apply=motion_trace_open(r->apply_path);
    if(!r->trace||!apply){if(r->trace)fclose(r->trace);if(apply)fclose(apply);free(r->samples);r->samples=NULL;if(motion_same_control(r))unlink(r->control);fprintf(stderr,"[recovery-ui:imu] rejected raw replay: trace files unavailable\n");return false;}
    fprintf(r->trace,"generation,seq,sample_ns,observed_ns,jitter_ns,source,accel_x_raw,accel_y_raw,accel_z_raw,accel_scale,illuminance_raw,lux_scale,up_x,up_y,up_z,calm_x,calm_y,calm_z,lux,power,als_consumed,published,rest\n");
    fprintf(apply,"generation,seq,sample_ns,observed_ns,apply_ns,azimuth,elevation,power,light_changed\n");
    pthread_mutex_lock(&motion.lock);
    if(motion.apply_trace)fclose(motion.apply_trace);
    motion.apply_trace=apply;motion.trace_retired=false;
    pthread_mutex_unlock(&motion.lock);
    r->active=true;motion_buffer_stop();
    fprintf(stderr,"[recovery-ui:imu] raw replay generation=%llu count=%zu rate=100 start_ns=%llu mount=%.0f,%.0f,%.0f;%.0f,%.0f,%.0f;%.0f,%.0f,%.0f raw_csv=%s apply_csv=%s\n",
        (unsigned long long)r->generation,r->count,(unsigned long long)r->start_ns,
        (double)motion.mount[0],(double)motion.mount[1],(double)motion.mount[2],(double)motion.mount[3],(double)motion.mount[4],(double)motion.mount[5],(double)motion.mount[6],(double)motion.mount[7],(double)motion.mount[8],r->raw_path,r->apply_path);
    return true;
}
static void motion_physical_lux(MotionFilter*f,uint64_t now){
    if(motion.light_found&&(!f->light_at||now-f->light_at>=1000u)){double v;if(motion_number(motion.light,"in_illuminance_raw",&v))motion_filter_lux(f,(float)v,now);}
}
static MotionSampleStamp motion_stamp(MotionSource source,uint64_t generation,uint64_t seq,uint64_t scheduled,uint64_t observed,const int32_t*raw,float light_raw){
    MotionSampleStamp s={.generation=generation,.seq=seq,.sample_ns=scheduled,.observed_ns=observed,.source=source,
        .accel_scale=motion.accel_scale,.lux_raw=light_raw,.lux_scale=motion.lux_scale};memcpy(s.raw,raw,sizeof(s.raw));return s;
}
static void*motion_main(void*unused){
    (void)unused;MotionFilter f;motion_filter_reset(&f);MotionReplay replay={0};bool tried=false;
    uint64_t control_at=0,generation=motion_ns(),seq=0;
    for(;;){
        pthread_mutex_lock(&motion.lock);bool on=motion.on,quit=motion.quit;pthread_mutex_unlock(&motion.lock);
        if(quit)break;
        if(!on){motion_replay_finish(&replay,"motion-disabled");motion_buffer_stop();motion_filter_reset(&f);tried=false;usleep(400000);continue;}
        uint64_t ns=motion_ns();
        if(replay.active&&!motion_same_control(&replay)){motion_replay_finish(&replay,"cancelled");motion_filter_reset(&f);tried=false;generation=motion_ns();seq=0;}
        if(!replay.active&&ns>=control_at){control_at=ns+200000000u;if(motion_replay_begin(&replay)){motion_filter_reset(&f);tried=false;}}
        if(replay.active){
            if(replay.next==replay.count){motion_replay_finish(&replay,"complete");motion_filter_reset(&f);tried=false;generation=motion_ns();seq=0;continue;}
            uint64_t scheduled=replay.start_ns+(uint64_t)replay.next*MOTION_REPLAY_STEP_NS;
            struct timespec due={(time_t)(scheduled/1000000000u),(long)(scheduled%1000000000u)};
            int wait;do{wait=clock_nanosleep(CLOCK_MONOTONIC,TIMER_ABSTIME,&due,NULL);}while(wait==EINTR);
            uint64_t seen=motion_ns(),jitter=seen>scheduled?seen-scheduled:0;
            pthread_mutex_lock(&motion.lock);on=motion.on;quit=motion.quit;pthread_mutex_unlock(&motion.lock);
            if(quit||!on||!motion_same_control(&replay))continue;
            if(jitter>replay.max_jitter_ns)replay.max_jitter_ns=jitter;
            if(wait||jitter>MOTION_REPLAY_LATE_NS){motion_replay_finish(&replay,wait?"clock-error":"deadline-missed");motion_filter_reset(&f);tried=false;generation=motion_ns();seq=0;continue;}
            MotionRawSample*s=&replay.samples[replay.next];int32_t raw[3]={s->raw[0],s->raw[1],s->raw[2]};
            bool als=motion_filter_lux(&f,s->light_raw,seen/1000000u);
            MotionSampleStamp stamp=motion_stamp(MOTION_SOURCE_RAW_REPLAY,replay.generation,replay.next+1,scheduled,seen,raw,s->light_raw);
            motion_filter_sample(&f,(float)raw[0],(float)raw[1],(float)raw[2],true,&stamp);
            bool rest=false,published=motion_publish(&f,MOTION_NEWS_FINE_DEG,seen/1000000u,&rest);
            fprintf(replay.trace,"%llu,%llu,%llu,%llu,%llu,raw-replay,%d,%d,%d,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%d,%d,%d\n",
                (unsigned long long)stamp.generation,(unsigned long long)stamp.seq,(unsigned long long)scheduled,(unsigned long long)seen,(unsigned long long)jitter,
                raw[0],raw[1],raw[2],(double)stamp.accel_scale,(double)s->light_raw,(double)stamp.lux_scale,
                (double)f.up[0],(double)f.up[1],(double)f.up[2],(double)f.calm[0],(double)f.calm[1],(double)f.calm[2],(double)f.lux,(double)motion_power(f.lux),als,published,rest);
            replay.next++;continue;
        }
        if(!tried){tried=true;if(motion_buffer_start())fprintf(stderr,"[recovery-ui:motion] buffer rate=%d\n",MOTION_RATE);}
        if(motion.buffer>=0){
            struct pollfd p={motion.buffer,POLLIN,0};int ready=poll(&p,1,250);
            uint64_t seen=motion_ns();motion_physical_lux(&f,seen/1000000u);
            if(ready>0){
                unsigned char data[6*32];ssize_t got=read(motion.buffer,data,sizeof(data));seen=motion_ns();
                for(ssize_t k=0;k+6<=got;k+=6){
                    int32_t raw[3];for(int i=0;i<3;i++)raw[i]=(int16_t)(motion.big_endian?(data[k+2*i]<<8|data[k+2*i+1]):(data[k+2*i+1]<<8|data[k+2*i]));
                    MotionSampleStamp stamp=motion_stamp(MOTION_SOURCE_IIO,generation,++seq,0,seen,raw,f.lux_raw);
                    motion_filter_sample(&f,(float)raw[0],(float)raw[1],(float)raw[2],true,&stamp);motion_publish(&f,MOTION_NEWS_FINE_DEG,seen/1000000u,NULL);
                }
                if(got<0&&errno!=EAGAIN&&errno!=EINTR)motion_buffer_stop();
            }
            motion_publish(&f,MOTION_NEWS_FINE_DEG,seen/1000000u,NULL);
        }else{
            double x,y,z;bool valid=motion_number(motion.accel,"in_accel_x_raw",&x)&&motion_number(motion.accel,"in_accel_y_raw",&y)&&motion_number(motion.accel,"in_accel_z_raw",&z);
            uint64_t seen=motion_ns();motion_physical_lux(&f,seen/1000000u);
            if(valid&&isfinite(x)&&isfinite(y)&&isfinite(z)&&fabs(x)<=32768.0&&fabs(y)<=32768.0&&fabs(z)<=32768.0){
                int32_t raw[3]={(int32_t)x,(int32_t)y,(int32_t)z};MotionSampleStamp stamp=motion_stamp(MOTION_SOURCE_SYSFS,generation,++seq,0,seen,raw,f.lux_raw);
                motion_filter_sample(&f,(float)x,(float)y,(float)z,false,&stamp);motion_publish(&f,MOTION_NEWS_DEG,seen/1000000u,NULL);
            }
            usleep(MOTION_EVERY_US);
        }
    }
    motion_replay_finish(&replay,"shutdown");motion_buffer_stop();return NULL;
}

/* Whether the light is to follow the phone now. */
static bool motion_wanted(const App*a){
    return a->glass_motion&&(ui_effects==FX_MAX||gg_readable())&&motion.started&&!(a->display_blank_known&&a->display_blanked)&&!a->soft_blanked;
}
/* The light as the settings and the phone's sensors make it now. */
static void motion_take(App*a){
    float up[3],lux;MotionSampleStamp sample;
    pthread_mutex_lock(&motion.lock);
    memcpy(up,motion.up,sizeof(up));lux=motion.lux;sample=motion.sample;
    if(sample.source==MOTION_SOURCE_RAW_REPLAY&&(!motion.apply_trace||
       (motion.trace_retired&&motion_applied.generation==sample.generation&&motion_applied.seq==sample.seq))){
        pthread_mutex_unlock(&motion.lock);return;
    }
    float az,el;motion_light(up,glass_light.azimuth,glass_light.height,&az,&el);
    unsigned int before=glass_live.stamp;
    glass_live_set(az,el,glass_light.power*motion_power(lux));
    /* The projected view can move even while a lamp is clamped at the
       horizon. Sensor publications already pass the motion filter. */
    bool view_changed=gg.ready&&gg_mode&&sample.source!=MOTION_SOURCE_NONE&&
        (fabsf(sample.up[0]-motion_applied.up[0])>.0001f||fabsf(sample.up[1]-motion_applied.up[1])>.0001f);
    sample.apply_ns=motion_ns();motion_applied=sample;motion_applied_light_stamp=glass_live.stamp;
    if(motion.apply_trace&&sample.source==MOTION_SOURCE_RAW_REPLAY)fprintf(motion.apply_trace,"%llu,%llu,%llu,%llu,%llu,%.9g,%.9g,%.9g,%d\n",
        (unsigned long long)sample.generation,(unsigned long long)sample.seq,(unsigned long long)sample.sample_ns,(unsigned long long)sample.observed_ns,(unsigned long long)sample.apply_ns,
        (double)glass_live.azimuth,(double)glass_live.height_exact,(double)glass_live.power_exact,glass_live.stamp!=before);
    if(motion.trace_retired&&motion.apply_trace){
        fclose(motion.apply_trace);motion.apply_trace=NULL;motion.trace_retired=false;
    }
    pthread_mutex_unlock(&motion.lock);
    if(glass_live.stamp!=before||view_changed){
        /* with the GPU's glass only the helper draws again (gg_light_dirty); else the page is drawn again */
        if(gg.ready&&gg_mode&&gg_synced)gg_light_dirty=true;else a->dirty=true;
        a->glass_light_at=a->now?a->now:1;  /* the frames' fast pace while it moves (loop_poll_timeout) */
        /* how often the light moved, noted once in fifteen seconds of moving: what the page shown lets it */
        static uint64_t since;static unsigned int moves;
        if(!since)since=a->now;
        moves++;
        if(a->now-since>=15000u){fprintf(stderr,"[recovery-ui:motion] light moves=%u in_ms=%llu azimuth=%.0f height=%.1f power=%.2f\n",moves,(unsigned long long)(a->now-since),(double)glass_live.azimuth,(double)glass_live.height,(double)glass_live.power);since=a->now;moves=0;}
    }
}
/* The thread has news. */
static void motion_apply(App*a){
    uint64_t drained;if(motion.wake>=0&&read(motion.wake,&drained,sizeof(drained))<0){}
    if(motion_wanted(a))motion_take(a);
}
/* Each turn of the loop: the thread reads the sensors only while the light is wanted; without it the light is the
   settings' again. */
static void motion_tick(App*a){
    if(!motion.started)return;
    bool want=motion_wanted(a);
    pthread_mutex_lock(&motion.lock);bool was=motion.on;motion.on=want;pthread_mutex_unlock(&motion.lock);
    if(was&&!want){
        unsigned int before=glass_live.stamp;
        bool had_view=gg.ready&&gg_mode&&motion_applied.source!=MOTION_SOURCE_NONE;
        glass_live_set(glass_light.azimuth,glass_light.height,glass_light.power);
        memset(&motion_applied,0,sizeof(motion_applied));
        if(glass_live.stamp!=before||had_view)a->dirty=true;
    }
}
static void motion_start(App*a){
    if(!a->device||a->preview||motion.started)return;
    motion_find();
    if(!motion.found)return;
    if(!getenv("A22X_RECOVERY_SENSORS"))motion_write("buffer/enable","0");  /* one left running by an interface that was killed */
    motion.wake=eventfd(0,EFD_NONBLOCK|EFD_CLOEXEC);
    if(motion.wake<0)return;
    pthread_mutex_lock(&motion.lock);motion.on=motion.quit=false;memset(&motion.sample,0,sizeof(motion.sample));pthread_mutex_unlock(&motion.lock);memset(&motion_applied,0,sizeof(motion_applied));
    if(pthread_create(&motion.thread,NULL,motion_main,NULL)){close(motion.wake);motion.wake=-1;return;}
    motion.started=true;
    fprintf(stderr,"[recovery-ui:motion] accelerometer=%s light=%s\n",motion.accel,motion.light_found?motion.light:"none");
}
/* The interface ends: the thread stops, and with it the accelerometer's buffer. */
static void motion_stop(void){
    if(!motion.started)return;
    pthread_mutex_lock(&motion.lock);motion.quit=true;pthread_mutex_unlock(&motion.lock);
    pthread_join(motion.thread,NULL);if(motion.apply_trace){fclose(motion.apply_trace);motion.apply_trace=NULL;motion.trace_retired=false;}
    motion.started=false;
    if(motion.wake>=0){close(motion.wake);motion.wake=-1;}
}
#ifdef MAINLINE_SHELL
#include "desktop_motion.h"
#endif
#endif
