#pragma once
#include <JuceHeader.h>
#include "AudioEngine.h"
#include "CaptureStore.h"
#include "SettingsStore.h"
#include "ConfigSnapshot.h"
#include "Stage5.h"
#include "SplCalibrator.h"
#include "UiTheme.h"
#include "CommandBar.h"
#include "Stage8.h"
#include "Stage9.h"
#include <atomic>
// So delay tren the TF: ms luon hien, met (343 m/s nhu LiveIR) chi
// khi du rong; trang thai yeu/chua chay ghi ro, khong khoa gia.
// status: 0 chua khoa, 1 da khoa that, 2 coh yeu, 3 chua chay/dung,
// 4 du lieu mau CI (khong bao gio la khoa that, khong luu settings).
inline int tfDelayCardStatus(int status,bool running,bool demo){
 if(demo)return 4;
 if(!running)return 3; // dung/rut USB: khong giu xanh khoa cu
 return status==4?3:status;}
inline juce::String tfDelayCardText(double delayMs,int status,int width){
 // Trang thai yeu/chua chay hien chu o MOI be rong the, khong roi
 // xuong so ms (the hep tung hien ms nhu da khoa); NaN/Inf khong
 // thanh 0.00 ms gia.
 if(status==3)return width>=64?juce::String::fromUTF8("Chưa chạy")
                               :juce::String::fromUTF8("Chờ");
 if(status==2)return width>=64?juce::String::fromUTF8("Coh yếu")
                               :juce::String::fromUTF8("Yếu");
 if(!std::isfinite(delayMs))return juce::String::fromUTF8("— ms");
 if(status==4)return width>=92?juce::String::fromUTF8("MẪU ")+juce::String(delayMs,2)+" ms"
                               :juce::String::fromUTF8("Mẫu ")+juce::String(delayMs,2);
 juce::String ms=juce::String(delayMs,2)+" ms";
 if(width>=92)return ms+" / "+juce::String(delayMs*0.343,2)+" m";
 if(width>=70)return juce::String(delayMs,2)+"ms "+juce::String(delayMs*0.343,2)+"m";
 return ms;}
