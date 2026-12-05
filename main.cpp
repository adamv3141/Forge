// Forge - a small, fast Direct3D 11 renderer for developers working on weak hardware.
//  - picks the strongest GPU (your Radeon instead of the Intel chip)
//  - MSAA, anisotropic tiled floor, PBR materials (plaster, brushed metal, mirror, marble), soft shadows
//  - a real planar mirror, five stateless GPU particle effects on pedestals, model import (obj, glb, gltf, stl)
//  - renders at an adaptive internal resolution and upscales to hold your target fps (measured with GPU timers)
// Usage: forge.exe [S K width height adapterIndex] [model]
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <d3d11.h>
#include <dxgi1_5.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <vector>
#include <string>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include "loaders.h"
#include "scene.h"
#include "gmath.h"
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"d3d11.lib")
#pragma comment(lib,"dxgi.lib")
#pragma comment(lib,"d3dcompiler.lib")
using Microsoft::WRL::ComPtr;

#define CK(x) do{HRESULT _h=(x);if(FAILED(_h)){printf("FAILED 0x%08X at %s:%d\n",(unsigned)_h,__FILE__,__LINE__);MessageBoxA(0,"A Direct3D call failed. See the console window.","Forge",MB_OK);exit(1);}}while(0)

// ------------------------------------------------------------------------------------------------ shaders
static const char* kShader =
R"HLSL(
#define ORTHO 13.5
#define LDEPTH 59.9
#define MIRROR_Z -9.35
cbuffer CB:register(b0){ float4x4 vp; float4x4 lvp; float4 cam; float4 ld; float4 prm; float4 prm2; float4 prm3; };
// prm: x = 1 while rendering the mirror image, y = flags (1 shadows, 2 surface detail), z = sharpen, w = mirror plane z
// prm2: xy = internal render size, z = shadow map size      prm3: y = 1 when the mirror is on
cbuffer PB:register(b1){ float4 po; float4 pp; };   // particles: po = emitter xyz + effect type, pp = time, count, size scale
Texture2D shMap:register(t0);
Texture2D scene:register(t1);
Texture2D refl:register(t2);
Texture2D floorTex:register(t3);
Texture2D parts:register(t4);
SamplerState lin:register(s0);
SamplerComparisonState shCmp:register(s1);
SamplerState aniso:register(s2);

struct VI{float3 p:POSITION; float3 n:NORMAL; float4 c:COLOR;};
struct VO{float4 pos:SV_Position; float3 wp:TEXCOORD0; float3 n:TEXCOORD1; float4 c:TEXCOORD2;};
VO VSScene(VI i){ VO o; o.wp=i.p; o.n=i.n; o.c=i.c; o.pos=mul(vp,float4(i.p,1)); return o; }
float4 VSShadow(float3 p:POSITION):SV_Position{ return mul(lvp,float4(p,1)); }

