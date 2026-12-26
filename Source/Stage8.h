#pragma once
#include <JuceHeader.h>
#include "TFEngine.h"
#include "SpectrumEngine.h"
#include <vector>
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
    juce::StringArray warnings;
};
struct AlignSessionResult {
    bool valid = false;
    juce::String error;
    std::vector<AlignResult> perPosition; // tung vi tri mic
    AlignResult consensus;                // delay chung 4 vi tri, uu tien nho
    int positionsUsed = 0;
};
// Phan tich 1 vi tri + quet delay/polarity. previewDelayMs/previewInvert
// chi anh huong duong Tong du doan "sau" khi nguoi dung keo xem truoc;
// ket qua Auto Phase van la addedDelaySubMs/invertSub toi uu.
AlignResult analyzeAlignment(const AlignPosition& pos, const AlignConfig& cfg,
                             double previewDelayMs, bool previewInvert,
                             bool usePreview);
// Gop toi da 4 vi tri: delay chung toi uu tong diem co trong so Coherence,
// van uu tien delay nho; canh bao vi tri nao xau di voi delay chung.
AlignSessionResult analyzeAlignSession(const std::vector<AlignPosition>& positions,
                                       const AlignConfig& cfg);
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
// RTA/Spectrograph, mo dan sau 6s khong con thay. Chi de xuat notch
// nhap tay, khong tu cat audio/ghi DSP.
struct FeedbackMark {
    double hz = 0, levelDb = -120, prominenceDb = 0;
    double notchGainDb = -6, notchQ = 12;  // de xuat nhap tay DSP
    double ageSec = 0;                      // tuoi tu khi xac nhan hu
    double sinceSeenSec = 0;                // thoi gian tu lan cuoi con dinh
    bool ringOut = false;                   // dinh con keo dai khi nen sut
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
        bool ringOut = false;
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
                         const std::vector<FeedbackMark>& marks);
juce::String feedbackNotchCsv(const std::vector<FeedbackMark>& marks);
bool stage8SelfTest(juce::String& log);
} // namespace mn
