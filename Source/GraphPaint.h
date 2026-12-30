#pragma once
#include <JuceHeader.h>
#include "AudioEngine.h"
#include "CaptureStore.h"
#include "Stage8.h"
#include "LiveIR.h"
#include <cmath>
#include <cstdint>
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
    left=juce::jmax(0,left);right=juce::jmax(0,right);
    top=juce::jmax(0,top);bottom=juce::jmax(0,bottom);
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
 int linH=show[0]?((!show[1]&&!show[2])?avail
   :(avail<168?h*24/100
   :juce::jlimit(0,avail,juce::jmax(juce::jmin(56,avail),h*24/100)))):0;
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
    const int W = juce::jmax(0,area.getWidth()), H = juce::jmax(0,area.getHeight());
    if(W==0||H==0){L.dataContentW=L.ctrlContentW=0;return L;}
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
 const int maxLabels=plotHeight<40?2:juce::jmax(2,plotHeight/26);
 while(span/step>maxLabels&&step<span)step*=2.0;
 return juce::jmin(step,span);}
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
 if(!std::isfinite(minRatio)||minRatio<=1.0
    ||tfColourContrastRatio(c,juce::Colours::black)>=minRatio)return c;
 // Vong Q: tron min 1/255 thay nac 0,22 tho: luoi phu 39424a
 // dich 2,2:1 truoc nhay thang 3,94:1 sang hon luoi chinh
 // 59636c 3,43:1, dao thu bac luoi. Nay dung ngay khi dat dich.
 for(int step=1;step<=255;++step){
  const double t=step/255.0;
  auto mix=[t](int v){return (juce::uint8)std::lround(v+(255-v)*t);};
  const juce::Colour cand=juce::Colour(mix(c.getRed()),mix(c.getGreen()),
      mix(c.getBlue())).withAlpha(c.getAlpha()/255.0f);
  if(tfColourContrastRatio(cand,juce::Colours::black)>=minRatio)return cand;
  if(step==255)return cand;}
 return c;}
// Vong G: be rong dai nhan truc trai that (trimmedPlotArea co dai
// nhan o khung hep) — nhan 42/48px co dinh tran vao plot/ngoai khung.
inline int axisLabelWidth(juce::Rectangle<int> frame,juce::Rectangle<int> plot){
 return juce::jlimit(0,48,plot.getX()-frame.getX()-4);}
// X nhan kep trong khung; khung hep hon nhan thi nhan co theo khung.
inline int clampedLabelX(int frameX,int frameRight,int desiredX,int labelW){
 labelW=juce::jmax(0,labelW);
 return juce::jlimit(frameX,juce::jmax(frameX,frameRight-labelW),desiredX);}
// Co font theo khung SPL/meters nho, san 9px de con doc duoc; khung
// thuong giu nguyen co cu (scale=1).
inline float scaledFontPx(float base,int availW,int needW,int availH,int needH){
 if(!std::isfinite(base)||base<=0)return 9.0f;
 double sc=1.0;
 if(needW>0&&availW<needW)sc=std::min(sc,(double)juce::jmax(0,availW)/needW);
 if(needH>0&&availH<needH)sc=std::min(sc,(double)juce::jmax(0,availH)/needH);
 return (float)juce::jmax(9.0,std::min((double)base,base*sc));}
// Nhan phu Magnitude (Group Delay/MTW/Coh) khong de nhau: be rong
// con lai cho Group Delay khi nhan Coh chiem 230px ben phai.
inline int groupDelayLabelWidth(int plotWidth,bool cohLabelShown){
 return juce::jmax(0,plotWidth-138-(cohLabelShown?232:0));}
// Vong H: nhan truc o mep tren/duoi plot (y-7/y-8) tran ra ngoai
// frame khi plot sat mep; kep Y nhan trong frame, khung thuong
// chi dich nhan dau/cuoi toi da 8px vao trong.
inline int clampedLabelY(int frameY,int frameBottom,int desiredY,int labelH){
 labelH=juce::jmax(0,labelH);
 return juce::jlimit(frameY,juce::jmax(frameY,frameBottom-labelH),desiredY);}
// Dai duoi plot (trimmedPlotArea co lai o khung thap) du cho 1 dong
// nhan Hz/ms + tick chua; thieu thi an nhan so, luoi/tick van du.
inline bool axisBottomStripFits(juce::Rectangle<int> frame,
        juce::Rectangle<int> plot,int labelH){
 return frame.getBottom()-plot.getBottom()>=labelH+4;}
