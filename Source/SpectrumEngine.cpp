#include "SpectrumEngine.h"
#include <cmath>
#include <complex>
#include <algorithm>
namespace mn {
void SpectrumEngine::prepare(int sampleRate){sr=sampleRate>0?sampleRate:48000;resetPeak();}
void SpectrumEngine::push(const float* mono,int frames){
 uint64_t w=writePos.load(std::memory_order_relaxed);
 for(int i=0;i<frames;++i) ring[(w+i)&(ringSize-1)]=mono[i];
 writePos.store(w+frames,std::memory_order_release);
}
void SpectrumEngine::resetPeak(){peakHold.clear();peakBands=0;}
double SpectrumEngine::aWeightDb(double f){
 if(f<=0) return -120;
 double f2=f*f;
 double ra=(12194.0*12194.0*f2*f2)/((f2+20.6*20.6)*std::sqrt((f2+107.7*107.7)*(f2+737.9*737.9))*(f2+12194.0*12194.0));
 return 20*std::log10(ra)+2.0;
}
double SpectrumEngine::cWeightDb(double f){
 if(f<=0) return -120; double f2=f*f;
 double rc=(12194.0*12194.0*f2)/((f2+20.6*20.6)*(f2+12194.0*12194.0));
 return 20*std::log10(rc)+0.06;
}
static void fft(std::vector<std::complex<double>>& a){
 int n=(int)a.size();
 for(int i=1,j=0;i<n;++i){int bit=n>>1;for(;j&bit;bit>>=1)j^=bit;j^=bit;if(i<j)std::swap(a[i],a[j]);}
 for(int len=2;len<=n;len<<=1){
  double ang=-2*3.14159265358979323846/len; std::complex<double> wl(std::cos(ang),std::sin(ang));
  for(int i=0;i<n;i+=len){std::complex<double> w(1,0);
   for(int j=0;j<len/2;++j){auto u=a[i+j],v=a[i+j+len/2]*w;a[i+j]=u+v;a[i+j+len/2]=u-v;w*=wl;}}}
}
SpectrumFrame SpectrumEngine::compute(int bandsPerOctave,int fftReq){ int fftSize=(fftReq==4096||fftReq==8192||fftReq==16384||fftReq==32768)?fftReq:8192;
 SpectrumFrame fr;
 if(bandsPerOctave!=3&&bandsPerOctave!=6&&bandsPerOctave!=12&&bandsPerOctave!=24&&bandsPerOctave!=48) bandsPerOctave=48;
 // Lay fftSize mau moi nhat
 std::vector<std::complex<double>> buf(fftSize);
 uint64_t w=writePos.load(std::memory_order_acquire);
 double sumSq=0,peak=0;
 for(int i=0;i<fftSize;++i){
  float s=(w>=(uint64_t)fftSize)?ring[(w-fftSize+i)&(ringSize-1)]:0.0f;
  sumSq+=(double)s*s; peak=std::max(peak,(double)std::abs(s));
  double hann=0.5-0.5*std::cos(2*3.14159265358979323846*i/(fftSize-1));
  buf[i]={s*hann,0};
 }
 fr.rmsDbfs=sumSq>0?10*std::log10(sumSq/fftSize):-120;
 fr.peakDbfs=peak>0?20*std::log10(peak):-120;
 fft(buf);
 // Cong suat bin, chuan hoa Hann: tong cong suat = RMS^2 khi cong tat ca bin (x2 mot phia)
 int half=fftSize/2;
 std::vector<double> binPow(half);
 double norm=0; for(int i=0;i<fftSize;++i){double h=0.5-0.5*std::cos(2*3.14159265358979323846*i/(fftSize-1));norm+=h*h;}
 for(int k=0;k<half;++k) binPow[k]=2.0*std::norm(buf[k])/(fftSize*norm);
 // Dai Oct tu 20Hz den 20kHz (hoac Nyquist)
 double fMax=std::min(20000.0,sr/2.0*0.95);
 for(double fc=20.0;fc<=fMax;fc*=std::pow(2.0,1.0/bandsPerOctave)){
  double lo=fc/std::pow(2.0,0.5/bandsPerOctave), hi=fc*std::pow(2.0,0.5/bandsPerOctave);
  int k0=std::max(1,(int)std::floor(lo*fftSize/sr)), k1=std::min(half-1,(int)std::ceil(hi*fftSize/sr));
  double p=0; for(int k=k0;k<=k1;++k) p+=binPow[k];
  fr.centerHz.push_back(fc);
  fr.bandDb.push_back(p>0?10*std::log10(p):-120);
 }
 {int best=-1; for(size_t i=0;i<fr.bandDb.size();++i){
   if(best<0||fr.bandDb[i]>fr.bandDb[(size_t)best])best=(int)i;
   if(std::abs(std::log2(fr.centerHz[i]/1000.0))<0.5)
     fr.band1kDb=std::max(fr.band1kDb,fr.bandDb[i]);}
  if(best>=0)fr.dominantHz=fr.centerHz[(size_t)best];}
 // SPL tuong doi A-weighted tu dai 1/12 tuong duong: dung dai hien tai + A weight
 double pA=0;
 for(size_t i=0;i<fr.bandDb.size();++i)
  pA+=std::pow(10.0,(fr.bandDb[i]+aWeightDb(fr.centerHz[i]))/10.0);
 fr.splDbRelative=pA>0?10*std::log10(pA):-120;
 // Peak hold, decay cham 0.2dB/frame (~4dB/s o 20Hz)
 if(peakBands!=bandsPerOctave||peakHold.size()!=fr.bandDb.size()){
  peakHold=fr.bandDb; peakBands=bandsPerOctave;
 }else for(size_t i=0;i<fr.bandDb.size();++i)
  peakHold[i]=std::max(fr.bandDb[i],peakHold[i]-0.2);
 fr.peakDb=peakHold;
 fr.valid=w>=(uint64_t)fftSize;
 return fr;
}
std::string SpectrumEngine::goldenSelfTest(){
 prepare(48000);
 std::vector<float> s(48000);
 double amp=std::pow(10.0,-20.0/20.0); // peak -20 dBFS
 for(int i=0;i<48000;++i) s[i]=(float)(amp*std::sin(2*3.14159265358979323846*1000.0*i/48000));
 push(s.data(),48000);
 auto fr=compute(6);
 int best=0; for(size_t i=1;i<fr.bandDb.size();++i) if(fr.bandDb[i]>fr.bandDb[best]) best=(int)i;
 char out[256];
 std::snprintf(out,sizeof(out),
  "Tự kiểm Spectrum: sine 1000Hz peak -20dBFS -> dai dinh %.0fHz %.1fdBFS, RMS %.1fdBFS, SPL tuong doi(A) %.1fdB",
  fr.centerHz[best],fr.bandDb[best],fr.rmsDbfs,fr.splDbRelative);
 return std::string(out);
}
}
