/* SPDX-License-Identifier: MIT — minimal renderer for sensor tests. */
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
