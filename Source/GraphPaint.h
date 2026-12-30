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
    const SpectrumFrame* specFrames = nullptr;   // mang specFrameCount
    int specFrameCount = 4;
    const TFFrame* lastTF = nullptr;
    const TFFrame* lastTFPhase = nullptr; // Oct Phase rieng, cung phep do
    const TFFrame* lastTFs = nullptr;            // mang tfFrameCount
    int tfFrameCount = 4;
    const CaptureStore* capture = nullptr;
    const std::vector<std::vector<double>>* spectroHistory = nullptr;
    const std::vector<double>* spectroCenterHz = nullptr; // tam dai cua hang spectro (metadata); thieu thi dung lastFrame neu khop kich thuoc, khong khop thi khong ve hang
    const std::vector<double>* irCache = nullptr;
    const AudioEngine::TFSettings* tfSettings = nullptr; // mang tfSettingsCount
    int tfSettingsCount = 4;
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
// Khung cuc nho (DPI150 hep/thu nho toi da): dai nhan co lai theo
// khung, plot luon nam trong frame va >=1px, khong am/khong tran ra
// ngoai nhu withTrimmedLeft(54) tren khung rong <56. Khung thuong
// Dai nhan <= nua khung thi giu nguyen nhu cu.
inline juce::Rectangle<int> trimmedPlotArea(juce::Rectangle<int> frame,
        int left, int bottom, int top, int right) {
    if (frame.isEmpty()) return {frame.getX(), frame.getY(), 0, 0};
    const int w = frame.getWidth(), h = frame.getHeight();
    // Tong dai nhan toi da nua khung: khung hep plot con >= nua be
    // rong/cao thay vi 1px sat mep phai/duoi. Khung thuong (dai nhan
    // <= nua khung) giu nguyen tung dai nhu cu.
    if (left + right > w / 2 && left + right > 0) {
        const int cap = w / 2, sum = left + right;
        left = left * cap / sum; right = cap - left;
    }
    if (top + bottom > h / 2 && top + bottom > 0) {
        const int cap = h / 2, sum = top + bottom;
        top = top * cap / sum; bottom = cap - top;
    }
    left = juce::jlimit(0, juce::jmax(0, w - 1), left);
    right = juce::jlimit(0, juce::jmax(0, w - 1 - left), right);
    top = juce::jlimit(0, juce::jmax(0, h - 1), top);
    bottom = juce::jlimit(0, juce::jmax(0, h - 1 - top), bottom);
    return {frame.getX() + left, frame.getY() + top,
            w - left - right, h - top - bottom};
}
inline juce::Rectangle<int> spectrumPlotArea(juce::Rectangle<int> frame) {
    return trimmedPlotArea(frame, 54, 34, 2, 2);
}
inline juce::Rectangle<int> spectroPlotArea(juce::Rectangle<int> frame) {
    return trimmedPlotArea(frame, 54, 34, 2, 2);
}
inline double spectrumHzToFrac(double hz, double fMin, double fMax) {
    if (!std::isfinite(hz) || !std::isfinite(fMin) || !std::isfinite(fMax)
        || hz <= 0 || fMin <= 0 || fMax <= fMin) return 0.0;
    return juce::jlimit(0.0, 1.0, std::log(hz / fMin) / std::log(fMax / fMin));
}
inline double spectrumFracToHz(double frac, double fMin, double fMax) {
    if (!std::isfinite(frac) || !std::isfinite(fMin) || !std::isfinite(fMax)
        || fMin <= 0 || fMax <= fMin) return 0.0;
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
    if (area.isEmpty()) {
        t.lin = t.phase = t.mag = {area.getX(), area.getY(), 0, 0};
        return t;
    }
    // Chieu cao khong am, tong 3 khung + 2 khe 6 <= h ke ca h<12
    // (khe co lai truoc, khung con lai chia theo ti le cu).
    const int h = area.getHeight(), gap = juce::jmin(6, h / 3);
    const int avail = h - 2 * gap;
    // h nho chia ti le tren avail de Magnitude khong bi 0; h thuong
    // giu dung 24/36% cua h nhu cu.
    const int linH = avail < 100 ? avail * 24 / 100
                                 : juce::jmin(h * 24 / 100, avail);
    const int phaseH = avail < 100 ? avail * 36 / 100
                                   : juce::jmin(h * 36 / 100, avail - linH);
    int y = area.getY();
    t.lin = {area.getX(), y, area.getWidth(), linH}; y += linH + gap;
    t.phase = {area.getX(), y, area.getWidth(), phaseH}; y += phaseH + gap;
    t.mag = {area.getX(), y, area.getWidth(), juce::jmax(0, area.getBottom() - y)};
    return t;
}
inline TfFrameAreas tfSlotAreas(juce::Rectangle<int> a,const bool show[3]){
 TfFrameAreas r; if(a.isEmpty()){r.lin=r.phase=r.mag={a.getX(),a.getY(),0,0};return r;}
 int n=(show[0]?1:0)+(show[1]?1:0)+(show[2]?1:0); if(n==0)return r;
 // Khung cuc thap: khe va san Lin 56 co theo h, moi chieu cao >=0,
 // tong khung + khe <= h, khong khung nao tran day (truoc day
 // linH=56 tren h=40 cho rest am -> phase/mag am, y tran khung).
 int h=a.getHeight(),gap=n>1?juce::jmin(6,h/(2*n)):0;
 int avail=h-gap*(n-1);
 int linH=show[0]?(avail<168?h*24/100
   :juce::jlimit(0,avail,juce::jmax(juce::jmin(56,avail),h*24/100))):0;
 if(show[0]&&(show[1]||show[2]))linH=juce::jmin(linH,avail);
 int rest=avail-linH;
 int phaseH=show[1]?(show[2]?rest*47/100:rest):0;
 int magH=show[2]?rest-phaseH:0; int y=a.getY();
 if(show[0]){r.lin={a.getX(),y,a.getWidth(),linH};y+=linH+gap;}
 if(show[1]){r.phase={a.getX(),y,a.getWidth(),phaseH};y+=phaseH+gap;}
 if(show[2]){r.mag={a.getX(),y,a.getWidth(),magH};}
 return r;}