float hs(float3 p){ p=frac(p*0.3183099+0.1); p*=17.0; return frac(p.x*p.y*p.z*(p.x+p.y+p.z)); }
float noise3(float3 x){
  float3 i=floor(x),f=frac(x),u=f*f*(3.0-2.0*f);
  return lerp(lerp(lerp(hs(i),hs(i+float3(1,0,0)),u.x),lerp(hs(i+float3(0,1,0)),hs(i+float3(1,1,0)),u.x),u.y),
              lerp(lerp(hs(i+float3(0,0,1)),hs(i+float3(1,0,1)),u.x),lerp(hs(i+float3(0,1,1)),hs(i+float3(1,1,1)),u.x),u.y),u.z);
}
float3 aces(float3 x){ return saturate((x*(2.51*x+0.03))/(x*(2.43*x+0.59)+0.14)); }
float3 envc(float3 d){   // simple environment: sky above the horizon, dark ground below
  float t=saturate(d.y*0.5+0.5);
  float3 sky=lerp(float3(0.72,0.78,0.88),float3(0.22,0.40,0.85),pow(t,0.6));
  return lerp(float3(0.16,0.15,0.14),sky,smoothstep(-0.08,0.12,d.y));
}
// Anti-aliased repeating line: box-filtered coverage of a line of half width w (world units) every `cell` units.
float lineAA(float x,float cell,float w,float aa){
  x/=cell; w/=cell; aa=max(aa/cell,1e-5);
  float d=abs(frac(x+0.5)-0.5);
  float lo=max(d-0.5*aa,-w), hi=min(d+0.5*aa,w);
  return saturate((hi-lo)/aa);
}
static const float2 BS[8]={float2(-2,-2),float2(2,-2),float2(-2,2),float2(2,2),float2(0,-3),float2(0,3),float2(-3,0),float2(3,0)};
// Smooth shadows: blocker search sets the penumbra, then a 3x3 tent PCF. Outside the shadow map everything is lit.
float shadowTerm(float3 wp,float3 ng,float ndl){
  float texelW=(2.0*ORTHO)/prm2.z;
  float4 lp=mul(lvp,float4(wp+ng*texelW*(0.8+1.5*(1.0-ndl)),1));
  float2 uv=lp.xy*float2(0.5,-0.5)+0.5; float z=lp.z-0.0003;
  float2 e2=abs(uv*2.0-1.0); float edge=max(e2.x,e2.y);
  if(edge>=1.0||z>=1.0||z<=0.0) return 1.0;
  float fade=saturate((1.0-edge)*8.0);
  int sz=(int)prm2.z; float2 tc=uv*prm2.z;
  float bsum=0.0,bn=0.0;
  [unroll] for(int k=0;k<8;k++){
    int2 q=clamp(int2(tc+BS[k]),int2(0,0),int2(sz-1,sz-1));
    float d=shMap.Load(int3(q,0)).r;
    if(d<z){bsum+=d;bn+=1.0;}
  }
  if(bn<0.5) return 1.0;
  float zb=bsum/bn;
  float pen=(z-zb)*LDEPTH*0.06/texelW;
  float r=clamp(pen,1.0,2.5);
  float s=0.0;
  [unroll] for(int j=-1;j<=1;j++){
    [unroll] for(int m=-1;m<=1;m++){
      float w=(m==0?2.0:1.0)*(j==0?2.0:1.0);
      s+=w*shMap.SampleCmpLevelZero(shCmp,uv+float2(m,j)*r/prm2.z,z);
    }
  }
  return lerp(1.0,s*(1.0/16.0),fade);
}
)HLSL"
R"HLSL(
static const float2 T6[6]={float2(-1,0),float2(1,0),float2(-0.5,0.7),float2(0.5,0.7),float2(-0.5,-0.7),float2(0.5,-0.7)};
float3 reflSample(float2 uv,float2 rad){   // glossy planar reflection: six taps stretched along x (brushed metal)
  float3 sky=lerp(float3(0.62,0.74,0.90),float3(0.30,0.50,0.88),smoothstep(0.6,0.0,uv.y));
  float3 acc=float3(0,0,0);
  [unroll] for(int k=0;k<6;k++){
    float4 r=refl.SampleLevel(lin,uv+T6[k]*rad,0);
    acc+=sky*(1.0-r.a)+r.rgb;
  }
  return acc*(1.0/6.0);
}
float4 PSScene(VO i):SV_Target{
  if(prm.x>0.5) clip(i.wp.z-prm.w);               // mirror pass: keep only what is in front of the mirror
  float3 dpx=ddx(i.wp), dpy=ddy(i.wp);
  int mat=(int)(i.c.w+0.5);
  float3 v=normalize(cam.xyz-i.wp);
  float3 n=normalize(i.n); float3 ng=n;
  float3 L=normalize(ld.xyz);
  uint fl=(uint)prm.y;
  float2 suv=i.pos.xy/prm2.xy;
  float dist=length(cam.xyz-i.wp);
  bool faceMir=prm3.y>0.5&&prm.x<0.5&&n.z>0.7&&cam.z>MIRROR_Z;   // front of the mirror / metal wall, seen from the front
  if(mat==4&&faceMir){                           // mirror: show the planar reflection
    float4 r=refl.SampleLevel(lin,suv,0);
    float3 sky=lerp(float3(0.62,0.74,0.90),float3(0.30,0.50,0.88),smoothstep(0.6,0.0,suv.y));
    return float4((sky*(1.0-r.a)+r.rgb)*0.94,1.0);
  }
  if(mat==4) mat=3;                              // back and sides of the mirror slab: brushed metal
  float3 alb=i.c.rgb; float rough=0.32, metal=0.0, ao=1.0, seamM=0.0;
  if(mat==1){                                    // polished stone tiles: one mip-mapped tile, flipped and tinted per tile
    float2 id=floor(i.wp.xz);
    float h=hs(float3(id.x,id.y,7.0)), h2=hs(float3(id.y,id.x,19.0));
    float2 f=frac(i.wp.xz);
    if(h>0.5) f.x=1.0-f.x;
    if(h2>0.5) f.y=1.0-f.y;
    float4 ft=floorTex.SampleGrad(aniso,f,dpx.xz,dpy.xz);
    float par=abs(fmod(id.x+id.y,2.0));
    alb=ft.rgb*(0.95+0.10*h)*lerp(1.0,0.92,par); rough=ft.a;
    float2 q=i.wp.xz; ao=1.0-0.30*exp(-dot(q,q)*0.12);
  } else if(mat==2){                             // plain plaster wall with panel seams and a baseboard
    float2 aa=abs(dpx.xy)+abs(dpy.xy);
    float seam=max(lineAA(i.wp.x,1.5,0.008,aa.x),lineAA(i.wp.y,1.5,0.008,aa.y));
    float nz=noise3(i.wp*7.0)*0.5+noise3(i.wp*23.0)*0.3;
    alb=i.c.rgb*(0.9+0.2*nz)*(1.0-0.35*seam);
    alb=lerp(alb*0.45,alb,smoothstep(0.20,0.25,i.wp.y-(-1.6)));
    rough=0.88;
  } else if(mat==3){                             // brushed metal with panel seams
    float2 aa=abs(dpx.xy)+abs(dpy.xy);
    float seam=max(lineAA(i.wp.x,1.4,0.012,aa.x),lineAA(i.wp.y,1.4,0.012,aa.y));
    float br=noise3(float3(i.wp.x*1.5,i.wp.y*110.0,i.wp.z*1.5));
    alb=float3(0.80,0.81,0.84)*(0.92+0.12*noise3(i.wp*3.0))*(1.0-0.75*seam);
    metal=1.0; rough=lerp(0.22+0.22*br,0.7,seam); seamM=seam;
  } else if(mat==5){                             // polished marble
    float m=noise3(i.wp*2.5)*0.65+noise3(i.wp*7.0)*0.35;
    float vein=1.0-smoothstep(0.0,0.035,abs(m-0.52));
    alb=lerp(float3(0.93,0.92,0.90),float3(0.45,0.46,0.50),vein*0.8); rough=lerp(0.15,0.35,vein);
  } else if((fl&2)&&dist<12.0){                  // painted objects: fine surface grain (only up close)
    float e=0.01; float3 q=i.wp*38.0; float b0=noise3(q);
    float3 g=float3(noise3(q+float3(e,0,0))-b0,noise3(q+float3(0,e,0))-b0,noise3(q+float3(0,0,e))-b0)/e;
    n=normalize(n-0.06*(g-n*dot(g,n)));
    alb*=0.9+0.2*noise3(q*0.2);
  }
  if(mat==0||mat==5) ao*=lerp(0.6,1.0,smoothstep(0.0,0.7,i.wp.y-(-1.6)));   // objects darken toward the floor
  float ndl=max(dot(n,L),0.0);
  float vis=1.0; if((fl&1)&&ndl>0.0) vis=shadowTerm(i.wp,ng,ndl);
  float3 h=normalize(L+v); float nh=saturate(dot(n,h)), nv=max(dot(n,v),1e-3), vh=saturate(dot(v,h));
  float a=rough*rough, a2=a*a, dd=nh*nh*(a2-1.0)+1.0, D=a2/(3.14159265*dd*dd+1e-6);
  float3 F0=lerp(float3(0.04,0.04,0.04),alb,metal);
  float3 F=F0+(1.0-F0)*pow(1.0-vh,5.0);
  float k=(rough+1.0)*(rough+1.0)/8.0;
  float G=(ndl/(ndl*(1.0-k)+k))*(nv/(nv*(1.0-k)+k));
  float3 spec=D*G*F/(4.0*nv*max(ndl,1e-3));
  float3 kd=(1.0-F)*(1.0-metal);
  float3 sun=lerp(float3(1.0,0.55,0.30),float3(1.0,0.93,0.80),saturate(ld.w*1.6))*3.2;
  float3 col=(kd*alb/3.14159265+spec)*sun*ndl*vis;
  float3 amb=lerp(float3(0.20,0.17,0.15),float3(0.40,0.50,0.70),n.y*0.5+0.5);
  col+=kd*alb*amb*0.42*ao;
  float3 Fe=F0+(max(float3(1,1,1)*(1.0-rough),F0)-F0)*pow(1.0-nv,5.0);
  col+=envc(reflect(-v,n))*Fe*ao*lerp(1.0,0.35,rough);
  col=pow(aces(col),1.0/2.2);
  if(mat==3&&faceMir){                           // brushed metal wall: blurred planar reflection of the scene
    float3 rc=reflSample(suv,float2(rough*0.05,rough*0.012));
    float fr=saturate(dot(Fe,float3(0.3333,0.3333,0.3333)))*0.95*(1.0-seamM);
    col=lerp(col,rc*alb*1.1,fr);
  }
  col=lerp(col,float3(0.62,0.74,0.90),mat==1?1.0-exp(-dist*0.02):0.0);
  return float4(col,1.0);
}
)HLSL"
R"HLSL(
struct FO{float4 pos:SV_Position; float2 uv:TEXCOORD0;};
FO VSFull(uint id:SV_VertexID){
  FO o; float2 uv=float2((id<<1)&2,id&2);
  o.uv=uv; o.pos=float4(uv*float2(2,-2)+float2(-1,1),0,1); return o;
}
float3 comp(float2 uv){   // scene target is premultiplied: sky shows where coverage is missing
  float4 c=scene.SampleLevel(lin,uv,0);
  float3 sky=lerp(float3(0.62,0.74,0.90),float3(0.30,0.50,0.88),smoothstep(0.6,0.0,uv.y));
  return sky*(1.0-c.a)+c.rgb;
}
float4 PSBlit(FO i):SV_Target{
  float2 d=1.0/prm2.xy;
  float3 c=comp(i.uv);
  if(prm.z>0.001){
    float3 avg=(comp(i.uv+float2(d.x,0))+comp(i.uv-float2(d.x,0))+comp(i.uv+float2(0,d.y))+comp(i.uv-float2(0,d.y)))*0.25;
    c=saturate(c+(c-avg)*prm.z);
  }
  if(prm3.w>0.5){ float4 pt=parts.SampleLevel(lin,i.uv,0); c=c*(1.0-pt.a)+pt.rgb; }   // particle layer (premultiplied)
  return float4(c,1.0);
}

