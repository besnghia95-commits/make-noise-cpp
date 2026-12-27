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
 std::vector<int> sampleRates; juce::String note;
 // Danh tinh vat ly manh (WASAPI DEVPKEY_Device_Parent). WinMM
 // wMid/wPid chi la hang/model nen KHONG ghi vao day: hai chiec cung
 // model trung identity se ghep nham clock. Khong co identity manh
 // thi ghep bang ten model + chan mo ho trong danh sach that.
 juce::String identity; };

inline std::set<juce::String> deviceNameTokens(juce::String n){
 n=n.toLowerCase(); juce::String clean;
 for(auto c:n) clean+=juce::CharacterFunctions::isLetterOrDigit(c)?juce::String::charToString(c):" ";
 std::set<juce::String> out;
 for(auto& t:juce::StringArray::fromTokens(clean," ","")){
  static const char* genericTokens[]={"headset","input","output","line","mic","microphone","speakers","speaker","headphones","device","audio","wave","usb","hd","192k","192khz","96k","96khz","48k","48khz","44k","sound","card","interface","digital","analog","stereo","mono","pro","plus","mini","usb2","usb3"};
  bool bad=false; for(auto g:genericTokens) if(t==g) bad=true;
  if(t.length()>=2&&!bad) out.insert(t);}
 return out;
}
inline int findPairedDevice(const std::vector<DeviceInfo>&,int,bool);
inline bool sameDeviceName(const juce::String& a,const juce::String& b){
 if(a.equalsIgnoreCase(b)) return true;
 auto ta=deviceNameTokens(a),tb=deviceNameTokens(b);
 if(ta.empty()||tb.empty()) return false;
 // Mot token hang chung (Behringer, Focusrite...) khong chung minh cung
 // model/clock. Can >=2 token khop, hoac 1 token model co chu so
 // (UMC204HD). Ten WinMM cat: XS khop + SoundCar tien to SoundCard = 2.
 // Hai model khac nhau cung hang (Scarlett 2i2 / 4i4) khong ghep du
 // trung token hang+dong: token co chu so phai trung nhau.
 auto modelTokens=[](const std::set<juce::String>& ts){std::set<juce::String> m;
  for(auto& t:ts){bool d=false;for(auto c:t)if(juce::CharacterFunctions::isDigit(c))d=true;
   if(d)m.insert(t);}return m;};
 auto ma=modelTokens(ta),mb=modelTokens(tb);
 if(!ma.empty()&&!mb.empty()){bool common=false;
  for(auto& t:ma)if(mb.count(t))common=true;
  if(!common)return false;}
 int matches=0; bool modelToken=false;
 for(auto& t:ta){
  bool hit=tb.count(t)>0;
  if(!hit) for(auto& u:tb){auto sh=t.length()<u.length()?t:u;auto lo=t.length()<u.length()?u:t;
   if(sh.length()>=4&&lo.startsWith(sh)){hit=true;break;}}
  if(hit){++matches;
   bool digit=false; for(auto c:t) if(juce::CharacterFunctions::isDigit(c)) digit=true;
   if(digit&&t.length()>=4) modelToken=true;}}
 return matches>=2||modelToken;
}
inline bool samePhysicalDevice(const DeviceInfo& a,const DeviceInfo& b){
 if(a.backend!=b.backend) return false;
 if(a.backend==BackendKind::Asio) return a.id==b.id;
 if(a.identity.isNotEmpty()&&b.identity.isNotEmpty()) return a.identity==b.identity;
 return sameDeviceName(a.name,b.name);
}
// Kiem tra cap chon tay trong danh sach that: mo ho (hai ung vien cung
// khop) hoac khac identity/clock deu bi chan ngay o open(), khong chi
// o ghep tu dong.
inline bool validateDevicePair(const std::vector<DeviceInfo>& devs,
                               const DeviceInfo& in,const DeviceInfo& out){
 if(in.backend!=out.backend) return false;
 if(in.backend==BackendKind::Asio) return in.id==out.id;
 if(!samePhysicalDevice(in,out)) return false;
 int inIdx=-1,outIdx=-1;
 for(size_t i=0;i<devs.size();++i){
  if(devs[i].id==in.id&&devs[i].backend==in.backend) inIdx=(int)i;
  if(devs[i].id==out.id&&devs[i].backend==out.backend) outIdx=(int)i;}
 if(inIdx<0||outIdx<0) return false; // da rut/doi id: khong mo doan, bao lam moi
 return findPairedDevice(devs,inIdx,false)==outIdx
     && findPairedDevice(devs,outIdx,true)==inIdx;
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
  if(src.identity.isNotEmpty()&&d.identity.isNotEmpty()){
   if(d.identity==src.identity){if(exact>=0)return -1;exact=(int)i;}
   continue;}
  if(d.name.equalsIgnoreCase(src.name)){if(exact>=0)return -1;exact=(int)i;continue;}
  if(sameDeviceName(d.name,src.name)){if(tokenMatch>=0)return -1;tokenMatch=(int)i;}}
 return exact>=0?exact:tokenMatch;
}
// Mask chuan theo so kenh (bit SPEAKER_*): 1 FC, 2 FL|FR,
 // 4 FL|FR|BL|BR, 6 5.1, 8 7.1. Mask chi FL|FR cho >2 kenh bi
 // Exclusive tu choi / lech kenh Mea-Ref.
inline unsigned channelMaskForChannels(int channels){
 switch(channels){
  case 1:return 0x4u;                 // FRONT_CENTER
  case 2:return 0x1u|0x2u;            // FL|FR
  case 3:return 0x1u|0x2u|0x4u;
  case 4:return 0x1u|0x2u|0x10u|0x20u; // FL|FR|BL|BR
  case 5:return 0x1u|0x2u|0x4u|0x10u|0x20u;
  case 6:return 0x1u|0x2u|0x4u|0x8u|0x10u|0x20u; // +LFE
  case 7:return 0x1u|0x2u|0x4u|0x8u|0x200u|0x400u|0x10u;
  default:return 0x1u|0x2u|0x4u|0x8u|0x10u|0x20u|0x200u|0x400u; // 7.1
 }}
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