inline int tfDelayCardHeight(bool compact){return compact?70:78;}
bool tfDelayCardSelfTest(juce::String& log);
// The engine o Ctrl Bar nhu anh Suite: cham mau, ten, nut chay, vach muc, vien do khi chon.
struct EngineCard final:juce::Component{
 juce::String name; juce::Colour colour{0xff39ff14};
 bool selected=false,running=false; float level=0.0f;
 // TF Engine: 2 dong den muc rieng Mea/Ref theo kenh do/tham chieu
 // cua tung engine (Nguyen chot 2026-12-27). Spectrum giu 1 vach.
 bool dualMeter=false; float levelMea=0.0f,levelRef=0.0f; int meaCh=0,refCh=1;
 // The TF: nut Find Delay + so delay cua dung engine nay.
 // delayStatus: 0 chua khoa, 1 da khoa, 2 coherence yeu, 3 chua chay.
 double delayMs=0; int delayStatus=0;
 std::function<void()> onSelect,onPlay,onMenu,onFindDelay;
 juce::Rectangle<int> findDelayBounds() const{
  if(!dualMeter)return {};
  auto r=getLocalBounds().reduced(6,3).removeFromBottom(20);
  return r.removeFromLeft(juce::jlimit(62,76,getWidth()*42/100));}
 void paint(juce::Graphics&g)override{
  auto a=getLocalBounds();
  g.setColour(juce::Colour(0xff2a2e33));g.fillRoundedRectangle(a.toFloat(),4.0f);
  if(selected){g.setColour(juce::Colour(0xffe91e63));g.drawRoundedRectangle(a.toFloat().reduced(1.0f),4.0f,2.0f);}
  g.setColour(colour);g.fillEllipse(8.0f,7.0f,16.0f,16.0f);
  g.setColour(juce::Colours::white);g.setFont(juce::FontOptions("Segoe UI",15.0f,juce::Font::plain));
  g.drawText(name,(dualMeter?a.withHeight(22):a).reduced(30,2).withTrimmedRight(30),juce::Justification::centredLeft,false);
  g.setColour(running?juce::Colour(0xff39ff14):juce::Colour(0xff9aa3ab));
  auto tri=a.removeFromRight(28).reduced(7,9);
  juce::Path p;if(running){p.addRectangle(tri.toFloat());}
  else{p.startNewSubPath((float)tri.getX(),(float)tri.getY());
   p.lineTo((float)tri.getRight(),(float)tri.getCentreY());
   p.lineTo((float)tri.getX(),(float)tri.getBottom());p.closeSubPath();}
  g.fillPath(p);
  if(dualMeter){
   // Hai dong den: nhan Mea/Ref + kenh, vach muc thang dB -60..0,
   // xanh < -12 dB, vang -12..-3, do > -3 (bao clip).
   auto rows=getLocalBounds().reduced(6,2).withTrimmedTop(20).withTrimmedBottom(22);
   const float lv[2]={levelMea,levelRef};
   const juce::String lab[2]={"Mea"+juce::String(meaCh+1),"Ref"+juce::String(refCh+1)};
   for(int r=0;r<2;++r){
    auto row=rows.removeFromTop(juce::jmax(10,rows.getHeight()/(2-r)));
    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions("Segoe UI",11.0f,juce::Font::bold));
    g.drawText(lab[r],row.removeFromLeft(38),juce::Justification::centredLeft,false);
    auto bar=row.reduced(0,2);
    g.setColour(juce::Colours::black);g.fillRect(bar);
    float db=lv[r]>0.00001f?20.0f*std::log10(lv[r]):-60.0f;
    float frac=juce::jlimit(0.0f,1.0f,(db+60.0f)/60.0f);
    auto fill=bar.withWidth((int)(bar.getWidth()*frac));
    // ve tung doan mau theo nguong dB tren cung thang
    auto seg=[&](float db0,float db1,juce::Colour c){
     int x0=bar.getX()+(int)(bar.getWidth()*(db0+60.0f)/60.0f);
     int x1=bar.getX()+(int)(bar.getWidth()*(db1+60.0f)/60.0f);
     auto part=fill.withX(juce::jmax(fill.getX(),x0));
     part.setWidth(juce::jmax(0,juce::jmin(fill.getRight(),x1)-part.getX()));
     if(part.getWidth()>0){g.setColour(c);g.fillRect(part);}};
    seg(-60.0f,-12.0f,juce::Colour(0xff39ff14));
    seg(-12.0f,-3.0f,juce::Colour(0xffffd600));
    seg(-3.0f,0.0f,juce::Colour(0xffff1744));}
   // Hang duoi: nut Find Delay bam that + so ms (met neu du rong).
   auto dr=getLocalBounds().reduced(6,3).removeFromBottom(20);
   auto btn=findDelayBounds();
   g.setColour(delayStatus==1?juce::Colour(0xff1b7a2e):juce::Colour(0xff3a4149));
   g.fillRoundedRectangle(btn.toFloat(),3.0f);
   g.setColour(juce::Colours::white);
   g.setFont(juce::FontOptions("Segoe UI",11.0f,juce::Font::bold));
   g.drawText("Find Delay",btn,juce::Justification::centred,false);
   dr.removeFromLeft(btn.getWidth()+4);
   g.setColour(delayStatus==1?juce::Colour(0xff39ff14)
     :(delayStatus==2||delayStatus==4?juce::Colour(0xffffd600)
                                      :juce::Colour(0xffc8d2da)));
   g.setFont(juce::FontOptions("Segoe UI",11.5f,juce::Font::bold));
   g.drawText(tfDelayCardText(delayMs,delayStatus,dr.getWidth()),dr,
              juce::Justification::centredRight,false);
   return;}
  auto bar=getLocalBounds().reduced(6,3).removeFromBottom(5);
  g.setColour(juce::Colours::black);g.fillRect(bar);
  g.setColour(colour);g.fillRect(bar.withWidth((int)(bar.getWidth()*juce::jlimit(0.0f,1.0f,level))));}
 void mouseDown(const juce::MouseEvent&e)override{
  // CI277 ctrl-repaint: Ctrl+click/Ctrl+Shift+click chon the
  // va repaint the dang chon ngay, khong roi vao Play/Menu
  // theo vi tri bam; click thuong giu nguyen Play/Find Delay.
  if(e.mods.isCtrlDown()||e.mods.isCommandDown()){
   if(onSelect)onSelect();
   repaint();return;}
  if(e.mods.isPopupMenu()){if(onMenu)onMenu();}
  else if(dualMeter&&findDelayBounds().contains(e.getPosition())){
   if(onFindDelay)onFindDelay();}
  else if(e.x>getWidth()-30&&e.y<24){if(onPlay)onPlay();}
  else if(onSelect)onSelect();
  repaint();}
};
// The engine chi hien sau khi khai cong (+ Spectrum/+ TF Engine):
// count 0 = chua khai, khong hien the nao o Ctrl tuong ung.
inline int visibleEngineCardCount(bool tfView,int specCount,int tfCount){
 int c=tfView?tfCount:specCount; return c<0?0:(c>4?4:c);}
