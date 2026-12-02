#ifndef A22X_BATTERY_PROBE_H
#define A22X_BATTERY_PROBE_H
/* One process-lifetime worker. It owns only copied paths and raw readings, never App.
 * At most one unread result and one coalesced request exist. A slow sysfs read cannot
 * hold the main thread's mutex or grow a queue. The wake fd belongs to the worker
 * context until a completed stop; on a stop deadline the context must remain alive. */
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/eventfd.h>
#include <time.h>
#include <unistd.h>

enum { BATTERY_PROBE_PERIODIC=1u, BATTERY_PROBE_POWER=2u };
typedef struct {
    long capacity,current,uv,counted,whole;
    bool full,charging_status,online,kept;
    uint64_t sequence,request_ns,last_request_ns,sample_ns,read_end_ns,worker_cpu_ns;
    unsigned int reasons,requests;
    bool measured,cpu_valid;
} BatteryReading;
typedef void (*BatteryReader)(const char*folder,BatteryReading*out,void*data);
typedef struct {
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    pthread_t thread;
    int wake;
    bool started,stop,finished,abandoned,pending,ready,busy;
    uint64_t sequence;
    char folder[1024];
    BatteryReader reader;
    void*reader_data;
    BatteryReading request,result;
} BatteryProbe;
#define BATTERY_PROBE_INITIALIZER { .mutex=PTHREAD_MUTEX_INITIALIZER, .cond=PTHREAD_COND_INITIALIZER, .wake=-1 }

static uint64_t battery_probe_clock(clockid_t clock){
    struct timespec ts;
    if(clock_gettime(clock,&ts)||ts.tv_sec<0)return 0;
    return (uint64_t)ts.tv_sec*1000000000u+(uint64_t)ts.tv_nsec;
}
static void battery_probe_wake(int fd){
    uint64_t one=1;
    if(fd>=0)while(write(fd,&one,sizeof(one))<0&&errno==EINTR){}
}
static void battery_probe_drain(int fd){
    uint64_t value;
    if(fd>=0)while(read(fd,&value,sizeof(value))<0&&errno==EINTR){}
}
static void*battery_probe_main(void*data){
    BatteryProbe*w=data;
    for(;;){
        pthread_mutex_lock(&w->mutex);
        while(!w->stop&&(!w->pending||w->ready))pthread_cond_wait(&w->cond,&w->mutex);
        if(w->stop){
            /* The notification is nonblocking and precedes finished. A main thread
             * observing finished may close the fd without a late write racing it. */
            int abandoned_fd=-1;
            if(w->abandoned){abandoned_fd=w->wake;w->wake=-1;w->started=false;}
            else battery_probe_wake(w->wake);
            w->busy=false;w->finished=true;
            pthread_mutex_unlock(&w->mutex);
            if(abandoned_fd>=0)close(abandoned_fd);
            return NULL;
        }
        BatteryReading sample=w->request;
        char folder[sizeof(w->folder)];memcpy(folder,w->folder,sizeof(folder));
        BatteryReader reader=w->reader;void*reader_data=w->reader_data;
        sample.sequence=++w->sequence;w->pending=false;w->busy=true;
        pthread_mutex_unlock(&w->mutex);

        sample.sample_ns=battery_probe_clock(CLOCK_MONOTONIC);
        uint64_t cpu=sample.measured?battery_probe_clock(CLOCK_THREAD_CPUTIME_ID):0;
        reader(folder,&sample,reader_data); /* All sysfs/USB I/O is outside the mutex. */
        uint64_t cpu_end=sample.measured?battery_probe_clock(CLOCK_THREAD_CPUTIME_ID):0;
        sample.read_end_ns=battery_probe_clock(CLOCK_MONOTONIC);
        sample.cpu_valid=cpu&&cpu_end>=cpu;sample.worker_cpu_ns=sample.cpu_valid?cpu_end-cpu:0;

        pthread_mutex_lock(&w->mutex);w->busy=false;
        if(!w->stop){w->result=sample;w->ready=true;battery_probe_wake(w->wake);}
        pthread_mutex_unlock(&w->mutex);
    }
}
static bool battery_probe_start(BatteryProbe*w,const char*folder,BatteryReader reader,void*data){
    if(!folder||!reader||strlen(folder)>=sizeof(w->folder))return false;
    pthread_mutex_lock(&w->mutex);
    if(w->started){pthread_mutex_unlock(&w->mutex);return false;}
    int fd=eventfd(0,EFD_NONBLOCK|EFD_CLOEXEC);
    if(fd<0){pthread_mutex_unlock(&w->mutex);return false;}
    w->wake=fd;w->stop=w->finished=w->abandoned=w->pending=w->ready=w->busy=false;
    w->sequence=0;w->reader=reader;w->reader_data=data;
    memcpy(w->folder,folder,strlen(folder)+1);memset(&w->request,0,sizeof(w->request));
    pthread_attr_t attr;int error=pthread_attr_init(&attr);
    if(!error){
        error=pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED);
        size_t stack=128u*1024u;if(stack<(size_t)PTHREAD_STACK_MIN)stack=(size_t)PTHREAD_STACK_MIN;
        if(!error)error=pthread_attr_setstacksize(&attr,stack);
        if(!error)error=pthread_create(&w->thread,&attr,battery_probe_main,w);
        pthread_attr_destroy(&attr);
    }
    if(error){close(fd);w->wake=-1;pthread_mutex_unlock(&w->mutex);return false;}
    w->started=true;pthread_mutex_unlock(&w->mutex);return true;
}
static int battery_probe_fd(BatteryProbe*w){
    pthread_mutex_lock(&w->mutex);int fd=w->started&&!w->stop?w->wake:-1;
    pthread_mutex_unlock(&w->mutex);return fd;
}
/* POLLNVAL identifies a lost descriptor, not a descriptor we may close again:
 * its numeric slot can already belong to an unrelated file. */
