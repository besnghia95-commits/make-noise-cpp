#pragma once
#include <JuceHeader.h>
#include "AudioEngine.h"
#include "CaptureStore.h"
#include "Stage8.h"
#include "LiveIR.h"
#include <cmath>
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
    double splLeqEnergy = 0, splPeakA = -120, splCalOffset = 0; bool splCalibrated = false; int splChannel = 0;
    long splLeqCount = 0;
    int resultY = 0;
    juce::Rectangle<int> menuArea, tabArea, dataArea, centreArea, ctrlArea,
        commandArea, rtaArea, spectroArea, scopeArea, tfArea;
    const SpectrumFrame* lastFrame = nullptr;
    const SpectrumFrame* specFrames = nullptr;   // mang 4
    const TFFrame* lastTF = nullptr;
    const TFFrame* lastTFPhase = nullptr; // Oct Phase rieng, cung phep do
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
 const mn::LiveIrResult* liveIr = nullptr; double irTrackedMs=-1; bool irTracking=false;
    // Giai doan 9: Coherence blanking (0=tat), Phase unwrap, Group Delay,
    // duong MTW (magenta tren TF). Con tro chi song trong 1 lan ve.
    double cohBlankThr = 0;
    bool showUnwrap = false, showGroupDelay = false;
    const std::vector<double>* mtwHz = nullptr;
    const std::vector<double>* mtwDb = nullptr;
    double pinkDb = -48;
    // Spectrum View chuan Suite (2026-12-26): trang thai thiet bi de ghi
    // ro giua do thi khi chua mo/chua chay (khong de khung den trong),
    // crosshair theo con tro chuot tren RTA/Spectrograph.
    bool engineRunning = false;
    bool tfView = false;         // loc Capture theo loai: Spectrum/TF khong chong cheo
    int selectedCapture = -1;    // capture dang chon o Data/traceBox (legend dam hon)
    juce::String tfHint;         // trang thai TF tieng Viet khi chua co du lieu
    juce::String spectrumHint;   // rong = dang co du lieu that
    bool cursorInSpectrum = false;
    int spectrumFrameType[2]{0,1}; // 0 RTA, 1 Spectrograph
    int tfFrameType[3]{0,1,2}; // slot tren: 0 Lin,3 Log,4 ETC; giua Phase, duoi Magnitude
    int tfTopMode=0;           // 0 Lin, 1 Log, 2 ETC cua TF engine dang chon
    bool irDemo=false;         // seed CI ghi [DU LIEU MAU] tren khung tren
    int tfEngineCount=0;
    bool tfSlotVisible[3]{true,true,true}; double tfMagTop=18,tfMagBottom=-18;
    double cursorHz = 1000, cursorDb = -120;
};
// Khung ve ben trong Spectrum View: dai nhan truc trai 46px + dai nhan
// tan so duoi (RTA 30px, Spectrograph 20px) nhu ho so Suite do anh
// (49px/33px tren 1920x1040). MainComponent dung chung de dat o chon
// Phổ Vào/Oct va doc con tro khop pixel ve.
inline juce::Rectangle<int> spectrumPlotArea(juce::Rectangle<int> frame) {
    if (frame.isEmpty()) return frame;
    return frame.withTrimmedLeft(54).withTrimmedBottom(34).withTrimmedTop(2).withTrimmedRight(2);
}
inline juce::Rectangle<int> spectroPlotArea(juce::Rectangle<int> frame) {
    if (frame.isEmpty()) return frame;
    return frame.withTrimmedLeft(54).withTrimmedBottom(34).withTrimmedTop(2).withTrimmedRight(2);
}
inline double spectrumHzToFrac(double hz, double fMin, double fMax) {
    return juce::jlimit(0.0, 1.0, std::log(juce::jmax(1.0, hz) / fMin) / std::log(fMax / fMin));
}
inline double spectrumFracToHz(double frac, double fMin, double fMax) {
    return fMin * std::pow(fMax / fMin, juce::jlimit(0.0, 1.0, frac));
}
// TF View chuan Suite (anh Nguyen 2026-12-26): 3 khung rieng
// Lin (tren, thap) / Phase (giua) / Magnitude (duoi), moi khung co
// dai nhan truc trai 52px + dai nhan duoi 20px (1 dong Hz/ms).
// Nguyen 2026-12-27: 3 khung thang hang doc — ca 3 cung chua dai
// phai 34px (Magnitude de nhan Coherence % ngoai khung, Lin/Phase
// de trong) nen mep trai/phai va truc Hz Phase/Magnitude trung
// thang dung, khong con khung Magnitude hut vao 32px nhu truoc.
// Oscilloscope la lua chon rieng, khong chiem khung Lin mac dinh.
struct TfFrameAreas { juce::Rectangle<int> lin, phase, mag; };
inline TfFrameAreas tfFrameAreas(juce::Rectangle<int> area) {
    TfFrameAreas t;
    if (area.isEmpty()) return t;
    int h = area.getHeight();
    t.lin = area.removeFromTop(h * 24 / 100); area.removeFromTop(6);
    t.phase = area.removeFromTop(h * 36 / 100); area.removeFromTop(6);
    t.mag = area;
    return t;
}
inline TfFrameAreas tfSlotAreas(juce::Rectangle<int> a,const bool show[3]){
 TfFrameAreas r; if(a.isEmpty())return r;
 int n=(show[0]?1:0)+(show[1]?1:0)+(show[2]?1:0); if(n==0)n=1;
 int h=a.getHeight(),linH=show[0]?juce::jmax(56,h*24/100):0;
 int rest=h-linH-(n>1?6*(n-1):0);
 int phaseH=show[1]?(show[2]?rest*47/100:rest):0;
 int magH=show[2]?rest-phaseH:0; int y=a.getY();
 if(show[0]){r.lin={a.getX(),y,a.getWidth(),linH};y+=linH+6;}
 if(show[1]){r.phase={a.getX(),y,a.getWidth(),phaseH};y+=phaseH+6;}
 if(show[2]){r.mag={a.getX(),y,a.getWidth(),magH};}
 return r;}
