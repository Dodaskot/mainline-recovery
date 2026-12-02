/* SPDX-License-Identifier: MIT
 * Standalone regression tests for the production motion path. No device nodes are opened.
 * The optional thread exercise uses a private synthetic sysfs directory, never host/phone IIO.
 */
#define _GNU_SOURCE
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#define PATH_LEN 1024
#define FX_MAX 2
static int ui_effects=FX_MAX;
static bool gg_readable(void){return ui_effects==1;}
typedef struct {bool device,preview,glass_motion,display_blank_known,display_blanked,soft_blanked,dirty;uint64_t now,glass_light_at;}App;
static struct{bool ready;}gg;
static bool gg_mode,gg_synced,gg_light_dirty;
static struct{float azimuth,height,power;}glass_light={315.f,45.f,1.f};
static struct{float azimuth,height,height_exact,power,power_exact;unsigned int stamp;}glass_live;
static void copy(char*d,size_t n,const char*s){snprintf(d,n,"%s",s);}
static void glass_live_set(float az,float el,float power){
    az=fmodf(az,360.f);if(az<0)az+=360.f;
    if(fabsf(az-glass_live.azimuth)>.00001f||fabsf(el-glass_live.height_exact)>.00001f||fabsf(power-glass_live.power_exact)>.00001f)glass_live.stamp++;
    glass_live.azimuth=az;glass_live.height=glass_live.height_exact=el;glass_live.power=glass_live.power_exact=power;
}
#include "motion_ui.h"