inline juce::Rectangle<int> tfPlotArea(juce::Rectangle<int> frame, bool magFrame) {
    juce::ignoreUnused(magFrame); // dai phai 34px chung cho moi loai khung
    return trimmedPlotArea(frame, 52, 20, 2, 34);
}
inline double tfHzToFrac(double hz) {
    if (!std::isfinite(hz) || hz <= 0) return 0.0;
    return juce::jlimit(0.0, 1.0, std::log(hz / 20.0) / std::log(1000.0));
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
    // Khung cuc nho: moi dai co theo H, tong menu+tab+command <= H,
    // centre khong am (removeFromTop/Bottom cua JUCE tu kep nhung
    // data/ctrl contentW phai khop be rong that ben duoi).
    int menuH = juce::jmin(H, L.compactH ? 20 : 22);
    int tabH = showTab ? juce::jmin(H - menuH, L.compactH ? 24 : 26) : 0;
    int cmdH = showCommand
        ? juce::jmin(H - menuH - tabH, L.commandTwoRows ? 64 : 36) : 0;
    L.menu = area.removeFromTop(menuH);
    L.tab = showTab ? area.removeFromTop(tabH) : juce::Rectangle<int>();
    L.command = showCommand ? area.removeFromBottom(cmdH)
                            : juce::Rectangle<int>();
    int dataW = !showData ? 0 : (L.compactW ? 128
                                 : (W < 900 ? 132 : juce::jlimit(160, 190, W / 10)));
    int ctrlW = !showCtrl ? 0 : (L.compactW ? 176
                                 : (W < 900 ? 196 : juce::jlimit(196, 214, W / 9)));
    // Do thi toi thieu 340px: thu Data truoc, roi Ctrl (noi dung cuon).
    while (showData && W - dataW - ctrlW < 340 && dataW > 72) dataW -= 8;
    while (showCtrl && W - dataW - ctrlW < 340 && ctrlW > 160) ctrlW -= 8;
    // W cuc hep (<232): Data/Ctrl co tiep theo W that, centre >=0 va
    // contentW = be rong that, khong khai 72/160 khi khung chi 100px.
    dataW = juce::jlimit(0, W, dataW);
    ctrlW = juce::jlimit(0, W - dataW, ctrlW);
    L.data = area.removeFromLeft(dataW);
    L.ctrl = area.removeFromRight(ctrlW);
    L.centre = area;
    L.dataContentW = L.data.getWidth();
    L.ctrlContentW = L.ctrl.getWidth();
    return L;
}
// Moc truc khung tren TF: buoc ms theo be rong de nhan khong chong
// o DPI100/125/150 (khung logic hep khi DPI cao), moc dB theo chieu cao.
inline double tfTopTickStepMs(int plotWidth){return plotWidth<180?20.0:(plotWidth<360?10.0:5.0);} // hep: nhan ms khong chong
inline std::vector<double> tfTopDbTicks(int plotHeight){
 if(plotHeight<70)return {0,-30,-60};
 if(plotHeight<110)return {0,-15,-30,-45,-60};
 return {0,-12,-24,-36,-48,-60};}
