#include "SpectrumEngine.h"
#include <cmath>
#include <complex>
#include <algorithm>
#include <limits>
#include <chrono>
namespace mn {
// prepare phai xoa sach ring/peak: doi thiet bi/rate khong duoc con
// mau cu (frame "valid" gia tu du lieu cua thiet bi truoc).
void SpectrumEngine::prepare(int sampleRate){
 sr=(sampleRate>0&&sampleRate<=768000)?sampleRate:48000;
 std::fill(ring.begin(),ring.end(),0.0f);
 writePos.store(0,std::memory_order_release);
 resetPeak();
}
void SpectrumEngine::push(const float* mono,int frames){
 if(!mono||frames<=0) return;
 uint64_t w=writePos.load(std::memory_order_relaxed);
 for(int i=0;i<frames;++i) ring[(w+(uint64_t)i)&(ringSize-1)]=mono[i];
 writePos.store(w+(uint64_t)frames,std::memory_order_release);
}
void SpectrumEngine::resetPeak(){peakHold.clear();peakHoldUntilSec.clear();peakBands=0;lastPeakUpdateSec=-1;}
double SpectrumEngine::aWeightDb(double f){
 if(!std::isfinite(f)||f<=0) return -120;
 double f2=f*f;
 double ra=(12194.0*12194.0*f2*f2)/((f2+20.6*20.6)*std::sqrt((f2+107.7*107.7)*(f2+737.9*737.9))*(f2+12194.0*12194.0));
 double db=20*std::log10(ra)+2.0;
 return std::isfinite(db)?db:-120;
}
double SpectrumEngine::cWeightDb(double f){
 if(!std::isfinite(f)||f<=0) return -120; double f2=f*f;
 double rc=(12194.0*12194.0*f2)/((f2+20.6*20.6)*(f2+12194.0*12194.0));
 double db=20*std::log10(rc)+0.06;
 return std::isfinite(db)?db:-120;
}
static void fft(std::vector<std::complex<double>>& a){
 int n=(int)a.size();
 for(int i=1,j=0;i<n;++i){int bit=n>>1;for(;j&bit;bit>>=1)j^=bit;j^=bit;if(i<j)std::swap(a[i],a[j]);}
 for(int len=2;len<=n;len<<=1){
  double ang=-2*3.14159265358979323846/len; std::complex<double> wl(std::cos(ang),std::sin(ang));
  for(int i=0;i<n;i+=len){std::complex<double> w(1,0);
   for(int j=0;j<len/2;++j){auto u=a[i+j],v=a[i+j+len/2]*w;a[i+j]=u+v;a[i+j+len/2]=u-v;w*=wl;}}}
}
SpectrumFrame SpectrumEngine::compute(int bandsPerOctave,int fftReq,bool updatePeakHold){ int fftSize=(fftReq==4096||fftReq==8192||fftReq==16384||fftReq==32768)?fftReq:8192;
 SpectrumFrame fr;
 if(bandsPerOctave!=3&&bandsPerOctave!=6&&bandsPerOctave!=12&&bandsPerOctave!=24&&bandsPerOctave!=48) bandsPerOctave=48;
 // Lay fftSize mau moi nhat
 std::vector<std::complex<double>> buf(fftSize);
 uint64_t w=writePos.load(std::memory_order_acquire);
 double sumSq=0,peak=0;
 bool finite=true;
 for(int i=0;i<fftSize;++i){
  float s=(w>=(uint64_t)fftSize)?ring[(w-(uint64_t)fftSize+(uint64_t)i)&(ringSize-1)]:0.0f;
  // Mau NaN/Inf (driver loi/buffer rac): frame invalid, thay 0 de
  // khong lan NaN vao band/SPL/peak-hold; khong bia so do.
  if(!std::isfinite(s)){finite=false;s=0.0f;}
  sumSq+=(double)s*s; peak=std::max(peak,(double)std::abs(s));
  double hann=0.5-0.5*std::cos(2*3.14159265358979323846*i/(fftSize-1));
  buf[i]={s*hann,0};
 }
 fr.rmsDbfs=sumSq>0?10*std::log10(sumSq/fftSize):-120;
 fr.peakDbfs=peak>0?20*std::log10(peak):-120;
 fft(buf);
 // Cong suat bin, chuan hoa Hann: tong cong suat = RMS^2 khi cong tat ca bin (x2 mot phia).
 // Bin 0 (DC) khong nhan x2 va khong vao dai/SPL.
 int half=fftSize/2;
 std::vector<double> binPow(half,0.0);
 double norm=0; for(int i=0;i<fftSize;++i){double h=0.5-0.5*std::cos(2*3.14159265358979323846*i/(fftSize-1));norm+=h*h;}
 for(int k=1;k<half;++k){
  double p=2.0*std::norm(buf[k])/(fftSize*norm);
  binPow[k]=std::isfinite(p)?p:0.0;
 }
 // Dai Oct tu 20Hz den 20kHz (hoac Nyquist). Moi bin duoc chia cho
 // cac dai theo phan giao cua khoang bin [(k-0.5)df,(k+0.5)df] voi
 // [lo,hi] cua dai: tong trong so cua 1 bin tren moi dai <=1 (=1 khi
 // bin nam tron vung dai), nen dai hep 1/48 o tan thap khong nhan
 // tron cong suat bin lap lai va tong nang luong dai = tong bin.
 double fMax=std::min(20000.0,sr/2.0*0.95);
 const double df=(double)sr/fftSize;
 for(double fc=20.0;fc<=fMax;fc*=std::pow(2.0,1.0/bandsPerOctave)){
  double lo=fc/std::pow(2.0,0.5/bandsPerOctave), hi=fc*std::pow(2.0,0.5/bandsPerOctave);
  int k0=std::max(1,(int)std::floor(lo/df-0.5)), k1=std::min(half-1,(int)std::ceil(hi/df+0.5));
  double p=0;
  for(int k=k0;k<=k1;++k){
   double binLo=(k-0.5)*df, binHi=(k+0.5)*df;
   double overlap=std::min(hi,binHi)-std::max(lo,binLo);
   if(overlap>0) p+=binPow[k]*(overlap/df);
  }
  fr.centerHz.push_back(fc);
  fr.bandDb.push_back(p>0?std::max(-120.0,10*std::log10(p)):-120);
 }
 {int best=-1; for(size_t i=0;i<fr.bandDb.size();++i){
   if(best<0||fr.bandDb[i]>fr.bandDb[(size_t)best])best=(int)i;
   if(std::abs(std::log2(fr.centerHz[i]/1000.0))<0.5)
     fr.band1kDb=std::max(fr.band1kDb,fr.bandDb[i]);}
  if(best>=0&&fr.bandDb[(size_t)best]>-120)fr.dominantHz=fr.centerHz[(size_t)best];}
 // SPL tuong doi A-weighted tinh MOT lan tu binPow co trong so A
 // theo tan so bin that. Khong cong tu bandDb: san hien thi -120
 // cua dai trong khong phai nang luong (im lang phai ra ~-120, khong
 // phai -120+10log10(so dai)), va bin khong bi dem trung qua dai.
 double pA=0;
 for(int k=1;k<half;++k){
  if(binPow[k]<=0) continue;
  double fk=k*df;
  if(fk>fMax&&fk>20000.0) continue;
  pA+=binPow[k]*std::pow(10.0,aWeightDb(fk)/10.0);
 }
 fr.splDbRelative=pA>0?std::max(-120.0,10*std::log10(pA)):-120;
 if(!std::isfinite(fr.splDbRelative)) fr.splDbRelative=-120;
 // Peak hold v0631: thanh vang dinh giu 0.5s roi roi 12dB/s. Frame loi
 // (NaN/Inf/chua du mau) khong cap nhat peak-hold. Khung phu chong hu
 // (updatePeakHold=false, Oct co dinh khac hien thi) khong cham vao
 // peakHold/peakBands, peakDb cua no chi la bandDb hien tai.
 if(!updatePeakHold){
  fr.peakDb=fr.bandDb;
 }else{
  if(peakBands!=bandsPerOctave||peakHold.size()!=fr.bandDb.size()){
   peakHold.assign(fr.bandDb.size(),-120.0);
   peakHoldUntilSec.assign(fr.bandDb.size(),-1.0);
   peakBands=bandsPerOctave; lastPeakUpdateSec=-1;
  }
  if(finite&&w>=(uint64_t)fftSize){
   const double nowSec=std::chrono::duration<double>(
    std::chrono::steady_clock::now().time_since_epoch()).count();
   const double dt=(lastPeakUpdateSec>=0&&nowSec>lastPeakUpdateSec)
    ?std::min(nowSec-lastPeakUpdateSec,1.0):0.0;
   lastPeakUpdateSec=nowSec;
   for(size_t i=0;i<fr.bandDb.size();++i){
    if(fr.bandDb[i]>=peakHold[i]){
     peakHold[i]=fr.bandDb[i];
     peakHoldUntilSec[i]=nowSec+0.5;
    }else if(nowSec>peakHoldUntilSec[i]){
     const double fallStart=std::max(peakHoldUntilSec[i],nowSec-dt);
     const double held=peakHold[i]-12.0*(nowSec-fallStart);
     peakHold[i]=std::max(fr.bandDb[i],held);
     if(peakHold[i]==fr.bandDb[i]) peakHoldUntilSec[i]=nowSec+0.5;
    }
   }
  }
  fr.peakDb=peakHold;
 }
 fr.valid=finite&&w>=(uint64_t)fftSize;
 return fr;
}

double SpectrumEngine::weightDb(int weight,double hz){
 switch(weight){
  case 1: return aWeightDb(hz);
  case 2: return cWeightDb(hz);
  case 3: { double v=aWeightDb(hz); return v<=-119.0?v:-v; }
  case 4: { double v=cWeightDb(hz); return v<=-119.0?v:-v; }
  default: return 0.0;
 }
}
void SpectrumEngine::applyWeight(SpectrumFrame& frame,int weight){
 if(weight<=0||weight>4) return;
 for(size_t i=0;i<frame.bandDb.size()&&i<frame.centerHz.size();++i){
  double w=weightDb(weight,frame.centerHz[i]);
  if(std::isfinite(frame.bandDb[i])&&w>-119.0) frame.bandDb[i]+=w;
  if(i<frame.peakDb.size()&&std::isfinite(frame.peakDb[i])&&w>-119.0)
   frame.peakDb[i]+=w;
 }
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
 std::string log(out);
 auto chk=[&](bool c,const char* name){
  log+=std::string(c?"\nPASS spectrum ":"\nFAIL spectrum ")+name;};
 // SPL tu binPow: sine 1kHz RMS -23,01 dBFS, A(1k)~0 -> SPL ~-23,
 // va khong phu thuoc so dai Oct (1/3 va 1/48 cho cung SPL).
 auto fr3=compute(3); auto fr48=compute(48);
 chk(fr.valid&&std::abs(fr.splDbRelative-(-23.01))<0.6,
     "SPL A tu binPow ~ RMS sine 1kHz");
 chk(std::abs(fr3.splDbRelative-fr48.splDbRelative)<0.3,
     "SPL khong doi theo Oct 1/3 vs 1/48");
 // Khung chong hu co dinh 1/12 Oct (updatePeakHold=false) xen giua
 // hai khung hien thi 1/48 khong reset peak-hold hien thi.
 {auto fb=compute(12,8192,false); auto fr48b=compute(48);
  bool peakKept=fb.valid&&fb.peakDb==fb.bandDb
   &&fr48b.peakDb.size()==fr48.peakDb.size();
  if(peakKept)for(size_t i=0;i<fr48.peakDb.size();++i)
   if(fr48b.peakDb[i]<fr48.peakDb[i]-0.01)peakKept=false;
  chk(peakKept,"khung chong hu 1/12 khong reset peak-hold 1/48");}
 // Tong nang luong dai (bo san -120) xap xi nang luong RMS: trong
 // so phan so tong=1, khong dem trung bin qua dai ke.
 double bandPow=0;
 for(double db:fr48.bandDb) if(db>-119.9) bandPow+=std::pow(10.0,db/10.0);
 double rmsPow=std::pow(10.0,fr48.rmsDbfs/10.0);
 chk(bandPow>rmsPow*0.7&&bandPow<rmsPow*1.15,
     "tong nang luong dai 1/48 ~ RMS, khong dem trung bin");
 // Im lang: SPL phai sat san -120, san dai khong thanh nang luong.
 prepare(48000);
 std::vector<float> silence(48000,0.0f);
 push(silence.data(),48000);
 auto sil=compute(48);
 chk(sil.valid&&sil.splDbRelative<=-119.0&&sil.rmsDbfs<=-119.0,
     "im lang SPL sat -120, khong nang luong san dai");
 // prepare xoa ring/valid: sau tieng to, prepare roi compute ngay
 // phai invalid + im lang, khong con mau cu.
 push(s.data(),48000); (void)compute(6);
 prepare(48000);
 auto afterPrep=compute(6);
 chk(!afterPrep.valid&&afterPrep.splDbRelative<=-119.0
     &&afterPrep.rmsDbfs<=-119.0,
     "prepare xoa ring/valid/peak");
 // NaN/Inf trong cua so FFT: frame invalid, moi so ra huu han.
 std::vector<float> bad=s;
 bad[40000]=std::numeric_limits<float>::quiet_NaN();
 bad[41000]=std::numeric_limits<float>::infinity();
 push(bad.data(),48000);
 auto badFr=compute(6);
 bool allFinite=std::isfinite(badFr.splDbRelative)
   &&std::isfinite(badFr.rmsDbfs)&&std::isfinite(badFr.peakDbfs);
 for(double db:badFr.bandDb) allFinite=allFinite&&std::isfinite(db);
 for(double db:badFr.peakDb) allFinite=allFinite&&std::isfinite(db);
 chk(!badFr.valid&&allFinite,"mau NaN/Inf frame invalid, so ra huu han");
 push(nullptr,100); push(s.data(),0); push(s.data(),-5); // khong crash
 chk(!std::isfinite(aWeightDb(std::numeric_limits<double>::quiet_NaN()))
     ||aWeightDb(std::numeric_limits<double>::quiet_NaN())<=-119.0,
     "aWeight NaN khong lan NaN");
 return log;
}

double spectrumFeedbackNotchDb(double promDb){
 if(promDb>15.0) return -12.0;
 if(promDb>=12.0) return -9.0;
 if(promDb>=9.0) return -6.0;
 return 0.0;
}
std::vector<SpectrumFeedbackPoint> SpectrumFeedbackDetector::update(
 const SpectrumFrame& fr,double dtSec){
 std::vector<SpectrumFeedbackPoint> cand;
 size_t n=std::min(fr.centerHz.size(),fr.bandDb.size());
 for(size_t i=1;i+1<n;i++){
  double f=fr.centerHz[i],m=fr.bandDb[i];
  if(!std::isfinite(f)||!std::isfinite(m)||m<-55.0) continue;
  double base=0; int cnt=0;
  for(long j=(long)i-4;j<=(long)i+4;j++){
   if(j<0||j>=(long)n||j==(long)i) continue;
   if(std::isfinite(fr.bandDb[(size_t)j])){base+=fr.bandDb[(size_t)j];cnt++;}
  }
  if(cnt<4) continue;
  double prom=m-base/cnt;
  if(prom>=9.0&&m>=fr.bandDb[i-1]&&m>=fr.bandDb[i+1])
   cand.push_back({f,prom,m,spectrumFeedbackNotchDb(prom),16.0});
 }
 std::sort(cand.begin(),cand.end(),
  [](const SpectrumFeedbackPoint&a,const SpectrumFeedbackPoint&b){return a.promDb>b.promDb;});
 if(cand.size()>5)cand.resize(5);
 std::vector<std::pair<double,double>> next;
 std::vector<SpectrumFeedbackPoint> out;
 for(auto&c:cand){
  double held=dtSec;
  for(auto&e:hold_) if(std::abs(std::log2(e.first/c.hz))<0.1) held+=e.second;
  next.push_back({c.hz,held});
  if(held>=0.6) out.push_back(c);
 }
 hold_=next;
 return out;
}
} // namespace mn
