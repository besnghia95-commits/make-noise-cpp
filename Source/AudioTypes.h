#pragma once
#include <JuceHeader.h>
#include <atomic>
#include <functional>
#include <vector>
#include <set>
namespace mn {
enum class BackendKind { WinMM, WasapiShared, WasapiExclusive, Asio };
inline juce::String backendName(BackendKind k){
 switch(k){case BackendKind::WinMM:return "WinMM";case BackendKind::WasapiShared:return "WASAPI Shared";
 case BackendKind::WasapiExclusive:return "WASAPI Exclusive";case BackendKind::Asio:return "ASIO";} return "?";}
struct DeviceInfo{ BackendKind backend; juce::String id,name; int inputChannels=0,outputChannels=0;
 std::vector<int> sampleRates; juce::String note; };

inline std::set<juce::String> deviceNameTokens(juce::String n){
 n=n.toLowerCase(); juce::String clean;
 for(auto c:n) clean+=juce::CharacterFunctions::isLetterOrDigit(c)?juce::String::charToString(c):" ";
 std::set<juce::String> out;
 for(auto& t:juce::StringArray::fromTokens(clean," ","")){
  static const char* genericTokens[]={"headset","input","output","line","mic","microphone","speakers","speaker","headphones","device","audio","wave","usb","hd","192k","192khz","96k","96khz","48k","48khz","44k","sound","card","soundcard","interface","digital","analog","stereo","mono","pro","plus","mini","usb2","usb3"};
  bool bad=false; for(auto g:genericTokens) if(t==g) bad=true;
  if(t.length()>=2&&!bad) out.insert(t);}
 return out;
}
inline bool sameDeviceName(const juce::String& a,const juce::String& b){
 if(a.equalsIgnoreCase(b)) return true;
 auto ta=deviceNameTokens(a),tb=deviceNameTokens(b);
 if(ta.empty()||tb.empty()) return false; // ten chung chung khong chung minh cung clock
 for(auto& t:ta){if(tb.count(t)) return true;
  // WinMM cat ten 31 ky tu: "XS SoundCar" (thu) vs "XS SoundCard" (phat)
  // khong trung token nao -> khop tien to token dai >=4.
  for(auto& u:tb){auto sh=t.length()<u.length()?t:u;auto lo=t.length()<u.length()?u:t;
   if(sh.length()>=4&&lo.startsWith(sh)) return true;}}
 return false;
}
// Ghep thu/phat CUNG mot soundcard/clock: ASIO cung driver; WinMM/WASAPI
// cung backend + ten khop (Line (UMC204HD) <-> Speakers (UMC204HD)).
inline int findPairedDevice(const std::vector<DeviceInfo>& devs,int idx,bool wantInput){
 if(idx<0||idx>=(int)devs.size()) return -1;
 auto& src=devs[(size_t)idx];
 if(src.backend==BackendKind::Asio)
  return (wantInput?src.inputChannels:src.outputChannels)>0?idx:-1;
 int tokenMatch=-1,exact=-1;
 for(size_t i=0;i<devs.size();++i){auto&d=devs[i];
  if(d.backend!=src.backend) continue;
  if(wantInput?d.inputChannels<=0:d.outputChannels<=0) continue;
  if(d.name.equalsIgnoreCase(src.name)){if(exact>=0)return -1;exact=(int)i;continue;}
  if(sameDeviceName(d.name,src.name)){if(tokenMatch>=0)return -1;tokenMatch=(int)i;}}
 return exact>=0?exact:tokenMatch;
}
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
