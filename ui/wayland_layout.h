/* SPDX-License-Identifier: MIT
 * Reflow groups of existing desktop widgets. Each group uses the same sampling
 * rectangle for display and inverse hit testing, including scaled outputs.
 */
#ifndef MAINLINE_WAYLAND_LAYOUT_H
#define MAINLINE_WAYLAND_LAYOUT_H
typedef struct { Rect source, destination; } ShellGroup;
typedef struct { ShellGroup groups[12]; unsigned count; } ShellLayout;

static void layout_group(ShellLayout *layout,int y,int height,int x,int top,
                         double scale,int ox,int oy){
    ShellGroup *group=&layout->groups[layout->count++];
    group->source=(Rect){0,y,CW,height};
    group->destination=(Rect){ox+(int)lround(x*scale),oy+(int)lround(top*scale),
                              (int)lround(CW*scale),(int)lround(height*scale)};
}

static ShellLayout layout_home(const App *a,int width,int height){
    ShellLayout layout={0};
    if(width<600 || (int64_t)width*5<(int64_t)height*4 || a->qs.visible || a->tr.active ||
       a->tr.armed || a->locked || a->toast_until>a->now || a->bt.pairing_kind || a->mu.output_sheet ||
       a->mu.device_sheet||task_shown(a))return layout;
    bool home=a->screen==HOME;
    bool apps=home&&desktop_state.view==1&&!desktop_state.search_keyboard;
    bool tasks=home&&desktop_state.view==2;
    bool history=home&&desktop_state.view==4;
    bool settings=a->screen==TOOLS,glass=a->screen==GLASS_SETTINGS,display=a->screen==DISPLAY_SETTINGS;
    bool volumes=a->screen==FILE_VOLUMES;
    bool files=volumes||a->screen==FILE_BROWSER;
    if(!(home&&desktop_state.view==0)&&!apps&&!tasks&&!history&&!settings&&!glass&&!display&&!files)return layout;
    const int columns=1464;
    int list_top=volumes?VOLUME_LIST_TOP:FILE_LIST_TOP;
    int list_bottom=volumes?VOLUME_LIST_BOTTOM-volume_shift(a):file_list_bottom(a);
    int total=history?980:apps?1000:settings?1080:glass?880:display?940:tasks?950:files?MAX(1040,list_bottom-list_top+38):938;
    double scale=fmin((double)(width-16)/columns,(double)(height-8)/total);
    int ox=(width-(int)lround(columns*scale))/2,oy=(height-(int)lround(total*scale))/2;
    if(history){
        if(notice_detail()){
            /* Sender and subject on the left, message body on the right. */
            layout_group(&layout,0,224,0,0,scale,ox,oy);
            layout_group(&layout,260,280,0,224,scale,ox,oy);
            layout_group(&layout,550,456,744,110,scale,ox,oy);
            layout_group(&layout,1014,260,0,506,scale,ox,oy);
            layout_group(&layout,1298,102,744,596,scale,ox,oy);
        }else{
            layout_group(&layout,0,224,0,0,scale,ox,oy);
            layout_group(&layout,224,108,744,106,scale,ox,oy);
            for(int i=0;i<NOTICE_PAGE_SIZE;i++)
                layout_group(&layout,338+i*216,216,(i%2)*744,224+(i/2)*216,scale,ox,oy);
            layout_group(&layout,1260,108,372,662,scale,ox,oy);
        }
        layout_group(&layout,1400,200,372,total-200,scale,ox,oy);
        return layout;
    }
    if(files){
        layout_group(&layout,0,list_top,0,0,scale,ox,oy);
        layout_group(&layout,list_top,list_bottom-list_top,744,18,scale,ox,oy);
        layout_group(&layout,list_bottom,CH-list_bottom,0,total-(CH-list_bottom)-20,scale,ox,oy);
        return layout;
    }
    if(display){
        layout_group(&layout,0,740,0,0,scale,ox,oy);
        layout_group(&layout,740,652,744,40,scale,ox,oy);
        layout_group(&layout,1400,200,0,740,scale,ox,oy);
        return layout;
    }
    if(glass){
        /* Split between complete adjustment rows; keep the system navigation
           separately centered below both columns. */
        layout_group(&layout,0,DESKTOP_GLASS_SPLIT_Y,0,0,scale,ox,oy);
        layout_group(&layout,DESKTOP_GLASS_SPLIT_Y,1510-DESKTOP_GLASS_SPLIT_Y,744,54,scale,ox,oy);
        layout_group(&layout,1510,CH-1510,372,total-(CH-1510),scale,ox,oy);
        return layout;
    }
    if(settings){
        layout_group(&layout,0,262,0,0,scale,ox,oy);
        for(int row=0;row<6;row++)
            layout_group(&layout,262+122*row,122,(row%2)*744,258+(row/2)*122,scale,ox,oy);
        layout_group(&layout,998,146,0,636,scale,ox,oy);     /* navigation modes */
        layout_group(&layout,1144,180,744,636,scale,ox,oy); /* network, sound and lock */
        layout_group(&layout,1324,86,0,800,scale,ox,oy);    /* rotation and suspend */
        layout_group(&layout,1410,190,372,890,scale,ox,oy);
        return layout;
    }
    if(tasks){
        layout_group(&layout,0,250,0,0,scale,ox,oy);
        layout_group(&layout,1296,104,744,128,scale,ox,oy);
        if(desktop_state.task_count>0){
            for(int row=0;row<8;row++)
                layout_group(&layout,264+row*124,124,(row%2)*744,260+(row/2)*124,scale,ox,oy);
        }else layout_group(&layout,410,142,372,368,scale,ox,oy);
        layout_group(&layout,1400,200,372,750,scale,ox,oy);
        return layout;
    }
    if(apps){
        layout_group(&layout,0,324,0,0,scale,ox,oy);          /* heading, search */
        layout_group(&layout,1280,120,744,204,scale,ox,oy);  /* pagination */
        /* Each original row holds two entries. Preserve row-major catalog order. */
        for(int row=0;row<4;row++)
            layout_group(&layout,336+row*226,222,(row%2)*744,336+(row/2)*230,scale,ox,oy);
    }else{
        layout_group(&layout,0,494,0,36,scale,ox,oy);        /* heading and clock */
        layout_group(&layout,1224,148,0,542,scale,ox,oy);    /* theme action */
        layout_group(&layout,502,718,744,20,scale,ox,oy);    /* six Home tiles */
    }
    layout_group(&layout,1400,200,372,total-200,scale,ox,oy);
    return layout;
}