// Tam nhan Hz ke nhau (stride x octPx) phai cach >=30px moi khong
// de chu; khung cuc hep an nhan so thay vi chong 31.5/250/2k len nhau.
inline bool hzLabelsFit(double octPx,int stride){
 return std::isfinite(octPx)&&stride>0&&octPx*stride>=30.0;}
// Nang tuong phan tren nen bat ky (logo tren tab Sang/Toi): tron ve
// trang neu nen toi, ve den neu nen sang, giu alpha. Mau da dat
// nguong (skin Toi) giu nguyen tung byte.
inline juce::Colour ensureContrastAgainst(juce::Colour c,juce::Colour bg,
        double minRatio){
 if(!std::isfinite(minRatio)||minRatio<=1.0
    ||tfColourContrastRatio(c,bg)>=minRatio)return c;
 const bool towardWhite=tfColourContrastRatio(juce::Colours::white,bg)
     >=tfColourContrastRatio(juce::Colours::black,bg);
 // Vong Q: tron min nhu ensureContrastOnBlack, mau logo/nhan chi
 // sang/toi vua du dich, khong nhay qua dich lam lech mau goc.
 for(int step=1;step<=255;++step){
  const double t=step/255.0;
  auto mix=[towardWhite,t](int v){return (juce::uint8)std::lround(
   towardWhite?v+(255-v)*t:v*(1.0-t));};
  const juce::Colour cand=juce::Colour(mix(c.getRed()),mix(c.getGreen()),
      mix(c.getBlue())).withAlpha(c.getAlpha()/255.0f);
  if(tfColourContrastRatio(cand,bg)>=minRatio)return cand;
  if(step==255)return cand;}
 return c;}
// Nhan Scope theo scopeVolt: volt lon bot thap phan de "-10.00"
// khong bi cat trong dai truc 48px; volt nho giu 2 thap phan.
inline int scopeVoltDecimals(double volt){
 const double a=std::isfinite(volt)?std::abs(volt):1.0;
 return a>=100.0?0:(a>=10.0?1:2);}
// Font nhan Phase unwrap gia tri lon (-1234 do) trong dai truc hep:
// co theo so ky tu uoc tinh, san 9px, khung thuong giu 12.5px.
inline float axisValueFontPx(int axisW,double maxAbs){
 if(!std::isfinite(maxAbs))maxAbs=180.0;
 const int chars=(maxAbs>=10000.0?6:(maxAbs>=1000.0?5:4));
 if(axisW>=chars*8)return 12.5f;
 return (float)juce::jmax(9.0,juce::jmin(12.5,axisW/(double)chars*1.55));}
// Dong SPL/meters chi ve khi con vua trong khung; khung cuc thap
// bo dong duoi thay vi de len dong Cal/tran day cua so.
inline bool textRowFits(int y,int rowH,int bottom){
 return rowH>0&&y+rowH<=bottom;}
inline int metersLabelY(int centreY,int centreBottom,int desiredY,int rowsH){
 return juce::jlimit(centreY,juce::jmax(centreY,centreBottom-rowsH),desiredY);}
// Locked Cursor can theo PLOT (sau dai truc), khong theo frame tho
// (lech ~54px o RTA, ~52px o TF nhu ban cu).
inline int lockedCursorX(juce::Rectangle<int> plot,double frac){
 if(!std::isfinite(frac))frac=0.0;
 return plot.getX()+(int)std::lround(
  juce::jlimit(0.0,1.0,frac)*juce::jmax(0,plot.getWidth()));}

// Vong I: legend Capture khong de nhan phu day plot (Group Delay/
// MTW/Coh o bottom-24..-46): so hang legend tinh tren phan plot
// con lai sau khi chua bottomReserve px o day.
inline int captureLegendRowsBottom(int plotHeight,int topOffset,
        int maxRows,int bottomReserve){
 bottomReserve=juce::jmax(0,bottomReserve);
 if(plotHeight<=topOffset+16+bottomReserve||maxRows<=0)return 0;
 return juce::jlimit(0,maxRows,
  (plotHeight-topOffset-4-bottomReserve)/17);}
