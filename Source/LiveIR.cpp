#include "LiveIR.h"
#include <algorithm>
#include <cmath>
namespace mn {
static const double PI = 3.14159265358979323846;
static double clampd(double v,double a,double b){return std::max(a,std::min(b,v));}
static void fft(std::vector<std::complex<double>>& a,bool inverse){
 int n=(int)a.size();
 for(int i=1,j=0;i<n;++i){int bit=n>>1;for(;j&bit;bit>>=1)j^=bit;j^=bit;
  if(i<j)std::swap(a[i],a[j]);}
 for(int len=2;len<=n;len<<=1){double ang=2*PI/len*(inverse?1:-1);
  std::complex<double> wlen(std::cos(ang),std::sin(ang));
  for(int i=0;i<n;i+=len){std::complex<double> w(1,0);
   for(int j=0;j<len/2;++j){auto u=a[i+j];auto v=a[i+j+len/2]*w;
    a[i+j]=u+v;a[i+j+len/2]=u-v;w*=wlen;}}}
 if(inverse)for(auto&x:a)x/=(double)n;
}
std::vector<std::complex<double>> synthTransfer(
    const std::vector<std::pair<double,double>>& taps,
    double sampleRate,int fftSize,double noiseAmp,unsigned seed){
 int bins=fftSize/2+1;
 std::vector<std::complex<double>> h((size_t)bins);
 unsigned s=seed?seed:1;
 for(int k=0;k<bins;++k){double f=(double)k*sampleRate/fftSize;
  std::complex<double> v(0,0);
  for(auto&t:taps){double ph=-2*PI*f*t.first/1000.0;
   v+=t.second*std::complex<double>(std::cos(ph),std::sin(ph));}
  if(noiseAmp>0){s=s*1664525u+1013904223u;
   double r1=((s>>8)&0xffff)/32768.0-1.0;
   s=s*1664525u+1013904223u;
   double r2=((s>>8)&0xffff)/32768.0-1.0;
   v+=noiseAmp*std::complex<double>(r1,r2);}
  h[(size_t)k]=v;}
 return h;
}
LiveIrResult computeLiveIr(const std::vector<std::complex<double>>& h,
                           const std::vector<double>& coherence,
                           double sampleRate,int fftSize){
 LiveIrResult r; r.sampleRate=sampleRate*4; // zero-pad x4
 int bins=fftSize/2+1;
 if((int)h.size()<bins||sampleRate<=0||fftSize<256) return r;
 const int M=fftSize*4;
 std::vector<std::complex<double>> spec((size_t)M,{0,0});
 double cohW=0,cohSum=0;
 for(int k=0;k<bins;++k){double f=(double)k*sampleRate/fftSize;
  // Cua so tan so: raised-cosine 20-40Hz len, 16-20kHz xuong,
  // giam ringing ngoai dai do, giu dinh truc tiep sac.
  double w=1.0;
  if(f<40) w=0.5-0.5*std::cos(PI*clampd((f-10)/30.0,0,1));
  if(f>16000) w*=0.5+0.5*std::cos(PI*clampd((f-16000)/4000.0,0,1));
  double coh=coherence.size()>=(size_t)bins?clampd(coherence[(size_t)k],0,1):1.0;
  if(f>=100&&f<=10000){double wt=std::norm(h[(size_t)k])+1e-12;
   cohSum+=coh*wt;cohW+=wt;}
  // Trong so sqrt(coherence): vung nhieu bi ha, khong xoa han pha that.
  spec[(size_t)k]=h[(size_t)k]*w*std::sqrt(std::max(0.02,coh));
  if(k>0&&k<fftSize/2) spec[(size_t)(M-k)]=std::conj(spec[(size_t)k]);}
 r.coherence=cohW>0?cohSum/cohW:0;
 r.lowCoherence=r.coherence<0.5;
 fft(spec,true);
 // spec[n] tuong ung t=n/(4*sr) ms, vong tron M mau = fftSize/sr giay.
 // Bao hinh lam muot ~0.08ms de tim dinh khong nhay theo rung song.
 int smooth=std::max(1,(int)std::lround(0.00008*r.sampleRate));
 std::vector<double> env((size_t)M,0);
 double acc=0;
 for(int i=0;i<M+smooth;++i){int idx=((i%M)+M)%M;
  acc+=std::abs(spec[(size_t)idx].real());
  if(i>=smooth){int o=((i-smooth)%M+M)%M;
   acc-=std::abs(spec[(size_t)o].real());}
  if(i>=smooth-1)env[(size_t)(((i-smooth/2)%M+M)%M)]=acc/smooth;}
 auto idxMs=[&](int i){double ms=i/r.sampleRate*1000.0;
  double period=M/r.sampleRate*1000.0;
  if(ms>period/2)ms-=period; return ms;};
 // Tim dinh toan cuc trong -2..120ms, roi dinh som nhat trong 12dB
 // cua no = dinh truc tiep (phan xa manh hon <=12dB khong cuop dinh).
 int gIdx=-1;double gVal=0;
 for(int i=0;i<M;++i){double ms=idxMs(i);
  if(ms<-2||ms>120)continue;
  if(env[(size_t)i]>gVal){gVal=env[(size_t)i];gIdx=i;}}
 if(gIdx<0||gVal<=0) return r;
 double thresh=gVal*std::pow(10.0,-12.0/20.0);
 int pIdx=gIdx;
 // Quet som -> muon theo ms tang dan, lay cuc dai dia phuong dau tien
 // vuot nguong va noi hon nen xung quanh 6dB trong +-0.5ms.
 int win=(int)std::lround(0.0005*r.sampleRate);
 for(int step=0;step<M;++step){
  double ms=-2.0+step/r.sampleRate*1000.0; if(ms>120)break;
  int i=(int)std::llround(ms/1000.0*r.sampleRate);
  i=((i%M)+M)%M;
  if(env[(size_t)i]<thresh)continue;
  bool local=true;
  for(int d=-win;d<=win;d+=std::max(1,win/8)){
   int j=((i+d)%M+M)%M;
   if(env[(size_t)j]>env[(size_t)i]*1.02){local=false;break;}}
  if(local){pIdx=i;break;}}
 // Noi suy parabol tren log bao hinh -> duoi mau.
 double frac=0;
 {double a=std::log(std::max(1e-12,env[(size_t)((pIdx-1+M)%M)]));
  double b=std::log(std::max(1e-12,env[(size_t)pIdx]));
  double c=std::log(std::max(1e-12,env[(size_t)((pIdx+1)%M)]));
  double den=a-2*b+c; if(std::abs(den)>1e-9)frac=clampd(0.5*(a-c)/den,-1,1);}
 // Can lai theo dinh song that trong +-0.15ms quanh dinh bao hinh:
 // bao hinh lam muot lech pha song, cuc tinh phai doc o dinh song.
 {int w2=(int)std::lround(0.00015*r.sampleRate);int best=pIdx;double bv=0;
  for(int d=-w2;d<=w2;++d){int j=((pIdx+d)%M+M)%M;
   double v=std::abs(spec[(size_t)j].real());
   if(v>bv){bv=v;best=j;}}
  pIdx=best;}
 r.peakMs=idxMs(pIdx)+frac/r.sampleRate*1000.0;
 r.peakMeters=r.peakMs/1000.0*343.0;
 r.polarity=spec[(size_t)pIdx].real()>=0?1:-1;
 // Phan xa manh nhat sau dinh truc tiep >1ms.
 double refl=0;double reflMs=-1;
 for(int i=0;i<M;++i){double ms=idxMs(i);
  if(ms<r.peakMs+1.0||ms>r.peakMs+60)continue;
  if(env[(size_t)i]>refl){refl=env[(size_t)i];reflMs=ms;}}
 if(reflMs>=0&&refl>0){r.reflectionMs=reflMs;
  r.reflectionDb=20*std::log10(refl/gVal);}
 double prominence=clampd((20*std::log10(gVal/thresh))/12.0,0,1);
 r.confidence=clampd(r.coherence*(0.6+0.4*prominence),0,1);
 // Cua so hien thi: dinh-5ms .. dinh+35ms (kep start>=-5).
 r.startMs=std::max(-5.0,r.peakMs-5.0);
 int n=(int)std::lround(40.0/1000.0*r.sampleRate);
 r.samples.resize((size_t)n);r.envelopeDb.resize((size_t)n);
 r.logDb.resize((size_t)n);r.etcDb.resize((size_t)n);
 double norm=std::max(1e-12,std::abs(spec[(size_t)pIdx].real()));
 double directEnvDb=20*std::log10(std::max(1e-12,env[(size_t)pIdx]/gVal));
 for(int i=0;i<n;++i){double ms=r.startMs+i/r.sampleRate*1000.0;
  int idx=(int)std::llround(ms/1000.0*r.sampleRate);
  idx=((idx%M)+M)%M;
  r.samples[(size_t)i]=spec[(size_t)idx].real()/norm;
  r.envelopeDb[(size_t)i]=clampd(20*std::log10(
      std::max(1e-9,env[(size_t)idx]/gVal)),-80,6);
  // Log: thang dB cua bao hinh bien do, chuan hoa dinh truc tiep=0dB
  // (phan xa -12dB hien -12dB ke ca khi phan xa manh hon truc tiep).
  r.logDb[(size_t)i]=clampd(r.envelopeDb[(size_t)i]-directEnvDb,-80,6);}
 // ETC that tu IR: binh phuong mau + trung binh cua so ngan 0,25ms,
 // 10log10(nang luong/nang luong dinh truc tiep). Khong suy tu Magnitude.
 {int win=std::max(1,(int)std::lround(0.00025*r.sampleRate));
  if(win%2==0)++win; int half=win/2;
  std::vector<double> prefix((size_t)n+1,0.0),energy((size_t)n,0.0);
  for(int i=0;i<n;++i)prefix[(size_t)i+1]=prefix[(size_t)i]
      +r.samples[(size_t)i]*r.samples[(size_t)i];
  for(int i=0;i<n;++i){int a=std::max(0,i-half),b=std::min(n,i+half+1);
   energy[(size_t)i]=(prefix[(size_t)b]-prefix[(size_t)a])/std::max(1,b-a);}
  int peakI=(int)std::lround((r.peakMs-r.startMs)/1000.0*r.sampleRate);
  double refE=1e-18;
  for(int i=std::max(0,peakI-half);i<std::min(n,peakI+half+1);++i)
   refE=std::max(refE,energy[(size_t)i]);
  for(int i=0;i<n;++i)r.etcDb[(size_t)i]=clampd(
      10*std::log10(std::max(1e-18,energy[(size_t)i]/refE)),-80,6);}
 r.valid=true; return r;
}
double irTopValueAtMs(const LiveIrResult& ir,int mode,double ms){
 if(!ir.valid||ir.samples.empty()||ir.sampleRate<=0)return std::nan("");
 const std::vector<double>* v=&ir.samples;
 if(mode==1)v=&ir.logDb; else if(mode==2)v=&ir.etcDb;
 if(v->size()!=ir.samples.size()||v->empty())return std::nan("");
 double pos=(ms-ir.startMs)/1000.0*ir.sampleRate;
 if(pos<0||pos>(double)v->size()-1)return std::nan("");
 int i=(int)std::floor(pos); double f=pos-i;
 // Lin lay mau gan nhat: noi suy tuyen tinh lam dinh song 100% tut
 // con ~92% tai peakMs le mau; Log/ETC muot thi noi suy.
 if(mode==0){int c=(int)std::lround(pos);double best=(*v)[(size_t)c];
  // Dinh bao hinh le dinh song 1 mau: lay cuc tri +-2 mau de readout
  // tai vach dinh doc dung 100%, khong tut 92% do le luoi mau.
  for(int j=std::max(0,c-2);j<std::min((int)v->size(),c+3);++j)
   if(std::abs((*v)[(size_t)j])>std::abs(best))best=(*v)[(size_t)j];
  return best*100.0;}
 double a=(*v)[(size_t)i];
 double b=i+1<(int)v->size()?(*v)[(size_t)i+1]:a;
 double out=a+(b-a)*f;
 return mode==0?out*100.0:out;
}
double IrDelayTracker::update(double estimateMs,double coherence,double dtSec){
 if(coherence<0.5||!std::isfinite(estimateMs))return trackedMs;
 dtSec=clampd(dtSec,0.01,10.0);
 if(!locked){trackedMs=estimateMs;prevEst_=estimateMs;locked=true;
  rejectStreak=0;return trackedMs;}
 if(std::abs(estimateMs-trackedMs)>1.0){
  // Nhay dinh phan xa: can 3 mau lien tiep gan nhau moi khoa lai.
  if(rejectStreak==0||std::abs(estimateMs-candMs_)>0.2){
   candMs_=estimateMs;rejectStreak=1;return trackedMs;}
  candMs_=estimateMs;
  if(++rejectStreak<3)return trackedMs;
  trackedMs=estimateMs;prevEst_=estimateMs;rejectStreak=0;
  return trackedMs;}
 rejectStreak=0;
 double inst=(estimateMs-prevEst_)/dtSec*60.0;
 driftMsPerMin+=0.1*(inst-driftMsPerMin);
 prevEst_=estimateMs;
 double alpha=dtSec/(dtSec+1.0); // tau 1s
 trackedMs+=alpha*(estimateMs-trackedMs);
 return trackedMs;
}
bool liveIrSelfTest(std::string& log){
 bool ok=true;
 auto chk=[&](bool c,const char* name){
  log+=std::string(c?"PASS liveir ":"FAIL liveir ")+name+"\n";
  if(!c)ok=false;};
 const double sr=48000;const int N=8192;
 auto run=[&](std::vector<std::pair<double,double>> taps,
              double noise=0.0,double coh=0.95){
  auto h=synthTransfer(taps,sr,N,noise);
  std::vector<double> c((size_t)(N/2+1),coh);
  return computeLiveIr(h,c,sr,N);};
 auto a=run({{0.37,1.0}});
 chk(a.valid&&std::abs(a.peakMs-0.37)<0.06&&a.polarity>0,
     "delay 0.37ms dung + cuc duong");
 auto b=run({{5.28,0.8}});
 chk(std::abs(b.peakMs-5.28)<0.06&&std::abs(b.peakMeters-5.28*0.343)<0.03,
     "delay 5.28ms + met dung");
 auto c=run({{23.7,-0.9}});
 chk(std::abs(c.peakMs-23.7)<0.08&&c.polarity<0,
     "delay 23.7ms nguoc cuc nhan dung");
 auto d=run({{8.0,1.0},{16.0,0.4}});
 chk(std::abs(d.peakMs-8.0)<0.06&&d.reflectionMs>14&&d.reflectionDb<-4,
     "phan xa yeu +8ms khong cuop dinh, bao phan xa");
 auto e=run({{8.0,0.5},{16.0,1.0}}); // phan xa manh hon 6dB
 chk(std::abs(e.peakMs-8.0)<0.08,
     "phan xa manh hon 6dB van chon dinh truc tiep som");
 auto f=run({{12.34,0.7},{20.0,0.3}},0.05);
 chk(std::abs(f.peakMs-12.34)<0.12,"nhieu pho van tim dung delay");
 auto g=run({{5.0,1.0}},0.0,0.3);
 chk(g.valid&&g.lowCoherence&&g.confidence<0.5,
     "coherence thap canh bao khong chot");
 chk(!a.samples.empty()&&a.envelopeDb.size()==a.samples.size(),
     "IR + bao hinh dB cung luoi hien thi");
 // Lin/Log/ETC cung IR that: dinh 5,28ms=100%/0dB, phan xa 13ms -12dB.
 auto top=run({{5.28,1.0},{13.0,0.25118864315}});
 double linPeak=irTopValueAtMs(top,0,top.peakMs);
 double logPeak=irTopValueAtMs(top,1,top.peakMs);
 double etcPeak=irTopValueAtMs(top,2,top.peakMs);
 double logRefl=irTopValueAtMs(top,1,13.0);
 double etcRefl=irTopValueAtMs(top,2,13.0);
 double etcTail=irTopValueAtMs(top,2,top.peakMs+25.0);
 chk(top.valid&&std::abs(top.peakMs-5.28)<0.06&&linPeak>80&&linPeak<=105,
     "Lin dinh truc tiep 5.28ms gan 100%");
 chk(std::abs(logPeak)<1.5&&logRefl>-16&&logRefl<-8,
     "Log dinh 0dB phan xa khoang -12dB");
 chk(std::abs(etcPeak)<1.5&&etcRefl>-16&&etcRefl<-8&&etcTail<etcRefl-10,
     "ETC dinh dung thoi gian phan xa -12dB duoi suy giam");
 chk(top.logDb.size()==top.samples.size()&&top.etcDb.size()==top.samples.size()
     &&std::isnan(irTopValueAtMs(top,1,top.startMs-1)),
     "Log/ETC cung luoi IR, ngoai cua so khong bia so");
 IrDelayTracker tr;
 tr.update(5.0,0.9,1.0);
 double held=tr.update(13.0,0.9,1.0); // nhay phan xa 1 mau
 chk(tr.locked&&std::abs(held-5.0)<0.01,"tracking giu khi nhay dinh don le");
 tr.update(13.05,0.9,1.0);
 double relock=tr.update(12.98,0.9,1.0);
 chk(std::abs(relock-12.98)<0.01,"nhay ben 3 mau khoa lai");
 double before=tr.trackedMs;
 tr.update(30.0,0.3,1.0);
 chk(std::abs(tr.trackedMs-before)<1e-9,"coherence thap tracking dung yen");
 IrDelayTracker dr;dr.update(5.0,0.9,1.0);
 for(int i=1;i<=20;++i)dr.update(5.0+i*0.01,0.9,1.0); // troi 0.6ms/phut
 chk(dr.trackedMs>5.1&&dr.trackedMs<5.25,"tracking bam troi cham on dinh");
 return ok;
}
} // namespace mn
