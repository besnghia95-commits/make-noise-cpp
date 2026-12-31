#include "TFEngine.h"
#include <cmath>
#include <complex>
#include <algorithm>
#include <limits>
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
void TFEngine::reset(){avgInit=false;writePos=0;lastAvgEndPos=0;
 avgUpdates=0;lastAvgDepth=0;updatesAtDepth=0;effWSum=0;effWSq=0;
 std::fill(avgSxyRe.begin(),avgSxyRe.end(),0.0);
 std::fill(avgSxyIm.begin(),avgSxyIm.end(),0.0);
 std::fill(avgSxx.begin(),avgSxx.end(),0.0);
 std::fill(avgSyy.begin(),avgSyy.end(),0.0);
 std::fill(ringMea.begin(),ringMea.end(),0.0f);
 std::fill(ringRef.begin(),ringRef.end(),0.0f);}
void TFEngine::prepare(int sampleRate){sr=sampleRate>0?sampleRate:48000;reset();}
void TFEngine::push(const float* mea,const float* ref,int frames){
 if(!mea||!ref||frames<=0) return;
 uint64_t pos=writePos.load(std::memory_order_relaxed);
 for(int i=0;i<frames;++i){float m=mea[i],r=ref[i];
  ringMea[(pos+i)&(ringSize-1)]=std::isfinite(m)?m:0.0f;
  ringRef[(pos+i)&(ringSize-1)]=std::isfinite(r)?r:0.0f;}
 writePos.store(pos+(uint64_t)frames,std::memory_order_release);
}
bool TFEngine::updateAverage(int avgDepth){
 uint64_t pos=writePos.load(std::memory_order_acquire);
 if(pos<(uint64_t)fftSize) return false;
 // Hop-gate: da co trung binh thi chi cap nhat khi du hopSize mau
 // moi ke tu cuoi block truoc. UI compute nhanh hon audio (tick
 // 50ms < hop 85ms @48k) khong duoc lap cung block vao average.
 int depth=std::min(1024,std::max(1,avgDepth));
 // Doi depth: reset EMA (chuan analyzer), khong de trung binh
 // depth cu cho coherence gan 100% gia o depth moi. Ring giu
 // nguyen de block hien tai la update dau tien cua depth moi.
 if(avgInit&&lastAvgDepth!=0&&depth!=lastAvgDepth){
  avgInit=false;avgUpdates=0;updatesAtDepth=0;effWSum=0;effWSq=0;
  lastAvgEndPos=0;
  std::fill(avgSxyRe.begin(),avgSxyRe.end(),0.0);
  std::fill(avgSxyIm.begin(),avgSxyIm.end(),0.0);
  std::fill(avgSxx.begin(),avgSxx.end(),0.0);
  std::fill(avgSyy.begin(),avgSyy.end(),0.0);}
 if(avgInit&&pos<lastAvgEndPos+(uint64_t)hopSize) return false;
 std::vector<std::complex<double>> mea(fftSize),ref(fftSize);
 uint64_t start=pos-fftSize;
 for(int i=0;i<fftSize;++i){double w=0.5-0.5*std::cos(2*PI*i/(fftSize-1));
  mea[i]=ringMea[(start+i)&(ringSize-1)]*w; ref[i]=ringRef[(start+i)&(ringSize-1)]*w;}
 fft(mea,false); fft(ref,false);
 int bins=fftSize/2+1;
 if(!avgInit||(int)avgSxx.size()!=bins){avgSxyRe.assign(bins,0);avgSxyIm.assign(bins,0);avgSxx.assign(bins,0);avgSyy.assign(bins,0);avgInit=true;}
 lastAvgDepth=depth;
 double alpha=1.0/lastAvgDepth;
 for(int k=0;k<bins;++k){auto sxy=mea[k]*std::conj(ref[k]);double sxx=std::norm(ref[k]);double syy=std::norm(mea[k]);
  avgSxyRe[k]+=alpha*(sxy.real()-avgSxyRe[k]);avgSxyIm[k]+=alpha*(sxy.imag()-avgSxyIm[k]);
  avgSxx[k]+=alpha*(sxx-avgSxx[k]);avgSyy[k]+=alpha*(syy-avgSyy[k]);}
 lastAvgEndPos=pos; ++avgUpdates; ++updatesAtDepth;
 effWSum=alpha+(1.0-alpha)*effWSum;
 effWSq=alpha*alpha+(1.0-alpha)*(1.0-alpha)*effWSq;
 return true;
}
double TFEngine::effectiveAverages() const{
 return effWSq>0?effWSum*effWSum/effWSq:0.0;}
bool TFEngine::coherenceReady() const{
 return lastAvgDepth>=2&&updatesAtDepth>=4
  &&effectiveAverages()>=2.75;}
