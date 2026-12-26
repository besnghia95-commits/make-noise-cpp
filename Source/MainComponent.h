#pragma once
#include <JuceHeader.h>
#include "AudioEngine.h"
#include <atomic>
bool mnAllSchema(juce::var v);
class MainComponent final:public juce::Component,private juce::Timer{
public:
 MainComponent(); ~MainComponent() override;
 void paint(juce::Graphics&) override; void resized() override;
 void mouseMove(const juce::MouseEvent&) override;
private:
 void timerCallback() override; void saveSettings(); void loadSettings(); void refreshDevices(); void openSelected(); void updateButtons();
 mn::AudioEngine engine; std::vector<mn::DeviceInfo> devices;
 juce::Label title,status,result;
 juce::ComboBox backendBox,inputBox,outputBox,rateBox,bufferBox,octBox;
 juce::Label cursorLabel,splLabel; juce::TextButton peakResetButton{"Xóa Peak"};
 mn::SpectrumFrame lastFrame; mn::TFFrame lastTF,captureTF; mn::TFFrame lastTFs[4],captureTFs[4]; int engineCount=1; bool hasCapture=false; juce::Rectangle<int> rtaArea,spectroArea,tfArea;
 std::vector<std::vector<double>> spectroHistory;
 juce::ComboBox engineBox,genBox,tfSelBox,tfAvgBox,tfDelayBox,tfChanBox; juce::Slider tfDelaySlider; juce::TextEditor tfNameEditor,specNameEditor; juce::ComboBox tfColorBox; juce::TextButton captureClearButton{"Xóa Capture"},captureLastButton{"Xóa trace chọn"}; juce::ComboBox captureIdxBox; int tfColors[4]{0,1,2,3}; juce::String tfNames[4]{"TF1","TF2","TF3","TF4"}; std::vector<mn::TFFrame> captureHistory; std::vector<juce::String> captureHistMeta; std::vector<bool> captureHistVisible; juce::TextButton captureHideButton{"Ẩn/Hiện trace"}; juce::ComboBox tfDeviceBox; mn::SpectrumFrame specFrames[4]; juce::TextButton tfEnableButton{"TF bật/tắt"}; juce::String captureMeta[4]; juce::TextButton giaoThoaButton{"Giao Thoa / Chống hú"}; juce::TextButton subMapButton{"SubMap tính delay"}; juce::ComboBox subBox; juce::TextButton autoPeqButton{"Auto PEQ"}; juce::TextButton polarityButton{"Kiểm tra cực tính"}; juce::Label genLabel; juce::Rectangle<int> scopeArea; juce::TextButton captureAllButton{"Chụp tất cả TF"}; juce::TextButton findDelayButton{"Tìm độ trễ TF"},captureTFButton{"Chụp TF"}; juce::Label tfLabel; juce::TextButton refreshButton{"Làm mới thiết bị"},openButton{"Mở thiết bị"},startButton{"Chạy"},
  stopButton{"Dừng"},pinkButton{"Bật Pink -48 dBFS"},pink24Button{"Loopback Pink -24 dBFS (ngắt loa!)"},
  analyzeButton{"Phân tích loopback"},goldenButton{"Golden tự kiểm"};
 std::atomic<bool> analyzing{false}; bool loadingSettings=false,settingsCorrupt=false; juce::String loadNotice; std::vector<double> specSmooth[4]; juce::ComboBox specWeightBox,tfOctBox,specChanBox,specAvgBox,fftBox;
 JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