static bool layout_position(const ShellLayout *layout,double x,double y,int *sx,int *sy){
    for(unsigned i=0;i<layout->count;i++){
        ShellGroup g=layout->groups[i];Rect d=g.destination;
        if(x<d.x||y<d.y||x>=d.x+d.w||y>=d.y+d.h)continue;
        *sx=g.source.x+(int)((x-d.x)*g.source.w/d.w);
        *sy=g.source.y+(int)((y-d.y)*g.source.h/d.h);
        return true;
    }
    *sx=*sy=0;
    return false;
}

/* Translate a canvas control to the same compositor-local rectangle used by
 * presentation and pointer hit testing, including truncated scroll rows. */
static bool layout_control(const ShellLayout *layout,Rect control,Rect *out){
    for(unsigned i=0;i<layout->count;i++){
        ShellGroup g=layout->groups[i];Rect s=g.source,d=g.destination;
        int left=MAX(control.x,s.x),top=MAX(control.y,s.y);
        int right=MIN(control.x+control.w,s.x+s.w),bottom=MIN(control.y+control.h,s.y+s.h);
        if(left>=right||top>=bottom)continue;
        *out=(Rect){d.x+(left-s.x)*d.w/s.w,d.y+(top-s.y)*d.h/s.h,
                    MAX(1,(right-left)*d.w/s.w),MAX(1,(bottom-top)*d.h/s.h)};
        return true;
    }
    return false;
}

static void layout_compose(const App *a,const ShellLayout *layout,const uint32_t *source,
                           size_t stride,uint32_t *frame,int width,int height,int scale){
    const uint32_t *wall=ui_theme->backdrop?a->backdrop:NULL;
    int xmap[8192];
    for(int x=0;x<width;x++)xmap[x]=x*NW/width;
    for(int y=0;y<height;y++){
        const uint32_t *line=wall?wall+(size_t)(y*NH/height)*NW:NULL;
        uint32_t *target=frame+(size_t)y*width;
        for(int x=0;x<width;x++)target[x]=line?line[xmap[x]]:BG;
    }
    for(unsigned i=0;i<layout->count;i++){
        ShellGroup g=layout->groups[i];Rect d=g.destination,s=g.source;
        d.x*=scale;d.y*=scale;d.w*=scale;d.h*=scale;
        for(int x=0;x<d.w;x++)xmap[x]=nx(s.x)+(int)((int64_t)x*nx(s.w)/d.w);
        for(int y=0;y<d.h;y++){
            int sy=nx(s.y)+(int)((int64_t)y*nx(s.h)/d.h);
            const uint32_t *row=source+(size_t)sy*stride;
            const uint32_t *background=wall?wall+(size_t)sy*NW:NULL;
            uint32_t *target=frame+(size_t)(d.y+y)*width+d.x;
            for(int x=0;x<d.w;x++){
                int sx=xmap[x];uint32_t color=row[sx];
                if(((color^(background?background[sx]:BG))&0xffffffu)!=0)target[x]=color;
            }
        }
    }
}
#endif
