#pragma once
#include <cstdint>
#include <cmath>
namespace mn {
// Paul Kellet pink filter; deterministic seed for repeatable loopback.
//
// Sample-rate: bo he so goc thiet ke quanh 44100 Hz. Cac cuc loc la
// one-pole a_i = exp(-2*pi*fc_i/44100); o sample-rate khac phai giu
// fc_i theo Hz nen a_i' = sign(a_i)*|a_i|^(44100/sr), va gain giu
// nguyen DC gain tung nhanh g_i' = g_i*(1-a_i')/(1-a_i). Hai so hang
// truc tiep/delay (white*0.5362, b6) nhan he so bu thuc nghiem
// (sr/44100)^0.18, khop dap ung octave giai tich (lech toi da ~0,09 dB
// o 48 kHz, ~0,28 dB o 96 kHz trong dai 31,5 Hz..16 kHz; xem NOTES).
// O dung 44100 Hz he so goc duoc dung nguyen van, chuoi mau trung
// khop ban cu voi cung seed.
//
// API: next(sr) / setSampleRate(sr) nhan sample-rate that. next()
// khong tham so giu tuong thich diem goi cu nhung dung sample-rate
// da cau hinh (mac dinh 44100 Hz neu chua ai cau hinh) -- diem goi
// biet sr that PHAI truyen sr, khong duoc dua vao mac dinh nay.
// sr khong huu han / ngoai 8000..384000 bi bo qua (giu sr cu), khong
// lam hong trang thai loc. Doi sr chi tinh lai he so (pow) mot lan
// khi sr doi, khong cap phat, khong khoa; dung duoc trong callback
// mien la chi mot thread goi next() (thread phat), nhu truoc day.
class PinkNoise{
public:
 static constexpr double kRefSampleRate=44100.0;
 static double sanitizeSampleRate(double sr,double fallback=kRefSampleRate){
  if(std::isfinite(sr)&&sr>=8000.0&&sr<=384000.0) return sr;
  // Fallback cung hong (NaN/inf/ngoai mien) thi ve 44,1 kHz,
  // khong tra thang gia tri hong cho caller dung lam sr that.
  return (std::isfinite(fallback)&&fallback>=8000.0
          &&fallback<=384000.0)?fallback:kRefSampleRate; }
 explicit PinkNoise(uint32_t seed=42,double sampleRate=kRefSampleRate)
  :state(seed?seed:1){ setSampleRate(sampleRate); }
 void reset(uint32_t seed=42){state=seed?seed:1;b0=b1=b2=b3=b4=b5=b6=0;}
 void reset(uint32_t seed,double sampleRate){reset(seed);setSampleRate(sampleRate);}
 void setSampleRate(double sr){
  double s=sanitizeSampleRate(sr,sampleRate_);
  // sr jitter duoi 1 Hz khong tinh lai he so (pow) moi mau trong
  // callback; sampleRate() giu gia tri danh nghia da cau hinh.
  if(coeffsReady_&&std::abs(s-sampleRate_)<=1.0) return;
  sampleRate_=s; coeffsReady_=true;
  if(s==kRefSampleRate){ // he so goc nguyen van
   a0=0.99886f;a1=0.99332f;a2=0.96900f;a3=0.86650f;a4=0.55000f;a5=-0.7616f;
   g0=0.0555179f;g1=0.0750759f;g2=0.1538520f;g3=0.3104856f;g4=0.5329522f;g5=-0.0168980f;
   direct=0.5362f;delayGain=0.115926f; return; }
  const double r=kRefSampleRate/s;
  auto pole=[r](double a){return std::copysign(std::pow(std::abs(a),r),a);};
  auto gain=[](double a,double ap,double g){return g*(1.0-ap)/(1.0-a);};
  const double p0=pole(0.99886),p1=pole(0.99332),p2=pole(0.96900),
               p3=pole(0.86650),p4=pole(0.55000),p5=pole(-0.7616);
  a0=(float)p0;a1=(float)p1;a2=(float)p2;a3=(float)p3;a4=(float)p4;a5=(float)p5;
  g0=(float)gain(0.99886,p0,0.0555179); g1=(float)gain(0.99332,p1,0.0750759);
  g2=(float)gain(0.96900,p2,0.1538520); g3=(float)gain(0.86650,p3,0.3104856);
  g4=(float)gain(0.55000,p4,0.5329522); g5=(float)gain(-0.7616,p5,-0.0168980);
  const double kd=std::pow(s/kRefSampleRate,0.18);
  direct=(float)(0.5362*kd); delayGain=(float)(0.115926*kd);
 }
 double sampleRate() const {return sampleRate_;}
 // RMS tho xap xi theo sr (do seed42: 0,420@8k 0,189@44,1k
 // 0,182@48k 0,136@96k 0,104@192k 0,085@384k), noi suy log-log
 // qua tung moc do. Chi de khoi tao AGC dung ngay khi doi sr,
 // AGC van do mau that de chinh tiep.
 static double approxRawRms(double sr){
  // Sr huu han ngoai 8..384 kHz kep ve moc do gan nhat thay vi
  // sanitizeSampleRate roi ve 44100 (approxRawRms(1000) truoc cho
  // 0,189 cua 44,1k thay vi 0,420 cua moc 8k; 1e6 cung 0,189 thay
  // vi 0,085). Sr khong huu han van ve 44100 nhu cu.
  // +/-inf cung kep ve moc gan nhat nhu so huu han cuc lon/nho
  // (approxRawRms(inf) truoc cho 0,189 cua 44,1k thay vi 0,085);
  // chi NaN moi ve 44,1k.
  double s=std::isnan(sr)?kRefSampleRate
           :(sr<8000.0?8000.0:(sr>384000.0?384000.0:sr));
  // Noi suy log-log qua cac moc do that (seed 42, 10 s) thay vi
  // extrapolate mot doan 44,1-96k: doan cu cho 0,389@8k (that
  // 0,420) va 0,075@384k (that 0,085), AGC khoi tao lech ~0,7-1,1 dB.
  static constexpr double kSr[]={8000,44100,48000,96000,192000,384000};
  static constexpr double kRms[]={0.420,0.189,0.182,0.136,0.104,0.085};
  if(s<=kSr[0])return kRms[0];
  for(int i=1;i<6;++i) if(s<=kSr[i]){
   double t=std::log(s/kSr[i-1])/std::log(kSr[i]/kSr[i-1]);
   return kRms[i-1]*std::pow(kRms[i]/kRms[i-1],t); }
  return kRms[5]; }
 float next(double sr){ setSampleRate(sr); return next(); }
 float next(){ // raw pink; RMS ~0,189 @44,1k, ~0,182 @48k, ~0,136 @96k (10s, seed 42)
  state=state*1664525u+1013904223u;
  float white=((state>>9)&0x7fffff)/4194304.0f-1.0f;
  b0=a0*b0+white*g0; b1=a1*b1+white*g1;
  b2=a2*b2+white*g2; b3=a3*b3+white*g3;
  b4=a4*b4+white*g4; b5=a5*b5+white*g5;
  float pink=b0+b1+b2+b3+b4+b5+b6+white*direct; b6=white*delayGain;
  float out=pink*0.11f; // Generator AGC chuan hoa RMS ve 1
  return std::isfinite(out)?out:0.0f;
 }
private:
 uint32_t state; float b0=0,b1=0,b2=0,b3=0,b4=0,b5=0,b6=0;
 double sampleRate_=kRefSampleRate; bool coeffsReady_=false;
 float a0=0.99886f,a1=0.99332f,a2=0.96900f,a3=0.86650f,a4=0.55000f,a5=-0.7616f;
 float g0=0.0555179f,g1=0.0750759f,g2=0.1538520f,g3=0.3104856f,g4=0.5329522f,g5=-0.0168980f;
 float direct=0.5362f,delayGain=0.115926f;
};
// dB -> gain co mien an toan: NaN/+-inf -> 0 (im lang, khong phat
// gain NaN ra DAC); kep -200..+60 dB tranh tran float.
inline float dbToGain(double db){
 if(!std::isfinite(db)) return 0.0f;
 double c=db<-200.0?-200.0:(db>60.0?60.0:db);
 return (float)std::pow(10.0,c/20.0);}
}