TFFrame TFEngine::bandsFrame(int bandsPerOctave,double delayMs) const{
 if(!std::isfinite(delayMs)) delayMs=0; // NaN khong lan sang caller
 TFFrame out; out.delayMs=delayMs;
 if(bandsPerOctave!=3&&bandsPerOctave!=6&&bandsPerOctave!=12
    &&bandsPerOctave!=24&&bandsPerOctave!=48) bandsPerOctave=6;
 int bins=fftSize/2+1;
 // Chuan phep do chung (Nguyen 2026-12-28): H1=Sxy/Sxx (Mea x
 // conj(Ref) / |Ref|^2), phase wrapped (-180,180] tu arg(H1),
 // coherence=|Sxy|^2/(Sxx*Syy). Trung binh pho phuc (EMA Sxy/Sxx/
 // Syy) roi moi gom dai Oct vector; khong trung binh goc/dB.
 struct Band{double f;std::complex<double> sxy;double sxx,syy,cohNum,cohDen;};
 std::vector<Band> bands; double maxSxx=0;
 for(double f=20.0;f<=20000.0;f*=std::pow(2.0,1.0/bandsPerOctave)){
  double lo=f*std::pow(2.0,-0.5/bandsPerOctave),hi=f*std::pow(2.0,0.5/bandsPerOctave);
  int k0=std::max(1,(int)std::floor(lo*fftSize/sr)),k1=std::min(bins-1,(int)std::ceil(hi*fftSize/sr));
  std::complex<double> sxy(0,0);double sxx=0,syy=0,cohNum=0,cohDen=0;
  for(int k=k0;k<=k1;++k){double hz=(double)k*sr/fftSize;
   // delay compensation: rotate Sxy by +2pi f delay
   double ang=2*PI*hz*delayMs/1000.0; std::complex<double> rot(std::cos(ang),std::sin(ang));
   std::complex<double> raw(avgSxyRe[k],avgSxyIm[k]);
   sxy+=raw*rot; sxx+=avgSxx[k]; syy+=avgSyy[k];
   // Coherence theo bin tu pho CHUA xoay, gom dai bang trong
   // so Sxx*Syy: sum|Sxy_k|^2/sum(Sxx_k*Syy_k). Gom Sxy chua
   // xoay ca dai se tu huy khi delay lon (pha quay trong dai).
   cohNum+=std::norm(raw); cohDen+=avgSxx[k]*avgSyy[k];}
  bands.push_back({f,sxy,sxx,syy,cohNum,cohDen});
  if(std::isfinite(sxx)) maxSxx=std::max(maxSxx,sxx);
 }
 const double nan=std::numeric_limits<double>::quiet_NaN();
 // Coherence can trung binh that: 1 block FFT (depth 1 hoac block
 // dau) cho coherence=1 theo dinh nghia, khong phai do duoc.
 bool cohValid=coherenceReady();
 for(auto&b:bands){
  out.centerHz.push_back(b.f);
  // RMS dai Ref tu Sxx: var ~= 16*Sxx_band/(3*N^2) (Hann,
  // Parseval mot phia). Cong tam -75 dB tuong doi / -88 dBFS
  // tuyet doi, cho do that XS/UMC roi chot lai.
  // EMA tu 0: chia effWSum de cong tuyet doi dung -88 dBFS ca
  // khi warm-up (depth lon, moi du update coherence).
  double refVar=16.0*b.sxx/(3.0*(double)fftSize*fftSize)
   /(effWSum>0?effWSum:1.0);
  bool ok=std::isfinite(b.sxy.real())&&std::isfinite(b.sxy.imag())
   &&std::isfinite(b.sxx)&&std::isfinite(b.syy)
   &&maxSxx>0&&b.sxx>maxSxx*std::pow(10.0,kRefGateRelDb/10.0)
   &&refVar>std::pow(10.0,kRefGateAbsDbFs/10.0)&&b.syy>0;
  if(ok){auto h=b.sxy/b.sxx;double ah=std::abs(h);
   if(std::isfinite(ah)&&ah>0){
    out.magDb.push_back(20*std::log10(ah));
    double ph=std::arg(h)*180.0/PI;
    if(ph<=-180.0) ph+=360.0; // arg(H1)=-pi -> +180, khung (-180,180]
    out.phaseDeg.push_back(ph);
    // Coherence tu Sxy CHUA xoay delay: doi delay khong duoc
    // lam coherence nhay (xoay tung bin roi gom dai doi |sum|).
    double coh=b.cohDen>0?b.cohNum/b.cohDen:nan;
    out.coherence.push_back(cohValid&&std::isfinite(coh)
     ?std::min(1.0,std::max(0.0,coh)):nan);
    continue;}}
  // Khong du Ref/khong huu han: NaN = khoang trong, khong bia
  // -60dB/0 do/coherence 0 thanh duong do gia.
  out.magDb.push_back(nan);out.phaseDeg.push_back(nan);
  out.coherence.push_back(nan);
 }
 // Frame toan NaN (im lang/Ref duoi cong) KHONG valid: caller
 // Capture/analyzer khong duoc chup/phan tich khung trong.
 out.valid=false;
 for(double m:out.magDb) if(std::isfinite(m)){out.valid=true;break;}
 return out;
}
TFFrame TFEngine::compute(int bandsPerOctave,double delayMs,int avgDepth){
 // Khong du mau moi: giu nguyen average cu (frame hop le, mag/coh
 // khong doi), chi chua co du lieu dau tien moi invalid.
 if(!updateAverage(avgDepth)&&!avgInit){TFFrame out;out.delayMs=delayMs;return out;}
 return bandsFrame(bandsPerOctave,delayMs);
}
void TFEngine::computePair(int magBandsPerOctave,int phaseBandsPerOctave,
                           double delayMs,int avgDepth,
                           TFFrame& mag,TFFrame& phase){
 mag=TFFrame(); phase=TFFrame(); mag.delayMs=delayMs; phase.delayMs=delayMs;
 if(!updateAverage(avgDepth)&&!avgInit) return;
 mag=bandsFrame(magBandsPerOctave,delayMs);
 phase=bandsFrame(phaseBandsPerOctave,delayMs);
}

