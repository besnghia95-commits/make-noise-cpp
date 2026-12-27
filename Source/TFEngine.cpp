#include "TFEngine.h"
#include <cmath>
#include <complex>
#include <algorithm>
namespace mn {
static const double PI=3.14159265358979323846;
static void fft(std::vector<std::complex<double>>& a,bool inverse){
 int n=(int)a.size();
 for(int i=1,j=0;i<n;++i){int bit=n>>1;for(;j&bit;bit>>=1)j^=bit;j^=bit;if(i<j)std::swap(a[i],a[j]);}
 for(int len=2;len<=n;len<<=1){double ang=2*PI/len*(inverse?1:-1);
  std::complex<double> wlen(std::cos(ang),std::sin(ang));
  for(int i=0;i<n;i+=len){std::complex<double> w(1,0);
   for(int j=0;j<len/2;++j){auto u=a[i+j];auto v=a[i+j+len/2]*w;a[i+j]=u+v;a[i+j+len/2]=u-v;w*=wlen;}}}
 if(inverse) for(auto&x:a)x/=(double)n;
}
void TFEngine::prepare(int sampleRate){sr=sampleRate;avgInit=false;writePos=0;
 std::fill(ringMea.begin(),ringMea.end(),0.0f);std::fill(ringRef.begin(),ringRef.end(),0.0f);}
void TFEngine::push(const float* mea,const float* ref,int frames){
 uint64_t pos=writePos.load(std::memory_order_relaxed);
 for(int i=0;i<frames;++i){ringMea[(pos+i)&(ringSize-1)]=mea[i];ringRef[(pos+i)&(ringSize-1)]=ref[i];}
 writePos.store(pos+frames,std::memory_order_release);
}
bool TFEngine::updateAverage(int avgDepth){
 uint64_t pos=writePos.load(std::memory_order_acquire);
 if(pos<(uint64_t)fftSize) return false;
 std::vector<std::complex<double>> mea(fftSize),ref(fftSize);
 uint64_t start=pos-fftSize;
 for(int i=0;i<fftSize;++i){double w=0.5-0.5*std::cos(2*PI*i/(fftSize-1));
  mea[i]=ringMea[(start+i)&(ringSize-1)]*w; ref[i]=ringRef[(start+i)&(ringSize-1)]*w;}
 fft(mea,false); fft(ref,false);
 int bins=fftSize/2+1;
 if(!avgInit||(int)avgSxx.size()!=bins){avgSxyRe.assign(bins,0);avgSxyIm.assign(bins,0);avgSxx.assign(bins,0);avgSyy.assign(bins,0);avgInit=true;}
 double alpha=1.0/std::max(1,avgDepth);
 for(int k=0;k<bins;++k){auto sxy=mea[k]*std::conj(ref[k]);double sxx=std::norm(ref[k]);double syy=std::norm(mea[k]);
  avgSxyRe[k]+=alpha*(sxy.real()-avgSxyRe[k]);avgSxyIm[k]+=alpha*(sxy.imag()-avgSxyIm[k]);
  avgSxx[k]+=alpha*(sxx-avgSxx[k]);avgSyy[k]+=alpha*(syy-avgSyy[k]);}
 return true;
}
TFFrame TFEngine::bandsFrame(int bandsPerOctave,double delayMs) const{
 TFFrame out; out.delayMs=delayMs;
 if(bandsPerOctave!=3&&bandsPerOctave!=6&&bandsPerOctave!=12
    &&bandsPerOctave!=24&&bandsPerOctave!=48) bandsPerOctave=6;
 int bins=fftSize/2+1;
 // bands 20Hz-20kHz
 for(double f=20.0;f<=20000.0;f*=std::pow(2.0,1.0/bandsPerOctave)){
  double lo=f*std::pow(2.0,-0.5/bandsPerOctave),hi=f*std::pow(2.0,0.5/bandsPerOctave);
  int k0=std::max(1,(int)std::floor(lo*fftSize/sr)),k1=std::min(bins-1,(int)std::ceil(hi*fftSize/sr));
  std::complex<double> sxy(0,0);double sxx=0,syy=0;
  for(int k=k0;k<=k1;++k){double hz=(double)k*sr/fftSize;
   // delay compensation: rotate Sxy by +2pi f delay
   double ang=2*PI*hz*delayMs/1000.0; std::complex<double> rot(std::cos(ang),std::sin(ang));
   sxy+=std::complex<double>(avgSxyRe[k],avgSxyIm[k])*rot; sxx+=avgSxx[k]; syy+=avgSyy[k];}
  out.centerHz.push_back(f);
  if(sxx>1e-20){auto h=sxy/sxx;out.magDb.push_back(20*std::log10(std::max(1e-9,std::abs(h))));
   out.phaseDeg.push_back(std::arg(h)*180.0/PI);
   out.coherence.push_back(std::min(1.0,std::norm(sxy)/std::max(1e-30,sxx*syy)));}
  else{out.magDb.push_back(-60);out.phaseDeg.push_back(0);out.coherence.push_back(0);}
 }
 out.valid=true; return out;
}
TFFrame TFEngine::compute(int bandsPerOctave,double delayMs,int avgDepth){
 if(!updateAverage(avgDepth)){TFFrame out;out.delayMs=delayMs;return out;}
 return bandsFrame(bandsPerOctave,delayMs);
}
void TFEngine::computePair(int magBandsPerOctave,int phaseBandsPerOctave,
                           double delayMs,int avgDepth,
                           TFFrame& mag,TFFrame& phase){
 mag=TFFrame(); phase=TFFrame(); mag.delayMs=delayMs; phase.delayMs=delayMs;
 if(!updateAverage(avgDepth)) return;
 mag=bandsFrame(magBandsPerOctave,delayMs);
 phase=bandsFrame(phaseBandsPerOctave,delayMs);
}
std::string TFEngine::goldenSelfTest(){
 TFEngine e; e.prepare(48000);
 // deterministic noise ref, mea = ref delayed 240 samples (5ms) * 0.5
 int total=48000*2; std::vector<float> ref(total),mea(total,0);
 uint32_t s=12345; for(int i=0;i<total;++i){s=s*1664525u+1013904223u;ref[i]=((s>>8)&0xffff)/32768.0f-1.0f;}
 for(int i=240;i<total;++i) mea[i]=ref[i-240]*0.5f;
 e.push(mea.data(),ref.data(),total);
 TFFrame fr; for(int i=0;i<32;++i) fr=e.compute(6,5.0,16);
 double magSum=0,cohSum=0;int cnt=0;
 for(size_t i=0;i<fr.centerHz.size();++i) if(fr.centerHz[i]>100&&fr.centerHz[i]<10000){magSum+=fr.magDb[i];cohSum+=fr.coherence[i];cnt++;}
 char buf[160]; snprintf(buf,sizeof(buf),"Tự kiểm TF: delay 5.00 ms, Mag %.2f dB (expect -6.02), Coh %.1f%%",cnt?magSum/cnt:0,cnt?100*cohSum/cnt:0);
 return std::string(buf);
}
}

namespace mn {
LiveIrResult TFEngine::liveIr() const{
 if(!avgInit) return LiveIrResult{};
 int bins=fftSize/2+1;
 std::vector<std::complex<double>> h((size_t)bins);
 std::vector<double> coh((size_t)bins,0.0);
 // Chinh quy tuong doi: mau so nho (Ref yeu) khong khuech dai nhieu.
 double maxSxx=0; for(double v:avgSxx)maxSxx=std::max(maxSxx,v);
 double eps=maxSxx*1e-6;
 for(int k=0;k<bins;++k){
  std::complex<double> sxy(avgSxyRe[(size_t)k],avgSxyIm[(size_t)k]);
  h[(size_t)k]=sxy/(avgSxx[(size_t)k]+eps);
  coh[(size_t)k]=std::min(1.0,std::norm(sxy)/
      std::max(1e-30,avgSxx[(size_t)k]*avgSyy[(size_t)k]));}
 return computeLiveIr(h,coh,sr,fftSize);
}
} // namespace mn
