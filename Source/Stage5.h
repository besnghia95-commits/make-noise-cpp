#pragma once
#include <JuceHeader.h>
#include "PinkNoise.h"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <utility>
#include <vector>
// Giai doan 5: SPL / Generator / Oscilloscope / Polarity.
// Moi muc phat ghi theo RMS dBFS; peak suy tu crest factor tung dang song,
// khong nhan he so khong giai thich nhu ban cu.
namespace mn {
// Kep tham so Generator o MOI duong vao (UI, snapshot, goi truc tiep):
// NaN khong duoc lot vao gain/pha (NaN mot lan la im lang/vo han mai),
// Nguyen chot 28/12: mac dinh -48 dB, anh tu tang dan, muc YEU CAU
// toi da 0 dB. RMS that sau tran crest hien rieng o nhan, khong ghi
// de muc yeu cau (Pink yeu cau 0 -> RMS that -12,1, o van hien 0).
inline constexpr double genDefaultLevelDb=-48.0;
inline double clampGenLevelDb(double db){
    if(!std::isfinite(db)) return genDefaultLevelDb;
    return juce::jlimit(-60.0,0.0,db);}
// Parse o muc chat: trong/chu sai/duong -> -48 (khong thanh 0 cao
// nhat); chi "0"/"0 dB" hop le la muc yeu cau 0, am hop le toi -60.
inline bool parseGenLevelDb(const juce::String& text,double& out){
    auto t=text.trim().toLowerCase();
    if(t.endsWith("db"))t=t.dropLastCharacters(2).trim();
    if(t.isEmpty())return false;
    // Khong nhan "+5"/"0x10"/"1 0": strtod doc hex/dau duong thanh
    // muc cao roi kep 0 nguy hiem; o muc chi so thap phan co dau tru.
    if(t.startsWithChar('+')||t.containsChar('x')||t.containsChar(' ')
       ||t.containsChar('\t'))return false;
    auto* begin=t.toRawUTF8(); char* end=nullptr;
    double v=std::strtod(begin,&end);
    if(end==begin||*end!='\0'||!std::isfinite(v))return false;
    // Electro v6: "5"/"5 dB"/"0.5"/"1e2" khong dau cong van la muc
    // duong vuot tran 0; tu choi de noi goi ve -48, khong kep thanh 0.
    if(v>0.0)return false;
    out=clampGenLevelDb(v); return true;}
inline double clampGenFreqHz(double hz){
    if(!std::isfinite(hz)) return 1000.0;
    return juce::jlimit(10.0,20000.0,hz);}
inline int clampGenType(int t){return juce::jlimit(0,7,t);}
inline double clampTrimDb(double db){
    if(std::isnan(db)) return 0.0;
    return juce::jlimit(-24.0,24.0,db);} // +/-inf kep ve bien
// Tran peak that: RMS + crest khong vuot -0.1 dBFS. Pink/White/WAV
// crest ~12 dB nen RMS toi da ~-12.1 dBFS; ghi -3 RMS roi xen peak
// 0.99 nhu cu lam RMS that thap hon so hien va meo tieng.
inline double genCrestDb(int t){
    // White deu [-sqrt3,sqrt3] RMS=1: crest 20log10(sqrt3)=4,77 dB,
    // khong phai 12 nhu Pink (kep 12 lam RMS/nhan White lech that).
    // WAV (5) crest do tu file o Generator::crestForType, 12 chi la
    // du phong khi chua nap file.
    switch(clampGenType(t)){case 1:return 4.77;case 2:return 3.01;
              case 3:return 0.0;case 4:return 3.01;
              case 7:return 4.7; // SMPTE 4:1 peak/RMS toi da ~4,69 dB
              default:return 12.0;} }
inline constexpr double genPeakCeilingDb=-0.1;
inline double clampGenLevelDbForType(double db,int type){
    return juce::jmin(clampGenLevelDb(db),
                       genPeakCeilingDb-genCrestDb(type));}
// Crest that khong kep 24/96: WAV xung rat hep crest co the >96 dB,
// kep bat ky tran nao cung lam RMS/nhan cao hon that va peak xen.
// Chi chan am/NaN; RMS that co the rat thap de peak <=-0,1 dBFS.
inline double sanitizeGenCrestDb(double crestDb){
    return std::isfinite(crestDb)?juce::jmax(0.0,crestDb):12.0;}
inline double clampGenLevelDbForCrest(double db,double crestDb){
    return juce::jmin(clampGenLevelDb(db),
                       genPeakCeilingDb-sanitizeGenCrestDb(crestDb));}
inline double effectiveTrimDb(double levelDb,int type,double trimDb){
    // Trim I-O van luu -24..+24, nhung gain ap len Generator bi tran
    // theo crest: level+crest+trim <= -0.1 dBFS, khong dua vao limiter.
    double room=genPeakCeilingDb-clampGenLevelDbForType(levelDb,type)
                -genCrestDb(type);
    return juce::jlimit(-24.0,juce::jmin(24.0,room),clampTrimDb(trimDb));}
// Canh bao theo RMS that sau crest + Trim ra lon nhat: tang Trim
// khong vong qua canh bao nhu chi xet muc o UI.
inline double effectiveTrimDbForCrest(double levelDb,double crestDb,double trimDb){
    double room=genPeakCeilingDb-clampGenLevelDbForCrest(levelDb,crestDb)
                -sanitizeGenCrestDb(crestDb);
    return juce::jlimit(-24.0,juce::jmin(24.0,room),clampTrimDb(trimDb));}
// Trim HIEU DUNG theo RMS THAT dang phat (da sau crest/hold): room
// = tran peak - (RMS+crest). Xac nhan Trim chi ghi dau ra hieu dung
// nay; ghi RMS+Trim THO (+24) thanh tran +11,9 mo duong doi Sine/
// WAV crest thap muc 0 khong canh bao (Electro v5).
inline double effectiveTrimDbForActualRms(double actualRmsDb,double crestDb,
                                          double trimDb){
    double room=genPeakCeilingDb-actualRmsDb-sanitizeGenCrestDb(crestDb);
    return juce::jlimit(-24.0,juce::jmin(24.0,room),clampTrimDb(trimDb));}
inline double genTrimOutputDb(double actualRmsDb,double crestDb,double trimDb){
    return actualRmsDb+effectiveTrimDbForActualRms(actualRmsDb,crestDb,trimDb);}
// Electro v10: Trim tho +24 ap luc cached crest cao (hieu dung ~0,
// khong canh bao) roi chuyen WAV crest thap: RMS hold giu nguyen
// nhung Trim hieu dung nhay +24, dau ra nhay cao khong canh bao.
// Hold phai khoa DAU RA (RMS+Trim hieu dung), khong chi RMS: Trim
// hieu dung bi kep de dau ra khong vuot tran hold phien cu cho toi
// khi xac nhan/Play moi go hold.
inline double effectiveTrimDbForActualRmsCapped(double actualRmsDb,
        double crestDb,double trimDb,double holdOutputDb){
    double eff=effectiveTrimDbForActualRms(actualRmsDb,crestDb,trimDb);
    if(std::isfinite(holdOutputDb)&&holdOutputDb<1e8)
        eff=juce::jmin(eff,holdOutputDb-actualRmsDb);
    return eff;}
inline double genTrimOutputDbCapped(double actualRmsDb,double crestDb,
        double trimDb,double holdOutputDb){
    return actualRmsDb+effectiveTrimDbForActualRmsCapped(
        actualRmsDb,crestDb,trimDb,holdOutputDb);}
// Canh bao theo RMS that sau crest + Trim ra lon nhat: tang Trim
// khong vong qua canh bao nhu chi xet muc o UI.
inline bool genNeedsWarningCrest(double levelDb,int type,double crestDb,
                                 double trimDb=0.0){
    double out=clampGenLevelDbForCrest(levelDb,crestDb)
               +effectiveTrimDbForCrest(levelDb,crestDb,trimDb);
    return out>-24.0||clampGenType(type)==3;}
inline bool genNeedsWarning(double levelDb,int type,double trimDb=0.0){
    return genNeedsWarningCrest(levelDb,type,genCrestDb(type),trimDb);}
inline bool genCrossesWarningCrest(double oldLevel,int oldType,double oldCrest,
                              double newLevel,int newType,double newCrest,
                              double oldTrimDb=0.0,double newTrimDb=0.0){
    return !genNeedsWarningCrest(oldLevel,oldType,oldCrest,oldTrimDb)
           &&genNeedsWarningCrest(newLevel,newType,newCrest,newTrimDb);}
// Xac nhan chi mo dung tran dau ra da xac nhan (RMS that+Trim) va
// dung dang Vuong neu da xac nhan Vuong: xac nhan Trim khong mo
// muc 0, xac nhan muc khong mo Trim cao hon tran da xac nhan.
// Vuong co tran xac nhan RIENG theo muc (confirmedSquareOutDb):
// Pink da xac nhan -20 doi Vuong cung RMS -20 van phai canh bao
// rieng; Vuong da xac nhan -20 roi Pink xac nhan len -12 thi Vuong
// -12 van phai canh bao lai, khong an theo tran RMS chung.
inline double genOutputDbCrest(double levelDb,double crestDb,double trimDb){
    return clampGenLevelDbForCrest(levelDb,crestDb)
           +effectiveTrimDbForCrest(levelDb,crestDb,trimDb);}
inline bool genSquareUnconfirmed(double levelDb,double crestDb,
                                 double trimDb,double confirmedSquareOutDb){
    return genOutputDbCrest(levelDb,crestDb,trimDb)
           >confirmedSquareOutDb+0.01;}
// Tang Trim khi dang Vuong day dau ra vuot tran Vuong da xac nhan
// (du van duoi tran RMS chung cua Pink) cung phai canh bao rieng.
inline bool genSquareTrimUnconfirmed(int type,double actualRmsDb,
        double oldTrimDb,double newTrimDb,double confirmedSquareOutDb){
    return clampGenType(type)==3&&newTrimDb>oldTrimDb+0.01
        &&actualRmsDb+newTrimDb>confirmedSquareOutDb+0.01;}
inline bool genConfirmedAllows(double levelDb,int type,double crestDb,
                               double trimDb,double confirmedOutDb,
                               double confirmedSquareOutDb){
    return genOutputDbCrest(levelDb,crestDb,trimDb)<=confirmedOutDb+0.01
        &&(clampGenType(type)!=3
           ||!genSquareUnconfirmed(levelDb,crestDb,trimDb,
                                   confirmedSquareOutDb));}
// Tran Trim theo crest LON HON giua WAV dang phat that (cached o
// callback) va loai sap chuyen: nap WAV crest thap moi khong duoc
// thay crest cached crest cao dang phat lam Trim day peak xen.
inline double genTrimCrestDb(double activeCachedCrestDb,double wantCrestDb){
    return juce::jmax(sanitizeGenCrestDb(activeCachedCrestDb),
                      sanitizeGenCrestDb(wantCrestDb));}
// Electro v8: khi da TAT/im lang, crest cached cua WAV cu khong con
// la tieng dang phat; lay max cached cao lam Play yeu cau 0 voi WAV
// crest thap moi tinh dau ra -12,1 (an theo tran da xac nhan cu) va
// bo canh bao, trong khi RMS that -0,1. Chi khi dang phat/con fade
// moi lay max cached+dich; tat han thi dung dung crest dich.
inline double genTrimCrestDbForState(double activeCachedCrestDb,
        double wantCrestDb,bool playingOrFading){
    return playingOrFading
        ?genTrimCrestDb(activeCachedCrestDb,wantCrestDb)
        :sanitizeGenCrestDb(wantCrestDb);}
// Electro v9: crest CANH BAO/tran xac nhan cua luot Play sap toi
// phai la crest DICH, khong phai crest Trim max cached+dich. Play
// lai trong fade ra cua WAV crest cao (hoac callback dung, audible
// cu con treo) ma xet canh bao theo max thi WAV crest thap yeu cau
// 0 bi tinh dau ra -12,1/-35,1, an tran xac nhan cu va bo canh bao,
// trong khi het fade RMS that len -0,1. Crest Trim van giu max o
// tren de Trim khong day peak ban cu dang fade xen; hai crest nay
// khong duoc dung chung cho nhau.
inline double genWarningCrestDb(double wantCrestDb){
    return sanitizeGenCrestDb(wantCrestDb);}
// Dang pending canh bao/hold RMS ma chi doi tan so (muc yeu cau va
// loai giu nguyen): chi doi tan so, khong tao lai pending nguy hiem
// muc yeu cau cu (vd WAV hold yeu cau 0 RMS giu -30, doi freq khong
// phai xac nhan tang len 0). Doi muc/loai that thi khong vao day.
inline bool genFreqOnlyWhilePendingOrHold(bool pendingOrHold,
        double wantLevelDb,double curLevelDb,int wantType,int curType){
    return pendingOrHold
        &&std::abs(wantLevelDb-curLevelDb)<=0.01
        &&clampGenType(wantType)==clampGenType(curType);}
// Freq-only phai huy CA pending Trim (Electro v7): hop Trim cu khoa
// theo phien cu, doi tan so xong ma de hop song thi xac nhan Trim
// ap len phien moi. Chi freq-only + dang pending Trim moi huy.
inline bool genFreqOnlyCancelsTrimPending(bool trimPending,
        double wantLevelDb,double curLevelDb,int wantType,int curType){
    return trimPending&&genFreqOnlyWhilePendingOrHold(true,
        wantLevelDb,curLevelDb,wantType,curType);}
inline bool genCrossesWarning(double oldLevel,int oldType,
                              double newLevel,int newType,
                              double oldTrimDb=0.0,double newTrimDb=0.0){
    return genCrossesWarningCrest(oldLevel,oldType,genCrestDb(oldType),
        newLevel,newType,genCrestDb(newType),oldTrimDb,newTrimDb);}
// 0 Pink,1 White,2 Sine,3 Square,4 Sweep log one-shot,5 WAV,
// 6 Pink Sweep (pink qua bandpass quet),7 SMPTE (60Hz+7kHz 4:1)
struct Generator {
    std::atomic<int> type{0};
    std::atomic<double> freq{1000}, levelDb{-48};
    std::atomic<bool> on{false}, sweepDone{false};
    std::atomic<uint64_t> epoch{0}, sweepDoneEpoch{0};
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
    // WAV la snapshot bat bien: UI nap file moi bang shared_ptr atomic
    // + tang wavGen, callback chi nap lai shared_ptr khi gen doi (mot
    // lan), con lai doc ban cache cua rieng callback. Khong con data
    // race vector/wavNorm/wavPos giua UI va callback nhu ban cu.
    struct WavData{std::vector<float> samples; double norm=1.0; double rate=48000; double crestDb=12.0;};
    std::atomic<std::shared_ptr<const WavData>> wavData;
    std::atomic<uint64_t> wavGen{0};
    // Crest WAV dang nap (atomic rieng de callback/process/UI doc
    // khong nap shared_ptr tung mau): WAV crest thap (0-5 dB) phai
    // dung crest file, khong kep 12 nhu Pink lam RMS callback -12,1
    // trong khi nhan/engine hien -0,1.
    // Crest WAV lay tu chinh snapshot du lieu (khong cong bo crest
    // truoc data): crest va samples luon cung mot ban WAV.
    double crestForType(int t) const{
        if(clampGenType(t)!=5)return genCrestDb(t);
        auto d=wavData.load(std::memory_order_acquire);
        return d?sanitizeGenCrestDb(d->crestDb):12.0;}
    int activeTypeValue() const{return activeType;} // chi callback/process doc
    // Crest cua loai DANG phat that o callback: WAV lay crest ban
    // cached dang phat, KHONG lay crest WAV moi nap (wavData) chua
    // chuyen sang. Callback cong bo qua atomic de UI doc cung gia
    // tri callback dung cho tran Trim, khong doc cachedWav (shared_ptr
    // callback so huu) tu UI thread gay race/lech crest (Electro v7).
    std::atomic<double> activeCachedCrestAtomic{12.0};
    std::atomic<bool> audibleAtomic{false}; // dang phat hoac con fade ra
    bool audible() const{return audibleAtomic.load(std::memory_order_acquire);}
    double activeCachedCrestDb() const{
        return sanitizeGenCrestDb(activeCachedCrestAtomic.load(
            std::memory_order_acquire));}
    void publishActiveCachedCrest(){ // chi callback goi
        double c=(clampGenType(activeType)!=5)?genCrestDb(activeType)
            :(cachedWav?sanitizeGenCrestDb(cachedWav->crestDb):12.0);
        activeCachedCrestAtomic.store(c,std::memory_order_release);}
    std::shared_ptr<const WavData> cachedWav; // chi callback so huu
    uint64_t cachedWavGen=0; size_t wavPos=0;   // chi callback so huu
    void setWavData(std::vector<float> s,double rate){
        auto d=std::make_shared<WavData>();
        double e=0;
        for(auto& v:s){ if(!std::isfinite(v)) v=0.0f;
            v=juce::jlimit(-1.0f,1.0f,v); e+=(double)v*v; }
        d->norm=(e>0&&!s.empty())?1.0/std::sqrt(e/(double)s.size()):1.0;
        {double peak=0; for(float v:s)peak=juce::jmax(peak,(double)std::abs(v));
         double rms=(e>0&&!s.empty())?std::sqrt(e/(double)s.size()):0;
         d->crestDb=(rms>0&&peak>0)?sanitizeGenCrestDb(20.0*std::log10(peak/rms)):12.0;}
        d->rate=(std::isfinite(rate)&&rate>0)?rate:48000.0;
        d->samples=std::move(s);
        wavData.store(std::shared_ptr<const WavData>(std::move(d)),
                      std::memory_order_release);
        wavGen.fetch_add(1,std::memory_order_release); }
    std::shared_ptr<const WavData> wavSnapshot() const{
        return wavData.load(std::memory_order_acquire); }
    void restoreWavSnapshot(std::shared_ptr<const WavData> d){
        wavData.store(std::move(d),std::memory_order_release);
        wavGen.fetch_add(1,std::memory_order_release); }
    // Reset KHONG ghi thang state callback dang dung (phase/pink/gain)
    // tu UI thread: chi tang co, callback tu ap reset o mau ke tiep.
    std::atomic<uint64_t> resetGen{0};
    uint64_t appliedResetGen=0; // chi callback so huu
    void reset(){ sweepDone.store(false); sweepDoneEpoch.store(0);
        resetGen.fetch_add(1,std::memory_order_release); }
    void applyPendingReset(){ // chi callback goi
        uint64_t g=resetGen.load(std::memory_order_acquire);
        if(g==appliedResetGen) return;
        appliedResetGen=g;
        phase=0;sweepT=0;bpLow=bpBand=0;pink.reset(42);
        pinkMsEst=0.19*0.19;pinkAgcGain=1.0/0.19;
        rng=22222;wavPos=0;curGain=0;
        activeType=clampGenType(type.load());pendingType=-1;
        publishActiveCachedCrest(); }
    static double crestDb(int t){return genCrestDb(t);} // peak-RMS
    float next(double sr){
        if(!std::isfinite(sr)||sr<=0) return 0.0f;
        ensureCoeffs(sr);
        applyPendingReset();
        bool isOn=on.load();
        if(!isOn&&curGain<1e-6){activeType=clampGenType(type.load());pendingType=-1;
            // Tat han: dong bo cached sang WAV moi nap luc tat, crest
            // cong bo la crest ban sap phat, khong giu crest cu.
            uint64_t wg=wavGen.load(std::memory_order_acquire);
            if(wg!=cachedWavGen){cachedWavGen=wg;
                cachedWav=wavData.load(std::memory_order_acquire);wavPos=0;}
            audibleAtomic.store(false,std::memory_order_release);
            publishActiveCachedCrest();return 0.0f;}
        audibleAtomic.store(isOn||curGain>=1e-6,std::memory_order_release);
        int wantType=clampGenType(type.load());
        if(wantType!=activeType){
            if(!isOn||curGain<1e-4){activeType=wantType;pendingType=-1;}
            else pendingType=wantType;
        }
        // Kep lai o callback du UI ghi thang vao atomic: muc cuc tri/
        // NaN khong duoc lam gain vo han hay dap tieng.
        // Tran crest theo loai sap phat (pending) lan loai dang phat:
        // doi sang Pink/Square khong co khoanh khac peak vuot tran.
        // Crest THAT tung loai: WAV dung crest file (thap thi RMS
        // duoc len -0,1 dung nhan, cao thi ha theo file), White 4,77.
        // Chi trong khoang fade doi loai moi lay max hai loai de peak
        // loai cu khong vuot tran; on dinh thi dung dung loai dang phat.
        if(activeType==5||wantType==5){
            uint64_t wg=wavGen.load(std::memory_order_acquire);
            if(wg!=cachedWavGen){cachedWavGen=wg;
                cachedWav=wavData.load(std::memory_order_acquire);wavPos=0;}}
        auto crestCb=[this](int t){return clampGenType(t)==5
            ?(cachedWav?sanitizeGenCrestDb(cachedWav->crestDb):12.0)
            :genCrestDb(t);};
        publishActiveCachedCrest(); // UI tran Trim doc dung ban dang phat
        double crest=juce::jmax(crestCb(activeType),crestCb(wantType));
        double lv=juce::jmin(clampGenLevelDb(levelDb.load()),
                             genPeakCeilingDb-sanitizeGenCrestDb(crest));
        if(lv!=cachedLevelDb){cachedLevelDb=lv;cachedRms=std::pow(10.0,lv/20.0);}
        double rms=cachedRms;
        double target=(isOn&&pendingType<0)?rms:0.0;
        double a=(pendingType>=0)?aFadeFast:aFade;
        curGain+=a*(target-curGain);
        if(pendingType>=0&&curGain<rms*0.05){
            activeType=pendingType;pendingType=-1;
            if(activeType==4||activeType==6)sweepT=0; // sweep moi tu dau
        }
        int t=clampGenType(activeType);
        double f=clampGenFreqHz(freq.load()); double s=0;
        const double twoPi=6.283185307179586;
        switch(t){
        case 0: s=normalizedPink(sr); break;               // AGC RMS=1
        case 1: rng=rng*1664525u+1013904223u;
                s=((rng>>8)/16777216.0*2.0-1.0)*1.7320508; break; // white RMS=1
        case 2: s=std::sin(phase)*1.41421356; phase+=twoPi*f/sr; break;
        case 3: s=(std::sin(phase)>=0?1.0:-1.0); phase+=twoPi*f/sr; break; // RMS=peak=1
        case 4: { // log sweep 20->20k, 10s, pha tich phan dung:
                  // f(t)=20*1000^(t/10); phase += 2pi*f(t)/sr moi mau
                  if(sweepT>=10.0){sweepDoneEpoch=epoch.load();on=false;sweepDone=true;s=0;break;}
                  double ft=20.0*std::pow(1000.0,sweepT/10.0);
                  s=std::sin(phase)*1.41421356; phase+=twoPi*ft/sr; sweepT+=1.0/sr; break; }
        case 5: { uint64_t g=wavGen.load(std::memory_order_acquire);
                  if(g!=cachedWavGen){cachedWavGen=g;
                      cachedWav=wavData.load(std::memory_order_acquire);
                      wavPos=0;}
                  if(!cachedWav||cachedWav->samples.empty()){s=0;break;}
                  s=cachedWav->samples[wavPos%cachedWav->samples.size()];
                  ++wavPos;
                  // chuan hoa RMS file ve muc chon o UI (norm tinh khi nap)
                  s*=cachedWav->norm; } break;
        case 6: { // pink sweep: pink qua state-variable bandpass quet log
                  if(sweepT>=10.0){sweepDoneEpoch=epoch.load();on=false;sweepDone=true;s=0;break;}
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
        double out=s*curGain;
        if(!std::isfinite(out)) out=0;
        return (float)juce::jlimit(-0.99,0.99,out);
    }
};
struct SplMeter {
    int weight=1;          // 0 Z,1 A,2 C
    bool fast=true;        // Fast 125ms, Slow 1s
    double calOffset=0;    // cong that vao moi so doc
    double current=-120, leqEnergy=0, leqTime=0; long leqCount=0;
    double lmax=-120, lmin=999;
    std::array<long,241> hist{}; // -120..120 dB, buoc 1dB
    std::vector<juce::String> log;
    void reset(){current=-120;leqEnergy=0;leqTime=0;leqCount=0;lmax=-120;lmin=999;hist.fill(0);log.clear();}
    // bandDb/centerHz tu SpectrumFrame; weightDb(hz) do noi goi cap
    template<typename W>
    void update(const std::vector<double>& bandDb,const std::vector<double>& hz,
                double dtSec,W weightDb){
        // Guard huu han/dt: dt NaN/am/0 hoac band NaN khong duoc lam
        // current/Leq hong vinh vien; bo qua mau loi, giu so cu.
        if(bandDb.empty()||hz.empty()) return;
        if(!std::isfinite(dtSec)||dtSec<=0) return;
        double dt=juce::jmin(dtSec,10.0);
        double cal=std::isfinite(calOffset)
            ?juce::jlimit(-50.0,150.0,calOffset):0.0;
        double e=0; bool any=false,sawFinite=false;
        for(size_t i=0;i<bandDb.size()&&i<hz.size();++i){
            double db=bandDb[i],f=hz[i];
            if(!std::isfinite(db)||!std::isfinite(f)||f<=0) continue;
            sawFinite=true;
            // Band dung san -120 la sentinel im lang cua Spectrum:
            // khong cong nang luong san cua N band (im lang thanh
            // -120+10log10(N)); chi tinh band co tin hieu that.
            if(db<=-119.999) continue;
            double w=weightDb(f);
            if(!std::isfinite(w)) w=0;
            double term=juce::jlimit(-200.0,100.0,db+w);
            e+=std::pow(10.0,term/10.0); any=true;}
        if(!sawFinite) return; // toan NaN: bo mau, khong ghi san gia
        double inst=any?10.0*std::log10(juce::jmax(1e-12,e))+cal
                        :-120.0+cal; // mot san duy nhat
        inst=juce::jlimit(-200.0,250.0,inst);
        if(!std::isfinite(current)) current=-120;
        if(!std::isfinite(leqEnergy)||leqEnergy<0||!std::isfinite(leqTime)||leqTime<0){leqEnergy=0;leqTime=0;leqCount=0;}
        if(!std::isfinite(lmax)) lmax=-120;
        if(!std::isfinite(lmin)) lmin=999;
        double tau=fast?0.125:1.0;
        double a=1.0-std::exp(-dt/tau);
        if(current<=-119) current=inst;
        else { double ec=std::pow(10.0,current/10.0);
               ec+=(std::pow(10.0,inst/10.0)-ec)*a;
               current=10.0*std::log10(juce::jmax(1e-12,ec)); }
        current=juce::jlimit(-200.0,250.0,current);
        // Leq theo thoi gian that (dt), sentinel im lang nang luong 0
        // nhung van tinh thoi gian: khong cong san -120 thanh nang luong.
        leqEnergy+=(any?std::pow(10.0,inst/10.0):0.0)*dt;
        leqTime+=dt; ++leqCount;
        if(leqEnergy>1e290){leqEnergy*=0.5;leqTime*=0.5;}
        if(any){lmax=juce::jmax(lmax,current); lmin=juce::jmin(lmin,current);
         int bin=juce::jlimit(0,240,(int)std::lround(current)+120); hist[(size_t)bin]++;}
    }
    double leq() const {
        if(leqTime<=0||!std::isfinite(leqEnergy)||leqEnergy<=0) return -120;
        return juce::jlimit(-200.0,250.0,
            10.0*std::log10(leqEnergy/leqTime)); }
    double percentile(double p) const { // L10 = muc vuot 10% thoi gian
        if(!std::isfinite(p)) return -120;
        p=juce::jlimit(0.0,100.0,p);
        long total=0; for(auto c:hist)total+=c; if(!total)return -120;
        long need=(long)std::ceil(total*p/100.0), acc=0;
        for(int i=240;i>=0;--i){acc+=hist[(size_t)i]; if(acc>=need)return i-120;}
        return -120;
    }
    juce::String summary() const {
        auto W=weight==1?"A":(weight==2?"C":"Z");
        auto fin=[](double v,double fb){return std::isfinite(v)?v:fb;};
        return juce::String("SPL ")+W+(fast?" Fast":" Slow")+" "
            +juce::String(fin(current,-120),1)+" dB Leq "+juce::String(leq(),1)
            +" Lmax "+juce::String(fin(lmax,-120),1)
            +" Lmin "+juce::String(lmin>900||!std::isfinite(lmin)?-120:lmin,1)
            +" L10 "+juce::String(percentile(10),0)
            +" L50 "+juce::String(percentile(50),0)
            +" L90 "+juce::String(percentile(90),0)
            +" CalOffset "+juce::String(fin(calOffset,0),1);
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
        for(int i=0;i<n;++i){
            L[(w+i)&(N-1)]=std::isfinite(l[i])?l[i]:0.0f;
            R[(w+i)&(N-1)]=std::isfinite(r[i])?r[i]:0.0f; }
        writePos.store(w+(uint64_t)n,std::memory_order_release);
    }
    // Mono that: R ghi im lang, KHONG nhan doi L. Scope/polarity doc
    // R=0 se ket luan "chua ro" thay vi tuong quan 1.0 gia tao.
    void pushMono(const float* l,int n){
        if(!l||n<=0) return;
        uint64_t w=writePos.load(std::memory_order_relaxed);
        for(int i=0;i<n;++i){
            L[(w+i)&(N-1)]=std::isfinite(l[i])?l[i]:0.0f;
            R[(w+i)&(N-1)]=0.0f; }
        writePos.store(w+(uint64_t)n,std::memory_order_release);
    }
    // Lay cua so n mau ket thuc tai writePos, co trigger canh len muc trig
    // tren kenh L (tim nguoc tu cuoi). Tra ve chi so bat dau tuong doi.
    std::pair<std::vector<float>,std::vector<float>>
    window(int n,double trigLevel,bool useTrig) const {
        n=juce::jlimit(0,N/2,n);
        if(!std::isfinite(trigLevel)){trigLevel=0;useTrig=false;}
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
    PolarityResult r;
    if(!std::isfinite(delayMs)||!std::isfinite(sr)||sr<=0) return r;
    int d=(int)std::lround(juce::jlimit(-1000.0,1000.0,delayMs)*sr/1000.0);
    double xy=0,xx=0,yy=0; int n=0;
    for(size_t i=0;i<ref.size();++i){
        long j=(long)i+d; if(j<0||j>=(long)mea.size()) continue;
        if(!std::isfinite(mea[(size_t)j])||!std::isfinite(ref[i])) continue;
        xy+=(double)mea[(size_t)j]*ref[i]; xx+=(double)mea[(size_t)j]*mea[(size_t)j];
        yy+=(double)ref[i]*ref[i]; ++n;
    }
    if(n<256||xx<1e-9||yy<1e-9||!std::isfinite(xy+xx+yy)) return r;
    r.corr=juce::jlimit(-1.0,1.0,xy/std::sqrt(xx*yy));
    double rms=std::sqrt(yy/n);
    r.quality=juce::jlimit(0.0,1.0,std::abs(r.corr))*(rms>0.001?1.0:rms/0.001);
    if(std::abs(r.corr)>=0.5&&rms>0.001) r.verdict=r.corr>0?1:-1;
    return r;
}
bool stage5SelfTest(juce::String& log);
} // namespace mn
