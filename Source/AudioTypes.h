#pragma once
#include <JuceHeader.h>
#include <atomic>
#include <functional>
#include <vector>
namespace mn {
enum class BackendKind { WinMM, WasapiShared, WasapiExclusive, Asio };
inline juce::String backendName(BackendKind k){
 switch(k){case BackendKind::WinMM:return "WinMM";case BackendKind::WasapiShared:return "WASAPI Shared";
 case BackendKind::WasapiExclusive:return "WASAPI Exclusive";case BackendKind::Asio:return "ASIO";} return "?";}
struct DeviceInfo{ BackendKind backend; juce::String id,name; int inputChannels=0,outputChannels=0;
 std::vector<int> sampleRates; juce::String note; };
struct StreamConfig{ DeviceInfo input,output; int sampleRate=48000; int bufferFrames=512; };
struct MeterState{ std::atomic<float> inPeakL{0},inPeakR{0},inRmsL{0},inRmsR{0},outPeakL{0},outPeakR{0};
 std::atomic<uint64_t> frames{0},xruns{0}; std::atomic<bool> running{false}; };
using AudioCallback=std::function<void(const float*,const float*,float*,float*,int,double)>;
class IAudioBackend{
public:
 virtual ~IAudioBackend()=default;
 virtual BackendKind kind() const=0;
 virtual std::vector<DeviceInfo> listDevices()=0;
 virtual juce::Result open(const StreamConfig&,AudioCallback)=0;
 virtual juce::Result start()=0; virtual void stop()=0; virtual void close()=0;
 virtual juce::String status() const=0;
 virtual int latencyFrames() const{return 0;} virtual uint64_t xruns() const{return 0;}
 virtual bool deviceLost() const{return false;}
};
}
