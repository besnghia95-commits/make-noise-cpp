#pragma once
#include <JuceHeader.h>
#include "PinkNoise.h"
#include <array>
#include <atomic>
#include <cmath>
#include <vector>
#include <memory>
#include <cstdint>
// Giai doan 5: SPL / Generator / Oscilloscope / Polarity.
// Moi muc phat ghi theo RMS dBFS; peak suy tu crest factor tung dang song,
// khong nhan he so khong giai thich nhu ban cu.
namespace mn {
// 0 Pink,1 White,2 Sine,3 Square,4 Sweep log one-shot,5 WAV,
// 6 Quet nhieu hong 1 luot 10s (pink qua lowpass 1 cuc bam fr),7 SMPTE (60Hz+7kHz 4:1)

inline double clampTrimDb(double v){return std::isnan(v)?0.0:juce::jlimit(-60.0,24.0,v);} // NaN->0, +inf->24, -inf->-60; UI/Config van -60..12
inline double clampGenLevelDb(double v){return std::isfinite(v)?juce::jlimit(-60.0,0.0,v):-48.0;}
inline int clampGenType(int t){return juce::jlimit(0,7,t);}
inline double clampGenFreqHz(double f){return std::isfinite(f)?juce::jlimit(10.0,20000.0,f):1000.0;}
inline double clampGenLevelDbForCrest(double req,double crest){return juce::jmin(clampGenLevelDb(req),-0.1-std::max(0.0,crest));}
inline double effectiveTrimDbForCrest(double rms,double crest,double trim){return juce::jmin(trim,-0.1-rms-crest);}
inline double genTrimOutputDb(double rms,double crest,double trim){return rms+effectiveTrimDbForCrest(rms,crest,trim);} // RMS dau ra sau Trim hieu dung
inline double genTrimOutputDbCapped(double rms,double crest,double trim,double cap){return juce::jmin(genTrimOutputDb(rms,crest,trim),cap);}
inline double effectiveTrimDbForActualRmsCapped(double rms,double crest,double trim,double cap){return juce::jmin(effectiveTrimDbForCrest(rms,crest,trim),cap-rms);}
inline double genTrimCrestDbForState(double cached,double target,bool audible){return audible?juce::jmax(cached,target):target;}
inline bool genNeedsWarningCrest(double req,int,double crest,double trim){return req+crest+trim>-12.1;}
inline bool genConfirmedAllows(double req,int,double crest,double trim,double confirmed,double){return req+crest+trim<=confirmed+0.01;}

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
 if(!std::isfinite(v))return false; out=clampGenLevelDb(v); return true;}
