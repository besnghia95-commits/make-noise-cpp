#include "LoopbackAnalyzer.h"
#include <cmath>
#include <complex>
namespace mn {
void LoopbackAnalyzer::prepare(int sr){std::lock_guard<std::mutex> lock(ringMutex); sampleRate=sr; meaRing.assign(ringSize,0); refRing.assign(ringSize,0); writePos=0; dropped.store(0); clearGen.fetch_add(1);}
void LoopbackAnalyzer::clear(){std::lock_guard<std::mutex> lock(ringMutex); clearGen.fetch_add(1); writePos.store(0); dropped.store(0);}
void LoopbackAnalyzer::push(const float* mea,const float* ref,int frames){
 std::unique_lock<std::mutex> lock(ringMutex,std::try_to_lock); if(!lock.owns_lock()){dropped.fetch_add((uint64_t)frames);return;}
 if(meaRing.empty()) return; uint64_t pos=writePos.load(std::memory_order_relaxed);
 for(int i=0;i<frames;++i){size_t idx=(size_t)((pos+i)&(ringSize-1));
  meaRing[idx]=std::isfinite(mea[i])?mea[i]:0.0f;
  refRing[idx]=std::isfinite(ref[i])?ref[i]:0.0f;}
 writePos.store(pos+frames,std::memory_order_release);
}
static double rmsDb(const std::vector<float>& v){double s=0;for(float x:v)if(std::isfinite(x))s+=(double)x*x;
 double rms=v.empty()?0:std::sqrt(s/v.size()); return rms>1e-12?20*std::log10(rms):-120;}
LoopbackResult LoopbackAnalyzer::analyze(){
 LoopbackResult r; std::vector<float> mea,ref; int n=0;
 { std::lock_guard<std::mutex> lock(ringMutex); uint64_t total=writePos.load();
   n=(int)std::min<uint64_t>(total,(uint64_t)sampleRate*5);
   if(n<sampleRate){r.dropped=dropped.load();r.summary=juce::String::fromUTF8("Chưa đủ dữ liệu: cần phát Pink ít nhất 5 giây rồi bấm Phân tích, dropped ")+juce::String((juce::int64)r.dropped)+juce::String::fromUTF8(" mẫu");return r;}
   mea.resize((size_t)n); ref.resize((size_t)n); uint64_t start=total-(uint64_t)n;
   for(int i=0;i<n;++i){size_t idx=(size_t)((start+(uint64_t)i)&(ringSize-1));mea[(size_t)i]=meaRing[idx];ref[(size_t)i]=refRing[idx];} }
 r.dropped=dropped.load(); r.meaDbfs=rmsDb(mea); r.refDbfs=rmsDb(ref);
 // Cross-correlation delay search +-50ms on decimated-by-4 signals, parabolic refine omitted (sample accuracy noted).
 int maxLag=sampleRate/20; double best=-1e100; int bestLag=0;
 for(int lag=-maxLag;lag<=maxLag;lag+=4){double s=0;int cnt=0;
  for(int i=maxLag;i<n-maxLag;i+=4){int j=i-lag; if(j>=0&&j<n){s+=(double)mea[i]*ref[j];++cnt;}}
  if(cnt&&s/cnt>best){best=s/cnt;bestLag=lag;}}
 // refine +-4 samples
 for(int lag=bestLag-4;lag<=bestLag+4;++lag){double s=0;int cnt=0;
  for(int i=maxLag;i<n-maxLag;++i){int j=i-lag;if(j>=0&&j<n){s+=(double)mea[i]*ref[j];++cnt;}}
  if(cnt&&s/cnt>best){best=s/cnt;bestLag=lag;}}
 r.delayMs=1000.0*bestLag/sampleRate;
 // Band transfer H=Sxy/Sxx at log bands after delay compensation, coherence from segment averages.
 const int seg=8192; const int avgDepth=16; // Avg 16 segment averages (evenly spaced over the 5s capture)
 struct Band{double magDb,phaseRad,coh;}; std::vector<Band> bandList;
 for(double freq=100;freq<=10000;freq*=1.122462048309373){ // 1/6 octave steps
  std::complex<double> sxy=0,sxx=0,syy=0; int segs=0;
  int maxBase=n-seg; if(maxBase<=0) continue;
  for(int k=0;k<avgDepth;++k){ int base=(int)((int64_t)maxBase*k/(avgDepth-1));
   std::complex<double> X=0,Y=0;
   auto step=std::exp(std::complex<double>(0,-2*juce::MathConstants<double>::pi*freq/sampleRate));
   std::complex<double> e=1;
   for(int i=0;i<seg;++i){int j=base+i-bestLag;
    if(j>=0&&j<n){double w=0.5-0.5*std::cos(2*juce::MathConstants<double>::pi*i/(seg-1));
     X+=ref[j]*w*e; Y+=mea[base+i]*w*e;}
    e*=step;}
   sxy+=std::conj(X)*Y; sxx+=std::conj(X)*X; syy+=std::conj(Y)*Y; ++segs;}
  if(std::abs(sxx)<1e-18||segs<2) continue;
  auto H=sxy/sxx; double coh=std::norm(sxy)/(std::abs(sxx)*std::abs(syy)+1e-30);
  if(!std::isfinite(H.real())||!std::isfinite(H.imag())
     ||!std::isfinite(coh)||std::abs(H)<=0) continue;
  bandList.push_back({20*std::log10(std::abs(H)),std::arg(H),
                      juce::jlimit(0.0,1.0,coh)});
 }
 // 1/6-octave smoothing: 3-band moving average (mag/coh linear, phase as unit vectors)
 double magSum=0,phaseX=0,phaseY=0,cohSum=0; int bands=0;
 for(size_t i=0;i<bandList.size();++i){ double m=0,c=0,px=0,py=0; int cnt=0;
  for(int d=-1;d<=1;++d){ long j=(long)i+d; if(j<0||j>=(long)bandList.size()) continue;
   m+=bandList[(size_t)j].magDb; c+=bandList[(size_t)j].coh;
   px+=std::cos(bandList[(size_t)j].phaseRad); py+=std::sin(bandList[(size_t)j].phaseRad); ++cnt; }
  magSum+=m/cnt; cohSum+=c/cnt; phaseX+=px/cnt; phaseY+=py/cnt; ++bands; }
 if(bands){r.magnitudeDb=magSum/bands;r.phaseDeg=std::atan2(phaseY,phaseX)*180/juce::MathConstants<double>::pi;
  if(r.phaseDeg<=-180.0)r.phaseDeg+=360.0; // (-180,180]
  r.coherence=100*cohSum/bands;r.valid=true;
  bool pass=std::abs(r.magnitudeDb)<=1&&std::abs(r.phaseDeg)<=5&&r.coherence>=95&&r.dropped==0;
  r.summary=juce::String(pass?juce::String::fromUTF8("ĐẠT ngưỡng loopback: "):juce::String::fromUTF8("CHƯA ĐẠT ngưỡng loopback: "))
   +"Delay "+juce::String(r.delayMs,2)+" ms, Magnitude "+juce::String(r.magnitudeDb,2)
   +juce::String::fromUTF8(" dB, Phase sau bù ")+juce::String(r.phaseDeg,1)+juce::String::fromUTF8("°, Coherence ")+juce::String(r.coherence,1)
   +"%, Mea "+juce::String(r.meaDbfs,1)+" dBFS, Ref "+juce::String(r.refDbfs,1)+" dBFS, dropped "+juce::String((juce::int64)r.dropped)+juce::String::fromUTF8(" mẫu (100Hz-10kHz, Avg16, làm mượt 1/6 Oct)");
 } else r.summary=juce::String::fromUTF8("Không đủ tín hiệu Ref để phân tích, dropped ")+juce::String((juce::int64)r.dropped)+juce::String::fromUTF8(" mẫu");
 return r;
}
LoopbackResult LoopbackAnalyzer::goldenSelfTest(){ // golden: ref=pink-like noise, mea delayed 240 samples (5ms@48k), gain 1
 LoopbackAnalyzer a; a.prepare(48000); std::vector<float> ref(48000*3),mea(48000*3,0); uint32_t s=12345;
 for(size_t i=0;i<ref.size();++i){s=s*1664525u+1013904223u;ref[i]=(((s>>9)&0x7fffff)/4194304.0f-1.0f)*0.1f; if(i>=240)mea[i]=ref[i-240];}
 a.push(mea.data(),ref.data(),(int)ref.size()); auto r=a.analyze();
 r.summary=juce::String::fromUTF8("Tự kiểm độ trễ kỳ vọng 5.00ms, đo ")+juce::String(r.delayMs,2)+"ms; "+r.summary; return r;}
}