// Vong Q: chu legend bat dau plotX+30, backdrop plotX+6 rong
// legendW: be rong chu trong backdrop con le phai 4px la
// legendW-28 (cu legendW-26 lam chu sat be rong do tran 4px ra
// ngoai nen den len song sang). Dong +N bat dau plotX+10 nen
// legendW-8 (cu legendW-4 sat mep phai backdrop, khong le).
inline int captureLegendTextWidth(int legendWidth){
 return juce::jmax(0,legendWidth-28);}
inline int capturePlusTextWidth(int legendWidth){
 return juce::jmax(0,legendWidth-8);}
// Font nhan truc co theo dai nhan that + so ky tu dai nhat, san
// 9px; dai qua hep (<5px/ky tu) an nhan thay vi ep chu khong doc.
inline float axisTextFontPx(int axisW,int chars,float base){
 if(!std::isfinite(base)||base<=0)base=12.5f;
 chars=juce::jmax(1,chars);
 if(axisW>=chars*8)return base;
 return (float)juce::jmax(9.0,juce::jmin((double)base,
  axisW/(double)chars*1.55));}
inline bool axisLabelsFit(int axisW,int chars){
 return axisW>=juce::jmax(1,chars)*5;}
// Tieu de Scope theo be rong plot: 0 an, 1 ngan, 2 day du; khung
// hep khong ep ngang cau dai thanh chu khong doc duoc.
inline int scopeTitleMode(int plotWidth,int plotHeight){
 if(plotWidth<180||plotHeight<28)return 0;
 return plotWidth<360?1:2;}
// Vong O: hint dam tieng Viet/chu hoa (TF, Pink, COH) rong hon uoc
// 0,52*font cu: uoc 0,60*font cho hintFontPx/hintFitsFloorPx, va
// paintGraphs do glyph + wrap theo tu that truoc khi ve (helper
// hintGlyphFontPx trong .cpp) nen uoc nay chi la lop phong thu.
inline constexpr double kHintCharWidthFactor=0.60;
// Vong P: moi helper uoc be rong chu (legend/meters/Impulse/
// locked/fitted) dung chung he so 0,60 nhu hint; 0,52 cu lac quan
// voi chu dam/hoa/dau tieng Viet lam helper bao vua trong khi
// glyph that cat chu. Duong ve chinh van do glyph that, uoc nay
// chi la lop phong thu truoc khi ve.
inline constexpr double kLabelCharWidthFactor=0.60;
// Font hint wrap nhieu dong: co font toi khi so dong vua hop,
// san 9px. Hint dai o khung hep khong bi ellipsis cat huong dan.
inline float hintFontPx(float base,int textChars,int boxW,int boxH){
 if(!std::isfinite(base)||base<=0)base=14.0f;
 if(textChars<=0||boxW<=0||boxH<=0)return 9.0f;
 float fs=base;
 while(fs>9.0f){
  const double charW=kHintCharWidthFactor*fs;
  const int perLine=juce::jmax(1,(int)(boxW/charW));
  const int lines=(textChars+perLine-1)/perLine;
  if(lines*1.25*fs<=boxH)break;
  fs-=0.5f;}
 return fs;}
// Cot RTA engine khong chon + song IR mo: alpha 0,55 cu cho mau
// xanh 009b05/hong tren den chi 2,3-2,5:1; 0,72 dat >=3:1 moi mau
// engine, van phan biet engine dang chon alpha 1,0.
inline constexpr float kRtaNonSelectedAlpha=0.72f;
// Meters chu dai: khung qua hep thi an thay vi ellipsis cat so dB.
inline bool metersFitWidth(int centreWidth){return centreWidth>=180;}

