/* SPDX-License-Identifier: MIT
 * Exercise the actual UI GPU protocol and presenter with a fake helper and RAM framebuffer.
 * No GPU, input, framebuffer or DRM device is opened. This is not panel qualification.
 */
#define main recovery_program_main
#include "recovery_ui.c"
#undef main

int main(void){
    char folder[]="/tmp/a22x-glass-trace-XXXXXX";assert(mkdtemp(folder));char control[PATH_LEN];snprintf(control,sizeof(control),"%s/trace",folder);assert(!setenv("A22X_RECOVERY_GLASS_TRACE_CONTROL",control,1));
    assert(glass_trace_begin(5,90,"aurora",GG_MAGIC));uint64_t run=glass_trace.run;
    App*a=calloc(1,sizeof(*a));assert(a);initialize(a);assert(a->pixels);
    Display d={.fd=-1,.drm=-1,.vw=NW,.vh=NH};d.v.xres=NW;d.v.yres=NH;d.v.bits_per_pixel=32;d.v.red=(struct fb_bitfield){16,8,0};d.v.green=(struct fb_bitfield){8,8,0};d.v.blue=(struct fb_bitfield){0,8,0};d.f.line_length=NW*4;d.length=(size_t)NW*NH*4;d.map=calloc(1,d.length);assert(d.map&&present_direct(&d));
    uint32_t*out0=calloc((size_t)GG_STRIDE*NH,sizeof(uint32_t)),*out1=calloc((size_t)GG_STRIDE*NH,sizeof(uint32_t));assert(out0&&out1);
    for(size_t k=0;k<(size_t)GG_STRIDE*NH;k++)out0[k]=out1[k]=0x00123456u;
    int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));gg.sock=pair[0];gg.mem=-1;gg.ready=true;gg.panel=true;gg.outs[0]=out0;gg.outs[1]=out1;
    gg.size=GG_SHARED_HEAD;gg.sh=mmap(NULL,gg.size,PROT_READ|PROT_WRITE,MAP_ANONYMOUS|MAP_PRIVATE,-1,0);assert(gg.sh!=MAP_FAILED);
    glass_live_fine=true;glass_live_set(123.25f,31.5f,.9f);
    uint64_t now=glass_trace_ns();motion_applied=(MotionSampleStamp){.generation=17,.seq=9,.sample_ns=now-3000000u,.observed_ns=now-2900000u,.apply_ns=now-2000000u,.source=MOTION_SOURCE_RAW_REPLAY,.raw={12,34,-16384},.up={0,0,1}};
    motion_applied_light_stamp=glass_live.stamp;
    gg_handed.cpu=(GlassRenderStamp){now-1500000u,now-1000000u,now-500000u,300000u};
    assert(gg_hand(a,GG_OUT));GgMsg message;assert(recv(pair[1],&message,sizeof(message),0)==(ssize_t)sizeof(message));assert(message.flags&GG_MEASURE);
    bool waiting_failed=true;
    assert(!gg_show(a,&d,false,&waiting_failed)&&!waiting_failed&&gg.pending);
    assert(!gg_hand(a,GG_OUT)&&gg.pending_serial==message.serial);
    float frozen_az=message.azimuth,frozen_el=message.height,frozen_power=message.power;
    /* Another sensor sample and a future light arrive while the submitted frame is in flight. */
    glass_live_set(245.f,50.f,1.2f);motion_applied.seq=10;motion_applied.source=MOTION_SOURCE_IIO;motion_applied_light_stamp=glass_live.stamp;gg_handed.cpu=(GlassRenderStamp){0};
    GgReply reply={.magic=GG_MAGIC,.serial=message.serial,.draw_us=123,.upload_us=7,.gpu_ns=123000,.gpu_timer_valid=1,.helper_cpu_us=44};
    assert(send(pair[1],&reply,sizeof(reply),0)==(ssize_t)sizeof(reply));
    assert(glass_trace.count==0);sweep.until=1;sweep.hz=90;bool failed=false;assert(gg_show(a,&d,true,&failed)&&!failed);present_sync();
    assert(glass_trace.count==1);const GlassTraceRow*row=&glass_trace.rows[0];
    assert(row->frame.serial==message.serial&&row->frame.az==frozen_az&&row->frame.el==frozen_el&&row->frame.power==frozen_power);
    assert(row->frame.motion.seq==9&&row->frame.motion.source==MOTION_SOURCE_RAW_REPLAY&&row->frame.cpu.thread_cpu_ns==300000);
    assert(row->frame.gpu_timer_valid&&row->frame.gpu_ns==123000&&row->frame.helper_cpu_us==44);
    assert(row->frame.submit_ns<=row->frame.reply_ns&&row->frame.reply_ns<=row->frame.enqueue_ns&&row->frame.enqueue_ns<=row->frame.dequeue_ns);
    assert(row->frame.dequeue_ns<=row->copy_begin_ns&&row->copy_begin_ns<=row->copy_end_ns);
    assert(!row->vblank.valid&&row->vblank.error==ENODEV); /* absent hardware remains explicitly unverified */
    assert(((uint32_t*)d.map)[0]==0x00123456u&&((uint32_t*)d.map)[(size_t)NW*NH-1]==0x00123456u);
    assert(sweep.rows==1&&sweep.row[0].az==frozen_az&&sweep.row[0].serial==message.serial&&sweep.row[0].imu_seq==9);sweep.until=0;
    /* The CPU fallback follows the same completion callback and carries no fake GPU timing. */
    for(size_t k=0;k<(size_t)NW*NH;k++)a->pixels[k]=0x00654321u;
    GlassRenderStamp cpu={.cycle_begin_ns=glass_trace_ns()};cpu.begin_ns=cpu.end_ns=cpu.cycle_begin_ns;
    (void)present_cpu_frame(cpu,GLASS_FRAME_CPU);assert(present_async(a,&d));present_sync();assert(glass_trace.count==2);
    row=&glass_trace.rows[1];assert(row->frame.kind==GLASS_FRAME_CPU&&!row->frame.gpu_timer_valid&&row->frame.az==glass_live.azimuth);
    assert(((uint32_t*)d.map)[0]==0x00654321u&&row->copy_end_ns>=row->copy_begin_ns);
    glass_trace_finish("test");char csv[PATH_LEN+100];snprintf(csv,sizeof(csv),"%s-%llu.csv",control,(unsigned long long)run);FILE*f=fopen(csv,"r");assert(f);char line[4096];assert(fgets(line,sizeof(line),f)&&strstr(line,"copy_end_ns"));assert(fgets(line,sizeof(line),f)&&strstr(line,"synthetic-raw-imu"));assert(fgets(line,sizeof(line),f)&&strstr(line,"iio-raw"));assert(!fgets(line,sizeof(line),f));fclose(f);
    /* Measuring is opt-in; ordinary frames do not request a GPU timer query. */
    assert(gg_hand(a,GG_OUT));assert(recv(pair[1],&message,sizeof(message),0)==(ssize_t)sizeof(message));assert(!(message.flags&GG_MEASURE));reply.serial=message.serial;assert(send(pair[1],&reply,sizeof(reply),0)==(ssize_t)sizeof(reply));assert(gg_take(50));
    /* The first optical interval overwrites a different page. Later intervals
       may skip constant spans, including the short last tile of a row. */
    present_sync();
    for(size_t i=0;i<(size_t)NW*NH;i++){
        out0[i]=(i/79u)&0xffffffu;out1[i]=out0[i];
        if(i%NW>1000||i%997==0)out1[i]^=0x40a0b0u;
    }
    light_changes(out0,out1);
    for(unsigned int alpha=0;alpha<=1;alpha++){
        d.v.transp.length=alpha?8:0;memset(d.map,0x52,d.length);
        const unsigned fractions[]={31,189,255};
        for(size_t j=0;j<3;j++){
            unsigned int f=fractions[j];
            const GgInkBand fresh[2]={{.top=4,.bottom=7},{.top=NH-3,.bottom=NH}};
            light_present(&d,out0,out1,f,j==0,fresh);
            canvas_mix_run(a->pixels,out0,out1,NW*NH,f);
            memcpy(a->pixels+4*NW,out1+4*NW,3u*NW*4);
            memcpy(a->pixels+(NH-3)*NW,out1+(NH-3)*NW,3u*NW*4);
            for(size_t i=0;i<(size_t)NW*NH;i++)
                assert(((const uint32_t*)d.map)[i]==(a->pixels[i]|(alpha?0xff000000u:0)));
        }
    }
    gg_client_stop(false);close(pair[1]);present_stop();free(out0);free(out1);free(d.map);free(a->pixels);free(a);
    printf("{\"ok\":true,\"frozen_light_and_imu\":true,\"completed_copy_callback\":true,\"cpu_fallback\":true,\"sweep_uses_frozen_light\":true,\"gpu_timer_opt_in\":true,\"physical_panel\":false,\"csv\":\"%s\"}\n",csv);return 0;
}