// Nguyen 2026-12-28: net song TF day hon mot chut (px logic, JUCE
// nhan theo DPI). Live 1.8->2.5, Capture 1.8->2.3 (van mong hon live
// de phan biet), Coherence 1.2->1.5 / capture 1.1->1.35 khong lan at.
inline constexpr float kTfLiveStrokePx=2.5f;
inline constexpr float kTfCaptureStrokePx=2.3f;
inline constexpr float kTfCoherenceStrokePx=1.5f;
inline constexpr float kTfCaptureCoherenceStrokePx=1.35f;
inline constexpr float kTfGroupDelayStrokePx=2.1f;
inline constexpr float kTfMtwStrokePx=2.3f;
// Nguyen 2026-12-28: song do Coherence hoi mo hon Magnitude.
// Magnitude live/capture giu alpha 1.0 (dam nhat); Coherence live
// 0.55->0.40, capture 0.35->0.26, van du thay dang song + thang %
// (nhan % giu nguyen do dam de doc). Chi alpha, khong doi mau goc.
inline constexpr float kTfMagnitudeAlpha=1.0f;
inline constexpr float kTfCoherenceAlpha=0.40f;
inline constexpr float kTfCaptureCoherenceAlpha=0.26f;
// Nguyen 2026-12-28: song Phase live giong anh ONE LIVE (wrapped
// phase rang cua/vet doc day khi delay chua bu) nhung mau XANH LUC
// ro, thay cyan cu. Xanh luc sang 00e65c phan biet Magnitude
// limegreen (32cd32, vang-luc dam hon) va Coherence do mo; Capture
// Phase giu mau capture rieng tung ban. Chi mau + cach noi diem
// wrapped, khong doi phep do/delay/blanking/Oct Phase.
inline juce::Colour tfPhaseLiveColour(){return juce::Colour(0xff00e65c);}
// Goi pha ve khung (-180,180] cho che do wrapped: 270->-90,
// -270->90, 180 giu 180. Che do unwrap khong qua ham nay.
inline double tfWrapPhaseDegDisplay(double v){
 if(!std::isfinite(v))return v;
 double w=std::fmod(v+180.0,360.0);
 if(w<=0.0)w+=360.0;
 return w-180.0;}
// Hai diem lien tiep nhay qua bien +180/-180 (chenh >180 do) o che
// do wrapped thi NOI thang thanh vet doc day nhu anh mau; diem bi
// coherence blanking/NaN van ngat doan o cho ve (khong bia du lieu).
inline bool tfPhaseWrapConnect(double prevDeg,double curDeg,bool showUnwrap){
 return !showUnwrap&&std::isfinite(prevDeg)&&std::isfinite(curDeg)
     &&std::abs(curDeg-prevDeg)>180.0;}
// Vi tri cat bien +-180 giua hai diem wrapped (0..1 theo truc Hz),
// -1 neu khong qua bien. Dung delta da goi (vd 179 -> -179 la +2 do,
// cat +180 o giua) de vet doc nam dung x cat bien, khong keo cheo
// tu diem truoc sang diem sau. Chi hien thi, khong doi so do.
inline double tfPhaseWrapCrossFrac(double prevDeg,double curDeg,bool showUnwrap){
 if(!tfPhaseWrapConnect(prevDeg,curDeg,showUnwrap))return -1.0;
 double delta=curDeg-prevDeg;
 if(delta>180.0)delta-=360.0;
 else if(delta<-180.0)delta+=360.0;
 if(delta==0.0||!std::isfinite(delta))return -1.0;
 const double boundary=delta>0.0?180.0:-180.0;
 const double frac=(boundary-prevDeg)/delta;
 return (frac>=0.0&&frac<=1.0&&std::isfinite(frac))?frac:-1.0;}