inline double genWarningCrestDb(double crest){return std::isfinite(crest)?std::max(0.0,crest):12.0;}
struct Generator {
    std::atomic<int> type{0};
    std::atomic<double> freq{1000}, levelDb{-48};
    std::atomic<bool> on{false}, sweepDone{false};
    double phase=0, sweepT=0, bpLow=0, bpBand=0, lpPink=0;
    PinkNoise pink{42};
    // AGC chuan hoa RMS Pink ve 1.0 truoc khi nhan muc RMS dBFS o UI.
    // PinkNoise tho do duoc RMS ~0.19 (khong phai 0.33 nhu hang so cu,
    // gay golden -24.87 thay vi -20 dBFS o CI run112). Khoi tao uoc
    // luong/gain theo 0.19 de dung ngay tu mau dau, sau do do RMS truot
    // (tau 250ms) va chinh gain mem (tau 100ms) theo mau that, kep gain
    // 2..12 tranh vo khi khoi dong. Tau du dai de khong dieu bien bien do
    // theo tung dao dong tan so thap cua pink.
    double pinkMsEst=0.19*0.19, pinkAgcGain=1.0/0.19;
    double normalizedPink(double sr){
        double raw=pink.next();
        double aMs=1.0-std::exp(-1.0/(sr*0.250));
        pinkMsEst+=aMs*(raw*raw-pinkMsEst);
        double target=juce::jlimit(2.0,12.0,
            1.0/std::sqrt(juce::jmax(1e-12,pinkMsEst)));
        double aGain=1.0-std::exp(-1.0/(sr*0.100));
        pinkAgcGain+=aGain*(target-pinkAgcGain);
        return raw*pinkAgcGain; // RMS ~1.0
    }
    uint32_t rng=22222;
    std::vector<float> wav; std::atomic<size_t> wavPos{0};
    double wavRate=48000;
    void reset(){phase=0;sweepT=0;bpLow=bpBand=lpPink=0;pink.reset(42);
        pinkMsEst=0.19*0.19;pinkAgcGain=1.0/0.19;
        rng=22222;wavPos=0;sweepDone=false;}
    static double crestDb(int t){ // peak-RMS
        switch(t){case 2:return 3.01;case 3:return 0.0;case 4:return 3.01;
                  case 7:return 4.69;default:return 12.0;} }
    float next(double sr){
        if(!on.load()){audibleAtomic=false;return 0.0f;} audibleAtomic=true;cachedCrest=crestForType(type.load());
        int t=type.load(); double rms=std::pow(10.0,levelDb.load()/20.0);
        double f=juce::jlimit(10.0,20000.0,freq.load()); double s=0;
        const double twoPi=6.283185307179586;
        switch(t){
        case 0: s=normalizedPink(sr); break;               // AGC RMS=1
        case 1: rng=rng*1664525u+1013904223u;
                s=((rng>>8)/16777216.0*2.0-1.0)*1.7320508; break; // white RMS=1
        case 2: s=std::sin(phase)*1.41421356; phase+=twoPi*f/sr; break;
        case 3: s=(std::sin(phase)>=0?1.0:-1.0); phase+=twoPi*f/sr; break; // RMS=peak=1
        case 4: { // log sweep 20->20k, 10s, pha tich phan dung:
                  // f(t)=20*1000^(t/10); phase += 2pi*f(t)/sr moi mau
                  if(sweepT>=10.0){on=false;sweepDone=true;sweepDoneEpoch=epoch.load();audibleAtomic=false;return 0.0f;}
                  double ft=20.0*std::pow(1000.0,sweepT/10.0);
                  s=std::sin(phase)*1.41421356*juce::jmin(1.0,juce::jmin(sweepT/0.1,(10.0-sweepT)/0.1)); phase+=twoPi*ft/sr; sweepT+=1.0/sr; break; }
        case 5: if(wav.empty()) return 0.0f;
                { size_t p=wavPos.load(); s=wav[p%wav.size()];
                  wavPos.store(p+1);
                  // chuan hoa RMS file ve muc chon o UI (wavRms tinh khi nap)
                  s*=wavNorm; } break;
        case 6: { // quet nhieu hong: pink qua lowpass 1 cuc bam fr, fade 0.1s
                  if(sweepT>=10.0){on=false;sweepDone=true;sweepDoneEpoch=epoch.load();audibleAtomic=false;return 0.0f;}
                  double ft=20.0*std::pow(1000.0,sweepT/10.0);
                  double a=1.0-std::exp(-twoPi*ft/sr);
                  lpPink+=a*(normalizedPink(sr)-lpPink);
                  s=lpPink*1.27*juce::jmin(1.0,juce::jmin(sweepT/0.1,(10.0-sweepT)/0.1)); sweepT+=1.0/sr; break; }
        case 7: { double a=std::sin(phase), b=std::sin(phase*7000.0/60.0);
                  // SMPTE 60Hz:7kHz ti le 4:1, chuan hoa RMS=1
                  s=(4.0*a+b)/std::sqrt((16.0+1.0)/2.0);
                  phase+=twoPi*60.0/sr; break; }
        default: s=0;
        }
        if(phase>twoPi*1000) phase=std::fmod(phase,twoPi);
        return (float)juce::jlimit(-0.99,0.99,s*rms);
    }
    double wavNorm=1.0;
    struct WavData{std::vector<float> samples;double rate=48000;double crestDb=12;double norm=1;};
    std::shared_ptr<const WavData> wavData; std::atomic<uint64_t> wavGen{0},epoch{0},sweepDoneEpoch{0};
    std::atomic<bool> audibleAtomic{false}; std::atomic<double> cachedCrest{12};
    bool audible() const {return audibleAtomic.load();}
    double activeCachedCrestDb() const {return cachedCrest.load();}
    double crestForType(int t) const {return t==5&&wavData?wavData->crestDb:(t==1?4.77:crestDb(t));}
    std::shared_ptr<const WavData> wavSnapshot() const {return wavData;}
    void restoreWavSnapshot(std::shared_ptr<const WavData> w){wavData=w;wav=w?w->samples:std::vector<float>{};wavRate=w?w->rate:48000;wavNorm=w?w->norm:1;wavGen.fetch_add(1);} // khong ghi de cachedCrest dang phat/fade, callback next cap nhat
    void setWavData(std::vector<float> s,double rate){auto w=std::make_shared<WavData>();w->samples=s;w->rate=rate;
        double peak=0,ms=0;for(float v:s){peak=std::max(peak,(double)std::abs(v));ms+=(double)v*v;}
        double rms=s.empty()?0:std::sqrt(ms/s.size());w->crestDb=(peak>0&&rms>0)?20*std::log10(peak/rms):12;w->norm=rms>0?1.0/rms:1;
        restoreWavSnapshot(w);}
};
struct SplMeter {
    int weight=1;          // 0 Z,1 A,2 C
    bool fast=true;        // Fast 125ms, Slow 1s
    double calOffset=0;    // cong that vao moi so doc
    double current=-120, leqEnergy=0; long leqCount=0;
    double lmax=-120, lmin=999;
    std::array<long,241> hist{}; // -120..120 dB, buoc 1dB
    std::vector<juce::String> log;
    void reset(){current=-120;leqEnergy=0;leqCount=0;lmax=-120;lmin=999;hist.fill(0);log.clear();}
    // bandDb/centerHz tu SpectrumFrame; weightDb(hz) do noi goi cap
    template<typename W>
    void update(const std::vector<double>& bandDb,const std::vector<double>& hz,
                double dtSec,W weightDb){
        if(bandDb.empty()) return;
        double e=0; for(size_t i=0;i<bandDb.size()&&i<hz.size();++i)
            e+=std::pow(10.0,(bandDb[i]+weightDb(hz[i]))/10.0);
        double inst=10.0*std::log10(juce::jmax(1e-12,e))+calOffset;
        double tau=fast?0.125:1.0;
        double a=1.0-std::exp(-dtSec/tau);
        if(current<=-119) current=inst;
        else { double ec=std::pow(10.0,current/10.0);
               ec+=(std::pow(10.0,inst/10.0)-ec)*a;
               current=10.0*std::log10(juce::jmax(1e-12,ec)); }
        leqEnergy+=std::pow(10.0,inst/10.0); ++leqCount;
        lmax=juce::jmax(lmax,current); lmin=juce::jmin(lmin,current);
        int bin=juce::jlimit(0,240,(int)std::lround(current)+120); hist[(size_t)bin]++;
    }
    double leq() const { return leqCount?10.0*std::log10(leqEnergy/leqCount):-120; }
    double percentile(double p) const { // L10 = muc vuot 10% thoi gian
        long total=0; for(auto c:hist)total+=c; if(!total)return -120;
        long need=(long)std::ceil(total*p/100.0), acc=0;
        for(int i=240;i>=0;--i){acc+=hist[(size_t)i]; if(acc>=need)return i-120;}
        return -120;
    }
    juce::String summary() const {
        auto W=weight==1?"A":(weight==2?"C":"Z");
        return juce::String("SPL ")+W+(fast?" Fast":" Slow")+" "
            +juce::String(current,1)+" dB Leq "+juce::String(leq(),1)
            +" Lmax "+juce::String(lmax,1)+" Lmin "+juce::String(lmin>900?-120:lmin,1)
            +" L10 "+juce::String(percentile(10),0)
            +" L50 "+juce::String(percentile(50),0)
            +" L90 "+juce::String(percentile(90),0)
            +" CalOffset "+juce::String(calOffset,1);
    }
};
// Scope ring co dinh 16384 mau/kenh, audio callback chi ghi, khong cap phat.
struct ScopeRing {
    static constexpr int N=16384;
    std::array<float,N> L{},R{};
    std::atomic<uint64_t> writePos{0};
    void push(const float* l,const float* r,int n){
        uint64_t w=writePos.load(std::memory_order_relaxed);
        for(int i=0;i<n;++i){ L[(w+i)&(N-1)]=l[i]; R[(w+i)&(N-1)]=r[i]; }
        writePos.store(w+(uint64_t)n,std::memory_order_release);
    }
    void pushMono(const float* l,int n){
        uint64_t w=writePos.load(std::memory_order_relaxed);
        for(int i=0;i<n;++i){ L[(w+i)&(N-1)]=l[i]; R[(w+i)&(N-1)]=0.0f; }
        writePos.store(w+(uint64_t)n,std::memory_order_release);
    }
    // Lay cua so n mau ket thuc tai writePos, co trigger canh len muc trig
    // tren kenh L (tim nguoc tu cuoi). Tra ve chi so bat dau tuong doi.
    std::pair<std::vector<float>,std::vector<float>>
    window(int n,double trigLevel,bool useTrig) const {
        n=juce::jmin(n,N/2);
        uint64_t w=writePos.load(std::memory_order_acquire);
        int start=(int)((w-(uint64_t)n)&(N-1));
        if(useTrig){
            for(int k=n/2;k<n-1;++k){
                float a=L[(start+k)&(N-1)], b=L[(start+k+1)&(N-1)];
                if(a<trigLevel&&b>=trigLevel){ start=(start+k-n/4)&(N-1); break; }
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
    PolarityResult r; int d=(int)std::lround(delayMs*sr/1000.0);
    double xy=0,xx=0,yy=0; int n=0;
    for(size_t i=0;i<ref.size();++i){
        long j=(long)i+d; if(j<0||j>=(long)mea.size()) continue;
        xy+=(double)mea[(size_t)j]*ref[i]; xx+=(double)mea[(size_t)j]*mea[(size_t)j];
        yy+=(double)ref[i]*ref[i]; ++n;
    }
    if(n<256||xx<1e-9||yy<1e-9) return r;
    r.corr=xy/std::sqrt(xx*yy);
    double rms=std::sqrt(yy/n);
    r.quality=juce::jlimit(0.0,1.0,std::abs(r.corr))*(rms>0.001?1.0:rms/0.001);
    if(std::abs(r.corr)>=0.5&&rms>0.001) r.verdict=r.corr>0?1:-1;
    return r;
}
bool stage5SelfTest(juce::String& log);
} // namespace mn
