#include "timing_ui.h"
#include <vector>
using namespace nuitime;
static uint16_t FB[320*240];
static void pushfn(int16_t x,int16_t y,int16_t w,int16_t h,const uint16_t* px,void*){
  for(int r=0;r<h;r++) for(int c=0;c<w;c++) FB[(y+r)*320+x+c]=px[r*w+c];
}
static void dump(const char* fn){
  FILE*f=fopen(fn,"wb"); fprintf(f,"P6\n320 240\n255\n");
  for(int i=0;i<320*240;i++){uint16_t v=FB[i];uint8_t r=((v>>11)&31)*255/31,g=((v>>5)&63)*255/63,b=(v&31)*255/31;fputc(r,f);fputc(g,f);fputc(b,f);} fclose(f);
}
int main(){
  static TimingUI ui; ui.begin(pushfn,nullptr); ui.enter();
  TimingIn in; in.rpm=8500; in.tps=0; in.afr=14.7; in.speedKmh=0; in.sats=12; in.gpsFix=true;
  uint32_t t=1000; ui.update(in,t); dump("s1_idle.ppm");
  // ทัช: เลือก 420m แล้ว START
  printf("touch tab2 -> %d\n", ui.touch(190,45));
  printf("touch START -> %d\n", ui.touch(280,205));
  in.rpm=3000; ui.update(in,t+=28); dump("s2_armed.ppm");
  // ออกตัว: เร่งจาก 0 ถึง ~150 km/h ใน 12 วินาที (ความเร็วเพิ่มแบบเชิงเส้น) -> เช็คเวลาที่ 420 m
  float v=0; int steps=0; double dist=0;
  float ideal_t=-1;
  for(int i=0;i<2000;i++){
    t+=28; v+=0.9f*(28/1000.f*10); if(v>150)v=150;   // km/h
    in.speedKmh=v; in.rpm=4000+v*45; in.tps=20+v*0.3; in.afr=12.5; 
    ui.update(in,t);
    dist+=(v/3.6)*0.028; 
    if(i==150){ dump("s3_run.ppm"); printf("run: t=%.3f d=%.1f (truth d=%.1f)\n",ui.elapsedSec(),ui.distance(),dist);}
    if(ui.state()==T_DONE){ printf("done: t=%.3f d=%.1f truth_d=%.1f steps=%d\n",ui.elapsedSec(),ui.distance(),dist,i); break; }
  }
  dump("s4_done.ppm");
  in.speedKmh=0;in.rpm=1200; in.tps=0; ui.update(in,t+=28);
  printf("touch RESET -> %d\n", ui.touch(260,228)); ui.update(in,t+=28); dump("s5_reset.ppm");
  // สถานะสุดขั้ว
  in.rpm=12000;in.tps=72.5;in.afr=19;in.speedKmh=187;in.sats=3;in.gpsFix=false; ui.selectDistance(3); ui.update(in,t+=28); dump("s6_max.ppm");
  in.rpm=0;in.afr=0;ui.update(in,t+=28); ui.update(in,t+=28); ui.update(in,t+=28);ui.update(in,t+=28);ui.update(in,t+=28); dump("s7_zero.ppm");
}