inline bool engineCardVisible(bool tfView,int specCount,int tfCount,int idx){
 return idx>=0&&idx<visibleEngineCardCount(tfView,specCount,tfCount);}
bool engineCardVisibilitySelfTest(juce::String& log);
// I-O Config (Nguyen 2026-12-28): hop duoi chi hien cong/keng khi da
// tick chon thiet bi o hop tren cua dung tab do. Ghep cap thu/phat cung
// soundcard/clock van giu o idx, nhung phia chua tick thi cong van an:
// tick Input khong tu hien cong Output va nguoc lai.
inline int ioVisibleChannelCount(bool ticked,int channels){
 return ticked?juce::jlimit(0,32,channels):0;}
inline void ioTickDevice(bool input,bool ticked,int idx,int pairedIdx,
                         int& inIdx,int& outIdx,bool& inTicked,bool& outTicked){
 if(input){
  inTicked=ticked&&idx>=0; inIdx=inTicked?idx:-1;
  if(inTicked&&pairedIdx!=outIdx){outIdx=pairedIdx;outTicked=false;}
 }else{
  outTicked=ticked&&idx>=0; outIdx=outTicked?idx:-1;
  if(outTicked&&pairedIdx!=inIdx){inIdx=pairedIdx;inTicked=false;}
 }}
