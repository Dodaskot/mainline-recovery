/* SPDX-License-Identifier: MIT
 * Reflow groups of existing Home widgets. Each group uses the same sampling
 * rectangle for display and inverse hit testing, including scaled outputs.
 */
#ifndef MAINLINE_WAYLAND_LAYOUT_H
#define MAINLINE_WAYLAND_LAYOUT_H
typedef struct { Rect source, destination; } ShellGroup;
typedef struct { ShellGroup groups[7]; unsigned count; } ShellLayout;

static void layout_group(ShellLayout *layout,int y,int height,int x,int top,
                         double scale,int ox,int oy){
    ShellGroup *group=&layout->groups[layout->count++];
    group->source=(Rect){0,y,CW,height};
    group->destination=(Rect){ox+(int)lround(x*scale),oy+(int)lround(top*scale),
                              (int)lround(CW*scale),(int)lround(height*scale)};
}

static ShellLayout layout_home(const App *a,int width,int height){
    ShellLayout layout={0};
    if(width<600 || (int64_t)width*5<(int64_t)height*4 || a->screen!=HOME ||
       a->qs.visible || a->tr.active || a->tr.armed || a->locked || desktop_state.search_keyboard ||
       a->toast_until>a->now || (desktop_state.view!=0 && desktop_state.view!=1))return layout;
    bool apps=desktop_state.view==1;
    const int columns=1464, total=apps?1000:938;
    double scale=fmin((double)(width-16)/columns,(double)(height-8)/total);
    int ox=(width-(int)lround(columns*scale))/2,oy=(height-(int)lround(total*scale))/2;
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