// ---- stateless GPU particles: position is a pure function of (particle id, time), so there are no buffers to update
float hsh(float n){ return frac(sin(n*127.1)*43758.5453); }
static const float2 Q6[6]={float2(-1,-1),float2(1,-1),float2(-1,1),float2(1,-1),float2(1,1),float2(-1,1)};
struct PartOut{float4 pos:SV_Position; float2 uv:TEXCOORD0; float4 col:TEXCOORD1;};
PartOut VSPart(uint vid:SV_VertexID,uint iid:SV_InstanceID){
  PartOut o; float id=(float)iid; float t=pp.x; int ty=(int)po.w;
  float h1=hsh(id+1.0),h2=hsh(id+7.3),h3=hsh(id+13.7),h4=hsh(id+23.1);
  float3 p=po.xyz; float size=0.1; float4 col=float4(0,0,0,0);
  if(ty==0){          // fire (additive)
    float a=frac(t/1.1+h1); float ang=6.2831853*h2; float r=0.38*(1.0-a)*h3;
    p+=float3(cos(ang)*r+sin(t*4.0+h4*30.0)*0.14*a, a*2.6, sin(ang)*r+cos(t*3.3+h4*20.0)*0.14*a);
    size=lerp(0.30,0.05,a);
    float3 c=lerp(float3(1.0,0.80,0.30),float3(1.0,0.22,0.04),saturate(a*1.7));
    col=float4(c,(1.0-a)*(1.0-a)*0.6);
  } else if(ty==1){   // smoke (alpha)
    float a=frac(t/4.5+h1);
    p+=float3(sin(h2*6.28+t*0.4)*0.30*a+0.9*a*a, a*3.8, cos(h3*6.28+t*0.35)*0.30*a);
    size=lerp(0.30,1.4,a); float g=0.20+0.12*h4;
    col=float4(g,g,g,sin(a*3.14159)*0.30);
  } else if(ty==2){   // fountain (additive)
    float a=frac(t/1.15+h1); float tt=a*1.15; float ang=6.2831853*h3;
    float3 vel=float3(cos(ang)*0.9*h2,5.0+0.6*h4,sin(ang)*0.9*h2);
    p+=vel*tt+float3(0,-4.9*tt*tt,0);
    size=0.07; col=float4(0.55,0.78,1.0,0.95*(1.0-a*a));
  } else if(ty==3){   // snow falling over the pedestal (alpha)
    float a=frac(h3+t*0.12*(0.7+0.6*h4));
    p+=float3((h1-0.5)*2.8+sin(t*0.9+h4*20.0)*0.25, lerp(4.2,0.12,a), (h2-0.5)*2.8+cos(t*0.8+h2*30.0)*0.25);
    size=0.035+0.03*h4; col=float4(1.0,1.0,1.0,0.9*saturate(a*12.0)*saturate((1.0-a)*12.0));
  } else {            // fireflies orbiting the pedestal (additive)
    float R=0.5+1.1*h1; float ang=t*(0.5+0.8*h2)*(h3>0.5?1.0:-1.0)+h4*6.2831853;
    p+=float3(cos(ang)*R,0.3+2.3*hsh(id+31.0)+sin(t*1.3+h1*30.0)*0.25,sin(ang)*R);
    size=0.05*(0.65+0.35*sin(t*4.0+h2*40.0));
    float3 c=0.6+0.4*cos(6.2831853*(h4+float3(0.0,0.33,0.67)));
    col=float4(c*1.4,1.0);
  }
  float3 right=normalize(vp[0].xyz), up=normalize(vp[1].xyz);
  float2 q=Q6[vid];
  float sz=size*pp.z;
  float cw=max(dot(vp[3],float4(p,1.0)),0.01);
  float pixW=2.0*0.4831*cw/max(pp.w,1.0);        // world size of one pixel of the particle layer at this depth
  float s2=max(sz,pixW*1.2);                     // never smaller than ~1 pixel (stops far particles from flickering)...
  col.a*=(sz*sz)/(s2*s2);                        // ...and keep the sprite's total brightness when it is clamped
  float3 wp=p+(right*q.x+up*q.y)*s2;
  o.pos=mul(vp,float4(wp,1)); o.uv=q; o.col=col;
  if(length(cam.xyz-wp)>70.0) o.pos=float4(0,0,2,1);
  return o;
}
float4 PSPart(PartOut i):SV_Target{
  float d=dot(i.uv,i.uv); float m=saturate(1.0-d); m*=m;
  float a=i.col.a*m; return float4(i.col.rgb*a,a);
}
)HLSL";