bool ioTickChannelSelfTest(juce::String& log);
class MainComponent final:public juce::Component,private juce::Timer,private juce::KeyListener{
public:
 explicit MainComponent(int forcedSkinOverride=-1,juce::String initialView={}); ~MainComponent() override;
 void paint(juce::Graphics&) override; void paintOverChildren(juce::Graphics&) override; void resized() override;
 void mouseMove(const juce::MouseEvent&) override; void mouseDown(const juce::MouseEvent&) override;
 void computeRegionStats(); void computeSpectrumRegionStats(); void mouseExit(const juce::MouseEvent&) override; void mouseDrag(const juce::MouseEvent&) override; void mouseUp(const juce::MouseEvent&) override;
 void showMenu(int); void handleMenuId(int);
 bool startEngineFromUi(); void stopEngineFromUi(); void selectTabFromUi(int);
 bool keyPressed(const juce::KeyPress&,juce::Component*) override;
private:
 void timerCallback() override; bool saveSettings(); void loadSettings(bool appStart=false); void refreshDevices(); juce::Result openSelected(); void deleteEngine(int idx,bool isTf); void updateButtons();
 mn::AudioEngine engine; std::vector<mn::DeviceInfo> devices;
 juce::Label title,status,result;
 juce::ComboBox backendBox,inputBox,outputBox,rateBox,bufferBox,octBox;
 juce::Label cursorLabel,splLabel; juce::TextButton peakResetButton;
 mn::SpectrumFrame lastFrame; mn::TFFrame lastTF; mn::TFFrame lastTFPhase; mn::TFFrame lastTFs[4]; int engineCount=1; mn::CaptureStore capture; mn::SettingsStore settingsStore; juce::Rectangle<int> rtaArea,spectroArea,tfArea;
 std::vector<std::vector<double>> spectroHistory;
 juce::ComboBox engineBox,genBox,tfSelBox,tfAvgBox,tfDelayBox,tfChanBox; juce::Slider tfDelaySlider; juce::TextEditor tfNameEditor,specNameEditor; juce::ComboBox tfColorBox; juce::TextButton captureClearButton,captureLastButton; juce::ComboBox captureIdxBox; int tfColors[4]{0,1,2,3}; juce::String tfNames[4]{"TF1","TF2","TF3","TF4"}; juce::TextButton captureHideButton; juce::ComboBox tfDeviceBox; mn::SpectrumFrame specFrames[4]; juce::TextButton tfEnableButton; juce::TextButton giaoThoaButton; juce::TextButton subMapButton; juce::ComboBox subBox; juce::TextButton autoPeqButton,xover3TopButton,autoXoverTopButton,chongHuTopButton; juce::TextButton polarityButton; juce::Label genLabel; juce::Rectangle<int> scopeArea; juce::TextButton captureAllButton; juce::TextButton findDelayButton,captureTFButton; juce::Label tfLabel; juce::TextButton refreshButton,openButton,startButton,
  stopButton,pinkButton,pink24Button,
  analyzeButton,goldenButton;
 std::atomic<bool> analyzing{false}; bool loadingSettings=false,settingsCorrupt=false; juce::String loadNotice; std::vector<double> specSmooth[4]; juce::ComboBox specWeightBox,tfOctBox,tfPhaseOctBox,specChanBox,specAvgBox,fftBox;
 juce::TextButton menuButtons[7];
 juce::TextButton tabButton,tabStartButton,tabStopButton; juce::ComboBox tabPresetBox; int activePresetIdx=-1; mn::ui::CommandBar commandBar;
 juce::Label dataTitle{juce::String(),"Data"},ctrlTitle{juce::String(),"Ctrl"};
 mn::ui::PanelContent dataContent,ctrlContent; juce::Viewport dataViewport,ctrlViewport;
 bool comboPopupWasActive=false; // dong dropdown -> repaint Ctrl/Data xoa bong chu
 void repaintPanels();
 juce::Rectangle<int> menuArea,tabArea,dataArea,centreArea,ctrlArea,commandArea,readoutArea;
 bool showData=true,showCtrl=true,tfView=false,showTab=true,showCommand=true,showMeters=true,readoutSpl=false;
 SuiteLookAndFeel suiteLaf;
 // Chuc nang bo sung chuan Suite (Nguyen chot lam luon)
 int mode=0; // 0 Real Time, 1 Impulse, 2 SPL
 juce::TextButton modeButtons[3];
 juce::TextButton gearButton,dataMenuButton{"\u2630"},addTabButton{"+"},closeTfButton{"X"},peakHoldButton{"Peak Hold (P)"};
 juce::TextEditor searchEditor; juce::Label searchLabel; std::vector<int> filteredTraces;
 juce::ComboBox tabBox; struct TabState{juce::String name;bool tfView=false,showData=true,showCtrl=true;int mode=0;};
 std::vector<TabState> tabs{{"Default Tab"}}; int activeTab=0;
 struct ViewPreset{bool valid=false,tfView=false,showData=true,showCtrl=true,showTab=true,showCommand=true,showMeters=true,light=false;int mode=0;double dbTop=-12,dbBottom=-96,fMin=20,fMax=20000;};
 ViewPreset presets[9];
 bool lightSkin=false,peakHoldOn=true,showTfFrame=true,lockedCursor=false; double lockedHz=1000;
 double selHzLo=0,selHzHi=0,selStartHz=0; bool draggingSel=false; // keo chon vung Phase+Magnitude v0630/v0631
 bool cursorInSpectrum=false; double cursorHz=1000,cursorDb=-120;
 // --darkskin/--lightskin (run105): -1 khong ep, 0 ep toi, 1 ep sang.
 // lightSkin la skin dang hien; persistedLightSkin la lua chon trong
 // settings, giu nguyen khi bi ep de arg chup anh khong ghi de so thich.
 int forcedSkinOverride=-1; bool persistedLightSkin=false;
 bool skinToPersist() const { return forcedSkinOverride>=0?persistedLightSkin:lightSkin; }
 void applyForcedSkin();
 double dbTop=-12,dbBottom=-96,fMin=20,fMax=20000;
 std::vector<double> irCache; double splLeqEnergy=0,splLeqTimeSec=0,lastSplDt=0.05; long splLeqCount=0; double splPeakA=-120;
 // Giai doan 5 controls
 juce::TextEditor genFreqEditor,genLevelEditor,genTrimEditor,calOffsetEditor,scopeTrigEditor;
 juce::ComboBox splWeightBox,splSpeedBox,scopeTimeBox,scopeVoltBox;
 juce::TextButton genPlayButton,genWavButton,splResetButton,splExportButton,scopeFreezeButton;
 mn::SplMeter splMeter; bool scopeFrozen=false;
 mn::FeedbackDetector feedbackDetector; std::vector<mn::FeedbackMark> qMarks; double lastFeedbackErrMs=-100000; size_t lastFeedbackCount=0; bool feedbackDemo=false; bool captureDemo=false;
 juce::String lastFeedbackSig,lastFeedbackDevice; int lastFeedbackSel=-1,lastFeedbackChan=-1; double lastFeedbackTickMs=0,lastSplTickMs=0; bool lastFeedbackRunning=false;
 std::pair<std::vector<float>,std::vector<float>> frozenScope;
 std::shared_ptr<juce::FileChooser> wavChooser;
 juce::String genWavPath; // duong dan WAV Generator de snapshot khoi phuc
 // Giai doan 9 controls/state
 juce::TextButton micCorrButton,micCorrClearButton,importCsvButton;
 juce::TextButton scopeButton; bool showScope=false; juce::String initialView;
 juce::Label groupLabels[8];
 juce::ComboBox specFrameBox[2],tfFrameBox[3];
 int spectrumFrameType[2]{0,1},tfFrameType[3]{0,1,2};
 juce::Label ctrlReadout,sessionLabel,traceTreeLabel;
 juce::TextButton closeSpecButton{"X"};
 juce::TextButton closeTfSlotButton[3]; juce::ComboBox traceBox;
 bool tfSlotVisible[3]{true,true,true}; double tfMagTop=18,tfMagBottom=-18;
 bool draggingTfMag=false; double dragTfMagTop=18,dragTfMagBottom=-18;
 juce::StringArray dataFolders; std::vector<int> traceFolder; std::vector<bool> traceArchived;
 bool showArchived=false; std::shared_ptr<juce::FileChooser> dataChooser;
 void syncTraceMeta(); void showDataMenu(); void showTraceMenu(int);
 void exportTraces(bool); void saveSessionSzs(); void loadSessionSzs();
 void confirmDeleteTrace(int); void renameTrace(int);
 void averageTrace(int); void recaptureTrace(int); void saveTraceAs(int);
 // Capture tach loai (Nguyen 2026-12-28): Spectrum chi o Spectrum View,
 // TF chi o TF View; Capture All chup dung loai cua view dang xem.
 bool captureSpectrumEngine(int i,juce::String&msg,const juce::String&nameOverride={});
 bool captureTfEngine(int i,juce::String&msg,const juce::String&nameOverride={});
 // v0631: dong bang du lieu luc bam Chup, hoi ten, Huy khong luu
 std::vector<mn::SpectrumFrame> frozenSpec; std::vector<mn::TFFrame> frozenTf; bool useFrozen=false; bool sweepCaptureFresh=false; juce::Point<int> lastMousePos{-10000,-10000}; bool sweepAccumActive=false; int sweepEngine=-1; mn::TFFrame sweepAccum; mn::AudioEngine::SweepRecord lastSweepRecord;
 // Generation luot Sweep: doi loai/view/mode/Stop/discontinuity
 // (xrun timestamp) huy luot, ket qua stale khong duoc Capture.
 uint64_t sweepGeneration=0,sweepRunGen=0,sweepXrunBase=0;
 int sweepGenType=-1,sweepMode=-1; bool sweepViewTf=false;
 void cancelSweepRun(bool notify);
 void captureCurrentView(bool all); void captureSweepTf(int lockedEngine);
 void copyTrace(int); void newDataFolder();
 bool showSpectroFrame=false,draggingDbScale=false; double dragDbStartTop=0,dragDbStartBottom=0; int dragDbStartY=0;
 juce::TextButton gdButton,unwrapButton,delayTrackButton,mtwButton;
 juce::ComboBox cohBlankBox;
 juce::TextEditor mtwStartEditor,mtwLenEditor;
 mn::Curve micCurve; bool micCorrOn=false;
 mn::MtwResult mtw;
 mn::DelayTracker delayTracker; bool delayTracking=false; int trackTick=0;
 mn::LiveIrResult liveIr; mn::IrDelayTracker irTracker; bool irDemo=false;
 juce::TextButton applyIrButton;
 std::shared_ptr<juce::FileChooser> micChooser,importChooser;
 juce::TextButton pauseButton,timerButton,ctrlGearButton,addEngineButton,viewButton,timerViewButton,genMinusButton,genPlusButton,dataInfoButton;
 juce::ComboBox genOutputBox; juce::Label readoutUnit,readoutMax,avgLabel,genTitle,timerLabel,searchIcon;
 mn::Stage5PopupButton stage5PopupButton; // CI280 popup Stage5 Main/Advanced
 bool displayPaused=false,showTimer=false; double timerStartSec=0,timerElapsedSec=0,readoutPeakMax=0;
 void showIoConfig(int initialTab=0,bool demoTicked=false); void styleGraphCombos();
 void showNewSpectrum(bool avg); void showNewTf(bool avg);
 bool createSpectrumEngine(const juce::String& name,const mn::DeviceInfo& device,int ch,bool avg);
 bool createTfEngine(const juce::String& name,const mn::DeviceInfo& device,int mea,int ref,bool avg);
 void refreshEngineCards(); void syncEngineCount(); void findDelayForEngine(int i);
 void showManageConfigurations(); void showMeasurementConfig();
 juce::var captureConfigSnapshot(); bool applyConfigSnapshot(const juce::var& snap,juce::String& note);
 void showSplConfig(); void showCommandBarConfig(); void showAmplitudeCalibration();
 EngineCard specCards[4],tfCards[4];
 int specEngineCount=0,tfEngineCount=0; juce::Label engineEmptyHint;
 bool ioIncompleteDeclared=false; // khai I-O thieu cap: refresh khong tu dien mac dinh
 bool backendChoiceLocked=false; // chon tay/settings/snapshot/I-O hop le: uu tien ASIO khong ghi de
 bool ioInTicked=false,ioOutTicked=false; juce::String persistedInputId,persistedOutputId; int persistedPairStart=0; // da tick o tab Input/Output: moi hien cong duoi
 // Mac dinh false: the chi chay sau khai cong (khai dat true) hoac
 // settings da luu true; khong tu hien/chay truoc khi khai.
 bool specCardRunning[4]{false,false,false,false},tfCardRunning[4]{false,false,false,false};
 int tfDelayStatus[4]{0,0,0,0}; // 0 chua khoa 1 da khoa 2 coh yeu 3 chua chay 4 mau CI
 void invalidateTfDelayLocks(int status=3);
 juce::TextButton trackButton{"Track"};
 juce::String friendlyInName,friendlyOutName,inChanName[8]{"Left","Right","Ch 3","Ch 4","Ch 5","Ch 6","Ch 7","Ch 8"},outChanName[2]{"Left","Right"};
 double calOffsetCh[8]{}; mn::SplCalState splCalState; juce::String splCalLoadWarning; int splChannel() const; juce::String splCalLabel() const; juce::String splDeviceKey(int ch) const; bool inChanUse[8]{false,false,false,false,false,false,false,false},outChanUse[2]{true,true}; /* in Use mac dinh false, tick/khai cong moi true */ uint64_t genPlaySeq=0; // huy Play async cu khi Stop/doi muc-loai
 bool genWarnPending=false,genTrimWarnPending=false; double genPendingLevel=-48; int genPendingType=-1; // genPendingFreq/genTrimSeq da go: chi ghi, khong doc (grep toan Main)
 double genConfirmedOutDb=-1e9,genConfirmedSquareOutDb=-1e9; // tran dau ra da xac nhan + tran Vuong rieng theo muc, khong mo cheo Trim/muc/Pink
 double genPendingTrim[2]{0,0}; // Trim cho xac nhan: cap nhat gia tri moi nhat, callback khong ap gia tri cu
 // Khoa pending theo phien: Stop/Play moi/doi thiet bi/WAV/snapshot
 // huy moi hop canh bao cu, callback cu khong xac nhan phien sau.
 void invalidateGenPending(){++genPlaySeq;
  genWarnPending=false;genTrimWarnPending=false;genConfirmedOutDb=-1e9;genConfirmedSquareOutDb=-1e9;
  // Nap WAV/Stop/Play moi: pending Trim cu huy han ca gia tri, hop
  // cu (seq cu) khong ap Trim phien cu len WAV/phien moi.
  genPendingTrim[0]=engine.outputTrimDb(0);
  genPendingTrim[1]=engine.outputTrimDb(1);} // canh bao vuot nguong khi dang phat: giu muc an toan, khong dung tieng
 juce::String outputPresetNames[9]; int activeOutputPreset=0;
 juce::String configNames[9]; bool configValid[9]{}; int configMode[9]{}; bool configTf[9]{};
 // CI277: trang thai preset/config dang dung chi doi khi nap/mo
 // thanh cong; loi thi giu nguyen duong dan + cau hinh hien tai.
 mn::PresetFileState presetFileState;
 mn::ConfigSnapshotSession configSession;
 juce::String tfCursorText(double hz);
 void setMode(int); void applySkin(); void showGraphSettings(); void applyPreset(int,bool); void rebuildTraceList(); juce::TooltipWindow tooltipWindow{this,600}; double traceDbOffset[4]{0,0,0,0};
 JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