TFRegionStats TFEngine::regionStats(const TFFrame& fr,double loHz,double hiHz){
 TFRegionStats st;
 if(loHz>hiHz) std::swap(loHz,hiHz);
 double magSum=0,magSq=0,sinSum=0,cosSum=0,cohMagSum=0;
 double bestDb=-1e18; size_t bestIx=0;
 const double pi=3.14159265358979323846;
 for(size_t i=0;i<fr.centerHz.size()&&i<fr.magDb.size();++i){
  double f=fr.centerHz[i],m=fr.magDb[i];
  if(!std::isfinite(f)||!std::isfinite(m)||f<loHz||f>hiHz) continue;
  if(st.points==0){st.magMinDb=st.magMaxDb=m;}
  st.magMinDb=std::min(st.magMinDb,m); st.magMaxDb=std::max(st.magMaxDb,m);
  magSum+=m; magSq+=m*m; ++st.points;
  if(m>bestDb){bestDb=m;bestIx=i;}
  if(i<fr.phaseDeg.size()&&std::isfinite(fr.phaseDeg[i])){
   double r=fr.phaseDeg[i]*pi/180.0; sinSum+=std::sin(r); cosSum+=std::cos(r);
  }
  if(i<fr.coherence.size()&&std::isfinite(fr.coherence[i])){
   double c=fr.coherence[i];
   if(c>=0.80) ++st.coh80;
   if(c>=0.50){ ++st.coh50; cohMagSum+=m; ++st.coh50Points; }
  }
 }
 if(st.points<2) return st;
 st.valid=true;
 st.magAvgDb=magSum/st.points;
 st.magDevDb=std::sqrt(std::max(0.0,magSq/st.points-st.magAvgDb*st.magAvgDb));
 if(st.coh50Points>0) st.magAvgCoh50Db=cohMagSum/st.coh50Points;
 double meanRad=std::atan2(sinSum,cosSum);
 st.phaseAvgDeg=meanRad*180.0/pi;
 double devSq=0; int phN=0;
 for(size_t i=0;i<fr.centerHz.size()&&i<fr.phaseDeg.size();++i){
  double f=fr.centerHz[i];
  if(!std::isfinite(f)||!std::isfinite(fr.phaseDeg[i])||f<loHz||f>hiHz) continue;
  double d=fr.phaseDeg[i]-st.phaseAvgDeg;
  while(d>180.0)d-=360.0; while(d<-180.0)d+=360.0;
  devSq+=d*d; ++phN;
 }
 if(phN>0){ st.phaseDevDeg=std::sqrt(devSq/phN); st.phaseRmsDeg=st.phaseDevDeg; }
 // Dinh cong huong: diem cao nhat, Q tu do rong -3dB quanh dinh.
 st.resonanceHz=fr.centerHz[bestIx]; st.resonanceDb=bestDb-st.magAvgDb;
 double loF=st.resonanceHz,hiF=st.resonanceHz;
 for(size_t i=bestIx;i-- >0;){ if(fr.magDb[i]>=bestDb-3.0) loF=fr.centerHz[i]; else break; }
 for(size_t i=bestIx+1;i<fr.centerHz.size()&&i<fr.magDb.size();++i){
  if(fr.magDb[i]>=bestDb-3.0) hiF=fr.centerHz[i]; else break; }
 if(hiF>loF) st.resonanceQ=st.resonanceHz/(hiF-loF);
 // v0635: Flat RMS, % trong +-3dB, do doc, group delay tuong duong.
 st.flatRmsDb=st.magDevDb;
 int within=0; double sx=0,sy=0,sxx=0,sxy=0; int nn=0;
 double firstPh=0,lastPh=0,firstF=0,lastF=0; bool havePh=false;
 for(size_t i=0;i<fr.centerHz.size()&&i<fr.magDb.size();++i){
  double f=fr.centerHz[i],m=fr.magDb[i];
  if(!std::isfinite(f)||!std::isfinite(m)||f<loHz||f>hiHz||f<=0) continue;
  if(std::abs(m-st.magAvgDb)<=3.0) ++within;
  double x=std::log2(f); sx+=x; sy+=m; sxx+=x*x; sxy+=x*m; ++nn;
  if(i<fr.phaseDeg.size()&&std::isfinite(fr.phaseDeg[i])){
   if(!havePh){firstPh=fr.phaseDeg[i];firstF=f;havePh=true;}
   lastPh=fr.phaseDeg[i]; lastF=f;
  }
 }
 if(st.points>0) st.pctWithin3Db=100.0*within/st.points;
 if(nn>1){ double den=nn*sxx-sx*sx; if(den>0) st.slopeDbPerOct=(nn*sxy-sx*sy)/den; }
 if(havePh&&lastF>firstF){
  double dph=lastPh-firstPh;
  while(dph>180.0)dph-=360.0; while(dph<-180.0)dph+=360.0;
  st.groupDelayMs=-dph/(360.0*(lastF-firstF))*1000.0;
 }
 return st;
}
std::string TFEngine::goldenSelfTest(){
 TFEngine e; e.prepare(48000);
 // deterministic noise ref, mea = ref delayed 240 samples (5ms) * 0.5
 int total=48000*2; std::vector<float> ref(total),mea(total,0);
 uint32_t s=12345; for(int i=0;i<total;++i){s=s*1664525u+1013904223u;ref[i]=((s>>8)&0xffff)/32768.0f-1.0f;}
 for(int i=240;i<total;++i) mea[i]=ref[i-240]*0.5f;
 // Nap theo hop + compute xen ke nhu UI that: moi lan cap nhat
 // average phai co mau moi, khong lap block cu 32 lan.
 TFFrame fr; int pushed=0;
 while(pushed<total){int n=std::min(TFEngine::hopSize,total-pushed);
  e.push(mea.data()+pushed,ref.data()+pushed,n); pushed+=n;
  fr=e.compute(6,5.0,16);}
 uint64_t updatesAfterFeed=e.averageUpdateCount();
 // Compute lai khi khong co mau moi (va khi chi them <hop mau):
 // mag/coherence phai GIONG HET, so lan cap nhat khong tang.
 TFFrame again=e.compute(6,5.0,16);
 bool hopGate=again.valid&&again.magDb==fr.magDb&&again.coherence==fr.coherence
  &&e.averageUpdateCount()==updatesAfterFeed;
 e.push(mea.data(),ref.data(),1024); // < hopSize mau moi
 TFFrame partial=e.compute(6,5.0,16);
 hopGate=hopGate&&partial.magDb==fr.magDb&&partial.coherence==fr.coherence
  &&e.averageUpdateCount()==updatesAfterFeed;
 e.push(mea.data()+1024,ref.data()+1024,TFEngine::hopSize-1024); // du hop
 e.compute(6,5.0,16);
 hopGate=hopGate&&e.averageUpdateCount()==updatesAfterFeed+1;
 double magSum=0,cohSum=0,phSum=0;int cnt=0;bool wrapped=true;
 for(size_t i=0;i<fr.centerHz.size();++i){
  if(std::isfinite(fr.phaseDeg[i])&&(fr.phaseDeg[i]<=-180.0||fr.phaseDeg[i]>180.0))wrapped=false;
  if(fr.centerHz[i]>100&&fr.centerHz[i]<10000&&std::isfinite(fr.magDb[i])){
   magSum+=fr.magDb[i];cohSum+=fr.coherence[i];
   phSum+=std::abs(fr.phaseDeg[i]);cnt++;}}
 // Golden chuan: depth 1 coherence phai NaN (khong 100% gia);
 // im lang mag/phase/coh NaN; mau NaN khong dau doc average.
 TFEngine e1;e1.prepare(48000);
 for(int off=0;off<48000;off+=TFEngine::hopSize){
  int n=std::min(TFEngine::hopSize,48000-off);
  e1.push(mea.data()+off,ref.data()+off,n);
  e1.compute(6,5.0,1);}
 TFFrame d1=e1.compute(6,5.0,1);bool cohDepth1=true;
 for(double c:d1.coherence) if(std::isfinite(c))cohDepth1=false;
 TFEngine es;es.prepare(48000);std::vector<float> zero(48000,0.0f);
 for(int off=0;off<48000;off+=TFEngine::hopSize){
  int n=std::min(TFEngine::hopSize,48000-off);
  es.push(zero.data()+off,zero.data()+off,n);
  es.compute(6,0.0,16);}
 TFFrame sil=es.compute(6,0.0,16);bool silenceGap=!sil.valid;
 for(size_t i=0;i<sil.centerHz.size();++i)
  if(std::isfinite(sil.magDb[i])||std::isfinite(sil.phaseDeg[i])
     ||std::isfinite(sil.coherence[i]))silenceGap=false;
 std::vector<float> bad(TFEngine::hopSize,
  std::numeric_limits<float>::quiet_NaN());
 e.push(bad.data(),bad.data(),TFEngine::hopSize);
 TFFrame afterBad=e.compute(6,5.0,16);bool nanSafe=afterBad.valid;
 for(size_t i=0;i<afterBad.centerHz.size();++i)
  if(afterBad.centerHz[i]>100&&afterBad.centerHz[i]<10000
     &&!std::isfinite(afterBad.magDb[i]))nanSafe=false;
 // Cong Ref tam: Ref rat yeu (-100 dBFS) du Mea=Ref cung khong
 // valid; dao cuc H1=-0.5 cho phase dung +180 (khong -180).
 TFEngine eq;eq.prepare(48000);std::vector<float> qref(48000),qmea(48000);
 for(int i=0;i<48000;++i){qref[i]=ref[i]*1e-5f;qmea[i]=qref[i];}
 for(int off=0;off<48000;off+=TFEngine::hopSize){
  int n=std::min(TFEngine::hopSize,48000-off);
  eq.push(qmea.data()+off,qref.data()+off,n);eq.compute(6,0.0,16);}
 bool refGate=!eq.compute(6,0.0,16).valid;
 TFEngine ei;ei.prepare(48000);std::vector<float> imea(48000);
 for(int i=0;i<48000;++i)imea[i]=-0.5f*ref[i];
 for(int off=0;off<48000;off+=TFEngine::hopSize){
  int n=std::min(TFEngine::hopSize,48000-off);
  ei.push(imea.data()+off,ref.data()+off,n);ei.compute(6,0.0,16);}
 TFFrame inv=ei.compute(6,0.0,16);bool phase180=inv.valid;int invCnt=0;
 for(size_t i=0;i<inv.centerHz.size();++i)
  if(inv.centerHz[i]>100&&inv.centerHz[i]<10000
     &&std::isfinite(inv.phaseDeg[i])){
   ++invCnt;if(std::abs(inv.phaseDeg[i]-180.0)>1.0)phase180=false;}
 phase180=phase180&&invCnt>0;
 // Reset doi kenh: EMA/ring cu sach, chua nap lai thi invalid,
 // nap cap dao Mea/Ref cho Mag +6.02 khong lan -6.02 cu.
 ei.reset();bool resetOk=!ei.compute(6,0.0,16).valid
  &&ei.averageUpdateCount()==0;
 for(int off=0;off<48000;off+=TFEngine::hopSize){
  int n=std::min(TFEngine::hopSize,48000-off);
  ei.push(ref.data()+off,imea.data()+off,n);ei.compute(6,0.0,16);}
 TFFrame swapped=ei.compute(6,0.0,16);double swSum=0;int swCnt=0;
 for(size_t i=0;i<swapped.centerHz.size();++i)
  if(swapped.centerHz[i]>100&&swapped.centerHz[i]<10000
     &&std::isfinite(swapped.magDb[i])){swSum+=swapped.magDb[i];++swCnt;}
 resetOk=resetOk&&swapped.valid&&swCnt>0
  &&std::abs(swSum/swCnt-6.02)<0.10;

 // Coherence 2 update / doi depth / depth1: NaN + LiveIR invalid,
 // khong gan 100% gia. Doi delay: coherence GIONG HET (chua xoay).
 TFEngine e2;e2.prepare(48000);
 e2.push(mea.data(),ref.data(),fftSize+hopSize);
 e2.compute(6,5.0,16);
 e2.push(mea.data()+fftSize+hopSize,ref.data()+fftSize+hopSize,hopSize);
 TFFrame two=e2.compute(6,5.0,16);bool coh2=true;
 for(double c:two.coherence) if(std::isfinite(c))coh2=false;
 coh2=coh2&&!e2.coherenceReady()&&!e2.liveIr().valid;
 bool cohDelayInv=true;
 {TFFrame d0=e.compute(6,0.0,16),dNeg=e.compute(6,-3.0,16);
  cohDelayInv=d0.coherence==afterBad.coherence
   &&dNeg.coherence==afterBad.coherence;}
 TFEngine ed;ed.prepare(48000);
 for(int off=0;off<48000;off+=hopSize){
  int n=std::min(hopSize,48000-off);
  ed.push(mea.data()+off,ref.data()+off,n);ed.compute(6,5.0,16);}
 bool depthReady=ed.coherenceReady()&&ed.liveIr().valid;
 ed.push(mea.data(),ref.data(),hopSize);
 TFFrame dchg=ed.compute(6,5.0,2);bool cohDepthChange=depthReady
  &&!ed.coherenceReady()&&!ed.liveIr().valid;
 for(double c:dchg.coherence) if(std::isfinite(c))cohDepthChange=false;
 bool liveIrDepth1=!e1.liveIr().valid;
 // Cong Ref gan nguong: Ref tong -80 dBFS, depth 32 vua du 4
 // update (effWSum~0.119) LiveIR van valid; -104 dBFS invalid.
 TFEngine e80;e80.prepare(48000);
 {std::vector<float> r80(fftSize+3*hopSize),m80(fftSize+3*hopSize);
  float g80=(float)(std::pow(10.0,-80.0/20.0)/0.57735026919);
  for(size_t i=0;i<r80.size();++i){r80[i]=ref[i]*g80;m80[i]=r80[i]*0.5f;}
  for(int off=0;off<(int)r80.size();off+=hopSize){
   int n=std::min(hopSize,(int)r80.size()-off);
   e80.push(m80.data()+off,r80.data()+off,n);e80.compute(6,0.0,32);}}
 bool refGateWarm=e80.coherenceReady()&&e80.liveIr().valid
  &&!eq.liveIr().valid;
 // Nhieu khong tuong quan: coherence trung binh thap, khong 100%.
 TFEngine eu;eu.prepare(48000);std::vector<float> umea(48000);
 uint32_t s2=987654321u;
 for(int i=0;i<48000;++i){s2=s2*1664525u+1013904223u;
  umea[i]=((s2>>8)&0xffff)/32768.0f-1.0f;}
 for(int off=0;off<48000;off+=hopSize){
  int n=std::min(hopSize,48000-off);
  eu.push(umea.data()+off,ref.data()+off,n);eu.compute(6,0.0,16);}
 TFFrame uf=eu.compute(6,0.0,16);double uSum=0;int uCnt=0;
 for(size_t i=0;i<uf.centerHz.size();++i)
  if(uf.centerHz[i]>100&&uf.centerHz[i]<10000
     &&std::isfinite(uf.coherence[i])){uSum+=uf.coherence[i];++uCnt;}
 bool uncorrCoh=uCnt>0&&uSum/uCnt<0.35;
 bool stdOk=wrapped&&cohDepth1&&silenceGap&&nanSafe&&refGate
  &&phase180&&resetOk&&coh2&&cohDelayInv&&cohDepthChange
  &&liveIrDepth1&&refGateWarm&&uncorrCoh&&cnt>0
  &&std::abs(magSum/cnt+6.02)<0.10&&cohSum/cnt>0.98
  &&phSum/cnt<2.0;
 char buf[512]; snprintf(buf,sizeof(buf),"Tự kiểm TF: delay 5.00 ms, Mag %.2f dB (expect -6.02), |Phase| %.1f do, Coh %.1f%%, hop-gate %s, chuan H1/wrapped/coh-2upd-doiDepth-depth1/delayInv/uncorr/im-lang/NaN/congRef-75-88tam/phase180/reset %s (updates %llu)",
  cnt?magSum/cnt:0,cnt?phSum/cnt:0,cnt?100*cohSum/cnt:0,
  hopGate?"PASS":"FAIL",stdOk?"PASS":"FAIL",
  (unsigned long long)updatesAfterFeed);
 return std::string(buf);
}
}

