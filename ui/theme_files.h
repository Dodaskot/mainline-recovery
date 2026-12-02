/* SPDX-License-Identifier: MIT
 * Themes that arrive as files. themes.py has checked and compiled them, so all this has
 * to prove is that a file is exactly as long as its header says and its strings end.
 * Bundled themes come with the image; imported ones wait in RAM, copied from storage at start.
 */
#ifndef A22X_THEME_FILES_H
#define A22X_THEME_FILES_H

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "theme.h"

#define THEME_FILE_MAX 12
#define THEME_FLAG_UI 1u
#define THEME_FLAG_TERMINAL 2u
#define THEME_FLAG_BENTO 4u
#define THEME_FLAG_LIGHT 8u
#define THEME_FLAG_AERO 16u   /* "look": "aero": glass as Windows 7's (recovery_ui.c aero_pane) */
#define THEME_FLAG_PICTURES 32u  /* the theme's own pictures after its backdrop (themes.py pictures_block) */
#define THEME_PICTURES_MAX 32u  /* the Start button, four windows' icons, the tray's and a slider's (2026-11-29) */
#define THEME_PICTURE_SIDE 512u
#define THEME_PICTURES_LIMIT (4u*1024u*1024u)  /* 2026-11-29: the icons, two pictures of them, besides the rest */
#define THEME_STYLE_MASK UINT32_C(0xffff0000)
#define THEME_BLUR_MASK UINT32_C(0x00007f00)
#define THEME_THUMB_W 117u
#define THEME_THUMB_H 261u
#define THEME_IMAGE_W 540u
#define THEME_IMAGE_H 1204u

static inline int theme_style_value(uint32_t style, unsigned shift, unsigned mask, int fallback) {
    unsigned encoded = (style >> shift) & mask;
    return encoded ? (int)encoded - 1 : fallback;
}

typedef struct {
    char magic[8];uint32_t flags;
    uint32_t colors[25],tile_fill[6],tile_ink[6],terminal_bg,terminal_fg,palette[16];
    uint32_t surface_alpha,edge_alpha,shadow_strength,preview_top,preview_bottom;
    uint32_t image_w,image_h,thumb_w,thumb_h;
    char code[24],name[48],note[80];
} ThemeFileHeader;
_Static_assert(sizeof(ThemeFileHeader)==420,"the layout is shared with HEADER in themes.py");

typedef struct {
    ThemeFileHeader header;Theme theme;TerminalScheme scheme;uint8_t *thumb;char path[4096];
    size_t pictures;  /* the size of its pictures block (THEME_FLAG_PICTURES), 0 without */
} ThemeFile;
static ThemeFile theme_files[THEME_FILE_MAX];
static unsigned int theme_file_count;
static bool theme_files_hidden;
static unsigned int theme_files_generation;  /* counted at each scan: what was read of a file may have changed */
static const char *theme_folders[2]={"/opt/a22x-recovery/themes","/run/a22x-recovery/themes"};

static inline bool theme_file_ui(const ThemeFile*f){return (f->header.flags&THEME_FLAG_UI)!=0;}
static inline bool theme_file_terminal(const ThemeFile*f){return (f->header.flags&THEME_FLAG_TERMINAL)!=0;}
static bool theme_text_ends(const char*s,size_t size){return memchr(s,0,size)!=NULL;}

/* Bits 6..7 store the material. Bit 15 distinguishes an explicit generic
   material from editor files written before materials were recorded. */
