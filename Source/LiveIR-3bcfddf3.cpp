#include "LiveIR.h"
#include <algorithm>
#include <cmath>
#include <limits>
namespace mn {
static const double PI = 3.14159265358979323846;
// NaN khong kep thanh b (coherence NaN tung thanh 1): tra a.
static double clampd(double v,double a,double b){
 if(!std::isfinite(v))return a;
 return std::max(a,std::min(b,v));}
static bool isPow2(int v){return v>0&&(v&(v-1))==0;}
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
 if(!isPow2(fftSize)||fftSize<256||fftSize>262144
    ||!std::isfinite(sampleRate)||sampleRate<=0||sampleRate>768000.0
    ||!std::isfinite(noiseAmp)||noiseAmp<0)
  return {};
 int bins=fftSize/2+1;
 std::vector<std::complex<double>> h((size_t)bins);
 unsigned s=seed?seed:1;
 for(int k=0;k<bins;++k){double f=(double)k*sampleRate/fftSize;
  std::complex<double> v(0,0);
  for(auto&t:taps){
   if(!std::isfinite(t.first)||!std::isfinite(t.second))continue;
   double ph=-2*PI*f*t.first/1000.0;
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
 LiveIrResult r;
 // fft phai luy thua 2, sr huu han trong dai thiet bi that.
 if(!isPow2(fftSize)||fftSize<256||fftSize>262144
    ||!std::isfinite(sampleRate)||sampleRate<=0||sampleRate>768000.0)
  return r;
 r.sampleRate=sampleRate*4; // zero-pad x4
 int bins=fftSize/2+1;
 if((int)h.size()<bins||(int)coherence.size()<bins) return r; // coherence ngan/rong invalid
 const int M=fftSize*4;
 std::vector<std::complex<double>> spec((size_t)M,{0,0});
 double cohW=0,cohSum=0;
 for(int k=0;k<bins;++k){double f=(double)k*sampleRate/fftSize;
  // Cua so tan so: raised-cosine 20-40Hz len, 16-20kHz xuong,
  // giam ringing ngoai dai do, giu dinh truc tiep sac.
  double w=1.0;
  if(f<40) w=0.5-0.5*std::cos(PI*clampd((f-10)/30.0,0,1));
  if(f>16000) w*=0.5+0.5*std::cos(PI*clampd((f-16000)/4000.0,0,1));
  // Coherence rong/thieu/NaN = 0: khong co bang chung coherence thi
  // khong duoc bao IR tin cay (truoc day rong -> 1 la gia tao).
  double coh=(k<(int)coherence.size()?clampd(coherence[(size_t)k],0,1):0.0);
  std::complex<double> hk=h[(size_t)k];
  if(!std::isfinite(hk.real())||!std::isfinite(hk.imag())) hk={0,0};
  if(f>=100&&f<=10000){double wt=std::norm(hk)+1e-12;
   if(std::isfinite(wt)){cohSum+=coh*wt;cohW+=wt;}}
  // Trong so sqrt(coherence): vung nhieu bi ha, khong xoa han pha that.
  spec[(size_t)k]=hk*w*std::sqrt(coh); // coh=0 khong ro bien do vao IR
  if(k>0&&k<fftSize/2) spec[(size_t)(M-k)]=std::conj(spec[(size_t)k]);}
 r.coherence=cohW>0?clampd(cohSum/cohW,0,1):0;
 if(coherence.empty()||r.coherence<=0) return r; // khong coherence: invalid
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
 // Gioi han alias: IR vong tron chu ky fftSize/sr; delay vuot nua
 // chu ky khong phan biet duoc voi delay am (alias). Chi tim trong
 // [-2, min(120, nua chu ky)] ms, vd FFT4096/48k -> toi da ~42,6ms.
 const double periodMs=(double)fftSize/sampleRate*1000.0;
 const double searchHiMs=std::min(120.0,periodMs/2.0-0.01);
 const double searchLoMs=std::max(-2.0,-periodMs/2.0+0.01);
 // Tim dinh toan cuc, roi dinh som nhat trong 12dB cua no = dinh
 // truc tiep (phan xa manh hon <=12dB khong cuop dinh).
 int gIdx=-1;double gVal=0;
 for(int i=0;i<M;++i){double ms=idxMs(i);
  if(ms<searchLoMs||ms>searchHiMs)continue;
  if(std::isfinite(env[(size_t)i])&&env[(size_t)i]>gVal){
   gVal=env[(size_t)i];gIdx=i;}}
 if(gIdx<0||gVal<=0) return r;
 double thresh=gVal*std::pow(10.0,-12.0/20.0);
 int pIdx=gIdx;
 // Quet som -> muon theo ms tang dan, lay cuc dai dia phuong dau tien
 // vuot nguong va noi hon nen xung quanh 6dB trong +-0.5ms.
 int win=(int)std::lround(0.0005*r.sampleRate);
 for(int step=0;step<M;++step){
  double ms=searchLoMs+step/r.sampleRate*1000.0; if(ms>searchHiMs)break;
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
 r.maxUnambiguousMs=periodMs/2.0;
 r.aliasSuspect=r.peakMs>periodMs/2.0-5.0||r.peakMs<-periodMs/2.0+5.0; // cua so hien thi 40ms cham bien vong
 r.peakMeters=r.peakMs/1000.0*343.0;
 r.polarity=spec[(size_t)pIdx].real()>=0?1:-1;
 // Phan xa manh nhat sau dinh truc tiep >1ms: phai la cuc dai dia
 // phuong co prominence that (>=6dB tren thung lung truoc/sau) va
 // tren -36dB rel dinh toan cuc. Mot tap don (ringing/sidelobe suy
 // giam) khong duoc bao la phan xa.
 double refl=0;double reflMs=-1;
 {
  auto envAtMs=[&](double ms){
   int idx=(int)std::llround(ms/1000.0*r.sampleRate);
   idx=((idx%M)+M)%M;
   double v=env[(size_t)idx];
   return std::isfinite(v)?v:0.0;};
  const double reflHiMs=std::min({r.peakMs+60.0,searchHiMs});
  const double stepMs=1000.0/r.sampleRate;
  for(double ms=r.peakMs+1.0;ms<=reflHiMs;ms+=stepMs){
   double v=envAtMs(ms);
   if(v<=refl||v<gVal*std::pow(10.0,-36.0/20.0))continue;
   bool local=true;
   for(double d=-0.25;d<=0.25;d+=0.05)
    if(envAtMs(ms+d)>v*1.02){local=false;break;}
   if(!local)continue;
   double valleyBefore=v,valleyAfter=v;
   for(double x=r.peakMs+0.5;x<ms;x+=0.05)
    valleyBefore=std::min(valleyBefore,envAtMs(x));
   for(double x=ms+0.25;x<=std::min(reflHiMs,ms+3.0);x+=0.05)
    valleyAfter=std::min(valleyAfter,envAtMs(x));
   double valley=std::max(valleyBefore,valleyAfter);
   if(valley>0&&20*std::log10(v/valley)<6.0)continue;
   refl=v;reflMs=ms;
  }
 }
 if(reflMs>=0&&refl>0){r.reflectionMs=reflMs;
  r.reflectionDb=20*std::log10(refl/gVal);}
 double prominence=clampd((20*std::log10(gVal/thresh))/12.0,0,1);
 r.confidence=clampd(r.coherence*(0.6+0.4*prominence),0,1);
 if(r.aliasSuspect)r.confidence*=0.5; // gan bien alias: giam tin cay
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
 // Mode/ms/sampleRate/startMs khong hop le -> NaN (readout ghi chua
 // co du lieu), khong doc ngoai mang/khong bia so.
 if(!ir.valid||ir.samples.empty()||mode<0||mode>2
    ||!std::isfinite(ms)||!std::isfinite(ir.startMs)
    ||!std::isfinite(ir.sampleRate)||ir.sampleRate<=0)
  return std::nan("");
 const std::vector<double>* v=&ir.samples;
 if(mode==1)v=&ir.logDb; else if(mode==2)v=&ir.etcDb;
 if(v->size()!=ir.samples.size()||v->empty())return std::nan("");
 double pos=(ms-ir.startMs)/1000.0*ir.sampleRate;
 if(!std::isfinite(pos)||pos<0||pos>(double)v->size()-1)return std::nan("");
 int i=(int)std::floor(pos); double f=pos-i;
 // Lin lay mau gan nhat: noi suy tuyen tinh lam dinh song 100% tut
 // con ~92% tai peakMs le mau; Log/ETC muot thi noi suy.
 if(mode==0){int c=(int)std::lround(pos);
  double best=std::nan("");
  // Dinh bao hinh le dinh song 1 mau: lay cuc tri +-2 mau de readout
  // tai vach dinh doc dung 100%, khong tut 92% do le luoi mau.
  for(int j=std::max(0,c-2);j<std::min((int)v->size(),c+3);++j){
   double cand=(*v)[(size_t)j];
   if(!std::isfinite(cand))continue;
   if(!std::isfinite(best)||std::abs(cand)>std::abs(best))best=cand;}
  return std::isfinite(best)?best*100.0:std::nan("");}
 double a=(*v)[(size_t)i];
 double b=i+1<(int)v->size()?(*v)[(size_t)i+1]:a;
 if(!std::isfinite(a)||!std::isfinite(b))return std::nan("");
 double out=a+(b-a)*f;
 return std::isfinite(out)?out:std::nan("");
}
double IrDelayTracker::update(double estimateMs,double coherence,double dtSec){
 if(!std::isfinite(coherence)||coherence<0.5
    ||!std::isfinite(estimateMs)||!std::isfinite(dtSec))return trackedMs;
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

namespace {
void fftInPlace(std::vector<std::complex<double>>& a,bool inverse){
 int n=(int)a.size();
 for(int i=1,j=0;i<n;i++){
  int bit=n>>1;
  for(;j&bit;bit>>=1)j^=bit;
  j^=bit;
  if(i<j)std::swap(a[i],a[j]);
 }
 const double pi=3.14159265358979323846;
 for(int len=2;len<=n;len<<=1){
  double ang=2*pi/len*(inverse?1:-1);
  std::complex<double> wlen(std::cos(ang),std::sin(ang));
  for(int i=0;i<n;i+=len){
   std::complex<double> w(1,0);
   for(int j=0;j<len/2;j++){
    auto u=a[i+j],v=a[i+j+len/2]*w;
    a[i+j]=u+v; a[i+j+len/2]=u-v; w*=wlen;
   }
  }
 }
 if(inverse) for(auto&v:a)v/=(double)n;
}
} // namespace
SweepDeconvResult sweepDeconv(const std::vector<float>& mea,
 const std::vector<float>& ref,int sampleRate){
 SweepDeconvResult out;
 int cnt=(int)std::min(mea.size(),ref.size());
 if(sampleRate<=0)sampleRate=48000;
 if(cnt<sampleRate*10){ out.note="thieu du lieu ghi"; return out; }
 double sumR=0,sumM=0;
 for(int i=0;i<cnt;i++){ sumR+=(double)ref[i]*ref[i]; sumM+=(double)mea[i]*mea[i]; }
 if(10*std::log10(std::max(sumR/cnt,1e-12))<-60){ out.note="Ref qua yeu"; return out; }
 if(10*std::log10(std::max(sumM/cnt,1e-12))<-70){ out.note="Mea qua yeu"; return out; }
 const int N=1048576;
 std::vector<std::complex<double>> X(N),Y(N);
 for(int i=0;i<cnt&&i<N;i++){ X[i]=ref[i]; Y[i]=mea[i]; }
 fftInPlace(X,false); fftInPlace(Y,false);
 double maxX=0;
 for(auto&v:X) maxX=std::max(maxX,std::norm(v));
 double eps=maxX*1e-6;
 std::vector<std::complex<double>> H(N);
 for(int k=0;k<N;k++) H[k]=Y[k]*std::conj(X[k])/(std::norm(X[k])+eps);
 auto ir=H; fftInPlace(ir,true);
 int pre=(int)std::round(1920.0*sampleRate/48000.0);
 int post=sampleRate; // 1 giay
 double best=-1; int bestLag=0;
 for(int lag=-pre;lag<=pre;lag++){
  int ix=(lag+N)%N; double v=std::abs(ir[ix].real());
  if(v>best){best=v;bestLag=lag;}
 }
 out.peakMs=bestLag*1000.0/sampleRate;
 out.ir.assign(pre+post+1,0.0);
 int tail=(int)std::round(30847.0*sampleRate/48000.0);
 for(int lag=-pre;lag<=post;lag++){
  int ix=(lag+N)%N;
  out.ir[lag+pre]=(lag>tail)?0.0:ir[ix].real();
 }
 const double pi=3.14159265358979323846;
 for(int i=0;i<=478;i++){
  double f=20.0*std::pow(2.0,i/48.0); if(f>20000)break;
  int k=(int)std::round(f*N/sampleRate);
  k=std::max(1,std::min(k,N/2-1));
  double mag=20*std::log10(std::max(1e-9,std::abs(H[k])));
  double ph=std::arg(H[k])*180.0/pi+360.0*f*out.peakMs/1000.0;
  while(ph>180)ph-=360; while(ph<=-180)ph+=360;
  double x2=std::norm(X[k]);
  out.centerHz.push_back(f); out.magDb.push_back(mag);
  out.phaseDeg.push_back(ph); out.coherencePct.push_back(100.0*x2/(x2+eps));
 }
 out.valid=true; out.note="giai chap chuan";
 return out;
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
 // Mot tap don: khong bao phan xa gia tu ringing/sidelobe.
 auto single=run({{5.28,1.0}});
 chk(single.valid&&(single.reflectionMs<0||single.reflectionDb<-36),
     "mot tap don khong phan xa gia");
 // Coherence NaN = 0: lowCoherence, confidence thap; H NaN khong lan.
 {
  auto h=synthTransfer({{5.28,1.0}},sr,N);
  std::vector<double> nanCoh((size_t)(N/2+1),
      std::numeric_limits<double>::quiet_NaN());
  auto nc=computeLiveIr(h,nanCoh,sr,N);
  chk(!nc.valid&&nc.coherence==0&&nc.confidence<0.1,
      "coherence NaN = 0, IR invalid khong thanh 100%");
  chk(!computeLiveIr(h,{},sr,N).valid,
      "coherence rong IR invalid, khong tu coi =1");
  h[100]={std::numeric_limits<double>::quiet_NaN(),0};
  std::vector<double> goodCoh((size_t)(N/2+1),0.95);
  auto nh=computeLiveIr(h,goodCoh,sr,N);
  bool finiteSamples=true;
  for(double v:nh.samples)finiteSamples=finiteSamples&&std::isfinite(v);
  chk(nh.valid&&finiteSamples&&std::abs(nh.peakMs-5.28)<0.1,
      "bin H NaN bi loai, IR van huu han");
 }
 // FFT khong luy thua 2 / sr NaN / tap NaN: invalid/rong ro rang.
 chk(!computeLiveIr(synthTransfer({{5.0,1.0}},sr,8192),
        std::vector<double>(4097,0.95),sr,8000).valid
     &&!computeLiveIr(synthTransfer({{5.0,1.0}},sr,8192),
        std::vector<double>(4097,0.95),
        std::numeric_limits<double>::quiet_NaN(),8192).valid
     &&synthTransfer({{5.0,1.0}},sr,8000).empty(),
     "fft khong luy thua 2/sr NaN bi tu choi");
 // Gioi han alias FFT4096/48k: chu ky 85,3ms, tim toi da ~42,6ms;
 // tap 40ms tim dung, khong bao dinh vuot nua chu ky.
 {
  auto h4=synthTransfer({{40.0,1.0}},sr,4096);
  auto a4=computeLiveIr(h4,std::vector<double>(2049,0.95),sr,4096);
  chk(a4.valid&&std::abs(a4.peakMs-40.0)<0.15&&a4.peakMs<42.7
      &&a4.aliasSuspect&&std::abs(a4.maxUnambiguousMs-42.667)<0.01,
      "alias limit FFT4096 dinh 40ms gan bien bi danh dau nghi alias");
 }
 // irTopValue mode/ms loi -> NaN.
 chk(std::isnan(irTopValueAtMs(top,3,top.peakMs))
     &&std::isnan(irTopValueAtMs(top,-1,top.peakMs))
     &&std::isnan(irTopValueAtMs(top,0,
         std::numeric_limits<double>::quiet_NaN()))
     &&std::isnan(irTopValueAtMs(top,1,
         std::numeric_limits<double>::infinity())),
     "irTopValue mode/ms loi tra NaN");
 return ok;
}
} // namespace mn