static void put(const char*path,const char*text){FILE*f=fopen(path,"w");assert(f);assert(fputs(text,f)>=0);assert(!fclose(f));}
static void model_mount(void){float m[9]={-1,0,0,0,1,0,0,0,-1};memcpy(motion.mount,m,sizeof(m));motion.lux_scale=.1f;motion.accel_scale=.0005985504f;}
static void raw_tilt(float x_deg,float y_deg,int32_t*r){
    float x=x_deg*.01745329252f,y=y_deg*.01745329252f;
    float up[3]={sinf(x)*cosf(y),sinf(y),cosf(x)*cosf(y)};
    r[0]=(int32_t)lrintf(-16384.f*up[0]);r[1]=(int32_t)lrintf(16384.f*up[1]);r[2]=(int32_t)lrintf(-16384.f*up[2]);
}
static bool feed(MotionFilter*f,uint64_t k,const int32_t*r,float als){
    uint64_t ns=1000000000u+k*MOTION_REPLAY_STEP_NS;
    motion_filter_lux(f,als,ns/1000000u);
    MotionSampleStamp s=motion_stamp(MOTION_SOURCE_RAW_REPLAY,1,k+1,ns,ns,r,als);
    motion_filter_sample(f,(float)r[0],(float)r[1],(float)r[2],true,&s);
    return motion_filter_news(f,MOTION_NEWS_FINE_DEG,ns/1000000u,NULL);
}
static float circle_delta(float a,float b){float d=fmodf(a-b+540.f,360.f)-180.f;return fabsf(d);}
static void deterministic_tests(void){
    model_mount();MotionFilter f;motion_filter_reset(&f);int32_t r[3];unsigned int changes=0;
    for(uint64_t k=0;k<1000;k++){raw_tilt(0,0,r);r[0]+=(int32_t)((k*13u)%11u)-5;r[1]+=(int32_t)((k*7u)%11u)-5;if(feed(&f,k,r,1000))changes++;}
    assert(changes==1);assert(motion_angle(f.up,(float[3]){0,0,1})<.02f);
    float settle[2][3];float max_step=0.f;unsigned int moving=0;
    for(int side=0;side<2;side++){
        motion_filter_reset(&f);float previous[3]={0,0,1};uint64_t k=0;
        for(;k<200;k++){raw_tilt(0,0,r);feed(&f,k,r,1000);}
        for(int j=0;j<400;j++,k++){
            float angle=(side?-30.f:30.f)*sinf((float)j*3.1415926536f/400.f);raw_tilt(angle,0,r);
            if(feed(&f,k,r,1000))moving++;
            float step=motion_angle(f.up,previous);if(step>max_step)max_step=step;memcpy(previous,f.up,sizeof(previous));
        }
        for(int j=0;j<400;j++,k++){raw_tilt(10,0,r);feed(&f,k,r,1000);}
        memcpy(settle[side],f.told_up,sizeof(f.told_up));
        raw_tilt(10,0,r);float expected[3];motion_axes((float)r[0],(float)r[1],(float)r[2],expected);assert(motion_angle(f.told_up,expected)<.08f);
        for(int j=0;j<500;j++,k++){raw_tilt(0,0,r);feed(&f,k,r,1000);}
        assert(motion_angle(f.told_up,(float[3]){0,0,1})<.06f);
    }
    assert(motion_angle(settle[0],settle[1])<.08f);assert(max_step<.3f);assert(moving>150);
    /* The same mount/filter step is used by IIO. Only provenance differs. */
    MotionFilter iio;motion_filter_reset(&f);motion_filter_reset(&iio);
    for(uint64_t k=0;k<600;k++){
        raw_tilt(30.f*sinf((float)k*.02f),15.f*cosf((float)k*.013f),r);
        uint64_t ns=1000000000u+k*MOTION_REPLAY_STEP_NS;
        MotionSampleStamp s=motion_stamp(MOTION_SOURCE_IIO,2,k+1,0,ns,r,1000);
        motion_filter_lux(&iio,1000,ns/1000000u);motion_filter_sample(&iio,(float)r[0],(float)r[1],(float)r[2],true,&s);
        bool a=motion_filter_news(&iio,MOTION_NEWS_FINE_DEG,ns/1000000u,NULL),b=feed(&f,k,r,1000);
        assert(a==b&&!memcmp(f.up,iio.up,sizeof(f.up))&&!memcmp(f.calm,iio.calm,sizeof(f.calm)));
    }
    /* Crossing 0/360 in the production light transform stays circularly continuous. */
    motion_filter_reset(&f);float previous_az=0;float max_wrap=0;bool crossed=false;
    for(uint64_t k=0;k<800;k++){
        raw_tilt(6.f*sinf((float)k*.008f),0,r);feed(&f,k,r,1000);
        float az,el;motion_light(f.up,0,45,&az,&el);assert(isfinite(az)&&isfinite(el));
        if(k){float step=circle_delta(az,previous_az);if(step>max_wrap)max_wrap=step;if(fabsf(az-previous_az)>300.f)crossed=true;}previous_az=az;
    }
    assert(crossed&&max_wrap<.3f);
    float flat[3]={0,0,1},az0,el0;motion_light(flat,0,45,&az0,&el0);
    for(int j=-2;j<=2;j++){float az,el;motion_light(flat,360.f*j,45,&az,&el);assert(circle_delta(az,az0)<.001f&&fabsf(el-el0)<.001f);}
    motion_filter_reset(&f);float old_power=.8f;
    for(uint64_t k=0;k<1000;k++){raw_tilt(0,0,r);feed(&f,k,r,k<100?0:200000);float p=motion_power(f.lux);assert(p>=old_power-.00001f&&p<=1.25001f);old_power=p;}
    assert(old_power>1.2f);
    /* The applied stamp names the exact sample passed through motion_light, not the next IMU sample. */
    motion.apply_trace=tmpfile();assert(motion.apply_trace);
    App a={.glass_motion=true,.now=123};memcpy(motion.up,f.told_up,sizeof(motion.up));motion.lux=f.lux;motion.sample=f.told_sample;motion_take(&a);
    MotionSampleStamp applied=motion_frame_source();assert(applied.seq==f.told_sample.seq&&applied.sample_ns==f.told_sample.sample_ns&&applied.apply_ns>0);
    fclose(motion.apply_trace);motion.apply_trace=NULL;
    printf("{\"deterministic\":\"pass\",\"rest_publications\":%u,\"moving_publications\":%u,\"max_step_deg\":%.6f,\"max_wrap_step_deg\":%.6f,\"return_difference_deg\":%.6f,\"iio_replay_filter_equal\":true}\n",changes,moving,(double)max_step,(double)max_wrap,(double)motion_angle(settle[0],settle[1]));
}
static void make_csv(const char*path,unsigned int count){
    FILE*f=fopen(path,"w");assert(f);fputs("t_us,accel_x_raw,accel_y_raw,accel_z_raw,illuminance_raw\n",f);
    for(unsigned int k=0;k<count;k++){int32_t raw[3];raw_tilt(20.f*sinf((float)k*.03f),0,raw);fprintf(f,"%u,%d,%d,%d,1000\n",k*10000u,raw[0],raw[1],raw[2]);}assert(!fclose(f));
}
static void parser_tests(const char*dir){
    char p[PATH_LEN];snprintf(p,sizeof(p),"%s/input.csv",dir);make_csv(p,20);MotionReplay r={0};copy(r.input,sizeof(r.input),p);assert(motion_replay_load(&r)&&r.count==20);free(r.samples);
    const char*bad[]={
        "t_us,accel_x_raw,accel_y_raw,accel_z_raw,illuminance_raw\n0,0,0,-16384,100\n9999,0,0,-16384,100\n",
        "t_us,accel_x_raw,accel_y_raw,accel_z_raw,illuminance_raw\n0,0,0,-16384,100\n10000,0,0,-32769,100\n",
        "t_us,accel_x_raw,accel_y_raw,accel_z_raw,illuminance_raw\n0,0,0,-16384,100\n10000,0,0,-16384,nan\n",
        "t_us,accel_x_raw,accel_y_raw,accel_z_raw,illuminance_raw\n0,0,0,-16384,100\n10000,0,0,-16384,100,junk\n",
        "t_us,accel_x_raw,accel_y_raw,accel_z_raw,illuminance_raw\n0,0,0,-16384,100\n10000,0,0,0,100\n"};
    for(size_t i=0;i<sizeof(bad)/sizeof(bad[0]);i++){put(p,bad[i]);memset(&r,0,sizeof(r));copy(r.input,sizeof(r.input),p);assert(!motion_replay_load(&r)&&!r.samples);}
    make_csv(p,MOTION_REPLAY_MAX+1);memset(&r,0,sizeof(r));copy(r.input,sizeof(r.input),p);assert(!motion_replay_load(&r));
    char fifo[PATH_LEN];snprintf(fifo,sizeof(fifo),"%s/fifo",dir);assert(!mkfifo(fifo,0600));assert(!motion_regular(fifo,1024,NULL));unlink(fifo);
    puts("{\"raw_csv_parser\":\"pass\",\"rejected_cases\":7}");
}
static void pump(App*a,unsigned int ms){
    uint64_t until=motion_ns()+(uint64_t)ms*1000000u;
    while(motion_ns()<until){struct pollfd p={motion.wake,POLLIN,0};a->now=motion_ns()/1000000u;if(poll(&p,1,3)>0)motion_apply(a);}
}
static MotionSource current_source(void){pthread_mutex_lock(&motion.lock);MotionSource s=motion.sample.source;pthread_mutex_unlock(&motion.lock);return s;}
static void thread_tests(const char*dir){
    char p[PATH_LEN],csv[PATH_LEN],control[PATH_LEN];snprintf(p,sizeof(p),"%s/accel",dir);assert(!mkdir(p,0700));snprintf(p,sizeof(p),"%s/light",dir);assert(!mkdir(p,0700));
    const char*names[]={"accel/in_accel_x_raw","accel/in_accel_y_raw","accel/in_accel_z_raw","accel/mount_matrix","accel/in_accel_scale","light/in_illuminance_raw","light/in_illuminance_scale"};
    const char*values[]={"0\n","0\n","-16384\n","-1, 0, 0; 0, 1, 0; 0, 0, -1\n","0.0005985504\n","1000\n","0.1\n"};
    for(size_t i=0;i<sizeof(names)/sizeof(names[0]);i++){snprintf(p,sizeof(p),"%s/%s",dir,names[i]);put(p,values[i]);}
    snprintf(csv,sizeof(csv),"%s/thread.csv",dir);snprintf(control,sizeof(control),"%s/control",dir);
    assert(!setenv("A22X_RECOVERY_SENSORS",dir,1));assert(!setenv("A22X_RECOVERY_IMU_CONTROL",control,1));
    App a={.device=true,.glass_motion=true};motion_start(&a);assert(motion.started);motion_tick(&a);pump(&a,500);assert(current_source()==MOTION_SOURCE_SYSFS);
    make_csv(csv,100);put(control,csv);pump(&a,600);assert(current_source()==MOTION_SOURCE_RAW_REPLAY);MotionSampleStamp seen=motion_frame_source();assert(seen.source==MOTION_SOURCE_RAW_REPLAY&&seen.sample_ns>0&&seen.observed_ns>=seen.sample_ns&&seen.apply_ns>=seen.observed_ns);
    pump(&a,1000);assert(access(control,F_OK)&&current_source()==MOTION_SOURCE_SYSFS);
    make_csv(csv,200);put(control,csv);pump(&a,600);assert(current_source()==MOTION_SOURCE_RAW_REPLAY);assert(!unlink(control));pump(&a,300);assert(current_source()==MOTION_SOURCE_SYSFS);
    make_csv(csv,200);put(control,csv);pump(&a,400);assert(current_source()==MOTION_SOURCE_RAW_REPLAY);a.display_blank_known=a.display_blanked=true;motion_tick(&a);assert(motion_frame_source().source==MOTION_SOURCE_NONE);pump(&a,100);assert(access(control,F_OK));
    a.display_blanked=false;motion_tick(&a);pump(&a,500);assert(current_source()==MOTION_SOURCE_SYSFS);motion_stop();assert(!motion.started);
    puts("{\"thread_replay\":\"pass\",\"completion_resumes_sensor\":true,\"cancel_resumes_sensor\":true,\"sleep_cancels_replay\":true,\"sensor_fixture\":\"sysfs\",\"physical_iio\":false}");
}
int main(int argc,char**argv){
    deterministic_tests();char temp[]="/tmp/a22x-raw-imu-XXXXXX";char*dir=mkdtemp(temp);assert(dir);parser_tests(dir);
    if(argc>1&&!strcmp(argv[1],"--thread"))thread_tests(dir);
    printf("{\"artifacts\":\"%s\"}\n",dir);return 0;
}
