#pragma once
#include <JuceHeader.h>
#include "AudioEngine.h"
#include "CaptureStore.h"
#include "SettingsStore.h"
#include "UiTheme.h"
#include "CommandBar.h"
#include "Stage8.h"
#include "Stage9.h"
#include <atomic>
class MainComponent final:public juce::Component,private juce::Timer,private juce::KeyListener{
public:
 explicit MainComponent(int forcedSkinOverride=-1,juce::String initialView={}); ~MainComponent() override;
 void paint(juce::Graphics&) override; void resized() override;
 void mouseMove(const juce::MouseEvent&) override; void mouseDown(const juce::MouseEvent&) override;
 void mouseExit(const juce::MouseEvent&) override; void mouseDrag(const juce::MouseEvent&) override;
 void showMenu(int); void handleMenuId(int);
 bool keyPressed(const juce::KeyPress&,juce::Component*) override;
private:
 void timerCallback() override; void saveSettings(); void loadSettings(); void refreshDevices(); void openSelected(); void updateButtons();
 mn::AudioEngine engine; std::vector<mn::DeviceInfo> devices;
 juce::Label title,status,result;
 juce::ComboBox backendBox,inputBox,outputBox,rateBox,bufferBox,octBox;
 juce::Label cursorLabel,splLabel; juce::TextButton peakResetButton;
 mn::SpectrumFrame lastFrame; mn::TFFrame lastTF; mn::TFFrame lastTFs[4]; int engineCount=1; mn::CaptureStore capture; mn::SettingsStore settingsStore; juce::Rectangle<int> rtaArea,spectroArea,tfArea;
 std::vector<std::vector<double>> spectroHistory;
 juce::ComboBox engineBox,genBox,tfSelBox,tfAvgBox,tfDelayBox,tfChanBox; juce::Slider tfDelaySlider; juce::TextEditor tfNameEditor,specNameEditor; juce::ComboBox tfColorBox; juce::TextButton captureClearButton,captureLastButton; juce::ComboBox captureIdxBox; int tfColors[4]{0,1,2,3}; juce::String tfNames[4]{"TF1","TF2","TF3","TF4"}; juce::TextButton captureHideButton; juce::ComboBox tfDeviceBox; mn::SpectrumFrame specFrames[4]; juce::TextButton tfEnableButton; juce::TextButton giaoThoaButton; juce::TextButton subMapButton; juce::ComboBox subBox; juce::TextButton autoPeqButton; juce::TextButton polarityButton; juce::Label genLabel; juce::Rectangle<int> scopeArea; juce::TextButton captureAllButton; juce::TextButton findDelayButton,captureTFButton; juce::Label tfLabel; juce::TextButton refreshButton,openButton,startButton,
  stopButton,pinkButton,pink24Button,
  analyzeButton,goldenButton;
 std::atomic<bool> analyzing{false}; bool loadingSettings=false,settingsCorrupt=false; juce::String loadNotice; std::vector<double> specSmooth[4]; juce::ComboBox specWeightBox,tfOctBox,specChanBox,specAvgBox,fftBox;
 juce::TextButton menuButtons[7];
 juce::TextButton tabButton; mn::ui::CommandBar commandBar;
 juce::Label dataTitle{juce::String(),"Data"},ctrlTitle{juce::String(),"Ctrl"};
 juce::Component dataContent,ctrlContent; juce::Viewport dataViewport,ctrlViewport;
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
 bool cursorInSpectrum=false; double cursorHz=1000,cursorDb=-120;
 // --darkskin/--lightskin (run105): -1 khong ep, 0 ep toi, 1 ep sang.
 // lightSkin la skin dang hien; persistedLightSkin la lua chon trong
 // settings, giu nguyen khi bi ep de arg chup anh khong ghi de so thich.
 int forcedSkinOverride=-1; bool persistedLightSkin=false;
 bool skinToPersist() const { return forcedSkinOverride>=0?persistedLightSkin:lightSkin; }
 void applyForcedSkin();
 double dbTop=-12,dbBottom=-96,fMin=20,fMax=20000;
 std::vector<double> irCache; double splLeqEnergy=0; long splLeqCount=0; double splPeakA=-120;
 // Giai doan 5 controls
 juce::TextEditor genFreqEditor,genLevelEditor,calOffsetEditor,scopeTrigEditor;
 juce::ComboBox splWeightBox,splSpeedBox,scopeTimeBox,scopeVoltBox;
 juce::TextButton genPlayButton,genWavButton,splResetButton,splExportButton,scopeFreezeButton;
 mn::SplMeter splMeter; bool scopeFrozen=false;
 mn::FeedbackDetector feedbackDetector; size_t lastFeedbackCount=0;
 std::pair<std::vector<float>,std::vector<float>> frozenScope;
 std::unique_ptr<juce::FileChooser> wavChooser;
 // Giai doan 9 controls/state
 juce::TextButton micCorrButton,micCorrClearButton,importCsvButton;
 juce::TextButton scopeButton; bool showScope=false; juce::String initialView;
 juce::Label groupLabels[8];
 juce::ComboBox specFrameBox[2],tfFrameBox[3];
 int spectrumFrameType[2]{0,1},tfFrameType[3]{0,1,2};
 juce::Label ctrlReadout,sessionLabel,traceTreeLabel;
 juce::TextButton closeSpecButton{"X"};
 bool showSpectroFrame=false,draggingDbScale=false; double dragDbStartTop=0,dragDbStartBottom=0; int dragDbStartY=0;
 juce::TextButton gdButton,unwrapButton,trackButton,mtwButton;
 juce::ComboBox cohBlankBox;
 juce::TextEditor mtwStartEditor,mtwLenEditor;
 mn::Curve micCurve; bool micCorrOn=false;
 mn::MtwResult mtw;
 mn::DelayTracker delayTracker; bool delayTracking=false; int trackTick=0;
 std::unique_ptr<juce::FileChooser> micChooser,importChooser;
 juce::TextButton pauseButton,timerButton,ctrlGearButton,addEngineButton,viewButton,timerViewButton,genMinusButton,genPlusButton,dataInfoButton;
 juce::ComboBox genOutputBox; juce::Label readoutUnit,readoutMax,avgLabel,genTitle,timerLabel,searchIcon;
 bool displayPaused=false,showTimer=false; double timerStartSec=0,timerElapsedSec=0,readoutPeakMax=0;
 void showIoConfig(); void styleGraphCombos();
 juce::String tfCursorText(double hz);
 void setMode(int); void applySkin(); void showGraphSettings(); void applyPreset(int,bool); void rebuildTraceList(); juce::TooltipWindow tooltipWindow{this,600}; double traceDbOffset[4]{0,0,0,0};
 JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
