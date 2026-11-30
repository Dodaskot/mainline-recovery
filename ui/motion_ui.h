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
 * A22X_RECOVERY_SENSORS names a folder with accel/ and light/ for tests. */
#ifndef A22X_MOTION_UI_H
#define A22X_MOTION_UI_H
#include <sys/eventfd.h>
#include <poll.h>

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
    bool found,light_found,started;char accel[PATH_LEN],light[PATH_LEN];float mount[9],lux_scale;
    int buffer;bool big_endian;  /* the accelerometer's buffer, open while it is read; its samples' byte order */
    pthread_t thread;pthread_mutex_t lock;int wake;  /* wake: an eventfd, readable when the thread has news */
    /* under the lock */
    bool on,quit;float up[3],lux;
}Motion;
static Motion motion={.buffer=-1,.wake=-1,.lock=PTHREAD_MUTEX_INITIALIZER,.mount={1,0,0,0,1,0,0,0,1},.lux_scale=1.f,.up={0,0,1},.lux=-1.f};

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
    if(motion.light_found&&motion_number(motion.light,"in_illuminance_scale",&v)&&v>0)motion.lux_scale=(float)v;
}
static inline void motion_unit(float*v){float l=sqrtf(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);if(l>1e-6f){v[0]/=l;v[1]/=l;v[2]/=l;}else{v[0]=v[1]=0.f;v[2]=1.f;}}
static inline float motion_angle(const float*a,const float*b){float c=a[0]*b[0]+a[1]*b[1]+a[2]*b[2];return acosf(c>1.f?1.f:(c<-1.f?-1.f:c))*57.29578f;}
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
static void*motion_main(void*unused){
    (void)unused;
    float up[3]={0,0,1},calm[3]={0,0,1},told_up[3]={0,0,1},lux=-1.f,told_power=-1.f;bool first=true,told=false,tried=false;uint64_t light_at=0,told_at=0;
    for(;;){
        pthread_mutex_lock(&motion.lock);bool on=motion.on,quit=motion.quit;pthread_mutex_unlock(&motion.lock);
        if(quit)break;
        if(!on){motion_buffer_stop();first=true;told=tried=false;usleep(400000);continue;}
        if(!tried){tried=true;if(motion_buffer_start())fprintf(stderr,"[recovery-ui:motion] buffer rate=%d\n",MOTION_RATE);}
        float news=MOTION_NEWS_DEG;
        if(motion.buffer>=0){
            /* the buffer: every sample as it comes */
            news=MOTION_NEWS_FINE_DEG;
            struct pollfd p={motion.buffer,POLLIN,0};
            if(poll(&p,1,250)>0){
                unsigned char data[6*32];ssize_t got=read(motion.buffer,data,sizeof(data));
                float take=1.f-expf(-1.f/((float)MOTION_RATE*MOTION_SETTLE_S)),slow=1.f-expf(-1.f/((float)MOTION_RATE*MOTION_CALM_S));
                for(ssize_t k=0;k+6<=got;k+=6){
                    int16_t v[3];for(int i=0;i<3;i++)v[i]=(int16_t)(motion.big_endian?(data[k+2*i]<<8|data[k+2*i+1]):(data[k+2*i+1]<<8|data[k+2*i]));
                    float s[3];motion_axes((float)v[0],(float)v[1],(float)v[2],s);
                    if(first){memcpy(up,s,sizeof(up));memcpy(calm,s,sizeof(calm));first=false;}
                    else{for(int i=0;i<3;i++){up[i]+=(s[i]-up[i])*take;calm[i]+=(s[i]-calm[i])*slow;}motion_unit(up);motion_unit(calm);}
                }
                if(got<0&&errno!=EAGAIN&&errno!=EINTR){motion_buffer_stop();}
            }
        }else{
            double x,y,z;
            if(motion_number(motion.accel,"in_accel_x_raw",&x)&&motion_number(motion.accel,"in_accel_y_raw",&y)&&motion_number(motion.accel,"in_accel_z_raw",&z)){
                float s[3];motion_axes((float)x,(float)y,(float)z,s);
                if(first){memcpy(up,s,sizeof(up));memcpy(calm,s,sizeof(calm));first=false;}
                else{for(int i=0;i<3;i++){up[i]+=(s[i]-up[i])*MOTION_SMOOTH;calm[i]+=(s[i]-calm[i])*MOTION_SMOOTH*.3f;}motion_unit(up);motion_unit(calm);}
            }
            usleep(MOTION_EVERY_US);
        }
        /* the room's light, once a second */
        uint64_t now=milliseconds();
        if(motion.light_found&&now-light_at>=1000u){light_at=now;double v;if(motion_number(motion.light,"in_illuminance_raw",&v)){float seen=(float)v*motion.lux_scale;lux=lux<0.f?seen:lux+(seen-lux)*.3f;}}
        float power=motion_power(lux);
        bool rest=told&&now-told_at>=MOTION_REST_MS&&motion_angle(up,calm)<MOTION_STILL_DEG&&motion_angle(calm,told_up)>MOTION_REST_DEG;
        if(!first&&(!told||rest||motion_angle(up,told_up)>news||fabsf(power-told_power)>=.05f)){
            /* still: where it is held (the slow smoothing); moving: where it is now */
            if(rest&&motion_angle(up,told_up)<=news)memcpy(up,calm,sizeof(up));
            memcpy(told_up,up,sizeof(up));told_power=power;told=true;told_at=now;
            pthread_mutex_lock(&motion.lock);memcpy(motion.up,up,sizeof(up));motion.lux=lux;pthread_mutex_unlock(&motion.lock);
            uint64_t one=1;if(write(motion.wake,&one,sizeof(one))<0){}
        }
    }
    motion_buffer_stop();
    return NULL;
}
/* Whether the light is to follow the phone now. */
static bool motion_wanted(const App*a){
    return a->glass_motion&&ui_effects==FX_MAX&&motion.started&&!(a->display_blank_known&&a->display_blanked)&&!a->soft_blanked;
}
/* The light as the settings and the phone's sensors make it now. */
static void motion_take(App*a){
    float up[3],lux;
    pthread_mutex_lock(&motion.lock);memcpy(up,motion.up,sizeof(up));lux=motion.lux;pthread_mutex_unlock(&motion.lock);
    float az,el;motion_light(up,glass_light.azimuth,glass_light.height,&az,&el);
    unsigned int before=glass_live.stamp;
    glass_live_set(az,el,glass_light.power*motion_power(lux));
    if(glass_live.stamp!=before){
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
    if(was&&!want){unsigned int before=glass_live.stamp;glass_live_set(glass_light.azimuth,glass_light.height,glass_light.power);if(glass_live.stamp!=before)a->dirty=true;}
}
static void motion_start(App*a){
    if(!a->device||a->preview||motion.started)return;
    motion_find();
    if(!motion.found)return;
    if(!getenv("A22X_RECOVERY_SENSORS"))motion_write("buffer/enable","0");  /* one left running by an interface that was killed */
    motion.wake=eventfd(0,EFD_NONBLOCK|EFD_CLOEXEC);
    if(motion.wake<0)return;
    if(pthread_create(&motion.thread,NULL,motion_main,NULL)){close(motion.wake);motion.wake=-1;return;}
    motion.started=true;
    fprintf(stderr,"[recovery-ui:motion] accelerometer=%s light=%s\n",motion.accel,motion.light_found?motion.light:"none");
}
/* The interface ends: the thread stops, and with it the accelerometer's buffer. */
static void motion_stop(void){
    if(!motion.started)return;
    pthread_mutex_lock(&motion.lock);motion.quit=true;pthread_mutex_unlock(&motion.lock);
    pthread_join(motion.thread,NULL);
    motion.started=false;
    if(motion.wake>=0){close(motion.wake);motion.wake=-1;}
}
#endif