namespace mn {
LiveIrResult TFEngine::liveIr() const{
 // Depth 1 / chua du trung binh hieu dung: coherence theo bin
 // =1 theo dinh nghia, LiveIR/Find Delay khong duoc qua cong.
 if(!avgInit||!coherenceReady()) return LiveIrResult{};
 int bins=fftSize/2+1;
 std::vector<std::complex<double>> h((size_t)bins);
 std::vector<double> coh((size_t)bins,0.0);
 // Chinh quy tuong doi: mau so nho (Ref yeu) khong khuech dai nhieu.
 double maxSxx=0; for(double v:avgSxx)
  if(std::isfinite(v))maxSxx=std::max(maxSxx,v);
 if(!(maxSxx>0)) return LiveIrResult{}; // Ref im/NaN: khong 0/0
 // Cong Ref tuyet doi TAM nhu bandsFrame (cho do XS/UMC):
 // RMS Ref toan dai duoi -88 dBFS thi khong chot IR/delay.
 double sumSxx=0; for(double v:avgSxx) if(std::isfinite(v))sumSxx+=v;
 double refVar=16.0*sumSxx/(3.0*(double)fftSize*fftSize)
  /(effWSum>0?effWSum:1.0); // chuan hoa warm-up EMA nhu bandsFrame
 if(!(refVar>std::pow(10.0,kRefGateAbsDbFs/10.0)))
  return LiveIrResult{};
 double eps=maxSxx*1e-6;
 for(int k=0;k<bins;++k){
  std::complex<double> sxy(avgSxyRe[(size_t)k],avgSxyIm[(size_t)k]);
  if(!std::isfinite(sxy.real())||!std::isfinite(sxy.imag())
     ||!std::isfinite(avgSxx[(size_t)k])
     ||!std::isfinite(avgSyy[(size_t)k])){h[(size_t)k]=0;coh[(size_t)k]=0;continue;}
  h[(size_t)k]=sxy/(avgSxx[(size_t)k]+eps);
  coh[(size_t)k]=std::min(1.0,std::norm(sxy)/
      std::max(1e-30,avgSxx[(size_t)k]*avgSyy[(size_t)k]));}
 return computeLiveIr(h,coh,sr,fftSize);
}

double tfAverageCoherence(const TFFrame& fr){
 double sum=0; int n=0;
 for(double c:fr.coherence) if(std::isfinite(c)){sum+=c;n++;}
 return n?sum/n:0.0;
}

} // namespace mn

