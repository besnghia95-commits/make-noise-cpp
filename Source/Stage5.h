#pragma once
#include <JuceHeader.h>
#include "PinkNoise.h"
#include <array>
#include <atomic>
#include <cmath>
#include <vector>
#include <memory>
#include <cstdint>
#include <thread>
#include <utility>
// Giai doan 5: SPL / Generator / Oscilloscope / Polarity.
// Moi muc phat ghi theo RMS dBFS; peak suy tu crest factor tung dang song,
// khong nhan he so khong giai thich nhu ban cu.
//
// Hop dong thread (vong B):
// - Generator::next(sr) chay trong audio callback: khong cap phat,
//   khong khoa, khong doc file, khong goi UI. No chi doc cac atomic
//   type/freq/levelDb/on va snapshot WAV bat bien (xem publishWav).
// - setWavData/restoreWavSnapshot goi tu mot thread dieu khien duy
//   nhat (UI) bat ky luc nao, ke ca dang phat: du lieu moi duoc dung
//   xong moi cong bo nguyen tu, callback khong bao gio doc vector
//   dang bi ghi/realloc (het race use-after-free cua ban cu, noi
//   callback doc thang wav/wavNorm con UI gan lai wav).
// - reset() va cac trang thai pha/AGC/pink la cua thread phat: chi
//   goi reset() khi callback da dung / Generator tat, nhu truoc day.
namespace mn {
// 0 Pink,1 White,2 Sine,3 Square,4 Sweep log one-shot,5 WAV,
// 6 Quet nhieu hong 1 luot 10s (pink qua lowpass 1 cuc bam fr),7 SMPTE (60Hz+7kHz 4:1)

// Crest gia dinh cho Pink/PinkSweep/WAV-chua-nap: 14,0 dB. Day la
// headroom de kep muc, KHONG phai cam ket peak: pink do that crest
// ~12,8 dB o 10 s va ~13,45 dB o 60 s (seed 42, 48/96 kHz), va crest
// cua nhieu khong co tran huu han theo thoi gian phat. Ban cu dung
// 12 dB, thap hon ca so do 10 s, nen cong Trim/peak bao peak thap
// hon that ~0,8 dB va mau bi kep cung +-0,99 im lang. Nay muc RMS
// trong next() bi kep theo crest nay (peak ky vong <= -0,1 dBFS),
// mau nao van vuot +-0,99 thi bi kep cung VA dem vao clippedSamples
// de khong con clip im lang.
inline constexpr double kPinkCrestDb=14.0;
inline double sanitizeCrestDb(double crest){
 return std::isfinite(crest)?juce::jmax(0.0,crest):kPinkCrestDb;}

inline double clampTrimDb(double v){return std::isnan(v)?0.0:juce::jlimit(-60.0,12.0,v);} // NaN->0, +inf->12, -inf->-60; khop UI/Config -60..12 (vong E, truoc lech 24)
inline double clampGenLevelDb(double v){return std::isfinite(v)?juce::jlimit(-60.0,0.0,v):-48.0;}
inline int clampGenType(int t){return juce::jlimit(0,7,t);}
inline double clampGenFreqHz(double f){return std::isfinite(f)?juce::jlimit(10.0,20000.0,f):1000.0;}
inline double clampGenLevelDbForCrest(double req,double crest){return juce::jmin(clampGenLevelDb(req),-0.1-sanitizeCrestDb(crest));}
inline double effectiveTrimDbForCrest(double rms,double crest,double trim){
 double r=std::isfinite(rms)?rms:-48.0;
 return juce::jmin(clampTrimDb(trim),-0.1-r-sanitizeCrestDb(crest));}
inline double genTrimOutputDb(double rms,double crest,double trim){return rms+effectiveTrimDbForCrest(rms,crest,trim);} // RMS dau ra sau Trim hieu dung
inline double genTrimOutputDbCapped(double rms,double crest,double trim,double cap){return juce::jmin(genTrimOutputDb(rms,crest,trim),cap);}
inline double effectiveTrimDbForActualRmsCapped(double rms,double crest,double trim,double cap){return juce::jmin(effectiveTrimDbForCrest(rms,crest,trim),cap-rms);}
inline double genTrimCrestDbForState(double cached,double target,bool audible){return audible?juce::jmax(cached,target):target;}
inline bool genNeedsWarningCrest(double req,int,double crest,double trim){
 return clampGenLevelDb(req)+sanitizeCrestDb(crest)+clampTrimDb(trim)>-12.1;}
inline bool genConfirmedAllows(double req,int,double crest,double trim,double confirmed,double){
 return std::isfinite(confirmed)
  &&clampGenLevelDb(req)+sanitizeCrestDb(crest)+clampTrimDb(trim)<=confirmed+0.01;}

inline bool genFreqOnlyWhilePendingOrHold(bool pendingOrHold,double wantLv,double curLv,int wantType,int curType){
 return pendingOrHold&&std::abs(wantLv-curLv)<=0.01&&wantType==curType;}
inline bool genFreqOnlyCancelsTrimPending(bool trimPending,double wantLv,double curLv,int wantType,int curType){
 return trimPending&&std::abs(wantLv-curLv)<=0.01&&wantType==curType;}
inline double genOutputDbCrest(double lv,double crest,double trim){return lv+crest+trim;}
inline bool parseGenLevelDb(const juce::String& text,double& out){
 auto t=text.trim(); if(t.isEmpty())return false;
 if(t.endsWithIgnoreCase("dB"))t=t.dropLastCharacters(2).trim();
 int i=0; if(i<t.length()&&(t[i]=='-'||t[i]=='+'))++i;
 bool digit=false,dot=false;
 for(;i<t.length();++i){juce::juce_wchar c=t[i];
  if(c>='0'&&c<='9')digit=true;
  else if((c=='.'||c==',')&&!dot)dot=true;
  else return false;}
 if(!digit)return false;
 double v=t.replace(",",".").getDoubleValue();
 if(!std::isfinite(v))return false;
 out=clampGenLevelDb(v); return true;}
inline double genWarningCrestDb(double crest){return sanitizeCrestDb(crest);}
// PinkSweep (type 6): pink RMS=1 qua lowpass 1 cuc bam ft, he so co
// dinh 1,27 cu cho RMS dau luot thap ~4,4 dB va cuoi luot cao ~1,7 dB
// so nhan RMS (do mo phong seed 42, 48 kHz, cua so 1 s). Bu gain theo
// ft: 1,27*2,36/sqrt(ln(1+ft/3)) khop RMS tung giay trong ~0,8 dB,
// nhan RMS that dung muc dat thay vi thap dau luot.
inline double pinkSweepGain(double ft){
 double f=std::isfinite(ft)?juce::jlimit(20.0,20000.0,ft):20.0;
 return juce::jlimit(0.5,2.5,1.27*2.36/std::sqrt(std::log(1.0+f/3.0)));}
inline double genExpectedRmsDb(double req,double crest){
 return clampGenLevelDbForCrest(req,crest);} // RMS ky vong sau kep crest, moi loai ke ca PinkSweep da bu gain
struct Generator {
    // Mac dinh -48 dBFS va tat: khong tu phat, khong hop canh bao dB.
    std::atomic<int> type{0};
    std::atomic<double> freq{1000}, levelDb{-48};
    std::atomic<bool> on{false}, sweepDone{false};
    double phase=0, phase7k=0, sweepT=0, bpLow=0, bpBand=0, lpPink=0;
    PinkNoise pink{42};
    // AGC chuan hoa RMS Pink ve 1.0 truoc khi nhan muc RMS dBFS o UI.
    // Pink tho RMS ~0,189 @44,1k / ~0,182 @48k / ~0,136 @96k (he so
    // theo sr trong PinkNoise.h). Khoi tao uoc luong/gain theo 0,19,
    // sau do do RMS truot (tau 250ms) va chinh gain mem (tau 100ms)
    // theo mau that, kep gain 2..12 (du cho 1/0,136=7,4 o 96 kHz).
    // Tau du dai de khong dieu bien bien do theo dao dong tan so thap.
    double pinkMsEst=0.19*0.19, pinkAgcGain=1.0/0.19, pinkAgcSr=0; bool prevWantOn=false;
    double normalizedPink(double sr){
        // Doi sr thiet bi (48k->96k): RMS tho doi 0,182->0,136, AGC
        // cu lam muc tut ~2,5dB trong tau 100ms. Khoi tao lai uoc
        // luong theo approxRawRms(sr) ngay mau dau o sr moi.
        if(pinkAgcSr!=sr){ pinkAgcSr=sr;
            double r=PinkNoise::approxRawRms(sr);
            pinkMsEst=r*r; pinkAgcGain=1.0/r; }
        double raw=pink.next(sr); // sr that -> he so Kellet theo sr
        if(!std::isfinite(raw)) raw=0;
        if(!std::isfinite(pinkMsEst)||pinkMsEst<=0) pinkMsEst=0.19*0.19;
        if(!std::isfinite(pinkAgcGain)) pinkAgcGain=1.0/0.19;
        double aMs=1.0-std::exp(-1.0/(sr*0.250));
        pinkMsEst+=aMs*(raw*raw-pinkMsEst);
        double target=juce::jlimit(2.0,12.0,
            1.0/std::sqrt(juce::jmax(1e-12,pinkMsEst)));
        double aGain=1.0-std::exp(-1.0/(sr*0.100));
        pinkAgcGain+=aGain*(target-pinkAgcGain);
        double out=raw*pinkAgcGain; // RMS ~1.0
        return std::isfinite(out)?out:0.0;
    }
    uint32_t rng=22222;
    // WAV snapshot bat bien, cong bo nguyen tu hai o (double-buffer):
    // thread dieu khien ghi o khong active roi store wavActive
    // (release); callback load wavActive (acquire), tang wavInUse[o],
    // kiem tra lai wavActive van la o do roi moi copy shared_ptr.
    // Thread dieu khien chi ghi de mot o khi wavInUse[o]==0 (cho bang
    // yield tren thread UI, khong bao gio cho trong callback), nen
    // shared_ptr trong o khong bi ghi de trong luc callback copy, va
    // ban copy local giu du lieu song suot mau dang phat ke ca khi
    // WAV moi duoc nap giua chung. Khong khoa trong callback, khong
    // cap phat trong callback (copy shared_ptr chi tang refcount).
    struct WavData{std::vector<float> samples;double rate=48000;
                   double crestDb=kPinkCrestDb;double norm=1;uint64_t gen=0;};
    std::shared_ptr<const WavData> wavSlots[2];
    std::atomic<int> wavActive{-1};
    mutable std::atomic<int> wavInUse[2]{{0},{0}};
    std::atomic<size_t> wavPos{0};
    std::atomic<uint64_t> wavGen{0},epoch{0},sweepDoneEpoch{0};
    std::atomic<bool> audibleAtomic{false}; std::atomic<double> cachedCrest{kPinkCrestDb};
    std::atomic<uint64_t> clippedSamples{0};
    std::atomic<bool> crestCappedAtomic{false};
    double wavPosLocal=0; uint64_t wavSeenGen=0; // chi thread phat
    // Fade bat/tat/doi loai/doi muc (vong E): truoc chi Sweep/PinkSweep
    // co fade 0,1s, cac loai con lai bat/tat/doi loai click cung.
    // fadeGain ramp tuyen tinh 10 ms; doi loai khi dang nghe thi fade
    // xuong bang loai cu roi moi chuyen loai moi va fade len.
    // smoothLevelDb lam mem doi muc (tau 10 ms) tranh nhay bien do.
    double fadeGain=0, smoothLevelDb=-48; int activeType=-1;
    bool audible() const {return audibleAtomic.load();}
    double activeCachedCrestDb() const {return cachedCrest.load();}
    bool levelCappedByCrest() const {return crestCappedAtomic.load();}
    std::shared_ptr<const WavData> acquireWav() const {
        for(;;){
            int idx=wavActive.load(std::memory_order_acquire);
            if(idx<0) return nullptr;
            wavInUse[idx].fetch_add(1,std::memory_order_acq_rel);
            if(wavActive.load(std::memory_order_acquire)==idx){
                auto snap=wavSlots[idx];
                wavInUse[idx].fetch_sub(1,std::memory_order_acq_rel);
                return snap;
            }
            wavInUse[idx].fetch_sub(1,std::memory_order_acq_rel);
        }
    }
    void publishWav(std::shared_ptr<const WavData> w){
        int cur=wavActive.load(std::memory_order_acquire);
        int target=(cur==0)?1:0;
        while(wavInUse[target].load(std::memory_order_acquire)>0)
            std::this_thread::yield(); // chi thread dieu khien cho
        wavSlots[target]=std::move(w);
        wavActive.store(target,std::memory_order_release);
        wavGen.fetch_add(1,std::memory_order_acq_rel);
    }
    std::shared_ptr<const WavData> wavSnapshot() const {return acquireWav();}
    // Khong ghi de cachedCrest dang phat/fade, callback next cap nhat.
    void restoreWavSnapshot(std::shared_ptr<const WavData> w){publishWav(std::move(w));}
    void setWavData(std::vector<float> s,double rate){
        auto w=std::make_shared<WavData>();
        for(auto& v:s) // mau NaN/inf -> 0, kep cuc tri tranh tran ms
            v=std::isfinite(v)?juce::jlimit(-4.0f,4.0f,v):0.0f;
        w->samples=std::move(s);
        w->rate=PinkNoise::sanitizeSampleRate(rate,48000.0);
        double peak=0,ms=0;
        for(float v:w->samples){peak=std::max(peak,(double)std::abs(v));ms+=(double)v*v;}
        double rms=w->samples.empty()?0:std::sqrt(ms/(double)w->samples.size());
        // Crest that cua file (peak/RMS), khong gia dinh 12 dB.
        w->crestDb=(peak>0&&rms>0)?juce::jlimit(0.0,60.0,20*std::log10(peak/rms))
                                  :kPinkCrestDb;
        w->norm=rms>0?juce::jlimit(0.0,1e6,1.0/rms):1.0; // file cuc nho khong norm inf
        w->gen=wavGen.load(std::memory_order_acquire)+1;
        publishWav(w);
    }
    void reset(){phase=0;phase7k=0;sweepT=0;bpLow=bpBand=lpPink=0;pink.reset(42);
        pinkMsEst=0.19*0.19;pinkAgcGain=1.0/0.19;
        rng=22222;wavPos=0;wavPosLocal=0;wavSeenGen=0;sweepDone=false;
        fadeGain=0;smoothLevelDb=-48;activeType=-1;pinkAgcSr=0;prevWantOn=false;
        clippedSamples=0;crestCappedAtomic=false;}
    static double crestDb(int t){ // peak-RMS, gia dinh headroom (xem kPinkCrestDb)
        switch(clampGenType(t)){
            case 1:return 4.77;              // white bi chan sqrt(3): chinh xac
            case 2:return 3.01;case 3:return 0.0;case 4:return 3.01;
            case 7:return 4.69;              // SMPTE 4:1: 5/sqrt(8,5)
            default:return kPinkCrestDb;} }  // Pink/PinkSweep/WAV-chua-nap
    double crestForType(int t) const {
        int ct=clampGenType(t);
        if(ct==5){ auto w=acquireWav();
                   return w?sanitizeCrestDb(w->crestDb):kPinkCrestDb; }
        return crestDb(ct);
    }
    float next(double sr){
        bool wantOn=on.load();
        // Bat lai Sweep/PinkSweep sau khi het luot (sweepT>=10) ma
        // khong doi loai: truoc day next() bao done ngay, khong quet
        // lai duoc neu caller chi bat on. Canh len on -> quet moi.
        if(wantOn&&!prevWantOn&&(clampGenType(type.load())==4
           ||clampGenType(type.load())==6)&&sweepT>=10.0){
            sweepT=0;sweepDone=false;activeType=clampGenType(type.load()); }
        prevWantOn=wantOn;
        if(!wantOn&&fadeGain<=0.0){audibleAtomic=false;crestCappedAtomic=false;return 0.0f;}
        // Bien callback tu sanitize: sr/level/freq/type ghi tu ngoai
        // (settings hong, snapshot cu) khong duoc lam mau NaN/inf lot
        // ra DAC/meter/FFT, va sr sai khong duoc dau doc pha/AGC.
        if(!std::isfinite(sr)||sr<8000.0||sr>384000.0){
            audibleAtomic=false;return 0.0f; } // khong tien trang thai
        int wantType=clampGenType(type.load());
        if(activeType<0) activeType=wantType;
        // Doi loai khi dang nghe: giu loai cu fade xuong het moi chuyen
        bool switching=wantOn&&wantType!=activeType&&fadeGain>0.001;
        if(wantOn&&wantType!=activeType&&!switching){
            activeType=wantType;
            if(activeType==4||activeType==6) sweepT=0; }
        int t=activeType;
        double level=clampGenLevelDb(levelDb.load()); // non-finite -> -48
        double f=juce::jmin(clampGenFreqHz(freq.load()),0.45*sr);
        if(!std::isfinite(phase)) phase=0;
        if(!std::isfinite(phase7k)) phase7k=0;
        if(!std::isfinite(sweepT)) sweepT=(t==4||t==6)?10.0:0.0;
        if(!std::isfinite(lpPink)) lpPink=0;
        if(!std::isfinite(bpLow)) bpLow=0;
        if(!std::isfinite(bpBand)) bpBand=0;
        std::shared_ptr<const WavData> wav;
        double crest=crestDb(t);
        if(t==5){ wav=acquireWav();
                  if(wav) crest=sanitizeCrestDb(wav->crestDb); }
        cachedCrest=crest;
        // Tran headroom trung thuc: RMS hieu dung khong vuot
        // -0,1-crest dBFS ke ca khi caller ghi thang levelDb cao
        // (AudioEngine da kep cung cong thuc nay, kep lai la idempotent).
        double capDb=-0.1-crest;
        crestCappedAtomic=wantOn&&level>capDb+0.01;
        double targetDb=juce::jmin(level,capDb);
        if(!std::isfinite(smoothLevelDb)) smoothLevelDb=-48;
        if(!std::isfinite(fadeGain)) fadeGain=0;
        double aLv=1.0-std::exp(-1.0/(sr*0.010));
        smoothLevelDb+=(targetDb-smoothLevelDb)*aLv;
        // Doi sang loai crest cao hon: muc mem cu co the vuot tran
        // peak vai ms. Kep ngay xuong capDb (chi keo xuong, khong
        // keo len) de peak ky vong khong vuot -0,1 dBFS.
        if(smoothLevelDb>capDb) smoothLevelDb=capDb;
        double rms=std::pow(10.0,smoothLevelDb/20.0);
        double fadeTarget=(wantOn&&!switching)?1.0:0.0;
        double step=1.0/(0.010*sr); // fade 10 ms
        fadeGain=juce::jlimit(0.0,1.0,
            fadeGain+juce::jlimit(-step,step,fadeTarget-fadeGain));
        audibleAtomic=fadeGain>0.0||wantOn;
        double s=0;
        const double twoPi=6.283185307179586;
        switch(t){
        case 0: s=normalizedPink(sr); break;               // AGC RMS=1
        case 1: rng=rng*1664525u+1013904223u;
                s=((rng>>8)/16777216.0*2.0-1.0)*1.7320508; break; // white RMS=1
        case 2: s=std::sin(phase)*1.41421356; phase+=twoPi*f/sr; break;
        case 3: { // Square PolyBLEP: song vuong cung alias manh o f cao,
                  // BLEP lam mem canh 1 mau, RMS/peak van ~1
                  double ph=std::fmod(phase,twoPi)/twoPi; if(ph<0)ph+=1.0;
                  double dt=f/sr; s=ph<0.5?1.0:-1.0;
                  auto blep=[dt](double t){ if(t<dt){t/=dt;return t+t-t*t-1.0;}
                      if(t>1.0-dt){t=(t-1.0)/dt;return t*t+t+t+1.0;} return 0.0; };
                  s+=blep(ph)-blep(std::fmod(ph+0.5,1.0));
                  phase+=twoPi*f/sr; break; }
        case 4: { // log sweep 20->20k, 10s, pha tich phan dung
                  if(sweepT>=10.0){on=false;prevWantOn=false;sweepDone=true;sweepDoneEpoch=epoch.load();fadeGain=0;audibleAtomic=false;return 0.0f;}
                  double ft=juce::jmin(20.0*std::pow(1000.0,sweepT/10.0),0.45*sr);
                  s=std::sin(phase)*1.41421356*juce::jmin(1.0,juce::jmin(sweepT/0.1,(10.0-sweepT)/0.1)); phase+=twoPi*ft/sr; sweepT+=1.0/sr; break; }
        case 5: { if(!wav||wav->samples.empty()){fadeGain=juce::jmax(0.0,fadeGain-1.0/(0.010*sr));audibleAtomic=fadeGain>0;return 0.0f;}
                  if(wav->gen!=wavSeenGen){wavSeenGen=wav->gen;wavPosLocal=0;}
                  // Resample tuyen tinh theo rate file -> sr phat
                  // (ban cu bo qua wavRate, file 44,1k phat o 48k sai
                  // cao do/toc do). Noi suy tuyen tinh: ha mau co the
                  // alias, ghi ro o NOTES, khong phai resampler chuan.
                  double rate=PinkNoise::sanitizeSampleRate(wav->rate,sr);
                  double norm=std::isfinite(wav->norm)
                      ?juce::jlimit(0.0,1e6,wav->norm):1.0;
                  const size_t n=wav->samples.size();
                  if(!std::isfinite(wavPosLocal)||wavPosLocal<0) wavPosLocal=0;
                  double pos=std::fmod(wavPosLocal,(double)n);
                  size_t i0=(size_t)pos; double frac=pos-(double)i0;
                  double s0=wav->samples[i0];
                  double s1=wav->samples[(i0+1)%n];
                  if(!std::isfinite(s0)) s0=0;
                  if(!std::isfinite(s1)) s1=0;
                  s=(s0+(s1-s0)*frac)*norm; // chuan hoa RMS file ve muc UI
                  wavPosLocal=pos+rate/sr;
                  wavPos.store((size_t)wavPosLocal,std::memory_order_relaxed);
                  break; }
        case 6: { // quet nhieu hong: pink qua lowpass 1 cuc bam fr, fade 0.1s
                  if(sweepT>=10.0){on=false;prevWantOn=false;sweepDone=true;sweepDoneEpoch=epoch.load();fadeGain=0;audibleAtomic=false;return 0.0f;}
                  double ft=juce::jmin(20.0*std::pow(1000.0,sweepT/10.0),0.45*sr);
                  double a=1.0-std::exp(-twoPi*ft/sr);
                  lpPink+=a*(normalizedPink(sr)-lpPink);
                  s=lpPink*pinkSweepGain(ft)*juce::jmin(1.0,juce::jmin(sweepT/0.1,(10.0-sweepT)/0.1)); sweepT+=1.0/sr; break; }
        case 7: { // SMPTE 60Hz:7kHz 4:1, RMS=1; pha 7k rieng de viec
                  // wrap pha 60Hz khong lam nhay pha 7k (ti so khong nguyen)
                  double a=std::sin(phase);
                  // sr thap (<~15,6k): 7kHz vuot 0,45*sr, phat thang
                  // se alias thanh tan so gia. Bo thanh 7k, chuan hoa
                  // lai RMS=1 bang 60Hz don (crest 3,01 thay 4,69,
                  // tran cap dung crest 4,69 van an toan hon).
                  if(7000.0<=0.45*sr){ double b=std::sin(phase7k);
                      s=(4.0*a+b)/std::sqrt((16.0+1.0)/2.0); }
                  else s=a*1.41421356;
                  phase+=twoPi*60.0/sr; phase7k+=twoPi*7000.0/sr; break; }
        default: s=0;
        }
        if(phase>twoPi*1000) phase=std::fmod(phase,twoPi);
        if(phase7k>twoPi*1000) phase7k=std::fmod(phase7k,twoPi);
        double out=s*rms*fadeGain;
        if(!std::isfinite(out)) return 0.0f;
        if(out>0.99){clippedSamples.fetch_add(1,std::memory_order_relaxed);out=0.99;}
        else if(out<-0.99){clippedSamples.fetch_add(1,std::memory_order_relaxed);out=-0.99;}
        return (float)out;
    }
};
struct SplMeter {
    int weight=1;          // 0 Z,1 A,2 C
    bool fast=true;        // Fast 125ms, Slow 1s
    double calOffset=0;    // cong that vao moi so doc
    double current=-120, leqEnergy=0; long leqCount=0;
    // Leq/histogram trong so theo dt that (giay), khong dem so lan
    // update: leqEnergy = sum(10^(inst/10) * dt), leqTimeSec = sum(dt)
    // cua cac frame hop le, khong clip, khong gap. Frame NaN/dt sai/
    // clip/gap khong cong gia vao Leq/L10/L50/L90 (dem rieng ben duoi).
    double leqTimeSec=0;
    double lmax=-120, lmin=999;
    std::array<long,241> hist{};    // dem update, -120..120 dB buoc 1dB
    std::array<double,241> histSec{}; // thoi gian (giay) moi bin
    long rejectedUpdates=0, gapUpdates=0, clippedUpdates=0, skippedBands=0;
    std::vector<juce::String> log;
    void reset(){current=-120;leqEnergy=0;leqCount=0;leqTimeSec=0;
        lmax=-120;lmin=999;hist.fill(0);histSec.fill(0);log.clear();
        rejectedUpdates=gapUpdates=clippedUpdates=skippedBands=0;}
    // bandDb/centerHz tu SpectrumFrame; weightDb(hz) do noi goi cap.
    // dtSec la thoi luong that frame nay dai dien. dtSec>2s coi la
    // gap (mat frame/nghi): chi bat lai current, khong cong ca khoang
    // gap vao Leq/histogram o muc inst. clipped=true (dau vao clip,
    // muc doc thap hon that): khong cap nhat current/Lmax/Lmin/
    // Leq/histogram. valid=false/dt=0: giu nguyen moi so.
    // Noi goi (Main/AudioEngine) phai truyen dt that va co clip that;
    // truyen dt co dinh 0,05 khi frame thua/day hon la cong gia.
    template<typename W>
    void update(const std::vector<double>& bandDb,const std::vector<double>& hz,
                double dtSec,W weightDb,bool clipped=false,bool valid=true){
        // dt=0 (pause/demo/tick trung): giu nguyen moi so, khong
        // tinh rejected, khong cong Leq/histogram.
        if(dtSec==0.0) return;
        if(!valid||bandDb.empty()||hz.empty()
           ||!std::isfinite(dtSec)||dtSec<0.0
           ||!std::isfinite(calOffset)||std::abs(calOffset)>200.0){
            ++rejectedUpdates; return; }
        // Frame clip: muc doc thap hon that, KHONG cap nhat
        // current/Lmax/Lmin/Leq/histogram; chi dem clippedUpdates.
        if(clipped){ ++clippedUpdates; return; }
        double e=0; long used=0;
        size_t n=juce::jmin(bandDb.size(),hz.size());
        skippedBands+=(long)(juce::jmax(bandDb.size(),hz.size())-n);
        for(size_t i=0;i<n;++i){
            double b=bandDb[i], f=hz[i];
            if(!std::isfinite(b)||!std::isfinite(f)||f<=0.0
               ||b<-300.0||b>200.0){ ++skippedBands; continue; }
            double w=weightDb(f);
            if(!std::isfinite(w)){ ++skippedBands; continue; }
            double term=b+w;
            if(term<-300.0||term>220.0){ ++skippedBands; continue; }
            e+=std::pow(10.0,term/10.0); ++used;
        }
        if(!used||!std::isfinite(e)||e<=0.0){ ++rejectedUpdates; return; }
        double inst=10.0*std::log10(e)+calOffset;
        if(!std::isfinite(inst)){ ++rejectedUpdates; return; }
        inst=juce::jlimit(-200.0,200.0,inst);
        bool gap=dtSec>2.0;
        if(gap||current<=-119||!std::isfinite(current)) current=inst;
        else { double tau=fast?0.125:1.0;
               double a=1.0-std::exp(-dtSec/tau);
               double ec=std::pow(10.0,current/10.0);
               ec+=(std::pow(10.0,inst/10.0)-ec)*a;
               current=10.0*std::log10(juce::jmax(1e-12,ec)); }
        if(!std::isfinite(current)) current=inst;
        lmax=juce::jmax(lmax,current); lmin=juce::jmin(lmin,current);
        if(gap){ ++gapUpdates; return; }        // khong cong gap
        leqEnergy+=std::pow(10.0,inst/10.0)*dtSec;
        leqTimeSec+=dtSec; ++leqCount;
        // Do dai han muc cao: leqEnergy tran double sau nhieu ngay.
        // Chia ca tu/mau 1e100 giu nguyen Leq, histSec khong doi.
        if(leqEnergy>1e250){leqEnergy*=1e-100;leqTimeSec*=1e-100;}
        int bin=juce::jlimit(0,240,(int)std::lround(
            juce::jlimit(-120.0,120.0,current))+120);
        hist[(size_t)bin]++; histSec[(size_t)bin]+=dtSec;
    }
    double leq() const {
        return (leqTimeSec>0&&std::isfinite(leqEnergy)&&leqEnergy>0)
            ?10.0*std::log10(leqEnergy/leqTimeSec):-120; }
    double percentile(double p) const { // L10 = muc vuot 10% thoi gian
        if(!std::isfinite(p)) return -120;
        p=juce::jlimit(0.0,100.0,p);
        // L0 = bin cao nhat co thoi gian, L100 = bin thap nhat:
        // vong lap need=0 truoc day tra bin cao nhat dung L0 nhung
        // need=total co the dung som o bin giua do cong don float.
        { double tot=0; for(auto c:histSec)tot+=c;
          if(!(tot>0))return -120;
          if(p<=0){for(int i=240;i>=0;--i)if(histSec[(size_t)i]>0)return i-120;}
          if(p>=100){for(int i=0;i<=240;++i)if(histSec[(size_t)i]>0)return i-120;} }
        double total=0; for(auto c:histSec)total+=c;
        if(!(total>0))return -120;
        double need=total*p/100.0, acc=0;
        for(int i=240;i>=0;--i){acc+=histSec[(size_t)i];
            if(acc>0&&acc>=need)return i-120;}
        return -120;
    }
    juce::String summary() const {
        auto W=weight==1?"A":(weight==2?"C":"Z");
        double cur=std::isfinite(current)?current:-120;
        double cal=std::isfinite(calOffset)?calOffset:0;
        return juce::String("SPL ")+W+(fast?" Fast":" Slow")+" "
            +juce::String(cur,1)+" dB Leq "+juce::String(leq(),1)
            +" Lmax "+juce::String(std::isfinite(lmax)?lmax:-120,1)
            +" Lmin "+juce::String(lmin>900?-120:lmin,1)
            +" L10 "+juce::String(percentile(10),0)
            +" L50 "+juce::String(percentile(50),0)
            +" L90 "+juce::String(percentile(90),0)
            +" CalOffset "+juce::String(cal,1);
    }
};
// Scope ring co dinh 16384 mau/kenh, audio callback chi ghi, khong cap phat.
struct ScopeRing {
    static constexpr int N=16384;
    std::array<float,N> L{},R{};
    std::atomic<uint64_t> writePos{0};
    void push(const float* l,const float* r,int n){
        if(!l||!r||n<=0) return;
        uint64_t w=writePos.load(std::memory_order_relaxed);
        for(int i=0;i<n;++i){ float a=l[i],b=r[i]; L[(w+i)&(N-1)]=std::isfinite(a)?juce::jlimit(-4.0f,4.0f,a):0.0f; R[(w+i)&(N-1)]=std::isfinite(b)?juce::jlimit(-4.0f,4.0f,b):0.0f; }
        writePos.store(w+(uint64_t)n,std::memory_order_release);
    }
    void pushMono(const float* l,int n){
        if(!l||n<=0) return;
        uint64_t w=writePos.load(std::memory_order_relaxed);
        for(int i=0;i<n;++i){ float a=l[i]; L[(w+i)&(N-1)]=std::isfinite(a)?juce::jlimit(-4.0f,4.0f,a):0.0f; R[(w+i)&(N-1)]=0.0f; }
        writePos.store(w+(uint64_t)n,std::memory_order_release);
    }
    // Lay cua so n mau ket thuc tai writePos, co trigger canh len muc trig
    // tren kenh L (tim nguoc tu cuoi). Tra ve chi so bat dau tuong doi.
    std::pair<std::vector<float>,std::vector<float>>
    window(int n,double trigLevel,bool useTrig) const {
        if(n<=0) return {{},{}};
        n=juce::jmin(n,N/2);
        double trig=std::isfinite(trigLevel)?trigLevel:0.0;
        uint64_t w=writePos.load(std::memory_order_acquire);
        int start=(int)((w-(uint64_t)n)&(N-1));
        if(useTrig){
            for(int k=n/2;k<n-1;++k){
                float a=L[(start+k)&(N-1)], b=L[(start+k+1)&(N-1)];
                if(a<trig&&b>=trig){ start=(start+k-n/4)&(N-1); break; }
            }
        }
        std::vector<float> oL((size_t)n),oR((size_t)n);
        for(int i=0;i<n;++i){oL[(size_t)i]=L[(start+i)&(N-1)];oR[(size_t)i]=R[(start+i)&(N-1)];}
        return {oL,oR};
    }
};
struct PolarityResult{double corr=0,quality=0; int verdict=0;}; // 1 cung, -1 nguoc, 0 chua ro
// Tuong quan Mea/Ref bu delayMs (Mea tre hon Ref), cong chat luong:
// RMS du lon va |corr|>=0.5 moi ket luan.
inline PolarityResult polarityCheck(const std::vector<float>& mea,
        const std::vector<float>& ref,double delayMs,double sr){
    PolarityResult r;
    if(!std::isfinite(delayMs)||!std::isfinite(sr)
       ||sr<8000.0||sr>384000.0) return r;
    double dms=juce::jlimit(-1000.0,1000.0,delayMs);
    int d=(int)std::lround(dms*sr/1000.0);
    double xy=0,xx=0,yy=0; int n=0;
    for(size_t i=0;i<ref.size();++i){
        long j=(long)i+d; if(j<0||j>=(long)mea.size()) continue;
        double m=mea[(size_t)j], f=ref[i];
        if(!std::isfinite(m)||!std::isfinite(f)) continue;
        xy+=m*f; xx+=m*m; yy+=f*f; ++n;
    }
    if(n<256||xx<1e-9||yy<1e-9) return r;
    r.corr=juce::jlimit(-1.0,1.0,xy/std::sqrt(xx*yy));
    if(!std::isfinite(r.corr)) return PolarityResult{};
    // Chat luong theo RMS nho hon cua Mea/Ref: Ref to ma Mea gan
    // im (mic hong) truoc day van quality cao/verdict theo nhieu.
    double rms=juce::jmin(std::sqrt(yy/n),std::sqrt(xx/n));
    r.quality=juce::jlimit(0.0,1.0,std::abs(r.corr))*(rms>0.001?1.0:rms/0.001);
    if(std::abs(r.corr)>=0.5&&rms>0.001) r.verdict=r.corr>0?1:-1;
    return r;
}
bool stage5SelfTest(juce::String& log);
} // namespace mn