// Nguyen 2026-12-28: vach ngang 0 dB Magnitude day hon ro de de nhin
// (luoi thuong drawHorizontalLine ~1px -> 2.4px logic, JUCE nhan DPI),
// chi vach 0, cac vach khac giu nguyen. Tam vach trung tam nhan "0".
inline constexpr float kTfGridStrokePx=1.0f;
inline constexpr float kTfMagZeroDbStrokePx=2.4f;
// Electro bac 2026-12-28 vong 2: tfFrameShell fill DEN ca 2 skin
// (khung do thi TF giu den nhu Suite), nen mau toi theo skin Sang
// (46525e/24313c) chim tren nen den that. Vach + nhan 0 dung mau
// SANG ca 2 skin; nguon su that duy nhat cua nen la tfFrameFillColour
// dung chung cho fill tfFrameShell va selftest tuong phan. Chi mau,
// giu nguyen 2.4px, vi tri tfMagZeroDbY va tam nhan trung tam vach.
inline juce::Colour tfFrameFillColour(){return juce::Colours::black;}
inline juce::Colour tfMagZeroDbLineColour(){
 return juce::Colour(0xff9aa7b1);}
inline juce::Colour tfMagZeroDbLabelColour(){
 return juce::Colour(0xffc8d2da);}
// Tuong phan WCAG (luminance tuong doi sRGB) de selftest 2 skin.
// Tuong phan gom alpha: mau a trong suot phai tron tren nen b truoc
// khi tinh luminance (trang alpha 0 tren den la 1.0, khong phai 21).
// Nen b co alpha thi tron tren den (khung TF den) lam nen cuoi.
inline double tfColourContrastRatio(juce::Colour a,juce::Colour b){
 auto over=[](juce::Colour fg,juce::Colour bg){
  const double t=fg.getAlpha()/255.0;
  auto mix=[t](int f,int g){return (int)std::lround(f*t+g*(1.0-t));};
  return juce::Colour((juce::uint8)mix(fg.getRed(),bg.getRed()),
                      (juce::uint8)mix(fg.getGreen(),bg.getGreen()),
                      (juce::uint8)mix(fg.getBlue(),bg.getBlue()));};
 const juce::Colour bgEff=over(b,juce::Colours::black);
 const juce::Colour fgEff=over(a,bgEff);
 a=fgEff; b=bgEff;
 auto lum=[](juce::Colour c){
  auto lin=[](double v){v/=255.0;
   return v<=0.04045?v/12.92:std::pow((v+0.055)/1.055,2.4);};
  return 0.2126*lin(c.getRed())+0.7152*lin(c.getGreen())
        +0.0722*lin(c.getBlue());};
 const double la=lum(a),lb=lum(b);
 return (juce::jmax(la,lb)+0.05)/(juce::jmin(la,lb)+0.05);}
// Y cua vach 0 dB theo thang Magnitude hien tai; -1 neu 0 nam ngoai
// thang (khong ve ngoai khung). Dung chung ve + selftest can truc.
inline int tfMagZeroDbY(double magTop,double magBottom,int plotY,int plotH){
 if(!(magTop>magBottom)||plotH<=0||magTop<0.0||magBottom>0.0)return -1;
 return plotY+(int)std::lround((magTop-0.0)/(magTop-magBottom)*plotH);}

// Vong F: khung do thi luon den ca 2 skin (tfFrameFillColour), nen
// nhan truc phai sang ca skin Sang. Mau 39424a cu tren den chi ~1.9:1
// (khong doc duoc); mau nay >10:1 tren den, selftest khoa nguong.
inline juce::Colour graphFrameAxisTextColour(){return juce::Colour(0xffc8d2da);}
// Nhan Hz khung hep: buoc nhay octave de tam nhan cach nhau >=~34px
// (labW toi thieu 28 + khe). octPx>=34 ve du, 18..34 cach 1 octave,
// hep hon cach 2 octave (31.5/250/2k/16k). Luoi van du moi octave.
inline int hzLabelStrideForOctavePx(double octPx){
 if(!std::isfinite(octPx)||octPx<18.0)return 3;
 return octPx<34.0?2:1;}