mn::TFFrame mn::mergeSweepCapture(const mn::TFFrame& captured,const mn::TFFrame& swept){
 if(captured.centerHz.empty()||captured.centerHz.size()<swept.centerHz.size())
  return swept;
 bool sameGrid=captured.centerHz.size()==swept.centerHz.size();
 if(sameGrid) for(size_t i=0;i<captured.centerHz.size();i++)
  if(std::abs(captured.centerHz[i]-swept.centerHz[i])>
     std::max(1.0,captured.centerHz[i]*0.01)){sameGrid=false;break;}
 if(!sameGrid) return swept;
 mn::TFFrame out=captured;
 size_t n=swept.centerHz.size();
 auto merge=[&](std::vector<double>& dst,const std::vector<double>& src){
  if(dst.size()<n)dst.resize(n,std::numeric_limits<double>::quiet_NaN());
  for(size_t i=0;i<n;i++)
   if(i<src.size()&&std::isfinite(src[i])) dst[i]=src[i];
 };
 merge(out.magDb,swept.magDb);
 merge(out.phaseDeg,swept.phaseDeg);
 merge(out.coherence,swept.coherence);
 out.delayMs=swept.delayMs;
 out.valid=captured.valid||swept.valid;
 return out;
}

// ---- Bang TF tren TFFrame (CI283) ----
namespace {
const double kTfNaN=std::numeric_limits<double>::quiet_NaN();
bool tfPointOk(double magDb,double phaseDeg){
 return std::isfinite(magDb)&&std::isfinite(phaseDeg);}
void tfPointToComplex(double magDb,double phaseDeg,double& re,double& im){
 double m=std::pow(10.0,magDb/20.0),r=phaseDeg*3.14159265358979323846/180.0;
 re=m*std::cos(r); im=m*std::sin(r);}
void tfPointFromComplex(double re,double im,double& magDb,double& phaseDeg){
 if(!std::isfinite(re)||!std::isfinite(im)){magDb=kTfNaN;phaseDeg=kTfNaN;return;}
 double m=std::hypot(re,im);
 if(!(m>0.0)){magDb=-std::numeric_limits<double>::infinity();phaseDeg=0.0;return;}
 magDb=20.0*std::log10(m);
 phaseDeg=mn::tfWrapPhaseDeg(std::atan2(im,re)*180.0/3.14159265358979323846);}
bool tfSameGrid(const mn::TFFrame& a,const mn::TFFrame& b){
 if(a.centerHz.empty()||a.centerHz.size()!=b.centerHz.size()) return false;
 for(size_t i=0;i<a.centerHz.size();++i){
  double fa=a.centerHz[i],fb=b.centerHz[i];
  if(!std::isfinite(fa)||!std::isfinite(fb)||fa<=0.0||fb<=0.0) return false;
  if(std::abs(fa-fb)>std::max(1.0,fa*0.01)) return false;}
 return true;}
double tfAt(const std::vector<double>& v,size_t i){
 return i<v.size()?v[i]:kTfNaN;}
} // namespace