// Vong J: so ky tu nhan truc that theo gia tri (dau tru + chu so
// nguyen + thap phan), khong uoc thieu lam nhan bi cat o dai hep.
inline int axisValueChars(double maxAbs){
 if(!std::isfinite(maxAbs))maxAbs=180.0;
 const double a=std::abs(maxAbs);
 const int digits=a>=10000.0?5:(a>=1000.0?4:(a>=100.0?3:(a>=10.0?2:1)));
 return digits+1; // dau tru
}
inline int scopeVoltChars(double volt){
 const double a=std::isfinite(volt)?std::abs(volt):1.0;
 const int dec=scopeVoltDecimals(volt);
 const int digits=a>=100.0?3:(a>=10.0?2:1);
 return 1+digits+(dec>0?1+dec:0);
}
// Ten legend Capture cat theo be rong legend that (font san 9,5px,
// uoc 0,60*font/ky tu) thay cat cung 36 ky tu roi ellipsis cat tiep
// o legend hep; legend rong giu tran 36 nhu cu.
inline int legendNameMaxChars(int legendWidth){
 const int avail=juce::jmax(0,legendWidth-30); // so thu tu + swatch
 return juce::jlimit(4,36,(int)(avail/(kLabelCharWidthFactor*9.5)));
}
// Nhan don vi truc (Hz/ms o dai trai) chi ve khi nhan so dau tien
// khong de len: don vi ket thuc o frameX+48, can khe 4px.
inline bool axisUnitLabelFits(int frameX,int firstLabelX){
 return firstLabelX>=frameX+52;
}
// Tieu de khung TF theo be rong o tieu de: >=300 day du (kem
// Dinh/Coh), 120..299 ngan, hep hon an thay ellipsis cat so.
inline int tfTitleMode(int titleWidth){
 if(titleWidth<120)return 0;
 return titleWidth<300?1:2;
}
// Be rong nhan phan xa theo do dai chu that, kep trong plot.
inline int reflectionLabelWidth(int plotWidth,int textChars){
 const int want=juce::jmax(120,textChars*6+12);
 return juce::jlimit(0,190,juce::jmin(want,juce::jmax(0,plotWidth-8)));
}
// Font meters co theo dong dai nhat that (uoc 0,60*font/ky tu),
// san 9px; khung rong giu font co so.
inline float metersFontPx(float base,int availW,int longestChars){
 if(!std::isfinite(base)||base<=0)base=13.5f;
 if(availW<=0||longestChars<=0)return 9.0f;
 const double fit=availW/(kLabelCharWidthFactor*longestChars);
 return (float)juce::jmax(9.0,juce::jmin((double)base,fit));
}
// Lech nhan chong hu: them nac x min hon (1/4,3/4,3/2 be rong nhan)
// de tim o trong khong de legend/nhan khac o plot hep.
inline int feedbackLabelOffsetCount(){return 11;}
inline int feedbackLabelOffsetX(int idx,int labelW){
 const int offs[11]={0,-labelW/4,labelW/4,-labelW/2,labelW/2,
  -3*labelW/4,3*labelW/4,-labelW,labelW,-3*labelW/2,3*labelW/2};
 return offs[juce::jlimit(0,10,idx)];
}

// Vong K: be rong nhan Locked Cursor kep theo PLOT that (khong theo
// frame tho): plot hep hon 80px thi nhan co theo plot, khong tran
// sang dai Coherence/ngoai khung.
inline int lockedLabelWidth(int plotWidth){
 return juce::jlimit(0,80,plotWidth);}
// Font nhan chong hu theo be ngang chu do that o font 12: co toi
// san 9px; san van khong vua thi tra 0 (an nhan, giu cot do/notch)
// thay ellipsis cat Hz/notch/Q thanh so khac.
inline float feedbackLabelFontPx(float textW12,int availW){
 if(!std::isfinite(textW12)||textW12<=0||availW<=0)return 0.0f;
 if(textW12<=(float)availW)return 12.0f;
 const float fs=12.0f*(float)availW/textW12;
 return fs>=9.0f?fs:0.0f;}
// Nhan Impulse: 2 = day du (dinh/met/cuc/Coh), 1 = ngan (dinh/Coh),
// 0 = an; uoc 0,60*9,5px/ky tu o font san, hop hep khong ellipsis
// cat mat Coh% nhu CI200.
inline int impulseLabelMode(int boxW,int fullChars,int shortChars){
 const double per=kLabelCharWidthFactor*9.5;
 if(boxW-16>=fullChars*per)return 2;
 if(boxW-16>=shortChars*per)return 1;
 return 0;}
// Dong Cal SPL: khung hep dung cau ngan (van du trang thai hieu
// chuan/kenh/Cal) thay cau dai wrap tran chieu cao con lai.
inline bool splCalShortText(int gaWidth){return gaWidth<340;}

// Vong L: dong chu o font san 9px (uoc 0,60*font/ky tu) con vua be
// rong that khong; khong vua thi an dong phu/nhan thay ellipsis cat
// mat chu so (meters/Locked/Impulse dong phu) thanh so doc sai.
inline bool textFitsFloorPx(int textChars,int availW){
 return textChars>=0&&availW>0&&textChars*kLabelCharWidthFactor*9.0<=availW;}