// ------------------------------------------------------------------------------------------------ input
static float gYaw=0.f,gPitch=-0.12f,gSpeed=4.f,gPos[3]={0.f,1.4f,10.5f};
static bool gDrag=false,gQuit=false,gVsync=false,gAuto=true,gShadow=true,gBump=true,gCycle=false,gMirror=true,gMSAA=true,gCull=true,gMsaaChanged=false;
static int gLX=0,gLY=0,gTargetIdx=3,gExtraIdx=0,gPartIdx=3,gPartScaleIdx=0;
static float gManual=0,gSunAz=0.9f,gSunEl=0.6f;
static const int kTargets[5]={30,60,90,120,144};
static const int kExtra[5]={0,25,100,300,800};
static const float kPart[6]={0.f,0.25f,0.5f,1.f,2.f,4.f};
static const char* kPartName[6]={"off","25%","50%","100%","200%","400%"};
static const float kPartScale[3]={0.5f,0.75f,1.0f};   // resolution of the particle layer relative to the scene
static std::string gDrop; static bool gUnload=false; static MeshData gModel; static bool gHasModel=false;
static double Now(){LARGE_INTEGER f,c;QueryPerformanceFrequency(&f);QueryPerformanceCounter(&c);return (double)c.QuadPart/(double)f.QuadPart;}
static LRESULT CALLBACK WndProc(HWND h,UINT m,WPARAM w,LPARAM l){
  switch(m){
    case WM_LBUTTONDOWN: SetCapture(h);gDrag=true;gLX=GET_X_LPARAM(l);gLY=GET_Y_LPARAM(l);return 0;
    case WM_LBUTTONUP: ReleaseCapture();gDrag=false;return 0;
    case WM_MOUSEMOVE: if(gDrag){int x=GET_X_LPARAM(l),y=GET_Y_LPARAM(l);gYaw+=(x-gLX)*0.004f;gPitch-=(y-gLY)*0.004f;
      if(gPitch<-1.5f)gPitch=-1.5f;if(gPitch>1.5f)gPitch=1.5f;gLX=x;gLY=y;}return 0;
    case WM_MOUSEWHEEL:{float s=GET_WHEEL_DELTA_WPARAM(w)>0?1.2f:0.8333f;gSpeed=std::min(60.f,std::max(0.5f,gSpeed*s));return 0;}
    case WM_KEYDOWN:
      if(w==VK_ESCAPE)gQuit=true;
      if(w=='1')gShadow=!gShadow;
      if(w=='2')gBump=!gBump;
      if(w=='3')gAuto=!gAuto;
      if(w=='4')gTargetIdx=(gTargetIdx+1)%5;
      if(w=='5'||w=='V')gVsync=!gVsync;
      if(w=='6')gMirror=!gMirror;
      if(w=='7'){gMSAA=!gMSAA;gMsaaChanged=true;}
      if(w=='8')gCull=!gCull;
      if(w=='9'){gPartScaleIdx=(gPartScaleIdx+1)%3;gMsaaChanged=true;}
      if(w=='O')gCycle=true;
      if(w=='P')gPartIdx=(gPartIdx+1)%6;
      if(w=='X')gUnload=true;
      if(w=='R'){gYaw=0.f;gPitch=-0.12f;gPos[0]=0.f;gPos[1]=1.4f;gPos[2]=10.5f;}
      if(w==VK_OEM_4){gAuto=false;gManual=-0.05f;}   // [
      if(w==VK_OEM_6){gAuto=false;gManual=+0.05f;}   // ]
      return 0;
    case WM_DROPFILES:{ char path[MAX_PATH]; if(DragQueryFileA((HDROP)w,0,path,MAX_PATH))gDrop=path; DragFinish((HDROP)w); return 0; }
    case WM_DESTROY: gQuit=true;PostQuitMessage(0);return 0;
  }
  return DefWindowProcA(h,m,w,l);
}

