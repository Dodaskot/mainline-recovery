/* Geometry-only cache. No light, colour, text, icons or completed material frames are cached.
   One mirrored quadrant per distinct rounded rectangle, keyed independently of location, tint and thickness.
   RGBA16F = d(height/T)/dx outward, dy outward, height/T, inset/B. A press changes T at draw time.
   Cache misses occur on geometry changes; ordinary motion and stats refreshes reuse the same entries. */
#ifndef A22X_GLASS_GPU_GEOM_H
#define A22X_GLASS_GPU_GEOM_H
_Static_assert(sizeof(_Float16)==2,"IEEE half storage");
static void gg_geometry_setup(Gg*g){
    const char*setting=getenv("A22X_GG_GEOMETRY_CACHE");if(setting&&!strcmp(setting,"0"))return;
    gg_glGenTextures(1,&g->geometry);gg_glBindTexture(GG_GL_TEXTURE_2D,g->geometry);
    gg_glTexImage2D(GG_GL_TEXTURE_2D,0,0x881a,GG_GEOMETRY_W,GG_GEOMETRY_H,0,GG_GL_RGBA,0x140b,NULL);
    gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_MIN_FILTER,GG_GL_NEAREST);gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_MAG_FILTER,GG_GL_NEAREST);
    gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_WRAP_S,GG_GL_CLAMP_TO_EDGE);gg_glTexParameteri(GG_GL_TEXTURE_2D,GG_GL_TEXTURE_WRAP_T,GG_GL_CLAMP_TO_EDGE);
    g->geometry_enabled=gg_glGetError()==0;
    fprintf(stderr,"glass_gpu: analytic geometry cache %s (RGBA16F, 16 MiB; no material images)\n",g->geometry_enabled?"enabled":"unavailable");
}
static void gg_geometry_texel(float w,float h,float r,float B,float px,float py,float v[4]){
    float qx=r-px,qy=r-py,mx=fmaxf(qx,0.f),my=fmaxf(qy,0.f);
    float d=r-sqrtf(mx*mx+my*my)-fminf(fmaxf(qx,qy),0.f);
    if(d<0.f){memset(v,0,4*sizeof(float));return;}
    float H=fminf(w,h)*.5f,s=fminf(fmaxf(fmaxf(fminf(.5f,r/(1.15f*B)),1.f-(H-r)/B),0.f),1.f),k=1.f-s;
    float D=r-fmaxf(qx,qy),gx=qx>qy?1.f:0.f,gy=qx>qy?0.f:1.f;
    if(fminf(qx,qy)+k*D>0.f){
        float aa=2.f*k*k-s*s,bb=k*(qx+qy)+r*s,cc=qx*qx+qy*qy-r*r,root=sqrtf(fmaxf(bb*bb-aa*cc,0.f));
        D=bb>=0.f?-cc/fmaxf(bb+root,1e-6f):(root-bb)/fmaxf(aa,1e-6f);
        if(D<B){float vx=qx+k*D,vy=qy+k*D,ri=r-s*D,den=fmaxf(k*(vx+vy)+s*ri,1e-6f);gx=vx/den;gy=vy/den;}
    }
    if(D>=B){v[0]=v[1]=0.f;v[2]=v[3]=1.f;return;}
    D=fmaxf(D,0.f);float q=1.f-D/B,base=fmaxf(1.f-q*q*sqrtf(q),0.f);
    float slope=q*sqrtf(q)*powf(fmaxf(base,1e-6f),-.6f)/B;
    v[0]=gx*slope;v[1]=gy*slope;v[2]=powf(base,.4f);v[3]=D/B;
}
/* -1: atlas full (caller may reset once); -2: analytic fallback for this geometry. */
static int gg_geometry_get(Gg*g,const GgPane*p){
    float w=p->box[2]-p->box[0],h=p->box[3]-p->box[1];
    if(w<=0.f||h<=0.f||p->bevel<=0.f||fabsf(w-roundf(w))>.001f||fabsf(h-roundf(h))>.001f)return -2;
    for(int i=0;i<g->geometry_count;i++){const GgGeometryEntry*e=&g->geometry_entry[i];if(e->w==w&&e->h==h&&e->r==p->radius&&e->b==p->bevel)return i;}
    int cw=(int)ceilf(w*.5f),ch=(int)ceilf(h*.5f);
    if(cw>GG_GEOMETRY_W||ch>GG_GEOMETRY_H)return -2;
    if(g->geometry_x+cw>GG_GEOMETRY_W){g->geometry_x=0;g->geometry_y+=g->geometry_row;g->geometry_row=0;}
    if(g->geometry_y+ch>GG_GEOMETRY_H||g->geometry_count>=GG_GEOMETRY_ENTRIES)return -1;
    _Float16*data=malloc((size_t)cw*(size_t)ch*4u*sizeof(*data));if(!data)return -2;
    for(int y=0;y<ch;y++)for(int x=0;x<cw;x++){float v[4];gg_geometry_texel(w,h,p->radius,p->bevel,(float)x+.5f,(float)y+.5f,v);
        size_t at=((size_t)y*(size_t)cw+(size_t)x)*4u;for(int c=0;c<4;c++)data[at+(size_t)c]=(_Float16)v[c];}
    gg_glActiveTexture(GG_GL_TEXTURE0+2);gg_glBindTexture(GG_GL_TEXTURE_2D,g->geometry);gg_glPixelStorei(GG_GL_UNPACK_ROW_LENGTH,0);
    gg_glTexSubImage2D(GG_GL_TEXTURE_2D,0,g->geometry_x,g->geometry_y,cw,ch,GG_GL_RGBA,0x140b,data);free(data);
    if(gg_glGetError())return -2;
    int id=g->geometry_count++;g->geometry_entry[id]=(GgGeometryEntry){w,h,p->radius,p->bevel,g->geometry_x,g->geometry_y,cw,ch};
    g->geometry_x+=cw;if(ch>g->geometry_row)g->geometry_row=ch;return id;
}
static void gg_geometry_panes(Gg*g,GgPane*panes,int n){
    for(int i=0;i<n;i++)memset(panes[i].spare,0,sizeof(panes[i].spare));
    if(!g->geometry_enabled)return;
    for(int pass=0;pass<2;pass++){
        bool reset=false;
        for(int i=0;i<n;i++){
            int id=gg_geometry_get(g,&panes[i]);
            if(id==-1&&!pass){g->geometry_count=g->geometry_x=g->geometry_y=g->geometry_row=0;reset=true;break;}
            if(id<0){memset(panes[i].spare,0,sizeof(panes[i].spare));continue;}
            const GgGeometryEntry*e=&g->geometry_entry[id];panes[i].spare[0]=(float)e->x;panes[i].spare[1]=(float)e->y;panes[i].spare[2]=(float)e->cw;panes[i].spare[3]=(float)e->ch;
        }
        if(!reset)break;
    }
}
#endif
