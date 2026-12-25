#pragma once
#include <JuceHeader.h>
#include "AudioEngine.h"
#include <atomic>
class MainComponent final:public juce::Component,private juce::Timer{
public:
 MainComponent(); ~MainComponent() override;
 void paint(juce::Graphics&) override; void resized() override;
 void mouseMove(const juce::MouseEvent&) override;
private:
 void timerCallback() override; void refreshDevices(); void openSelected(); void updateButtons();
 mn::AudioEngine engine; std::vector<mn::DeviceInfo> devices;
 juce::Label title,status,result;
 juce::ComboBox backendBox,inputBox,outputBox,rateBox,bufferBox,octBox;
 juce::Label cursorLabel,splLabel; juce::TextButton peakResetButton{"Xoa Peak"};
 mn::SpectrumFrame lastFrame; juce::Rectangle<int> rtaArea,spectroArea;
 std::vector<std::vector<double>> spectroHistory;
 juce::TextButton refreshButton{"Làm mới thiết bị"},openButton{"Mở thiết bị"},startButton{"Chạy"},
  stopButton{"Dừng"},pinkButton{"Bật Pink -48 dBFS"},pink24Button{"Loopback Pink -24 dBFS (ngắt loa!)"},
  analyzeButton{"Phân tích loopback"},goldenButton{"Golden tự kiểm"};
 std::atomic<bool> analyzing{false};
 JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
