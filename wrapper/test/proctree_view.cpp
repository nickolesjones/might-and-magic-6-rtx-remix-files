#ifndef MM6_DATA
#define MM6_DATA "mm6/data"   // your game's Data folder: -DMM6_DATA=\"C:/Games/Might and Magic 6/Data\"
#endif
#include "../src/proctree.h"
using namespace wl;
static std::vector<uint8_t> RA(const char* p){ std::vector<uint8_t> v; FILE* f=fopen(p,"rb"); fseek(f,0,SEEK_END); long n=ftell(f); fseek(f,0,SEEK_SET); v.resize(n); if(fread(v.data(),1,n,f)){} fclose(f); return v; }
static const int R=400; static std::vector<uint32_t> out; static std::vector<float> zb; static int OW;
static void Draw(const std::vector<Vtx>& v, const Image& tex, int ox, float ang, float sc, bool alpha, bool wrap){
  float ca=cosf(ang), sa=sinf(ang);
  for(size_t t=0;t+2<v.size();t+=3){ float X[3],Y[3],Z[3];
    for(int j=0;j<3;j++){ const Vtx& p=v[t+j]; float xr=p.x*ca-p.y*sa, yr=p.x*sa+p.y*ca; X[j]=ox+R/2+xr*sc; Y[j]=R-10-p.z*sc; Z[j]=yr; }
    int x0=std::max(ox,(int)floor(std::min({X[0],X[1],X[2]}))), x1=std::min(ox+R-1,(int)ceil(std::max({X[0],X[1],X[2]})));
    int y0=std::max(0,(int)floor(std::min({Y[0],Y[1],Y[2]}))), y1=std::min(R-1,(int)ceil(std::max({Y[0],Y[1],Y[2]})));
    float den=(Y[1]-Y[2])*(X[0]-X[2])+(X[2]-X[1])*(Y[0]-Y[2]); if(fabs(den)<1e-9) continue;
    for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++){ float px=x+.5f,py=y+.5f;
      float w0=((Y[1]-Y[2])*(px-X[2])+(X[2]-X[1])*(py-Y[2]))/den, w1=((Y[2]-Y[0])*(px-X[2])+(X[0]-X[2])*(py-Y[2]))/den, w2=1-w0-w1;
      if(w0<0||w1<0||w2<0) continue; float z=w0*Z[0]+w1*Z[1]+w2*Z[2]; int o=y*OW+x; if(z>=zb[o]) continue;
      float u=w0*v[t].u+w1*v[t+1].u+w2*v[t+2].u, vv=w0*v[t].v+w1*v[t+1].v+w2*v[t+2].v;
      if(wrap){u-=floorf(u); vv-=floorf(vv);} int tx=std::min(tex.w-1,std::max(0,(int)(u*tex.w))), ty=std::min(tex.h-1,std::max(0,(int)(vv*tex.h)));
      uint32_t c=tex.px[ty*tex.w+tx]; if(alpha && (c>>24)<0x80) continue;
      float nx=w0*v[t].nx+w1*v[t+1].nx+w2*v[t+2].nx, ny=w0*v[t].ny+w1*v[t+1].ny+w2*v[t+2].ny, nz=w0*v[t].nz+w1*v[t+1].nz+w2*v[t+2].nz;
      float nxr=nx*ca-ny*sa, nyr=nx*sa+ny*ca; float nl=sqrtf(nxr*nxr+nyr*nyr+nz*nz)+1e-6f;
      float L=0.45f+0.55f*std::max(0.0f,(-0.4f*nxr-0.7f*nyr+0.6f*nz)/nl);
      zb[o]=z; out[o]=pt::Rgb(((c>>16)&255)*L,((c>>8)&255)*L,(c&255)*L)&0xFFFFFF; } } }
int main(int c,char**a){ auto fs=RA(MM6_DATA "/SPRITES.LOD"), fb=RA(MM6_DATA "/BITMAPS.LOD"); Lod S,B; S.Open(fs.data(),fs.size()); B.Open(fb.data(),fb.size());
  int n=c-1; OW=R*n; out.assign(OW*R,0x9AB4D0); zb.assign(OW*R,1e9);
  for(int k=1;k<c;k++){ const uint8_t* r; uint32_t sz; if(!S.Find(a[k],r,sz)) {printf("miss %s\n",a[k]); continue;} Image im; DecodeSprite(r,sz,B,im);
    pt::Kind kd=pt::KindOf(a[k]); pt::Shape ms=pt::Measure(im); pt::Shape sh=pt::NiceShape(kd,(uint32_t)std::hash<std::string>()(a[k])); sh.leaf=ms.leaf; sh.leaf2=ms.leaf2; sh.bark=ms.bark; Image crown; bool hc=pt::CrownLeafTex(im,ms.crownBot,crown); pt::Mesh m; pt::Build(kd,sh,(uint32_t)std::hash<std::string>()(a[k]),m);
    printf("%s kind %d crownBot %.2f crownW %.2f trunk %.3f leaf %06x bark %06x tris %zu+%zu\n",a[k],kd,sh.crownBot,sh.crownW,sh.trunkW,sh.leaf,sh.bark,m.bark.size()/3,m.foliage.size()/3);
    Image bt=pt::DeepBarkTex(sh.bark), ft= hc? crown : kd==pt::CONIFER? pt::NeedleTex(sh.leaf,sh.leaf2): kd==pt::CHERRY? pt::BlossomTex(sh.leaf,sh.leaf2): pt::LeafTex(sh.leaf,sh.leaf2);
    Draw(m.bark,bt,(k-1)*R,0.6f,R*0.9f,false,true); Draw(m.foliage,ft,(k-1)*R,0.6f,R*0.9f,true,false); if(!m.hang.empty()){ Image ht=pt::HangTex(sh.leaf,sh.leaf2); Draw(m.hang,ht,(k-1)*R,0.6f,R*0.9f,true,false);} }
  FILE* f=fopen("pt.ppm","wb"); fprintf(f,"P6 %d %d 255\n",OW,R); for(auto p:out){unsigned char b[3]={(unsigned char)(p>>16),(unsigned char)(p>>8),(unsigned char)p}; fwrite(b,1,3,f);} fclose(f);
  Image t0=pt::TuftTex(0); f=fopen("tuft.ppm","wb"); fprintf(f,"P6 128 128 255\n"); for(auto p:t0.px){ if(!(p>>24)) p=0x9AB4D0; unsigned char b[3]={(unsigned char)(p>>16),(unsigned char)(p>>8),(unsigned char)p}; fwrite(b,1,3,f);} fclose(f);
}