// Buoc nhan dB theo chieu cao: nhan cach nhau >=26px, buoc tron
// 1.5/3/6/12/24/48/96. Khung thuong giu buoc nen (12 RTA, 3/6 Mag).
inline double dbLabelStepDb(double span,int plotHeight,double baseStep){
 if(!std::isfinite(span)||span<=0||!std::isfinite(baseStep)||baseStep<=0)
  return 12.0;
 double step=baseStep;
 const int maxLabels=juce::jmax(2,plotHeight/26);
 while(span/step>maxLabels&&step<96.0)step*=2.0;
 return step;}
// Legend capture trong plot: rong/ so hang kep theo plot that, khong
// tran mep phai/day o khung hep/thap (252px/6 hang co dinh cu tran).
inline int captureLegendWidth(int plotWidth){
 return juce::jlimit(0,252,plotWidth-12);}
inline int captureLegendRows(int plotHeight,int topOffset,int maxRows){
 if(plotHeight<=topOffset+16||maxRows<=0)return 0;
 return juce::jlimit(0,maxRows,(plotHeight-topOffset-4)/17);}
// Nang tuong phan mau tren den bang tron ve trang (giu alpha/hue
// tuong doi), toi khi dat nguong hoac trang. Dung cho nhan/luoi
// chinh; khong doi mau trace Nguyen da chot (Phase/Coherence alpha).
inline juce::Colour ensureContrastOnBlack(juce::Colour c,double minRatio){
 if(!std::isfinite(minRatio)||minRatio<=1.0)return c;
 for(int i=0;i<12&&tfColourContrastRatio(c,juce::Colours::black)<minRatio;++i){
  auto mix=[](int v){return (juce::uint8)std::lround(v+(255-v)*0.22);};
  c=juce::Colour(mix(c.getRed()),mix(c.getGreen()),mix(c.getBlue()))
     .withAlpha(c.getAlpha()/255.0f);}
 return c;}

