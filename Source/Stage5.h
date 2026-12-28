#pragma once
#include <JuceHeader.h>
#include "PinkNoise.h"
#include <array>
#include <atomic>
#include <cmath>
#include <vector>
// Giai doan 5: SPL / Generator / Oscilloscope / Polarity.
// Moi muc phat ghi theo RMS dBFS; peak suy tu crest factor tung dang song,
// khong nhan he so khong giai thich nhu ban cu.
namespace mn {
// 0 Pink,1 White,2 Sine,3 Square,4 Sweep log one-shot,5 WAV,
// 6 Pink Sweep (pink qua bandpass quet),7 SMPTE (60Hz+7kHz 4:1)
struct Generator {
    std::atomic<int> type{0};
    std::atomic<double> freq{1000}, levelDb{-48};
    std::atomic<bool> on{false}, sweepDone{false};
    double phase=0, sweepT=0, bpLow=0, bpBand=0;
    PinkNoise pink{42};
    // AGC chuan hoa RMS Pink ve 1.0 truoc khi nhan muc RMS dBFS o UI.
    // PinkNoise tho do duoc RMS ~0.19 (khong phai 0.33 nhu hang so cu,
    // gay golden -24.87 thay vi -20 dBFS o CI run112). Khoi tao uoc
    // luong/gain theo 0.19 de dung ngay tu mau dau, sau do do RMS truot
    // (tau 250ms) va chinh gain mem (tau 100ms) theo mau that, kep gain
    // 2..12 tranh vo khi khoi dong. Tau du dai de khong dieu bien bien do
    // theo tung dao dong tan so thap cua pink.
    double pinkMsEst=0.19*0.19, pinkAgcGain=1.0/0.19;
    // He so tinh MOT lan khi sample rate doi, khong exp()/pow() tung mau
    // trong callback ASIO buffer nho (deadline 128 mau = 2,7ms @48k).
    double coeffSr=0,aMs=0,aGain=0,aFade=0,aFadeFast=0;
    void ensureCoeffs(double sr){
        if(sr==coeffSr&&sr>0) return; coeffSr=sr;
        aMs=1.0-std::exp(-1.0/(sr*0.250));
        aGain=1.0-std::exp(-1.0/(sr*0.100));
        aFade=1.0-std::exp(-1.0/(sr*0.005));     // fade muc/on-off 5ms
        aFadeFast=1.0-std::exp(-1.0/(sr*0.002)); // fade doi loai 2ms
    }
    double normalizedPink(double sr){
        ensureCoeffs(sr);
        double raw=pink.next();
        pinkMsEst+=aMs*(raw*raw-pinkMsEst);
        double target=juce::jlimit(2.0,12.0,
            1.0/std::sqrt(juce::jmax(1e-12,pinkMsEst)));
        pinkAgcGain+=aGain*(target-pinkAgcGain);
        return raw*pinkAgcGain; // RMS ~1.0
    }
    // Gain mem + doi loai khong click/dap: muc/on/off fade 5ms, doi
    // loai khi dang phat fade xuong 2ms roi moi chuyen nguon, fade len.
    double curGain=0,cachedLevelDb=1e9,cachedRms=0;
    int activeType=0,pendingType=-1;
    uint64_t underruns=0; // dem khoang im lang bat thuong khi dang on
    uint32_t rng=22222;
    std::vector<float> wav; std::atomic<size_t> wavPos{0};
    double wavRate=48000;
    void reset(){phase=0;sweepT=0;bpLow=bpBand=0;pink.reset(42);
        pinkMsEst=0.19*0.19;pinkAgcGain=1.0/0.19;
        rng=22222;wavPos=0;sweepDone=false;
        curGain=0;activeType=type.load();pendingType=-1;}
    static double crestDb(int t){ // peak-RMS
        switch(t){case 2:return 3.01;case 3:return 0.0;case 4:return 3.01;
                  case 7:return 4.0;default:return 12.0;} }
    float next(double sr){
        ensureCoeffs(sr);
        bool isOn=on.load();
        if(!isOn&&curGain<1e-6){activeType=type.load();pendingType=-1;return 0.0f;}
        int wantType=type.load();
        if(wantType!=activeType){
            if(!isOn||curGain<1e-4){activeType=wantType;pendingType=-1;}
            else pendingType=wantType;
        }
        double lv=levelDb.load();
        if(lv!=cachedLevelDb){cachedLevelDb=lv;cachedRms=std::pow(10.0,lv/20.0);}
        double rms=cachedRms;
        double target=(isOn&&pendingType<0)?rms:0.0;
        double a=(pendingType>=0)?aFadeFast:aFade;
        curGain+=a*(target-curGain);
        if(pendingType>=0&&curGain<rms*0.05){
            activeType=pendingType;pendingType=-1;
            if(activeType==4||activeType==6)sweepT=0; // sweep moi tu dau
        }
        int t=activeType;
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
                  if(sweepT>=10.0){on=false;sweepDone=true;s=0;break;}
                  double ft=20.0*std::pow(1000.0,sweepT/10.0);
                  s=std::sin(phase)*1.41421356; phase+=twoPi*ft/sr; sweepT+=1.0/sr; break; }
        case 5: if(wav.empty()){s=0;break;}
                { size_t p=wavPos.load(); s=wav[p%wav.size()];
                  wavPos.store(p+1);
                  // chuan hoa RMS file ve muc chon o UI (wavRms tinh khi nap)
                  s*=wavNorm; } break;
        case 6: { // pink sweep: pink qua state-variable bandpass quet log
                  if(sweepT>=10.0){on=false;sweepDone=true;s=0;break;}
                  double ft=20.0*std::pow(1000.0,sweepT/10.0);
                  double F=2.0*std::sin(3.141592653589793*ft/sr);
                  double in=normalizedPink(sr);
                  bpLow+=F*bpBand; double high=in-bpLow-0.7*bpBand;
                  bpBand+=F*high; s=bpBand*2.2; sweepT+=1.0/sr; break; }
        case 7: { double a=std::sin(phase), b=std::sin(phase*7000.0/60.0);
                  // SMPTE 60Hz:7kHz ti le 4:1, chuan hoa RMS=1
                  s=(4.0*a+b)/std::sqrt((16.0+1.0)/2.0);
                  phase+=twoPi*60.0/sr; break; }
        default: s=0;
        }
        if(phase>twoPi*1000) phase=std::fmod(phase,twoPi);
        return (float)juce::jlimit(-0.99,0.99,s*curGain);
    }
    double wavNorm=1.0;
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
