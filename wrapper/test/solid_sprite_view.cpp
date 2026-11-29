#ifndef MM6_DATA
#define MM6_DATA "mm6/data"   // your game's Data folder: -DMM6_DATA=\"C:/Games/Might and Magic 6/Data\"
#endif
#include "../src/wlod.h"
using namespace wl;
static std::vector<uint8_t> ReadAll(const char* p){ std::vector<uint8_t> v; FILE* f=fopen(p,"rb"); fseek(f,0,SEEK_END); long n=ftell(f); fseek(f,0,SEEK_SET); v.resize(n); fread(v.data(),1,n,f); fclose(f); return v; }
int main(int c, char** a){
  auto fs=ReadAll(MM6_DATA "/SPRITES.LOD"), fb=ReadAll(MM6_DATA "/BITMAPS.LOD");
  Lod S,B; S.Open(fs.data(),fs.size()); B.Open(fb.data(),fb.size());
  for(int k=1;k<c;k++){ const uint8_t* r; uint32_t sz; if(!S.Find(a[k],r,sz)) {printf("miss %s\n",a[k]);continue;}
    Image im; if(!DecodeSprite(r,sz,B,im)){printf("bad\n");continue;}
    int cs=std::max(1,(std::max(im.w,im.h)+27)/28), mw=(im.w+cs-1)/cs, mh=(im.h+cs-1)/cs;
    std::vector<uint8_t> m(mw*mh); float mcu=cs/(float)im.w, mcv=cs/(float)im.h;
    for(int cy=0;cy<mh;cy++)for(int cx=0;cx<mw;cx++){int n=0,t=0; for(int y=cy*cs;y<std::min(im.h,cy*cs+cs);y++)for(int x=cx*cs;x<std::min(im.w,cx*cs+cs);x++){t++; if((im.px[y*im.w+x]>>24)>=0x80)n++;} m[cy*mw+cx]=t&&n*8>=t;}
    std::vector<Vtx> v; SolidSprite(m,mw,mh,mcu,mcv,v);
    printf("%s %dx%d cells %dx%d tris %zu\n",a[k],im.w,im.h,mw,mh,v.size()/3);
    // render 4 views (angles 0,30,90,150 deg) orthographic, textured, z-buffer, simple lambert from (−0.5,−1,0.7)
    const int R=256; int views=4; std::vector<uint32_t> out(R*views*R,0x303840); std::vector<float> zb(R*views*R,1e9);
    float aspect=im.h/(float)im.w, H=aspect; // world: width 1, height aspect
    float angs[4]={0,0.5236f,1.5708f,2.618f};
    for(int vi=0;vi<views;vi++){ float ca=cosf(angs[vi]), sa=sinf(angs[vi]); float sc=R/std::max(1.4f,H*1.1f);
      auto proj=[&](const Vtx& p,float&X,float&Y,float&Z){ float x=p.x, y=p.y, z=p.z*H; float xr=x*ca+y*sa, yr=-x*sa+y*ca; X=vi*R+R/2+xr*sc; Y=R-8-z*sc; Z=yr; };
      for(size_t t=0;t+2<v.size();t+=3){ float X[3],Y[3],Z[3]; for(int j=0;j<3;j++) proj(v[t+j],X[j],Y[j],Z[j]);
        int x0=std::max(vi*R,(int)floor(std::min({X[0],X[1],X[2]}))), x1=std::min(vi*R+R-1,(int)ceil(std::max({X[0],X[1],X[2]})));
        int y0=std::max(0,(int)floor(std::min({Y[0],Y[1],Y[2]}))), y1=std::min(R-1,(int)ceil(std::max({Y[0],Y[1],Y[2]})));
        float den=(Y[1]-Y[2])*(X[0]-X[2])+(X[2]-X[1])*(Y[0]-Y[2]); if(fabs(den)<1e-6) continue;
        for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++){ float px=x+.5f,py=y+.5f;
          float w0=((Y[1]-Y[2])*(px-X[2])+(X[2]-X[1])*(py-Y[2]))/den, w1=((Y[2]-Y[0])*(px-X[2])+(X[0]-X[2])*(py-Y[2]))/den, w2=1-w0-w1;
          if(w0<0||w1<0||w2<0) continue; float z=w0*Z[0]+w1*Z[1]+w2*Z[2]; int o=y*R*views+x; if(z>=zb[o]) continue;
          float u=w0*v[t].u+w1*v[t+1].u+w2*v[t+2].u, vv=w0*v[t].v+w1*v[t+1].v+w2*v[t+2].v;
          int tx=std::min(im.w-1,(int)(u*im.w)), ty=std::min(im.h-1,(int)(vv*im.h)); uint32_t col=im.px[ty*im.w+tx]; if((col>>24)<0x80) continue;
          float nx=w0*v[t].nx+w1*v[t+1].nx+w2*v[t+2].nx, ny=w0*v[t].ny+w1*v[t+1].ny+w2*v[t+2].ny, nz=w0*v[t].nz+w1*v[t+1].nz+w2*v[t+2].nz; float nl=sqrtf(nx*nx+ny*ny+nz*nz)+1e-6f;
          float L=0.55f+0.45f*fabsf((-0.5f*nx-1*ny+0.7f*nz)/nl/1.32f);
          int rr=std::min(255,(int)(((col>>16)&255)*L)),gg=std::min(255,(int)(((col>>8)&255)*L)),bb=std::min(255,(int)((col&255)*L));
          zb[o]=z; out[o]=rr<<16|gg<<8|bb; } } }
    char fn[64]; snprintf(fn,64,"%s.ppm",a[k]); FILE* f=fopen(fn,"wb"); fprintf(f,"P6 %d %d 255\n",R*views,R); for(auto p:out){unsigned char b[3]={(unsigned char)(p>>16),(unsigned char)(p>>8),(unsigned char)p}; fwrite(b,1,3,f);} fclose(f);
  }
}