inline juce::Rectangle<int> tfPlotArea(juce::Rectangle<int> frame, bool magFrame) {
    juce::ignoreUnused(magFrame); // dai phai 34px chung cho moi loai khung
    if (frame.isEmpty()) return frame;
    return frame.withTrimmedLeft(52).withTrimmedBottom(20)
                .withTrimmedTop(2).withTrimmedRight(34);
}
inline double tfHzToFrac(double hz) {
    return juce::jlimit(0.0, 1.0, std::log(juce::jmax(1.0, hz) / 20.0) / std::log(1000.0));
}
// Layout co gian that (sua run134): cua so logic nho o DPI150
// (674x485 tren man 1024x768) van giu do thi >=340px, Data thu gon
// 104px + cuon ngang noi dung 190px, Ctrl 188px, Command 2 hang.
// MainComponent dung chung ham nay; selftest kiem tra cung so lieu.
struct MainLayout {
    juce::Rectangle<int> menu, tab, data, centre, ctrl, command;
    int dataContentW = 0, ctrlContentW = 0;
    bool compactW = false, compactH = false, commandTwoRows = false;
};
inline MainLayout computeMainLayout(juce::Rectangle<int> area, bool showData,
                                    bool showCtrl, bool showTab, bool showCommand) {
    MainLayout L;
    const int W = area.getWidth(), H = area.getHeight();
    L.compactW = W < 760; L.compactH = H < 560;
    L.commandTwoRows = L.compactW;
    L.menu = area.removeFromTop(L.compactH ? 20 : 22);
    L.tab = showTab ? area.removeFromTop(L.compactH ? 24 : 26)
                    : juce::Rectangle<int>();
    L.command = showCommand
        ? area.removeFromBottom(L.commandTwoRows ? 64 : 36)
        : juce::Rectangle<int>();
    int dataW = !showData ? 0 : (L.compactW ? 128
                                 : (W < 900 ? 132 : juce::jlimit(160, 190, W / 10)));
    int ctrlW = !showCtrl ? 0 : (L.compactW ? 176
                                 : (W < 900 ? 196 : juce::jlimit(196, 214, W / 9)));
    // Do thi toi thieu 340px: thu Data truoc, roi Ctrl (noi dung cuon).
    while (showData && W - dataW - ctrlW < 340 && dataW > 72) dataW -= 8;
    while (showCtrl && W - dataW - ctrlW < 340 && ctrlW > 160) ctrlW -= 8;
    L.data = area.removeFromLeft(dataW);
    L.ctrl = area.removeFromRight(ctrlW);
    L.centre = area;
    L.dataContentW = dataW; // run136: vua khung, khong cuon ngang cat chu
    L.ctrlContentW = ctrlW;
    return L;
}
// Moc truc khung tren TF: buoc ms theo be rong de nhan khong chong
// o DPI100/125/150 (khung logic hep khi DPI cao), moc dB theo chieu cao.
inline double tfTopTickStepMs(int plotWidth){return plotWidth<360?10.0:5.0;}
inline std::vector<double> tfTopDbTicks(int plotHeight){
 if(plotHeight<70)return {0,-30,-60};
 if(plotHeight<110)return {0,-15,-30,-45,-60};
 return {0,-12,-24,-36,-48,-60};}
void paintGraphs(juce::Graphics& g, const GraphPaintState& s);
// Selftest hieu nang ve that: paintGraphs vao juce::Image offscreen
// 1000x720 (du lieu tong hop ghi ro), do ms/FPS paint, tai CPU compute lap
// Spectrum+TF, va display latency UOC LUONG (gia dinh ghi trong log,
// khong phai do man hinh/compositor that). Tra false neu so do vo ly/anh trang.
bool graphPaintPerfSelfTest(juce::String& log);
} // namespace mn::ui
