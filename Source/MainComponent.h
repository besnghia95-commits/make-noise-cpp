#pragma once
#include <JuceHeader.h>
#include "AudioEngine.h"
#include "CaptureStore.h"
#include "SettingsStore.h"
#include <atomic>
// Font chuan Windows (ho so chua xac minh font goc Suite): Segoe UI,
// menu/tab/command 13, nut/ctrl 13, nhan 12, readout 16 dam.
struct SuiteLookAndFeel final:juce::LookAndFeel_V4{
 juce::Font getTextButtonFont(juce::TextButton&,int) override{return juce::FontOptions("Segoe UI",13.0f,juce::Font::plain);}
 juce::Font getComboBoxFont(juce::ComboBox&) override{return juce::FontOptions("Segoe UI",13.0f,juce::Font::plain);}
 juce::Font getLabelFont(juce::Label&) override{return juce::FontOptions("Segoe UI",12.0f,juce::Font::plain);}
 juce::Font getPopupMenuFont() override{return juce::FontOptions("Segoe UI",13.0f,juce::Font::plain);}
 void drawButtonBackground(juce::Graphics&g,juce::Button&b,const juce::Colour&bg,bool over,bool down) override{
  auto c=b.getToggleState()?juce::Colour(0xff92969e):bg;
  if(down)c=c.darker(0.25f);else if(over)c=c.brighter(0.12f); // hover sang nhu anh ho so
  g.setColour(c);g.fillRoundedRectangle(b.getLocalBounds().toFloat().reduced(0.5f),3.0f);
  g.setColour(juce::Colour(0xff11151a));g.drawRoundedRectangle(b.getLocalBounds().toFloat().reduced(0.5f),3.0f,1.0f);}
};
class MainComponent final:public juce::Component,private juce::Timer,private juce::KeyListener{
public:
 MainComponent(); ~MainComponent() override;
 void paint(juce::Graphics&) override; void resized() override;
 void mouseMove(const juce::MouseEvent&) override;
 void showMenu(int);
 bool keyPressed(const juce::KeyPress&,juce::Component*) override;
private:
 void timerCallback() override; void saveSettings(); void loadSettings(); void refreshDevices(); void openSelected(); void updateButtons();
 mn::AudioEngine engine; std::vector<mn::DeviceInfo> devices;
 juce::Label title,status,result;
 juce::ComboBox backendBox,inputBox,outputBox,rateBox,bufferBox,octBox;
 juce::Label cursorLabel,splLabel; juce::TextButton peakResetButton{"Xóa Peak"};
 mn::SpectrumFrame lastFrame; mn::TFFrame lastTF; mn::TFFrame lastTFs[4]; int engineCount=1; mn::CaptureStore capture; mn::SettingsStore settingsStore; juce::Rectangle<int> rtaArea,spectroArea,tfArea;
 std::vector<std::vector<double>> spectroHistory;
 juce::ComboBox engineBox,genBox,tfSelBox,tfAvgBox,tfDelayBox,tfChanBox; juce::Slider tfDelaySlider; juce::TextEditor tfNameEditor,specNameEditor; juce::ComboBox tfColorBox; juce::TextButton captureClearButton{"Xóa trace đã chụp"},captureLastButton{"Xóa trace chọn"}; juce::ComboBox captureIdxBox; int tfColors[4]{0,1,2,3}; juce::String tfNames[4]{"TF1","TF2","TF3","TF4"}; juce::TextButton captureHideButton{"Ẩn/Hiện trace"}; juce::ComboBox tfDeviceBox; mn::SpectrumFrame specFrames[4]; juce::TextButton tfEnableButton{"TF bật/tắt"}; juce::TextButton giaoThoaButton{"Giao Thoa / Chống hú"}; juce::TextButton subMapButton{"SubMap tính delay"}; juce::ComboBox subBox; juce::TextButton autoPeqButton{"Auto PEQ"}; juce::TextButton polarityButton{"Kiểm tra cực tính"}; juce::Label genLabel; juce::Rectangle<int> scopeArea; juce::TextButton captureAllButton{"Chụp tất cả TF"}; juce::TextButton findDelayButton{"Tìm độ trễ TF"},captureTFButton{"Chụp TF"}; juce::Label tfLabel; juce::TextButton refreshButton{"Làm mới thiết bị"},openButton{"Mở thiết bị"},startButton{"Chạy"},
  stopButton{"Dừng"},pinkButton{"Bật Pink -48 dBFS"},pink24Button{"Loopback Pink -24 dBFS (ngắt loa!)"},
  analyzeButton{"Phân tích loopback"},goldenButton{"Golden tự kiểm"};
 std::atomic<bool> analyzing{false}; bool loadingSettings=false,settingsCorrupt=false; juce::String loadNotice; std::vector<double> specSmooth[4]; juce::ComboBox specWeightBox,tfOctBox,specChanBox,specAvgBox,fftBox;
 juce::TextButton menuButtons[7]{{"File"},{"Config"},{"Options"},{"View"},{"Command"},{"Window"},{"Help"}};
 juce::TextButton tabButton{"Default Tab"},commandButtons[10]{{"Data Bar"},{"Capture"},{"Capture All"},{"Reset Avg"},{"Spectrum View"},{"TF View"},{"Clear All dB"},{"dB +"},{"dB -"},{"Ctrl Bar"}};
 juce::Label dataTitle{juce::String(),"Data"},ctrlTitle{juce::String(),"Ctrl"};
 juce::Component dataContent,ctrlContent; juce::Viewport dataViewport,ctrlViewport;
 juce::Rectangle<int> menuArea,tabArea,dataArea,centreArea,ctrlArea,commandArea,readoutArea;
 bool showData=true,showCtrl=true,tfView=false,showTab=true,showCommand=true,showMeters=true,readoutSpl=false;
 SuiteLookAndFeel suiteLaf; juce::TooltipWindow tooltipWindow{this,600}; double traceDbOffset[4]{0,0,0,0};
 JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
