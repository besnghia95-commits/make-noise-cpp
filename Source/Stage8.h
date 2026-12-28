#pragma once
#include <JuceHeader.h>
#include "TFEngine.h"
#include "SpectrumEngine.h"
#include <vector>
#include <utility>
// Giai doan 8: Giao Thoa Sub-Full + Auto Phase/Auto Align + Auto X-over
// + chong hu tu dong. Chuan PowerShell da duyet moi nhat:
//  v0617 Auto Phase uu tien delay nho, v0619 4 vi tri mic,
//  v0622 preset Giao Thoa, v0623 slope Auto X-over trong hop,
//  v0625 Delay ms<->met theo nhiet do, v0629 chong hu tu chay khi RTA nhay.
// MOI de xuat chi NHAP TAY DSP: khong tu mute, khong tu ghi DSP,
// khong cat audio. Chong hu chi danh dau Hz + notch de xuat.
namespace mn {
struct AlignTrace {
    juce::String name;
    TFFrame frame;
};
// Mot vi tri mic: luot do Full / Sub / Total (Total do that de kiem chung,
// co the trong). Toi da 4 vi tri (v0619).
struct AlignPosition {
    juce::String name;
    AlignTrace full, sub, total;
    bool hasFull = false, hasSub = false, hasTotal = false;
};
struct AlignConfig {
    double fLow = 40.0, fHigh = 250.0;   // vung giao thoa Hz
    double tempC = 25.0;                  // -> c = 331.3 + 0.606*T (v0625)
    double delayScanMs = 20.0;            // quet delay them vao Sub +-gia tri nay
    int slopeDbOct = 24;                  // slope X-over dang xet (v0623)
    // Auto Align nhu clip (2026-12-27): dai tan nguoi dung keo chon/
    // nhap so. customBand=false giu che do Full-Sub tu tim diem giao
    // trong fLow..fHigh nhu truoc; true thi tinh dung bandLow..bandHigh
    // cho hai vet TF bat ky (full=TF1, sub=TF2).
    bool customBand = false;
    double bandLowHz = 80.0, bandHighHz = 160.0;
    juce::String trace1Name{"Full"}, trace2Name{"Sub"};
};
struct AlignResult {
    bool valid = false;
    juce::String error;
    double crossoverHz = 0;               // diem giao |Full|=|Sub|
    bool crossingFound = false;           // false = chi diem gan nhat
    double phaseDiffDeg = 0;              // pha Sub-Full tai diem giao, -180..180
    double cohFull = 0, cohSub = 0;       // Coherence tai diem giao
    // Auto Phase / Auto Align (uu tien delay nho v0617):
    double addedDelaySubMs = 0;           // delay them vao Sub (am = delay Full)
    bool invertSub = false;               // dao cuc Sub
    juce::String speakerToDelay;          // "Sub" / "Full" / "Khong can"
    double delayMs = 0, delayMetres = 0;  // gia tri duong nhap tay DSP
    double gainTrimSubDb = 0;             // can gain Sub tai diem giao, kep +-6
    double scoreBeforeDb = 0, scoreAfterDb = 0; // cong huong vung giao, cang cao cang tot
    double totalAtFcBeforeDb = 0, totalAtFcAfterDb = 0;
    double measuredTotalAtFcDb = 0; bool hasMeasuredTotal = false;
    // Duong ve: Full/Sub/Tong du doan truoc-sau tren luoi log.
    std::vector<double> gridHz, fullDb, subDb, totalBeforeDb, totalAfterDb;
    std::vector<double> phaseDiffGridDeg;
    // The ket qua Auto Align + kiem chung sau nhap DSP.
    double bandLowHz = 0, bandHighHz = 0; // dai thuc te da tinh
    double phaseBeforeDeg = 0, phaseAfterDeg = 0; // trung binh |lech pha| co trong so; after = delay TOI UU
    double matchBeforePct = 0, matchAfterPct = 0; // 100 = dong pha; after = delay TOI UU
    double sumGainDb = 0;                 // SUM du doan o delay TOI UU hon vet manh hon
    // Tach ro delay toi uu (the/Copy/bao cao) voi xem truoc slider:
    double optimalPhaseAfterDeg = 0, optimalMatchAfterPct = 0, optimalSumGainDb = 0;
    double previewDelayMs = 0; bool previewInvert = false; // trang thai slider xem truoc
    double previewPhaseAfterDeg = 0, previewMatchAfterPct = 0, previewSumGainDb = 0;
    // Do tin cay % = 100 x [trung binh sqrt(Coh1*Coh2) tren diem dung]
    //                 x [so diem dung / 61 diem luoi dai].
    double confidencePct = 0;
    double verifyDelayMs = 0; bool verifyInvert = false; // delay DA CHOT (toi uu), khong theo slider
    double verifyRmsDb = 0, verifyMeanDb = 0; // Tong that - Tong du doan o delay da chot
    bool verifyPass = false;              // RMS <= 1.5 dB va |mean| <= 1.0 dB
    std::vector<double> phaseBeforeGridDeg, phaseAfterGridDeg;
    juce::StringArray warnings;
};
// Predicted Sum / Smart Sum (C++, tich hop Giao Thoa 2026-12-27):
// tong phuc du doan cua hai vet, DeltaPhase/Match/RMS va hai phuong an
// A giu cuc vet 2 (Sub) / B dao cuc vet 2, quet delay tuong doi
// 0-12 ms (delay vet 1 hoac vet 2) uu tien tong delay nho.
enum class SmartSumVerdict { InPhase, Partial, OutOfPhase, InsufficientData };
struct SmartSumCandidate {
    bool valid = false;
    bool invertSub = false;               // A=false, B=true
    double addedDelaySubMs = 0;           // am = delay vet 1 (Full)
    juce::String speakerToDelay;          // vet can delay + gia tri duong
    double delayMs = 0, delayMetres = 0;
    double matchPct = 0;                  // % trong so diem DeltaPhase <= 30 do
    double rmsPhaseDeg = 0, meanPhaseDeg = 0;
    double sumGainDb = 0;                 // SUM du doan hon vet manh hon
    double confidencePct = 0;
    double score = 0;                     // RMS + 1.6*delay - 0.08*Match
};
struct SmartSumResult {
    bool valid = false;
    juce::String error;
    bool autoBand = false;                // true: vung giao tu magnitude+Coherence
    double bandLowHz = 0, bandHighHz = 0, crossoverHz = 0;
    SmartSumVerdict verdict = SmartSumVerdict::InsufficientData;
    juce::String verdictText;
    // Trang thai hien tai (chua delay/dao cuc):
    double currentMatchPct = 0, currentRmsPhaseDeg = 0;
    double currentMeanPhaseDeg = 0, currentSumGainDb = 0;
    double confidencePct = 0;
    SmartSumCandidate keepPolarity;       // A: giu cuc vet 2
    SmartSumCandidate invertSub;          // B: dao cuc vet 2
    bool recommendInvert = false;         // phuong an diem tot hon
    bool recommendValid = false;          // false khi Coherence thap: khong khuyen nghi
    bool candidatesValid = false;         // chi true khi du tin cay de tao A/B that
    bool bandReliable = false;            // vung giao dat nguong Coherence
    double meanCoherencePct = 0;          // trung binh sqrt(Coh1*Coh2) toan luoi dai
    double coveragePct = 0;               // % diem luoi co sqrt(Coh1*Coh2) >= 50%
    int positionsUsed = 0;                // toi da 4 mic phan biet
    int duplicatesIgnored = 0;            // vi tri trung noi dung bi bo
    int overLimitIgnored = 0;             // vi tri phan biet vuot 4 mic bi bo
    double autoBandPeakDb = 0;            // muc manh hon cao nhat khi quet tu nhan
    double autoBandFloorDb = 0;           // san magnitude = dinh - 24 dB
    juce::StringArray positionNames;
    std::vector<int> positionIndices;     // tap mic phan biet dung chung tinh/ve/the/bao cao
    double previewDelayMs = 0; bool previewInvert = false;
    // Duong Tong du doan tren luoi 20-20000 Hz, gop TOI DA 4 mic phan
    // biet o positionIndices bang cung trong so interaction x
    // (0.05+0.95*sqrt(Coh1*Coh2)) nhu loi tinh Smart Sum. A/B rong
    // khi thieu du lieu/Coherence yeu/vung giao khong tin cay.
    std::vector<double> gridHz, predictedCurrentDb, predictedPreviewDb;
    std::vector<double> predictedADb, predictedBDb;
    std::vector<double> deltaPhaseDeg;
};
struct AlignSessionResult {
    bool valid = false;
    juce::String error;
    std::vector<AlignResult> perPosition; // tung vi tri mic
    AlignResult consensus;                // delay chung 4 vi tri, uu tien nho
    int positionsUsed = 0;
};
// Phan tich 1 vi tri + quet delay/polarity. previewDelayMs/previewInvert
// chi anh huong duong Tong/Phase xem truoc + preview* metrics khi keo
// slider; the/Copy/bao cao/kiem chung dung delay toi uu da chot
// (addedDelaySubMs/invertSub, verifyDelayMs/verifyInvert).
AlignResult analyzeAlignment(const AlignPosition& pos, const AlignConfig& cfg,
                             double previewDelayMs, bool previewInvert,
                             bool usePreview);
// Gop toi da 4 vi tri: delay chung toi uu tong diem co trong so Coherence,
// van uu tien delay nho; canh bao vi tri nao xau di voi delay chung.
AlignSessionResult analyzeAlignSession(const std::vector<AlignPosition>& positions,
                                       const AlignConfig& cfg);
// Predicted/Smart Sum tren toi da 4 vi tri mic phan biet (quet het
// dau vao de bo trung truoc khi dem 4). cfg.customBand=true dung dai
// chon tay; false tu nhan vung giao magnitude lech <=12 dB, muc manh
// hon khong thap hon dinh quet -24 dB va Coherence hinh hoc >=50%.
SmartSumResult analyzeSmartSum(const std::vector<AlignPosition>& positions,
                               const AlignConfig& cfg,
                               double previewDelayMs = 0.0,
                               bool previewInvert = false);
// Chu Copy A/B doc lap slider/trang thai ap dung ao: dung candidate
// da tinh (vet/ms/met/cuc tinh), khong doc trang thai giao dien.
// Tra rong khi chua du tin cay Coherence (recommendValid=false):
// khong cho copy delay A/B de nhap DSP tu du lieu yeu.
bool smartSumReliable(const SmartSumResult& r);
juce::String smartSumCopyText(const SmartSumResult& r, bool invert);
// Auto X-over (v0623): thu fc 60-160Hz x slope 12/18/24/36/48 dB/oct
// (LR cho bac chan, Butterworth 18), mo phong HP cho Full + LP cho Sub
// cong phuc + quet delay, chon phang nhat vung fc/2..2fc.
struct XoverResult {
    bool valid = false;
    juce::String error;
    double fcHz = 0; int slopeDbOct = 24;
    juce::String filterName;              // "Linkwitz-Riley 24 dB/oct" ...
    double addedDelaySubMs = 0; bool invertSub = false;
    double flatRmsDb = 0;                 // RMS lech trung vi vung giao sau loc
    double scoreDb = 0;
};
XoverResult autoCrossover(const AlignPosition& pos, const AlignConfig& cfg);
// Dap ung phuc loc analog (mag dB + phase do) de ve/kiem chung.
void crossoverResponse(double hz, double fcHz, int slopeDbOct, bool highPass,
                       double& magDb, double& phaseDeg);
// Delay ms <-> met theo nhiet do (v0625).
double delayMsToMetres(double ms, double tempC);
double metresToDelayMs(double metres, double tempC);

// --- Chong hu tu dong (v0626-v0629): tu chay khi RTA nhay, khong can
// bat/tat, khong mo hop. Dinh hep ben >=0.6s, toi da 8 notch, dau Hz tren
// RTA/Spectrograph. Chi de xuat notch nhap tay, khong tu cat audio/ghi DSP.
// Nguyen chot 2026-12-28: nguong bao do chong hu la -18 dB. Chi DINH
// HEP ben >=0.6s dat >= -18 dB moi bao do/gia han dau; dinh hep
// thoang qua, duoi -18 dB, tieng rong (bang gan dau >= -18 nhung
// khong con dinh hep ben) khong cap
// nhat Hz/muc, khong gia han. Khi dinh tut/mat, dau do + Hz/muc cu giu
// nguyen 3s ke tu lan cuoi thay dinh hep >= -18 dB roi moi tat. Gan
// dinh<->ung vien/dau la mot-mot moi khung: mot dinh khong cap nhat
// nhieu dau, cao nguyen (plateau) khong cong don thoi gian ben nhieu lan.
inline constexpr double kFeedbackRedThresholdDb = -18.0;
inline constexpr double kFeedbackHoldSec = 3.0;
inline constexpr double kFeedbackSustainSec = 0.6;
inline constexpr double kFeedbackGapSec = 0.12;   // mat dinh qua day: tinh lai ben
inline constexpr double kFeedbackMatchOct = 1.0 / 6.0;
inline bool feedbackIsRed(double levelDb) {
    return std::isfinite(levelDb) && levelDb >= kFeedbackRedThresholdDb;
}
struct FeedbackMark {
    double hz = 0, levelDb = -120, prominenceDb = 0;
    double notchGainDb = -6, notchQ = 12;  // de xuat nhap tay DSP
    double ageSec = 0;                      // tuoi tu khi xac nhan hu
    double sinceSeenSec = 0;                // thoi gian tu lan cuoi con dinh
    bool ringOut = false;                   // dinh con keo dai khi nen sut
    bool redAlert = false;                  // true chi khi levelDb >= -18
    double confidence = 0;                  // 0..1
};
class FeedbackDetector {
public:
    // Goi moi khung RTA khi engine dang chay (dt giay giua 2 khung).
    void update(const SpectrumFrame& frame, double dtSec);
    void tick(double dtSec);              // chi lam gia/mo dau khi dung do
    void reset();
    const std::vector<FeedbackMark>& marks() const { return confirmed_; }
private:
    struct Candidate {
        double hz = 0, levelDb = -120, prominenceDb = 0;
        double sustainedSec = 0, sinceSeenSec = 0, firstLevelDb = -120;
        bool ringOut = false; bool seenPrevFrame = false;
    };
    std::vector<Candidate> candidates_;
    std::vector<FeedbackMark> confirmed_;
    double prevMedianDb_ = -120; bool hasPrevMedian_ = false;
};
// Preset/phien Giao Thoa (v0622): cau hinh + trace 4 vi tri, luu/nap file.
juce::String alignSessionSerialize(const std::vector<AlignPosition>& positions,
                                   const AlignConfig& cfg);
bool alignSessionParse(const juce::String& text,
                       std::vector<AlignPosition>& positions, AlignConfig& cfg);
juce::String alignReport(const AlignSessionResult& r, const AlignConfig& cfg,
                         const XoverResult* xover,
                         const std::vector<FeedbackMark>& marks,
                         const SmartSumResult* smartSum = nullptr);
juce::String feedbackNotchCsv(const std::vector<FeedbackMark>& marks);
bool sameAlignTraceContent(const AlignTrace& a, const AlignTrace& b);
// Tao duong AVG: trung binh phuc co trong so Coherence cua toi da 4
// trace phan biet DA CHON tren luoi log chung; trung chi tinh mot lan.
// Tra trace rong (frame.valid=false) neu duoi 2 trace phan biet dung duoc.
AlignTrace averageAlignTraces(const std::vector<AlignTrace>& traces,
                              const juce::String& name);

// X-over mo phong v0632-v0634 (SzXover): ma filter 12/24/48=LR,
// 112/118/124/148=Butterworth, 212/218/224=Bessel, 0=khong filter.
struct XoverSimOption{
 double fcTop=0,fcSub=0; int codeTop=0,codeSub=0;
 double delayMs=0; int speaker=0; bool flip=false; // speaker 0=Top 1=Sub
 double score=0,rmsDb=0,eqDeg=0,coh=0,worstRms=0;
};
struct XoverSimRow{ double f,topMag,topPhase,topCoh,subMag,subPhase,subCoh; };
// Tra {magDb,phaseDeg} cua filter tai f.
std::pair<double,double> xoverFilterResponse(double f,double fc,int code,bool highPass);
// Quet Fc 50-200 buoc 5 + tinh chinh Fc/slope rieng hai phia,
// delay/dao cuc, cham chung moi dataset (vi tri mic), tru DSP
// hien tai (curTop/curSub) truoc khi mo phong. Toi da 5 phuong an.
std::vector<XoverSimOption> xoverOptimize(
 const std::vector<std::vector<XoverSimRow>>& datasets,
 int curTop,double curFcTop,int curSub,double curFcSub);

// X-over 3-way v0636 + chinh tay v0638.
struct Xover3Row{ double f,subM,subP,subC,midM,midP,midC,topM,topP,topC; };
struct Xover3Option{
 double fcLow=0,fcHigh=0; int codeLow=0,codeHigh=0;
 double delayMidMs=0,delayTopMs=0; bool flipMid=false,flipTop=false;
 double rmsDb=0,score=0;
};
std::vector<Xover3Option> xoverOptimize3(const std::vector<Xover3Row>& rows);
// Chinh tay: RMS vung giao thoa cua cap Full/Sub voi filter chon tay.
double xoverManualRms(const std::vector<XoverSimRow>& rows,
 int codeTop,double fcTop,int codeSub,double fcSub,
 int curTop,double curFcTop,int curSub,double curFcSub,
 double delayMs=0,int speaker=0,bool flip=false);
bool stage8SelfTest(juce::String& log);
} // namespace mn
