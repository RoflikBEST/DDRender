#include "game/client/components/demo_camera_track.h"
#include "engine/shared/video.h"
#include <cassert>
#include <cstring>
#include <cstdio>
int main() {
 CDemoCameraTrack t;
 t.m_vKeys={{0,{0.f,50.f},10,true},{50,{100.f,0.f},20,false},{150,{-10.f,30.f},-2,true}};
 assert(t.Sample(-2).m_Scale==10 && t.Sample(155).m_Scale==-2);
 assert(t.Sample(25).m_Pos.x==50 && t.Sample(25).m_Pos.y==25);
 assert(t.Sample(12.5).m_Pos.x==15.625f);
 assert(t.Sample(100).m_Pos.x==45 && t.Sample(100).m_Scale==9);
 float x=-1;
 for(int i=0;i<=240;++i){auto k=t.Sample(i*50.f/240.f);assert(k.m_Pos.x>x);x=k.m_Pos.x;}
 const char *names[] = {".mp4","_tee.mov","_background.mov","_background.mp4","_background.mov","_map.mov","_map.mov","_background.mov","_background.mp4","_background.mp4"};
 int counts[]={1,1,2,2,1,1,2,3,1,3};
 for(int m=0;m<10;++m){
  CVideoLayers l{m};assert(l.Count()==counts[m] && !strcmp(l.Suffix(0),names[m]));
  if(l.Pair())assert(l.Tee() && !strcmp(l.Suffix(1),"_tee.mov"));
  if(l.Triple())assert(l.Background() && l.Map() && !strcmp(l.Suffix(2),"_map.mov"));
  assert((m==0?1:0)+l.Background()+l.Map()+l.Tee()==l.Count());
 }
 puts("PASS: 241 camera samples, key boundaries, linear/ease, 10 output configurations");
}