struct GpuTimer{ ComPtr<ID3D11Query> dj,t0,t1; bool pending=false; };
struct CBData{ Mat vp,lvp; float cam[4],ld[4],prm[4],prm2[4],prm3[4]; };

int main(int argc,char** argv){
  std::vector<std::string> na; std::string modelArg;
  for(int i=1;i<argc;i++){ std::string a=argv[i],e=ExtOf(a); if(e=="obj"||e=="glb"||e=="gltf"||e=="stl"||e=="blend")modelArg=a; else na.push_back(a); }
  int S=na.size()>1?atoi(na[0].c_str()):300,K=na.size()>1?atoi(na[1].c_str()):250;
  int W=na.size()>3?atoi(na[2].c_str()):1280,H=na.size()>3?atoi(na[3].c_str()):720;
  int forced=na.size()>4?atoi(na[4].c_str()):-1;
  S=std::max(S,8);K=std::max(K,4);

  WNDCLASSA wc{};wc.lpfnWndProc=WndProc;wc.hInstance=GetModuleHandleA(nullptr);wc.lpszClassName="ForgeWnd";wc.hCursor=LoadCursorA(nullptr,(LPCSTR)IDC_ARROW);RegisterClassA(&wc);
  DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;RECT rc{0,0,W,H};AdjustWindowRect(&rc,style,FALSE);
  HWND hwnd=CreateWindowA("ForgeWnd","Forge",style|WS_VISIBLE,CW_USEDEFAULT,CW_USEDEFAULT,rc.right-rc.left,rc.bottom-rc.top,nullptr,nullptr,wc.hInstance,nullptr);
  DragAcceptFiles(hwnd,TRUE);

  // --- pick the strongest GPU
  ComPtr<IDXGIFactory1> fac; CK(CreateDXGIFactory1(IID_PPV_ARGS(&fac)));
  ComPtr<IDXGIAdapter1> ad; SIZE_T bestMem=0; int bestIdx=-1;
  printf("Adapters:\n");
  for(UINT i=0;;i++){
    ComPtr<IDXGIAdapter1> a; if(fac->EnumAdapters1(i,&a)==DXGI_ERROR_NOT_FOUND)break;
    DXGI_ADAPTER_DESC1 d; a->GetDesc1(&d);
    printf("  [%u] %ls  (%zu MB dedicated)\n",i,d.Description,(size_t)(d.DedicatedVideoMemory>>20));
    if(d.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)continue;
    if((int)i==forced){bestIdx=(int)i;bestMem=(SIZE_T)-1;ad=a;continue;}
    if(d.DedicatedVideoMemory>bestMem||(bestIdx<0)){ if(bestMem!=(SIZE_T)-1){bestMem=d.DedicatedVideoMemory;bestIdx=(int)i;ad=a;} }
  }
  if(!ad){MessageBoxA(0,"No usable GPU found.","Forge",MB_OK);return 1;}
  DXGI_ADAPTER_DESC1 ades; ad->GetDesc1(&ades); printf("Using: %ls\n",ades.Description);

  ComPtr<ID3D11Device> dev; ComPtr<ID3D11DeviceContext> ctx;
  D3D_FEATURE_LEVEL fls[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0}; D3D_FEATURE_LEVEL got;
  CK(D3D11CreateDevice(ad.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,0,fls,2,D3D11_SDK_VERSION,&dev,&got,&ctx));
  { ComPtr<IDXGIDevice1> d1; if(SUCCEEDED(dev.As(&d1))) d1->SetMaximumFrameLatency(1); }
  { UINT q=0; dev->CheckMultisampleQualityLevels(DXGI_FORMAT_R8G8B8A8_UNORM,4,&q); if(!q){gMSAA=false;printf("4x MSAA is not supported on this GPU.\n");} }

  BOOL tearing=FALSE; { ComPtr<IDXGIFactory5> f5; if(SUCCEEDED(fac.As(&f5))) f5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,&tearing,sizeof(tearing)); }
  ComPtr<IDXGIFactory2> f2; CK(fac.As(&f2));
  DXGI_SWAP_CHAIN_DESC1 sd{}; sd.Width=W;sd.Height=H;sd.Format=DXGI_FORMAT_R8G8B8A8_UNORM;sd.SampleDesc.Count=1;
  sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;sd.BufferCount=2;sd.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;sd.Flags=tearing?DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING:0;
  ComPtr<IDXGISwapChain1> sc; CK(f2->CreateSwapChainForHwnd(dev.Get(),hwnd,&sd,nullptr,nullptr,&sc));
  fac->MakeWindowAssociation(hwnd,DXGI_MWA_NO_ALT_ENTER);
  ComPtr<ID3D11Texture2D> back; CK(sc->GetBuffer(0,IID_PPV_ARGS(&back)));
  ComPtr<ID3D11RenderTargetView> backRTV; CK(dev->CreateRenderTargetView(back.Get(),nullptr,&backRTV));

  // --- shaders
  auto Compile=[&](const char* entry,const char* target)->ComPtr<ID3DBlob>{
    ComPtr<ID3DBlob> code,err;
    HRESULT hr=D3DCompile(kShader,strlen(kShader),"forge.hlsl",nullptr,nullptr,entry,target,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&err);
    if(err&&err->GetBufferSize())printf("%s\n",(const char*)err->GetBufferPointer());
    if(FAILED(hr)){MessageBoxA(0,"Shader compile failed. See the console win