double mn::tfWrapPhaseDeg(double deg){
 if(!std::isfinite(deg)) return kTfNaN;
 double w=std::fmod(deg+180.0,360.0); if(w<=0.0) w+=360.0; return w-180.0;}

mn::TFFrame mn::tfTableCombine(const mn::TFFrame& a,const mn::TFFrame& b,
                               mn::TfTableOp op){
 mn::TFFrame out;
 if(!a.valid||!b.valid||!tfSameGrid(a,b)) return out;
 size_t n=a.centerHz.size();
 out.centerHz=a.centerHz;
 out.magDb.assign(n,kTfNaN); out.phaseDeg.assign(n,kTfNaN);
 out.coherence.assign(n,kTfNaN);
 int finitePts=0;
 for(size_t i=0;i<n;++i){
  double am=tfAt(a.magDb,i),ap=tfAt(a.phaseDeg,i);
  double bm=tfAt(b.magDb,i),bp=tfAt(b.phaseDeg,i);
  if(!tfPointOk(am,ap)||!tfPointOk(bm,bp)) continue;
  double mag=kTfNaN,phase=kTfNaN;
  switch(op){
   case mn::TfTableOp::Add: case mn::TfTableOp::Sub: {
    double ar,ai,br,bi;
    tfPointToComplex(am,ap,ar,ai); tfPointToComplex(bm,bp,br,bi);
    double s=(op==mn::TfTableOp::Add)?1.0:-1.0;
    tfPointFromComplex(ar+s*br,ai+s*bi,mag,phase); break;}
   case mn::TfTableOp::Mul:
    mag=am+bm; phase=mn::tfWrapPhaseDeg(ap+bp); break;
   case mn::TfTableOp::Div: case mn::TfTableOp::LR:
    mag=am-bm; phase=mn::tfWrapPhaseDeg(ap-bp); break;
   case mn::TfTableOp::Phase:
    mag=am; phase=mn::tfWrapPhaseDeg(ap-bp); break;
   case mn::TfTableOp::Mono: {
    mag=10.0*std::log10((std::pow(10.0,am/10.0)
        +std::pow(10.0,bm/10.0))*0.5);
    double ar,ai,br,bi,vm,vp;
    tfPointToComplex(am,ap,ar,ai); tfPointToComplex(bm,bp,br,bi);
    tfPointFromComplex(ar+br,ai+bi,vm,vp); phase=vp; break;}
  }
  if(!std::isfinite(phase)) continue;
  out.magDb[i]=mag; out.phaseDeg[i]=phase; ++finitePts;
  double ca=tfAt(a.coherence,i),cb=tfAt(b.coherence,i);
  if(std::isfinite(ca)&&std::isfinite(cb))
   out.coherence[i]=std::min(ca,cb);
 }
 if(finitePts==0) return mn::TFFrame{};
 switch(op){
  case mn::TfTableOp::Mul: out.delayMs=a.delayMs+b.delayMs; break;
  case mn::TfTableOp::Sub: case mn::TfTableOp::Div:
  case mn::TfTableOp::LR: out.delayMs=a.delayMs-b.delayMs; break;
  case mn::TfTableOp::Phase: out.delayMs=a.delayMs; break;
  default: out.delayMs=0.5*(a.delayMs+b.delayMs); break;
 }
 out.valid=true;
 return out;}

