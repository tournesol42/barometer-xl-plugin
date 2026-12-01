#include "../Source/dsp/DelayEngine.h"
#include <fstream>
#include <cmath>
using namespace bxl;
int main(){ const double sr=48000; const int B=128; DelayEngine p(sr); const int N=(int)std::lround(12*sr/B); std::vector<float> out((size_t)N*B*2); long long t=0;
 auto inp=[](double t){return (std::fmod(t,0.75)<0.03?0.7*std::sin(2*PI*660*t):0)+0.1*std::sin(2*PI*110*t);};
 auto at=[&](int b,double s){return b==(int)std::lround(s*sr/B);}; const double NaN=std::nan("");
 std::vector<float> iL(B),iR(B),oL(B),oR(B);
 for(int b=0;b<N;b++){
  if(b==0){p.fb(0.6,0.5);double s[2]={0.3,0.45};p.time(s,0);}
  if(at(b,2)){double s[2]={0.2,0.6};p.time(s,0);}
  if(at(b,3)){double s[2]={0.25,0.4};p.time(s,0.3);}
  if(at(b,4))p.filter(-0.5);
  if(at(b,5))p.filter(0.4);
  if(at(b,6)){p.filter(0);p.engine(true);double l[2]={0.3,0.4},r[2]={1,1};p.otis(l,r,0.1);}
  if(at(b,7.5)){double r[2]={1.4983,-0.75};p.otis(nullptr,r,-1);}
  if(at(b,9)){double l[2]={0.15,0.8};p.otis(l,nullptr,-1);}
  if(at(b,10.5))p.engine(false);
  for(int k=0;k<B;k++){double v=inp((double)(t+k)/sr);iL[k]=(float)v;iR[k]=(float)(v*0.7);} t+=B;
  p.process(iL.data(),iR.data(),oL.data(),oR.data(),B);
  for(int k=0;k<B;k++){out[((size_t)b*B+k)*2]=oL[k];out[((size_t)b*B+k)*2+1]=oR[k];}}
 std::ofstream o("dly_cpp.f32",std::ios::binary);o.write((const char*)out.data(),out.size()*4);(void)NaN;}