inline bool metersRowFits(int textChars,int availW){
 return textFitsFloorPx(textChars,availW);}
inline bool lockedLabelFits(int textChars,int availW){
 return textFitsFloorPx(textChars,availW);}
inline bool impulseLab2Fits(int textChars,int labelW){
 return textFitsFloorPx(textChars,labelW-16);}
// Dong "+N Capture Spectrum/TF" o legend hep (<120px) rut gon
// "+N Capture" de vua font san, khong ellipsis cat mat chu.
inline bool capturePlusShortText(int legendWidth){
 return legendWidth<120;}
// Hint/Cal wrap nhieu dong: o font san 9px so dong uoc tinh phai
// vua chieu cao hop, khong thi an thay wrap bi cat mat dong cuoi.
inline bool hintFitsFloorPx(int textChars,int boxW,int boxH){
 if(textChars<=0||boxW<=0||boxH<=0)return false;
 const int perLine=juce::jmax(1,(int)(boxW/(kHintCharWidthFactor*9.0)));
 const int lines=(textChars+perLine-1)/perLine;
 return lines*1.25*9.0<=boxH;}

// Vong M: nhan 1 dong co font toi san rieng (tieu de TF/Scope san
// 10px, legend/phan xa san 9,5px, Coh san 10px) con vua be rong
// that khong; khong vua thi an nhan thay ellipsis cat chu/so.
inline bool fittedLabelFitsFloorPx(int textChars,int availW,float floorPx){
 return textChars>=0&&availW>0&&std::isfinite(floorPx)&&floorPx>0
  &&textChars*kLabelCharWidthFactor*(double)floorPx<=availW;}

// Vong N: nen den sau nhan/hint/legend alpha 0,88 (cu 0,72): tren
// cot/trace sang nhat (trang/vang) nen tron con ~#1f1f1f thay
// #474747, chu cam/vang/magenta/trang giu tuong phan >=4,5:1.
// Khong doi mau chu/net trace Nguyen da chot.
inline juce::Colour labelBackdropColour(){
 return juce::Colours::black.withAlpha(0.88f);}
// Vong Q/R/S: mien ky tu lam sach hint/ten legend dong bo
// AudioTypes P/Q/R/S + WASAPI/WinMM P/Q/R + Menu/Config/Main P/Q/R:
// format Mongolian VS, specials, toan tu vo hinh, format Cf con
// sot vong Q (U+0600-0605/06DD/070F/0890-0891/08E2/110BD/
// 110CD/13430-1343F), surrogate le/qua U+10FFFF, khoang trang
// Unicode, tach dong/doan, dau to hop mo coi. cleanLabelText
// trong .cpp dung chung cac ham nay; tieng Viet phan ra sau chu
// goc giu nguyen. Truoc vong R ky tu Cf con sot bi coi la chu
// goc: glyph hop trong hint/legend va dau to hop sau no bam vao
// ky tu vo hinh thay bi bo nhu dau mo coi.
inline bool labelSpaceCodePoint(std::uint32_t ch){
 return ch==0x09||ch==0x20||ch==0x00a0||ch==0x1680
  ||(ch>=0x2000&&ch<=0x200a)||ch==0x202f||ch==0x205f||ch==0x3000;}
inline bool labelLineBreakCodePoint(std::uint32_t ch){
 return ch==0x0a||ch==0x0b||ch==0x0c||ch==0x0d||ch==0x85
  ||ch==0x2028||ch==0x2029;}
inline bool labelInvisibleCodePoint(std::uint32_t ch){
 if(labelSpaceCodePoint(ch)||labelLineBreakCodePoint(ch))return false;
 return ch<0x20||(ch>=0x7f&&ch<=0x9f)||ch==0x00ad||ch==0x034f
  ||(ch>=0x0600&&ch<=0x0605)||ch==0x061c||ch==0x06dd||ch==0x070f
  ||ch==0x0890||ch==0x0891||ch==0x08e2
  ||ch==0x115f||ch==0x1160||ch==0x17b4||ch==0x17b5
  ||(ch>=0x180b&&ch<=0x180d)||ch==0x180f
  ||(ch>=0x200b&&ch<=0x200f)||(ch>=0x202a&&ch<=0x202e)
  ||(ch>=0x2060&&ch<=0x206f)||ch==0x3164
  ||(ch>=0xfe00&&ch<=0xfe0f)||ch==0xfeff||ch==0xffa0
  ||(ch>=0xd800&&ch<=0xdfff)||ch>0x10ffff
  ||(ch>=0xfff0&&ch<=0xfffc)||(ch>=0xfdd0&&ch<=0xfdef)
  ||(ch&0xfffe)==0xfffe||ch==0x110bd||ch==0x110cd
  ||(ch>=0x13430&&ch<=0x1343f)||ch==0xe0001
  ||(ch>=0xe0020&&ch<=0xe007f)||(ch>=0xe0100&&ch<=0xe01ef);}