#define THEME_MATERIAL_SET (1u<<15)
static enum GlassMaterial theme_file_material(const ThemeFileHeader*h){
    if(h->flags&THEME_MATERIAL_SET)return (enum GlassMaterial)((h->flags>>6)&3u);
    if((h->flags&THEME_FLAG_AERO)||strncmp(h->code,"custom-",7))return MATERIAL_GENERIC;
    for(unsigned int i=1;i<THEME_COUNT;i++){
        unsigned matches=0;
        for(int k=0;k<6;k++)matches+=h->tile_fill[k]==themes[i].tile_fill[k];
        if(matches>=4)return themes[i].material;
    }
    return MATERIAL_GENERIC;
}
static void theme_file_fill(ThemeFile*f){
    const ThemeFileHeader*h=&f->header;const uint32_t*c=h->colors;
    f->theme=(Theme){.material=theme_file_material(h),.code=h->code,.name=h->name,.bg=c[0],.panel=c[1],.panel2=c[2],.line=c[3],.edge=c[4],.text=c[5],.muted=c[6],.accent=c[7],.container=c[8],.container_edge=c[9],
        .on_accent=c[10],.icon_fill=c[11],.knob=c[12],.green=c[13],.red=c[14],.blue=c[15],.purple=c[16],.danger=c[17],.toast_fill=c[18],.toast_text=c[19],.shadow=c[20],
        .hero_top=c[21],.hero_bottom=c[22],.hero_text=c[23],.hero_sub=c[24],.terminal_bg=h->terminal_bg,.terminal_fg=h->terminal_fg,
        .terminal_palette=(h->flags&THEME_FLAG_TERMINAL)?h->palette:((h->flags&THEME_FLAG_LIGHT)?terminal_light_palette:NULL),
        .blur=(h->flags&THEME_BLUR_MASK)>>8,.tile_style=h->flags&THEME_STYLE_MASK,.surface_alpha=h->surface_alpha,.edge_alpha=h->edge_alpha,.shadow_strength=h->shadow_strength,.bento=(h->flags&THEME_FLAG_BENTO)!=0,.aero=(h->flags&THEME_FLAG_AERO)!=0};
    memcpy(f->theme.tile_fill,h->tile_fill,sizeof(h->tile_fill));memcpy(f->theme.tile_ink,h->tile_ink,sizeof(h->tile_ink));
    f->scheme=(TerminalScheme){.code=h->code,.name=h->name,.bg=h->terminal_bg,.fg=h->terminal_fg};memcpy(f->scheme.palette,h->palette,sizeof(h->palette));
}

/* Read one header and its thumbnail. A later folder replaces a theme of the same name. */
static void theme_file_add(const char*path){
    ThemeFileHeader h;struct stat st;int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return;
    bool good=fstat(fd,&st)==0&&S_ISREG(st.st_mode)&&read(fd,&h,sizeof(h))==(ssize_t)sizeof(h)&&!memcmp(h.magic,"A22XTHM1",8)&&(h.flags&(THEME_FLAG_UI|THEME_FLAG_TERMINAL))
        &&theme_text_ends(h.code,sizeof(h.code))&&theme_text_ends(h.name,sizeof(h.name))&&theme_text_ends(h.note,sizeof(h.note))&&h.code[0]
        &&h.image_w<=THEME_IMAGE_W&&h.image_h<=THEME_IMAGE_H&&(h.image_w==0)==(h.image_h==0)
        &&((h.thumb_w==THEME_THUMB_W&&h.thumb_h==THEME_THUMB_H)||(h.thumb_w==0&&h.thumb_h==0));
    size_t thumb=(size_t)h.thumb_w*h.thumb_h*3,image=(size_t)h.image_w*h.image_h*3,pictures=0;
    /* the theme's own pictures: a magic, a count, then each one's name, size and RGBA, read and bounded before the
       file is taken (2026-11-29) */
    if(good&&(h.flags&THEME_FLAG_PICTURES)){
        off_t at=(off_t)(sizeof(h)+thumb+image);uint8_t head[12];uint32_t count=0;
        good=pread(fd,head,12,at)==12&&!memcmp(head,"A22XPIC1",8);
        if(good){memcpy(&count,head+8,4);good=count>=1&&count<=THEME_PICTURES_MAX;}
        pictures=12;at+=12;size_t total=0;
        for(uint32_t k=0;good&&k<count;k++){
            uint8_t entry[24];uint32_t w=0,hh=0;
            good=pread(fd,entry,24,at)==24&&memchr(entry,0,16)!=NULL;
            if(good){memcpy(&w,entry+16,4);memcpy(&hh,entry+20,4);good=w>=1&&hh>=1&&w<=THEME_PICTURE_SIDE&&hh<=THEME_PICTURE_SIDE;}
            if(good){size_t bytes=(size_t)w*hh*4u;total+=bytes;good=total<=THEME_PICTURES_LIMIT;pictures+=24+bytes;at+=(off_t)(24+bytes);}
        }
    }
    if(good)good=(uint64_t)st.st_size==sizeof(h)+thumb+image+pictures;
    uint8_t*pixels=NULL;
    if(good&&thumb){pixels=malloc(thumb);good=pixels&&read(fd,pixels,thumb)==(ssize_t)thumb;}
    close(fd);
    if(!good){free(pixels);return;}
    unsigned int slot=theme_file_count;
    for(unsigned int n=0;n<theme_file_count;n++)if(!strcmp(theme_files[n].header.code,h.code))slot=n;
    if(slot==THEME_FILE_MAX){free(pixels);return;}
    ThemeFile*f=&theme_files[slot];free(f->thumb);memset(f,0,sizeof(*f));
    f->header=h;f->thumb=pixels;f->pictures=pictures;snprintf(f->path,sizeof(f->path),"%s",path);theme_file_fill(f);
    if(slot==theme_file_count)theme_file_count++;
}

