/* SPDX-License-Identifier: MIT — Windows 7's look of the player: Windows Media Player 12 for music and video, Windows
 * Photo Viewer for the photos (2026-11-29). Drawn only in that look (w7_on()); after player_ui.h and photo_ui.h, whose
 * helpers it uses. */
#ifndef A22X_AERO_MEDIA_UI_H
#define A22X_AERO_MEDIA_UI_H

/* --- the player as Windows Media Player 12, its photos as Photo Viewer (2026-11-29, the owner's mock-ups) ----------
   A program's window: its title, then its own bars, no address bar (the taskbar's Back goes back). The tabs on a strip
   of glass; Music: the cover (this recovery reads none from files: WMP 12's own note on blue), the title, the queue;
   Video: the picture with its full-screen button; under them, standing still, the time and its bar, WMP 12's control
   bar with its round Play, the volume and where the sound goes. The queue alone scrolls, as on the other looks. */
/* ...and a locked recovery's pages: nowhere to go from them, no address (2026-11-29) */
static bool w7_program_window(const App*a){return a->screen==PLAYER||a->locked;}
#define W7_PLAYER_TABS_H 68
#define W7_PLAYER_CONTROLS 300
static void w7_player_tabs(App*a,int y){
    Bounds b=canvas_bounds(a);Rect strip={W7_EDGE,y,CW-2*W7_EDGE,W7_PLAYER_TABS_H};
    canvas_rounded(a->pixels,b,nx(strip.x),nx(strip.y),nx(strip.x+strip.w),nx(strip.y+strip.h),0.f,0xf3f8feu,0xd2e2f4u,255);
    canvas_rect(a->pixels,b,nx(strip.x),nx(strip.y+strip.h)-2,nx(strip.x+strip.w),nx(strip.y+strip.h),0x9fb7d3u,255);
    static const char*const tabs[3]={"Music","Video","Photos"};
    int w=(strip.w-32)/3;
    for(int t=0;t<3;t++){
        Rect r={strip.x+8+t*(w+8),y+8,w,strip.h-16};int id=t<2?A_PL_TAB+t:A_PH_TAB;bool down=pressed(a,id),on=a->mu.tab==t;
        if(on||down)w7_button_face(a,r,on,down,true);
        centered(a,r,1,0x10243eu,tabs[t]);
        register_button(a,r,id,true,0);
    }
}
/* Windows 7's information bar (Internet Explorer's): pale yellow, a line of why */
static int w7_info_bar(App*a,int y,const char*message){
    Bounds b=canvas_bounds(a);Rect r={16,y,CW-32,104};
    canvas_rounded(a->pixels,b,nx(r.x),nx(r.y),nx(r.x+r.w),nx(r.y+r.h),2.f,0xffffe1u,0xfff8c8u,255);
    glass_edge(a,r,2,2,0,0x9c9c8cu,255u,255u);
    icon(a,ICON_INFO,r.x+14,r.y+14,36,0x1f5fa8u);
    wrapped(a,r.x+62,r.y+12,r.w-76,0,0x10243eu,message,3);
    return r.h+12;
}
static void w7_media_button(App*a,Rect r,int glyph,bool lit,int action,bool enabled){
    w7_button_face(a,r,lit,pressed(a,action),enabled);
    icon(a,glyph,r.x+r.w/2-18,r.y+r.h/2-18,36,enabled?(lit?0x0f4f9eu:0x1e395bu):0x9aa3adu);
    register_button(a,r,action,enabled,0);
}
/* WMP 12's control bar: shuffle and repeat when given, back, the round Play (PLAY), on; CAPTION under Play */
static void w7_transport(App*a,int y,int prev,int play,int next,bool playing,bool can_play,bool can_step,int shuffle,bool shuffle_on,int repeat,bool repeat_on,const char*caption){
    Bounds b=canvas_bounds(a);Rect bar={24,y,CW-48,84};
    canvas_rounded(a->pixels,b,nx(bar.x),nx(bar.y),nx(bar.x+bar.w),nx(bar.y+bar.h),6.f,0xfbfdffu,0xd3e2f2u,255);
    canvas_rounded(a->pixels,b,nx(bar.x),nx(bar.y),nx(bar.x+bar.w),nx(bar.y)+nx(bar.h)/2,6.f,0xffffffu,0xffffffu,80);
    glass_edge(a,bar,5,2,0,0x8ea9c6u,255u,255u);
    aero_bar_streaks(a,(Rect){bar.x+2,bar.y+2,bar.w-4,bar.h-4},110);  /* a little of the glass's reflection, as WMP 12's bar */
    int cy=bar.y+bar.h/2;
    if(shuffle)w7_media_button(a,(Rect){bar.x+14,cy-30,92,60},ICON_SHUFFLE,shuffle_on,shuffle,true);
    w7_media_button(a,(Rect){CW/2-64-108,cy-30,108,60},ICON_PREV,false,prev,can_step);
    w7_media_button(a,(Rect){CW/2+64,cy-30,108,60},ICON_NEXT,false,next,can_step);
    if(repeat)w7_media_button(a,(Rect){bar.x+bar.w-14-92,cy-30,92,60},ICON_REPEAT,repeat_on,repeat,true);
    bool down=pressed(a,play);
    aero_sphere(a,CW/2,cy,52,playing?ICON_PAUSE:ICON_PLAY,48,down?0x7cc0ffu:0x4f9ee8u,down?0x1258b8u:0x0e4a9cu,0x8fd0ffu,down?140u:70u);
    register_button(a,(Rect){CW/2-58,cy-58,116,116},play,can_play,0);
    if(caption)centered(a,(Rect){CW/2-150,bar.y+bar.h+14,300,30},0,0x10243eu,caption);
}
static void w7_seek_row(App*a,int y,bool current){
    const MediaCard*m=&a->mu.local;uint32_t position=current?media_position_of(a,m):0,duration=current?m->duration_ms:0;char left[24],right[24];
    int x0=140,x1=CW-140;
    if(a->mu.slider_drag==2&&duration){int fx=a->mu.seek_drag_x<x0?x0:(a->mu.seek_drag_x>x1?x1:a->mu.seek_drag_x);position=(uint32_t)((uint64_t)duration*(uint64_t)(fx-x0)/(uint64_t)(x1-x0));}
    player_time(left,sizeof(left),position);player_time(right,sizeof(right),duration);
    text(a,24,y+10,0,0x10243eu,left);text(a,CW-24-text_width(right,0),y+10,0,0x10243eu,right);
    int k=duration?x0+(int)((uint64_t)position*(uint64_t)(x1-x0)/duration):x0;if(k>x1)k=x1;
    w7_trackbar(a,x0,x1,y+22,k,duration>0,pressed(a,A_PL_SEEK));
    a->mu.seek_x0=x0;a->mu.seek_x1=x1;
    Rect hit={x0-20,y-8,x1-x0+40,60};register_button(a,hit,A_PL_SEEK,duration>0,0);
    if(duration){int z[4]={hit.x,hit.y,hit.w,hit.h};memcpy(a->mu.seek_zone,z,sizeof(z));}
}
static void w7_volume_row(App*a,int y){
    int vol=a->sound_available?a->sound_volume:(a->mu.volume?a->mu.volume:80),glyph=vol==0?ICON_MUTE:ICON_SPEAKER;
    if(!w7_icon_box(a,glyph,(Rect){22,y,46,46},true))icon(a,glyph,26,y+5,36,0x1f5fa8u);
    text(a,80,y+10,0,0x10243eu,sound_volume_label());
    char p[12];snprintf(p,sizeof(p),"%d%%",vol);text(a,CW-24-text_width(p,0),y+10,0,0x10243eu,p);
    int x0=300,x1=CW-110,k=x0+(x1-x0)*vol/100;
    w7_trackbar(a,x0,x1,y+24,k,true,pressed(a,A_PL_VOLUME));
    Rect hit={x0-20,y-6,x1-x0+40,60};register_button(a,hit,A_PL_VOLUME,true,0);
    a->mu.drag_dy=x0;a->mu.drag_dx=x1;
    int z[4]={hit.x,hit.y,hit.w,hit.h};memcpy(a->mu.vol_zone,z,sizeof(z));
}
/* The queue's header: its name in the group's blue, Add files at the right */
static void w7_queue_head(App*a,int y,const char*head){
    raw_text(true);text(a,24,y+12,1,0x1e5aa8u,head);raw_text(false);
    Rect add={CW-24-268,y,268,56};bool down=pressed(a,A_PL_ADD);
    w7_button_face(a,add,false,down,true);
    if(!w7_window_picture(a,TAB_FILES,add.x+30,add.y+add.h/2,34))icon(a,A_FILES,add.x+12,add.y+10,36,0x1f5fa8u);
    ellipsis(a,add.x+58,add.y+add.h/2-14,add.w-70,0,0x10243eu,"Add files");
    register_button(a,add,A_PL_ADD,true,0);
}
/* One row of a queue: its icon, its name and where it is, × at the right; the one playing lit */
static void w7_queue_row(App*a,int y,int glyph,const char*name,const char*where,bool now,int item,int remove){
    Bounds b=canvas_bounds(a);Rect r={16,y,CW-32,64};bool down=pressed(a,item);
    if(now||down)aero_select(a,r,3,down);
    if(!w7_icon_box(a,glyph,(Rect){r.x+10,r.y+12,40,40},true))icon(a,glyph,r.x+12,r.y+14,36,0x1f5fa8u);
    raw_text(true);ellipsis(a,r.x+64,r.y+6,r.w-64-84,0,0x10243eu,name);ellipsis(a,r.x+64,r.y+34,r.w-64-84,0,0x5a6a7cu,where);raw_text(false);
    Rect x={r.x+r.w-62,r.y+6,52,52};bool xd=pressed(a,remove);
    if(xd)w7_button_face(a,x,false,true,true);
    vector_line(a,x.x+17,x.y+17,x.x+35,x.y+35,3,0x4a5566u);vector_line(a,x.x+35,x.y+17,x.x+17,x.y+35,3,0x4a5566u);
    if(!now)canvas_rect(a->pixels,b,nx(r.x+8),nx(r.y+r.h)-1,nx(r.x+r.w-8),nx(r.y+r.h),0xe2e8efu,255);
    register_button(a,(Rect){r.x,r.y,r.w-72,r.h},item,true,0);register_button(a,(Rect){r.x+r.w-70,r.y,70,r.h},remove,true,0);
}
/* The list between TOP and BOTTOM scrolls; its rows are drawn by the caller between begin and end */
static int w7_list_begin(App*a,int top,int bottom){
    a->mu.list_top=top;a->mu.list_h=bottom-top>64?bottom-top:64;
    a->clip_active=true;a->clip=(Rect){0,top,CW,a->mu.list_h};
    return top-(int)a->page_scroll;
}
static void w7_list_end(App*a,int content){
    a->page_content=content;a->clip_active=false;
    if(a->page_scroll>page_max_scroll(a)){a->page_scroll=page_max_scroll(a);a->dirty=true;}
    scroll_indicator(a,(Rect){CW-9,a->mu.list_top,5,a->mu.list_h},a->page_scroll,a->page_content,0x7b9cc4u);
}
static void w7_render_photos(App*a,int y);
static void w7_render_player(App*a){
    heading(a,"Player",NULL,true);
    Bounds b=canvas_bounds(a);
    int y=W7_PROGRAM_Y;
    w7_player_tabs(a,y);y+=W7_PLAYER_TABS_H+14;
    if(a->mu.tab==2){w7_render_photos(a,y);return;}
    Rect win=w7_window(a,a->shell.tab);int bottom=win.y+win.h-8,ctop=bottom-W7_PLAYER_CONTROLS;
    /* the service's progress at its first start, or why it does not run */
    if(a->mu.progress[0]&&(!a->mu.known||a->mu.player_fd<0))y+=w7_info_bar(a,y,a->mu.progress);
    else if(a->mu.known&&!a->mu.available&&a->mu.reason[0]&&a->mu.player_fd<0)y+=w7_info_bar(a,y,a->mu.reason);
    bool current=a->mu.count>0&&a->mu.at<a->mu.count&&a->mu.queue[a->mu.at].video==(a->mu.tab==1);
    int shown_now=player_shown_count(a),keep=a->mu.tab?1:2;if(shown_now<keep)keep=shown_now;
    int below=86+68+(keep?keep*64:96)+12;
    int art=ctop-y-below;
    const char*title=current?(a->mu.local.title[0]?a->mu.local.title:a->mu.queue[a->mu.at].name):tr("Nothing plays");
    char sub[160];snprintf(sub,sizeof(sub),"%s",current?(a->mu.local.subtitle[0]?a->mu.local.subtitle:tr("Local file")):tr("Add music or videos from Files"));
    if(a->mu.tab==0){
        if(art>300)art=300;
        if(art<96)art=96;
        /* no cover is read from files: WMP 12's own, a note on blue */
        Rect c={CW/2-art/2,y,art,art};
        canvas_shadow(a->pixels,b,nx(c.x),nx(c.y),nx(c.x+c.w),nx(c.y+c.h),6.f,0x000000u,60u);
        canvas_rounded(a->pixels,b,nx(c.x),nx(c.y),nx(c.x+c.w),nx(c.y+c.h),2.f,0xd9e9f9u,0x8db6e2u,255);
        canvas_rounded(a->pixels,b,nx(c.x),nx(c.y),nx(c.x+c.w),nx(c.y)+nx(c.h)*45/100,2.f,0xffffffu,0xffffffu,60);
        glass_edge(a,c,2,2,0,0x7f9cc0u,255u,255u);
        int g=art*55/100;if(!w7_icon_box(a,ICON_MUSIC,(Rect){CW/2-g/2,c.y+(art-g)/2,g,g},true))icon(a,ICON_MUSIC,CW/2-g/2,c.y+(art-g)/2,g,0xffffffu);
        y+=art+12;
        raw_text(true);
        if(text_width(title,1)<=CW-48)text(a,(CW-text_width(title,1))/2,y,1,0x10243eu,title);else ellipsis(a,24,y,CW-48,1,0x10243eu,title);
        if(text_width(sub,0)<=CW-48)text(a,(CW-text_width(sub,0))/2,y+40,0,0x4e5d6eu,sub);else ellipsis(a,24,y+40,CW-48,0,0x4e5d6eu,sub);
        raw_text(false);
        y+=86;
    }else{
        int h=(CW-48)*9/16;if(art<h)h=art;if(h<160)h=160;
        Rect area={24,y,CW-48,h};
        canvas_rect(a->pixels,b,nx(area.x),nx(area.y),nx(area.x+area.w),nx(area.y+area.h),0x000000u,255);
        glass_edge(a,area,1,2,0,0x6f86a3u,255u,255u);
        if(current&&a->mu.video&&!a->mu.full){int fw,fh;player_fit(a,area.w,area.h,&fw,&fh);media_frame_size(a,fw,fh);
            if(!player_blit(a,area.x,area.y,area.w,area.h,area))icon(a,ICON_VIDEO,area.x+area.w/2-40,area.y+area.h/2-40,80,0x8c96a3u);}
        else icon(a,ICON_VIDEO,area.x+area.w/2-40,area.y+area.h/2-40,80,0x8c96a3u);
        {Rect ex={area.x+area.w-64,area.y+area.h-64,52,52};bool ok=current&&a->mu.video;
         w7_button_face(a,ex,false,pressed(a,A_PL_FULL),ok);icon(a,ICON_EXPAND,ex.x+12,ex.y+12,28,ok?0x1e395bu:0x9aa3adu);
         register_button(a,(Rect){ex.x-8,ex.y-8,ex.w+16,ex.h+16},A_PL_FULL,ok,0);}
        y+=h+12;
        raw_text(true);ellipsis(a,24,y,CW-48,1,0x10243eu,title);ellipsis(a,24,y+40,CW-48,0,0x4e5d6eu,sub);raw_text(false);
        y+=86;
    }
    /* the queue: what is shown is this tab's part of it */
    {char head[64];snprintf(head,sizeof(head),T("Queue (%d)"),shown_now);w7_queue_head(a,y,head);}
    y+=68;
    int top=y,ly=w7_list_begin(a,top,ctop-10),shown=0;
    for(int n=0;n<a->mu.count;n++){
        if(!player_item_shown(a,n))continue;
        w7_queue_row(a,ly,a->mu.queue[n].video?ICON_VIDEO:ICON_MUSIC,a->mu.queue[n].name,a->mu.queue[n].volume,n==a->mu.at,A_PL_ITEM+n,A_PL_REMOVE+n);
        ly+=64;shown++;
    }
    if(!shown){wrapped(a,28,ly+12,CW-56,0,0x4e5d6eu,a->mu.tab?"Videos you add from Files show here.":"Music you add from Files shows here. Open a file and choose Play.",3);ly+=110;}
    w7_list_end(a,ly+(int)a->page_scroll-top);
    /* the controls, standing still */
    canvas_rect(a->pixels,b,nx(16),nx(ctop)-2,nx(CW-16),nx(ctop),0xc5d3e4u,255);
    w7_seek_row(a,ctop+14,current);
    w7_transport(a,ctop+72,A_PL_PREV,A_PL_PLAY,A_PL_NEXT,a->mu.local.playing,a->mu.count>0,true,A_PL_SHUFFLE,a->mu.shuffle,A_PL_REPEAT,a->mu.repeat,NULL);
    w7_volume_row(a,ctop+176);
    w7_dropdown(a,(Rect){24,ctop+236,CW-48,60},media_output_bt(a->mu.output)?ICON_HEADPHONES:ICON_SPEAKER,player_output_label(a),A_PL_OUTPUT);
    if(a->mu.error[0]&&a->now<a->mu.error_until)(void)w7_info_bar(a,ctop-118,a->mu.error);
    if(a->mu.output_sheet)render_player_outputs(a);
}
/* Photos as Windows Photo Viewer: the name and the count, the picture on its pale ground (a tap: the whole screen), the
   list of the player's photos (no filmstrip: each picture is decoded alone, in a child of its own, so there are no
   thumbnails), back, the slideshow's round button, on. No Print or Send: this recovery does neither. */