inline bool labelCombiningCodePoint(std::uint32_t ch){
 return (ch>=0x0300&&ch<=0x036f)||(ch>=0x0483&&ch<=0x0489)
  // Vong S: dau Hebrew/Arabic/Indic/Tibetan/kana dong bo
  // isCombiningMarkChar AudioTypes S + Config/Stage7/Main/
  // WASAPI/WinMM R (GraphPaint R chua gom): mo coi dau hint/
  // ten legend/sau khoang trang bi bo nhu dau Latin, sau chu
  // goc giu nguyen, hint chi cac dau nay ve rong dung du phong.
  // Vong T: dau accent Hebrew U+0591..U+05AF + Arabic
  // U+0610..U+061A (no vong R/S, dong bo isCombiningMarkChar
  // AudioTypes T + Config/Stage7/Main/WASAPI/WinMM S) cung
  // mien: mo coi dau hint/ten legend/sau khoang trang bi bo,
  // sau chu goc giu nguyen, hint chi cac dau nay ve rong dung
  // du phong TF.
  // Vong U: dau Arabic Extended-B U+0898..U+089F/Extended-A
  // U+08CA..U+08E1/U+08E3..U+08FF + Indic stress/Vedic/
  // Devanagari Ext (tru U+1CE1 Mc) dong bo isCombiningMarkChar
  // AudioTypes U cung mien.
  ||(ch>=0x0591&&ch<=0x05af)||(ch>=0x0610&&ch<=0x061a)
  ||(ch>=0x0898&&ch<=0x089f)||(ch>=0x08ca&&ch<=0x08e1)
  ||(ch>=0x08e3&&ch<=0x08ff)
  ||(ch>=0x0951&&ch<=0x0954)||ch==0x09fe||ch==0x0a51||ch==0x0b55
  ||(ch>=0x1cd0&&ch<=0x1cd2)||(ch>=0x1cd4&&ch<=0x1ce0)
  ||(ch>=0x1ce2&&ch<=0x1ce8)||ch==0x1ced||ch==0x1cf4
  ||(ch>=0x1cf8&&ch<=0x1cf9)||(ch>=0xa8e0&&ch<=0xa8f1)
  ||(ch>=0x05b0&&ch<=0x05bd)||ch==0x05bf
  ||(ch>=0x05c1&&ch<=0x05c2)||(ch>=0x05c4&&ch<=0x05c7)
  ||(ch>=0x064b&&ch<=0x065f)||ch==0x0670
  ||(ch>=0x06d6&&ch<=0x06dc)||(ch>=0x06df&&ch<=0x06e4)
  ||(ch>=0x06e7&&ch<=0x06e8)||(ch>=0x06ea&&ch<=0x06ed)
  ||ch==0x093c||ch==0x09bc||ch==0x0a3c||ch==0x0b3c
  ||ch==0x0c56||ch==0x0dca
  ||(ch>=0x0f71&&ch<=0x0f84)||ch==0x3099||ch==0x309a
  ||(ch>=0x1ab0&&ch<=0x1aff)||(ch>=0x1dc0&&ch<=0x1dff)
  ||(ch>=0x20d0&&ch<=0x20ff)||(ch>=0xfe20&&ch<=0xfe2f);}
// Vong S: chu/so/dau fullwidth U+FF01..U+FF5E dan tu web chuan
// hoa ve ASCII dong bo Stage7/Main/Stage5 S truoc khi do glyph/
// cat legend (glyph fullwidth rong gap doi lam hint/legend bi
// an/cat oan); ngoai mien giu nguyen codepoint.
inline std::uint32_t labelNormalisedCodePoint(std::uint32_t ch){
 return (ch>=0xff01&&ch<=0xff5e)?ch-0xfee0:ch;}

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