mn::TFFrame mn::tfTableAdd(const mn::TFFrame& a,const mn::TFFrame& b){
 return mn::tfTableCombine(a,b,mn::TfTableOp::Add);}
mn::TFFrame mn::tfTableSub(const mn::TFFrame& a,const mn::TFFrame& b){
 return mn::tfTableCombine(a,b,mn::TfTableOp::Sub);}
mn::TFFrame mn::tfTableMul(const mn::TFFrame& a,const mn::TFFrame& b){
 return mn::tfTableCombine(a,b,mn::TfTableOp::Mul);}
mn::TFFrame mn::tfTableDiv(const mn::TFFrame& a,const mn::TFFrame& b){
 return mn::tfTableCombine(a,b,mn::TfTableOp::Div);}
mn::TFFrame mn::tfTablePhase(const mn::TFFrame& a,const mn::TFFrame& b){
 return mn::tfTableCombine(a,b,mn::TfTableOp::Phase);}
mn::TFFrame mn::tfTablePhase(const mn::TFFrame& a){
 mn::TFFrame out;
 if(!a.valid||a.centerHz.empty()) return out;
 out=a; int finitePts=0;
 for(size_t i=0;i<out.phaseDeg.size();++i){
  double p=out.phaseDeg[i];
  out.phaseDeg[i]=std::isfinite(p)?mn::tfWrapPhaseDeg(p):kTfNaN;
  if(std::isfinite(out.phaseDeg[i])
     &&std::isfinite(tfAt(out.magDb,i))) ++finitePts;}
 out.valid=finitePts>0;
 return out;}
mn::TFFrame mn::tfTableLR(const mn::TFFrame& l,const mn::TFFrame& r){
 return mn::tfTableCombine(l,r,mn::TfTableOp::LR);}
mn::TFFrame mn::tfTableMono(const mn::TFFrame& a,const mn::TFFrame& b){
 return mn::tfTableCombine(a,b,mn::TfTableOp::Mono);}
