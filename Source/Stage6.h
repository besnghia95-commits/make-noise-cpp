#pragma once
#include <JuceHeader.h>
#include "TFEngine.h"
#include <functional>
#include <vector>
// Giai doan 6: Auto PEQ chi DE XUAT nhap tay DSP, khong tu ghi DSP.
// Gop 1-8 trace Capture (trung binh cong suat, trace NaN/lech
// kich thuoc bi tu choi), target Flat/House +6,
// toi uu toan cuc uu tien cut, Q/gain bien thien, mo phong dap ung PEQ
// (biquad peaking RBJ) chong lan va lap tinh chinh, trong so Coherence
// lan can. Before/after du doan + sai so tung vi tri + canh bao xau di.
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
    std::vector<juce::String> traceNames;
    std::vector<PeqPoint> points;            // toi da 8
    std::vector<double> gridHz, beforeDb, afterDb, targetDb, weight;
    std::vector<bool> validBand;
    double rmsBefore = 0, rmsAfter = 0;      // RMS lech target, vung hop le
    double maxDevBefore = 0, maxDevAfter = 0;
    std::vector<double> traceRmsBefore, traceRmsAfter;
    std::vector<juce::String> excludedTraces;
    juce::String anchorName; double anchorRefDb=0;
    double coveragePct=0, maeBefore=0, maeAfter=0;
    juce::String worstTraceName; double worstTraceMaeAfter=0;
    double boostMaxDb=0;
    std::vector<double> traceCoveragePct, traceMaeBefore, traceMaeAfter;
    juce::StringArray warnings;              // vi tri xau di sau du doan
};
// targetType: 0 Flat 0dB, 1 House +6dB tram (tap dan ve 0 o 250Hz)
double peqTargetDb(double hz, int targetType);
// Dap ung magnitude (dB) cua 1 peaking biquad RBJ tai hz, sr=48000.
double peqResponseDb(double hz, const PeqPoint& p, double sampleRate = 48000.0);
double peqTotalResponseDb(double hz, const std::vector<PeqPoint>& pts);
// Chay toi uu. traces 1..8 (chi Capture, khong TF live).
PeqResult runAutoPeq(const std::vector<PeqTraceInput>& traces, int targetType,
                     int maxPoints = 8);
// Tinh lai after/sai so/canh bao sau khi nguoi dung sua/bat-tat tung diem.
// beforeDb/grid/weight/validBand va traceRmsBefore giu nguyen; can cac
// trace goc de tinh lai tung vi tri.
void recomputePeqPrediction(PeqResult& r,
                            const std::vector<PeqTraceInput>& traces,
                            int targetType);
// Giai doan 9: target tuy bien (Target CSV / House tuy bien) qua ham
// targetDb(hz); ten target ghi vao ket qua/xuat file.
PeqResult runAutoPeqCustom(const std::vector<PeqTraceInput>& traces,
                           const std::function<double(double)>& targetFn,
                           const juce::String& targetName,
                           int maxPoints = 8);
void recomputePeqPredictionCustom(PeqResult& r,
                                  const std::vector<PeqTraceInput>& traces,
                                  const std::function<double(double)>& targetFn);
juce::String peqExportText(const PeqResult& r);
juce::String peqExportCsv(const PeqResult& r);
bool peqPointsValid(const std::vector<PeqPoint>& pts);
bool peqPointsValid(const std::vector<PeqPoint>& pts, juce::String* error);
bool stage6SelfTest(juce::String& log);
} // namespace mn
