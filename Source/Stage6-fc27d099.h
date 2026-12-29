#pragma once
#include <JuceHeader.h>
#include "TFEngine.h"
#include <functional>
#include <limits>
#include <vector>
// Giai doan 6: Auto PEQ chi DE XUAT nhap tay DSP, khong tu ghi DSP.
// Theo hanh vi PowerShell v0652: luoi 241 diem 40Hz-16kHz, chuan hoa
// tung trace quanh 1kHz (Coherence>=50%, >=3 diem), sai lech
// Magnitude-Ref-Target, moi trace can >=40 diem hop le, tinh chung
// can >=2 trace hop le tai moi tan so va tong vung chung >=40 diem,
// trace yeu bi loai ghi ly do. Fit tam 50Hz-12,8kHz, Q 0,7..4,
// gain -9..+3, tong dap ung boost <=+3,5dB, center-valid.
// Before/after du doan + MAE tung vi tri + trace xau nhat + canh bao.
namespace mn {
struct PeqTraceInput {
    juce::String name;
    TFFrame frame;
};
struct PeqPoint {
    double hz = 1000, gainDb = 0, q = 2.0;
    bool enabled = true;
};
struct PeqResult {
    bool valid = false;
    juce::String error;
    juce::String targetName;                 // "Flat" / "House +6"
    juce::String anchorName;                 // trace neo du doan
    double anchorRefDb = std::numeric_limits<double>::quiet_NaN();                  // Ref 1kHz cua trace neo
    std::vector<juce::String> traceNames;    // trace duoc tinh
    std::vector<juce::String> excludedTraces;// "ten: ly do"
    std::vector<PeqPoint> points;            // toi da 8
    // before/after/target la dB TUONG DOI sau chuan hoa Ref 1kHz cua
    // tung trace (target Flat quanh 0dB), khong phai Magnitude tuyet
    // doi; anchorRefDb giu Ref trace neo. Diem validBand=false co
    // beforeDb/afterDb=NaN de giao dien ngat duong, khong ve 0 gia.
    std::vector<double> gridHz, beforeDb, afterDb, targetDb, weight;
    std::vector<bool> validBand;
    // Khi valid=false, cac chi so du doan la NaN (khong phai 0 gia);
    // giao dien phai hien error va de trong chi so.
    double coveragePct = std::numeric_limits<double>::quiet_NaN();                  // % luoi 241 vung hop le chung
    double maeBefore = std::numeric_limits<double>::quiet_NaN(), maeAfter = std::numeric_limits<double>::quiet_NaN();      // MAE muot 1/6 oct, trong so Coh
    double rmsBefore = std::numeric_limits<double>::quiet_NaN(), rmsAfter = std::numeric_limits<double>::quiet_NaN();      // RMS lech target, vung hop le
    double maxDevBefore = std::numeric_limits<double>::quiet_NaN(), maxDevAfter = std::numeric_limits<double>::quiet_NaN();
    std::vector<double> traceCoveragePct;
    std::vector<double> traceMaeBefore, traceMaeAfter;
    std::vector<double> traceRmsBefore, traceRmsAfter;
    juce::String worstTraceName;
    double worstTraceMaeAfter = std::numeric_limits<double>::quiet_NaN();
    double boostMaxDb = std::numeric_limits<double>::quiet_NaN();                   // dap ung boost tong lon nhat
    // Du lieu luoi tung trace da tinh (de sua tay tinh lai dung trace
    // da dung, khong phu thuoc danh sach trace caller truyen lai).
    std::vector<std::vector<double>> traceGridDb;   // Magnitude luoi
    std::vector<std::vector<double>> traceGridCoh;  // Coherence 0..1
    std::vector<std::vector<bool>> traceGridValid;
    std::vector<double> traceRefDb;
    juce::StringArray warnings;              // vi tri xau di / boost >+3,5
};
// targetType: 0 Flat 0dB, 1 House +6dB tram theo v0652:
// min(6, 6*max(0,log2(200/f))/3) -> 50Hz=+4, 100Hz=+2, 200Hz=0.
double peqTargetDb(double hz, int targetType);
// Dap ung magnitude (dB) cua 1 peaking biquad RBJ tai hz, sr=48000.
// Diem ngoai mien sua tay (Hz 40..16000, gain -15..+15, Q 0,4..10)
// tra 0, khong am tham kep Q/gain roi xuat so goc.
double peqResponseDb(double hz, const PeqPoint& p, double sampleRate = 48000.0);
double peqTotalResponseDb(double hz, const std::vector<PeqPoint>& pts);
// Kiem diem sua tay: toi da 8 diem, tung diem trong mien tren.
bool peqPointsValid(const std::vector<PeqPoint>& pts, juce::String* error = nullptr);
// Chay toi uu. traces 1..8 ten khac nhau, maxPoints 1..8 (chi
    // Capture, khong TF live). Trace neo
// la trace hop le dau tien; trace yeu bi loai ghi ly do.
PeqResult runAutoPeq(const std::vector<PeqTraceInput>& traces, int targetType,
                     int maxPoints = 8);
// Tinh lai after/MAE/canh bao sau khi nguoi dung sua/bat-tat tung diem.
void recomputePeqPrediction(PeqResult& r,
                            const std::vector<PeqTraceInput>& traces,
                            int targetType);
// Target tuy bien (Target CSV / House tuy bien) qua ham targetDb(hz).
PeqResult runAutoPeqCustom(const std::vector<PeqTraceInput>& traces,
                           const std::function<double(double)>& targetFn,
                           const juce::String& targetName,
                           int maxPoints = 8);
void recomputePeqPredictionCustom(PeqResult& r,
                                  const std::vector<PeqTraceInput>& traces,
                                  const std::function<double(double)>& targetFn);
// So truoc/sau 2 trace theo chuan hoa 1kHz nhu v0652: MAE muot tren
// vung hop le chung ca hai (Coh>=50%), can >=40 diem chung.
struct PeqCompareResult {
    bool valid = false;
    juce::String error;
    juce::String beforeName, afterName;
    double maeBefore = std::numeric_limits<double>::quiet_NaN(), maeAfter = std::numeric_limits<double>::quiet_NaN(), delta = std::numeric_limits<double>::quiet_NaN(), coveragePct = std::numeric_limits<double>::quiet_NaN();
    juce::String verdict; // tot hon / te hon / gan nhu cu
};
PeqCompareResult compareAutoPeq(const PeqTraceInput& before,
                                const PeqTraceInput& after, int targetType);
// Xuat chi diem dang bat, sap Hz tang, kem coverage/MAE/worst/per-trace.
// Ket qua invalid thi xuat ghi ro invalid + ly do, khong xuat diem.
juce::String peqExportText(const PeqResult& r);
juce::String peqExportCsv(const PeqResult& r);
bool stage6SelfTest(juce::String& log);
} // namespace mn