// Sanitize ban sao state truoc khi ve (B-M13): moi truong so ngoai
// mien/NaN/Inf ve mac dinh an toan, loai khung theo dung slot, so
// luong mang con tro kep theo count khai bao (null -> 0). Con tro
// khong bi deref o day; noi ve van kiem null/valid tung frame.
// paintGraphs dung ham nay; selftest kiem truc tiep tung mien.
inline GraphPaintState sanitizeGraphPaintState(GraphPaintState c){
 auto finiteOr=[](double v,double fb){return std::isfinite(v)?v:fb;};
 auto finitePos=[](double v){return std::isfinite(v)&&v>0;};
 c.mode=juce::jlimit(0,2,c.mode);
 c.specFrameCount=c.specFrames?juce::jlimit(0,4,c.specFrameCount):0;
 c.tfFrameCount=c.lastTFs?juce::jlimit(0,4,c.tfFrameCount):0;
 c.tfSettingsCount=c.tfSettings?juce::jlimit(0,4,c.tfSettingsCount):0;
 c.engineCount=juce::jlimit(0,4,c.engineCount);
 c.selectedEngine=c.engineCount>0
   ?juce::jlimit(0,c.engineCount-1,c.selectedEngine):0;
 c.dbTop=juce::jlimit(-200.0,100.0,finiteOr(c.dbTop,-12));
 c.dbBottom=juce::jlimit(-240.0,90.0,finiteOr(c.dbBottom,-96));
 if(c.dbTop-c.dbBottom<6.0){c.dbTop=-12;c.dbBottom=-96;}
 c.fMin=finitePos(c.fMin)?juce::jlimit(1.0,100000.0,c.fMin):20;
 c.fMax=finitePos(c.fMax)?juce::jlimit(2.0,1000000.0,c.fMax):20000;
 if(c.fMax<=c.fMin*1.01){c.fMin=20;c.fMax=20000;}
 c.lockedHz=finitePos(c.lockedHz)
   ?juce::jlimit(c.fMin,c.fMax,c.lockedHz):juce::jlimit(c.fMin,c.fMax,1000.0);
 c.cursorHz=finitePos(c.cursorHz)
   ?juce::jlimit(c.fMin,c.fMax,c.cursorHz):juce::jlimit(c.fMin,c.fMax,1000.0);
 c.cursorDb=juce::jlimit(c.dbBottom,c.dbTop,finiteOr(c.cursorDb,c.dbBottom));
 c.splLeqEnergy=juce::jmax(0.0,finiteOr(c.splLeqEnergy,0));
 c.splPeakA=juce::jlimit(-240.0,200.0,finiteOr(c.splPeakA,-120));
 c.splCalOffset=juce::jlimit(-50.0,150.0,finiteOr(c.splCalOffset,0));
 c.splChannel=juce::jlimit(0,7,c.splChannel);
 if(c.splLeqCount<0)c.splLeqCount=0;
 c.scopeVolt=finitePos(c.scopeVolt)
   ?juce::jlimit(1.0e-6,1.0e6,c.scopeVolt):1.0;
 c.cohBlankThr=juce::jlimit(0.0,1.0,finiteOr(c.cohBlankThr,0));
 c.tfMagTop=juce::jlimit(-120.0,120.0,finiteOr(c.tfMagTop,18));
 c.tfMagBottom=juce::jlimit(-180.0,60.0,finiteOr(c.tfMagBottom,-18));
 if(c.tfMagTop-c.tfMagBottom<6.0){c.tfMagTop=18;c.tfMagBottom=-18;}
 c.pinkDb=juce::jlimit(-120.0,0.0,finiteOr(c.pinkDb,-48));
 c.irTrackedMs=finiteOr(c.irTrackedMs,-1);
 if(c.irTrackedMs<-1)c.irTrackedMs=-1;
 c.tfTopMode=juce::jlimit(0,2,c.tfTopMode);
 c.tfEngineCount=juce::jlimit(0,4,c.tfEngineCount);
 c.selectedCapture=juce::jlimit(-1,100000,c.selectedCapture);
 for(double&off:c.traceDbOffset)
  off=juce::jlimit(-100.0,100.0,finiteOr(off,0));
 for(float*mp:{&c.inRmsL,&c.inPeakL,&c.inRmsR,&c.inPeakR,
               &c.outPeakL,&c.outPeakR})
  *mp=(std::isfinite(*mp)&&*mp>0)?juce::jmin(*mp,10.0f):0.0f;
 for(int&t:c.spectrumFrameType)t=(t==1)?1:0;
 // Loai khung TF theo slot: tren Lin/Log/ETC, giua Phase/RTA/
 // Spectro/Mag, duoi Mag/Spectro/Phase/RTA; ngoai tap ve mac dinh
 // slot do, khong roi xuong nhanh ve khac im lang.
 if(c.tfFrameType[0]!=0&&c.tfFrameType[0]!=3&&c.tfFrameType[0]!=4)
  c.tfFrameType[0]=c.tfTopMode==1?3:(c.tfTopMode==2?4:0);
 if(c.tfFrameType[1]!=1&&c.tfFrameType[1]!=5&&c.tfFrameType[1]!=6
    &&c.tfFrameType[1]!=2)c.tfFrameType[1]=1;
 if(c.tfFrameType[2]!=2&&c.tfFrameType[2]!=5&&c.tfFrameType[2]!=1
    &&c.tfFrameType[2]!=6)c.tfFrameType[2]=2;
 if(!c.tfSlotVisible[0]&&!c.tfSlotVisible[1]&&!c.tfSlotVisible[2])
  c.tfSlotVisible[2]=true; // tat het thi giu Magnitude, khong khung den trong
 // Vung ve am kich thuoc -> rong tai goc da kep, khong ve nguoc.
 for(juce::Rectangle<int>*r:{&c.menuArea,&c.tabArea,&c.dataArea,
      &c.centreArea,&c.ctrlArea,&c.commandArea,&c.rtaArea,
      &c.spectroArea,&c.scopeArea,&c.tfArea})
  if(r->getWidth()<0||r->getHeight()<0)
   *r={r->getX(),r->getY(),0,0};
 c.resultY=juce::jlimit(0,100000,c.resultY);
 return c;}
void paintGraphs(juce::Graphics& g, const GraphPaintState& s);
// Selftest hieu nang ve that: paintGraphs vao juce::Image offscreen
// 1000x720 (du lieu tong hop ghi ro), do ms/FPS paint, tai CPU compute lap
// Spectrum+TF, va display latency UOC LUONG (gia dinh ghi trong log,
// khong phai do man hinh/compositor that). Tra false neu so do vo ly/anh trang.
bool graphPaintPerfSelfTest(juce::String& log);
} // namespace mn::ui