static void battery_probe_invalid_wake(BatteryProbe*w){
    pthread_mutex_lock(&w->mutex);w->wake=-1;pthread_mutex_unlock(&w->mutex);
}
static bool battery_probe_request(BatteryProbe*w,unsigned int reasons,bool measured){
    uint64_t now=battery_probe_clock(CLOCK_MONOTONIC);
    pthread_mutex_lock(&w->mutex);
    if(!w->started||w->stop||w->finished){pthread_mutex_unlock(&w->mutex);return false;}
    if(!w->pending){memset(&w->request,0,sizeof(w->request));w->request.request_ns=now;w->pending=true;}
    w->request.last_request_ns=now;w->request.reasons|=reasons;w->request.measured|=measured;
    if(w->request.requests<UINT_MAX)w->request.requests++;
    pthread_cond_signal(&w->cond);pthread_mutex_unlock(&w->mutex);return true;
}
static bool battery_probe_take(BatteryProbe*w,BatteryReading*out){
    pthread_mutex_lock(&w->mutex);battery_probe_drain(w->wake);
    bool ready=w->started&&!w->stop&&w->ready;
    if(ready){*out=w->result;w->ready=false;pthread_cond_signal(&w->cond);}
    pthread_mutex_unlock(&w->mutex);return ready;
}
/* Never cancel a thread inside libc/sysfs. On timeout its static process-owned
 * storage and fd remain valid; it closes its fd when the read eventually returns.
 * started prevents a second worker from replacing that context in the meantime. */
static bool battery_probe_stop(BatteryProbe*w,unsigned int timeout_ms){
    uint64_t begin=battery_probe_clock(CLOCK_MONOTONIC),deadline=begin+(uint64_t)timeout_ms*1000000u;
    pthread_mutex_lock(&w->mutex);
    if(!w->started){pthread_mutex_unlock(&w->mutex);return true;}
    /* Exactly one stop caller owns the wait/cleanup. In particular, after its
     * deadline the detached worker owns the retained fd; later stops must not
     * poll, drain or close a saved numeric fd while that worker can close it. */
    if(w->stop){pthread_mutex_unlock(&w->mutex);return false;}
    w->stop=true;w->pending=w->ready=false;pthread_cond_signal(&w->cond);
    int fd=w->wake;pthread_mutex_unlock(&w->mutex);
    for(;;){
        pthread_mutex_lock(&w->mutex);
        if(w->finished){int owned=w->wake;w->started=false;w->wake=-1;pthread_mutex_unlock(&w->mutex);if(owned>=0)close(owned);return true;}
        uint64_t now=battery_probe_clock(CLOCK_MONOTONIC);
        if(fd<0||!begin||!now||now>=deadline){w->abandoned=true;pthread_mutex_unlock(&w->mutex);return false;}
        pthread_mutex_unlock(&w->mutex);
        unsigned int left=(unsigned int)((deadline-now+999999u)/1000000u);
        struct pollfd p={fd,POLLIN,0};int ready=poll(&p,1,(int)left),error=errno;
        bool invalid=(ready>0&&(p.revents&POLLNVAL))||(ready<0&&error==EBADF);
        if(invalid||(ready<0&&error!=EINTR)){
            pthread_mutex_lock(&w->mutex);
            if(invalid&&w->wake==fd)w->wake=-1;
            bool done=w->finished;int owned=-1;
            if(done){owned=w->wake;w->wake=-1;w->started=false;}else w->abandoned=true;
            pthread_mutex_unlock(&w->mutex);if(owned>=0)close(owned);return done;
        }
        if(ready>0)battery_probe_drain(fd);
    }
}
#endif