static void w7_render_photos(App*a,int y){
    if(a->ph.queue_count){photo_use_queue(a);photo_load(a);}
    const PhotoItem*it=a->ph.queue_count?photo_item(a):NULL;Bounds b=canvas_bounds(a);
    Rect win=w7_window(a,a->shell.tab);int bottom=win.y+win.h-8,ctop=bottom-140;
    bool many=a->ph.queue_count>1;
    {char count[32]="";if(it)snprintf(count,sizeof(count),"%d / %d",a->ph.at+1,a->ph.count);
     raw_text(true);ellipsis(a,24,y,CW-48-text_width(count,0)-20,0,0x10243eu,it?it->name:tr("No photos yet"));raw_text(false);
     text(a,CW-24-text_width(count,0),y,0,0x10243eu,count);}
    y+=40;
    int keep=a->ph.queue_count<2?a->ph.queue_count:2,art=ctop-y-(68+(keep?keep*64:120)+24);
    if(art>900)art=900;
    if(art<200)art=200;
    Rect area={W7_EDGE,y,CW-2*W7_EDGE,art};
    canvas_rounded(a->pixels,b,nx(area.x),nx(area.y),nx(area.x+area.w),nx(area.y+area.h),0.f,0xf7faffu,0xdce7f4u,255);
    if(it&&a->ph.pixels&&a->ph.shown[0]&&!a->ph.loading[0]){
        Rect in={area.x+12,area.y+12,area.w-24,area.h-24};
        a->clip_active=true;a->clip=in;float zoom=a->ph.zoom;a->ph.zoom=1.f;photo_draw(a,nx(in.x),nx(in.y),nx(in.w),nx(in.h),0xeaf1f9u,0,false);a->ph.zoom=zoom;a->clip_active=false;
        int w,h;photo_turned(a,&w,&h);char size[48];snprintf(size,sizeof(size),"%d × %d",w,h);
        Rect tag={area.x+12,area.y+area.h-46,text_width(size,0)+24,34};
        canvas_rounded(a->pixels,b,nx(tag.x),nx(tag.y),nx(tag.x+tag.w),nx(tag.y+tag.h),3.f,0xffffffu,0xffffffu,200);text(a,tag.x+12,tag.y+5,0,0x10243eu,size);
        Rect ex={area.x+area.w-64,area.y+area.h-64,52,52};w7_button_face(a,ex,false,pressed(a,A_PH_FULL),true);icon(a,ICON_EXPAND,ex.x+12,ex.y+12,28,0x1e395bu);
    }else if(it&&!a->ph.error[0])photo_ring(a,area.x+area.w/2,area.y+area.h/2,0x3c7fb1u);
    else{
        int g=96;if(!w7_icon_box(a,ICON_IMAGE,(Rect){area.x+area.w/2-g/2,area.y+area.h/2-g-10,g,g},true))icon(a,ICON_IMAGE,area.x+area.w/2-g/2,area.y+area.h/2-g-10,g,0x7f9cc0u);
        if(it)wrapped(a,area.x+40,area.y+area.h/2+10,area.w-80,0,0x4e5d6eu,a->ph.error,3);
        else centered(a,(Rect){area.x,area.y+area.h/2+6,area.w,40},1,0x1e395bu,"No photos yet");
    }
    register_button(a,area,A_PH_FULL,it!=NULL,0);
    y+=art+14;
    {char head[64];snprintf(head,sizeof(head),T("Photos (%d)"),a->ph.queue_count);w7_queue_head(a,y,head);}
    y+=68;
    int top=y,ly=w7_list_begin(a,top,ctop-10);
    for(int n=0;n<a->ph.queue_count;n++){w7_queue_row(a,ly,ICON_IMAGE,a->ph.queue[n].name,a->ph.queue[n].volume,n==a->ph.queue_at,A_PH_ITEM+n,A_PH_REMOVE+n);ly+=64;}
    if(!a->ph.queue_count){wrapped(a,28,ly+12,CW-56,0,0x4e5d6eu,"Pictures you add from Files show here: open a picture and choose Add to the player. JPEG, PNG, GIF, BMP, WebP, HEIC, AVIF and TIFF.",4);ly+=140;}
    w7_list_end(a,ly+(int)a->page_scroll-top);
    canvas_rect(a->pixels,b,nx(16),nx(ctop)-2,nx(CW-16),nx(ctop),0xc5d3e4u,255);
    w7_transport(a,ctop+12,A_PH_PREV,A_PH_SLIDE,A_PH_NEXT,a->ph.slideshow,many,many,0,false,0,false,"Slideshow");
    if(a->mu.output_sheet)render_player_outputs(a);
}

#endif
