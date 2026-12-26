#pragma once
#include <JuceHeader.h>
#include "AudioEngine.h"
#include "CaptureStore.h"
#include "Stage8.h"
#include <utility>
#include <vector>

// Ve do thi tach khoi MainComponent (run102): RTA/Spectrograph,
// Oscilloscope, TF Magnitude/Phase/trace, Impulse/SPL, Locked Cursor, meter.
// MainComponent chi gom GraphPaintState roi goi paintGraphs(); khong doi
// hanh vi ve, khong dung loi do. Con tro trong state chi song trong 1 lan ve.
namespace mn::ui {
struct GraphPaintState {
    bool lightSkin = false, peakHoldOn = true, showMeters = true, lockedCursor = false;
    int mode = 0;              // 0 Real Time, 1 Impulse, 2 SPL
    int engineCount = 1, selectedEngine = 0;
    double dbTop = -12, dbBottom = -96, fMin = 20, fMax = 20000, lockedHz = 1000;
    double splLeqEnergy = 0, splPeakA = -120;
    long splLeqCount = 0;
    int resultY = 0;
    juce::Rectangle<int> menuArea, tabArea, dataArea, centreArea, ctrlArea,
        commandArea, rtaArea, spectroArea, scopeArea, tfArea;
    const SpectrumFrame* lastFrame = nullptr;
    const SpectrumFrame* specFrames = nullptr;   // mang 4
    const TFFrame* lastTF = nullptr;
    const TFFrame* lastTFs = nullptr;            // mang 4
    const CaptureStore* capture = nullptr;
    const std::vector<std::vector<double>>* spectroHistory = nullptr;
    const std::vector<double>* irCache = nullptr;
    const AudioEngine::TFSettings* tfSettings = nullptr; // mang 4
    double traceDbOffset[4]{0, 0, 0, 0};
    std::pair<std::vector<float>, std::vector<float>> scope;
    float inRmsL = 0, inPeakL = 0, inRmsR = 0, inPeakR = 0, outPeakL = 0, outPeakR = 0;
    uint64_t frames = 0, xruns = 0;
    bool pinkOn = false; double scopeVolt=1.0; juce::String splSummary;
 const std::vector<mn::FeedbackMark>* feedbackMarks = nullptr;
    // Giai doan 9: Coherence blanking (0=tat), Phase unwrap, Group Delay,
    // duong MTW (magenta tren TF). Con tro chi song trong 1 lan ve.
    double cohBlankThr = 0;
    bool showUnwrap = false, showGroupDelay = false;
    const std::vector<double>* mtwHz = nullptr;
    const std::vector<double>* mtwDb = nullptr;
    double pinkDb = -48;
};
void paintGraphs(juce::Graphics& g, const GraphPaintState& s);
// Selftest hieu nang ve that: paintGraphs vao juce::Image offscreen
// 1000x720 (du lieu tong hop ghi ro), do ms/FPS paint, tai CPU compute lap
// Spectrum+TF, va display latency UOC LUONG (gia dinh ghi trong log,
// khong phai do man hinh/compositor that). Tra false neu so do vo ly/anh trang.
bool graphPaintPerfSelfTest(juce::String& log);
} // namespace mn::ui