static bool theme_file_suffix(const char*name,const char*suffix){size_t a=strlen(name),b=strlen(suffix);return a>b&&!strcmp(name+a-b,suffix);}
static int theme_file_order(const struct dirent**one,const struct dirent**two){return strcmp((*one)->d_name,(*two)->d_name);}

static void theme_files_scan(void){
    for(unsigned int n=0;n<theme_file_count;n++)free(theme_files[n].thumb);
    memset(theme_files,0,sizeof(theme_files));theme_file_count=0;theme_files_hidden=false;theme_files_generation++;
    for(unsigned int folder=0;folder<2;folder++){
        if(!theme_folders[folder])continue;
        struct dirent**names=NULL;int count=scandir(theme_folders[folder],&names,NULL,theme_file_order);
        for(int n=0;n<count;n++){
            const char*name=names[n]->d_name;char path[4096],note[4096];
            if(theme_file_suffix(name,".hidden"))theme_files_hidden=true;
            if(theme_file_suffix(name,".theme")&&snprintf(path,sizeof(path),"%s/%s",theme_folders[folder],name)<(int)sizeof(path)){
                /* A theme of the image that was removed stays away until it is asked back. */
                int stem=(int)strlen(name)-6;bool hidden=folder==0&&snprintf(note,sizeof(note),"%s/%.*s.hidden",theme_folders[1],stem,name)<(int)sizeof(note)&&!access(note,F_OK);
                if(!hidden)theme_file_add(path);
            }
            free(names[n]);
        }
        free(names);
    }
}

/* The theme's own picture NAME (RGBA, W by H), or NULL. The caller frees it. */
static uint8_t*theme_file_picture(const ThemeFile*f,const char*name,int*w,int*h){
    if(!f->pictures)return NULL;
    size_t thumb=(size_t)f->header.thumb_w*f->header.thumb_h*3,image=(size_t)f->header.image_w*f->header.image_h*3;
    int fd=open(f->path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return NULL;
    off_t at=(off_t)(sizeof(ThemeFileHeader)+thumb+image);uint8_t head[12];uint32_t count=0;uint8_t*out=NULL;
    if(pread(fd,head,12,at)==12&&!memcmp(head,"A22XPIC1",8)){memcpy(&count,head+8,4);at+=12;
        for(uint32_t k=0;k<count&&k<THEME_PICTURES_MAX;k++){
            uint8_t entry[24];uint32_t pw=0,ph=0;if(pread(fd,entry,24,at)!=24)break;
            memcpy(&pw,entry+16,4);memcpy(&ph,entry+20,4);size_t bytes=(size_t)pw*ph*4u;
            if(pw>THEME_PICTURE_SIDE||ph>THEME_PICTURE_SIDE)break;
            if(!strncmp((const char*)entry,name,16)){out=malloc(bytes);if(out&&pread(fd,out,bytes,at+24)!=(ssize_t)bytes){free(out);out=NULL;}if(out){*w=(int)pw;*h=(int)ph;}break;}
            at+=(off_t)(24+bytes);
        }
    }
    close(fd);return out;
}
/* The whole pictures block of a theme (for the editor to keep it), its size in *SIZE; NULL without. */
static uint8_t*theme_file_pictures_block(const ThemeFile*f,size_t*size){
    if(!f->pictures)return NULL;
    size_t thumb=(size_t)f->header.thumb_w*f->header.thumb_h*3,image=(size_t)f->header.image_w*f->header.image_h*3;
    int fd=open(f->path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return NULL;
    uint8_t*out=malloc(f->pictures);
    if(out&&pread(fd,out,f->pictures,(off_t)(sizeof(ThemeFileHeader)+thumb+image))!=(ssize_t)f->pictures){free(out);out=NULL;}
    close(fd);if(out)*size=f->pictures;return out;
}
/* The picture of one theme, width and height in its header. The caller frees it. */
static uint8_t*theme_file_image(const ThemeFile*f){
    size_t thumb=(size_t)f->header.thumb_w*f->header.thumb_h*3,size=(size_t)f->header.image_w*f->header.image_h*3;if(!size)return NULL;
    int fd=open(f->path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return NULL;
    uint8_t*pixels=malloc(size);
    if(pixels&&pread(fd,pixels,size,(off_t)(sizeof(ThemeFileHeader)+thumb))!=(ssize_t)size){free(pixels);pixels=NULL;}
    close(fd);return pixels;
}
#endif
