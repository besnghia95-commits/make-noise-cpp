#include "AudioEngine.h"
#include <cmath>
#include <set>
namespace mn {

static std::set<juce::String> nameTokens(juce::String n){
 n=n.toLowerCase(); juce::String clean;
 for(auto c:n) clean+=juce::CharacterFunctions::isLetterOrDigit(c)?juce::String::charToString(c):" ";
 std::set<juce::String> out;
 for(auto& t:juce::StringArray::fromTokens(clean," ",""))
  if(t.length()>2&&t!="input"&&t!="output"&&t!="line"&&t!="mic"&&t!="microphone"&&t!="speakers"&&t!="speaker"&&t!="headphones"&&t!="device"&&t!="audio") out.insert(t);
 return out;
}
static bool sameDeviceName(const juce::String& a,const juce::String& b){
 if(a.equalsIgnoreCase(b)) return true;
 auto ta=nameTokens(a),tb=nameTokens(b);
 if(ta.empty()||tb.empty()) return true; // cannot prove different clock from name alone
 for(auto& t:ta) if(tb.count(t)) return true;
 return false;
}
AudioEngine::AudioEngine(){analyzer.prepare(48000);for(auto&e:spectrumEngines)e.prepare(48000);for(auto&e:tfEngines)e.prepare(48000);}
std::vector<DeviceInfo> AudioEngine::listAllDevices(){
 std::vector<DeviceInfo> all;
 std::unique_ptr<IAudioBackend> backends[]={makeWinMmBackend(),makeWasapiBackend(false),makeWasapiBackend(true),makeAsioBackend()};
 for(auto& b:backends){ if(!b) continue; auto list=b->listDevices(); all.insert(all.end(),list.begin(),list.end()); }
 return all;
}
juce::Result AudioEngine::open(const StreamConfig& cfg){
 close();
 if(cfg.input.backend!=cfg.output.backend) return juce::Result::fail(juce::String::fromUTF8("Chặn: thu/phát khác backend/clock"));
 if(cfg.input.backend==BackendKind::Asio&&cfg.input.id!=cfg.output.id) return juce::Result::fail(juce::String::fromUTF8("Chặn: ASIO thu/phát phải cùng driver/clock"));
 if(cfg.input.backend!=BackendKind::Asio&&!sameDeviceName(cfg.input.name,cfg.output.name)) return juce::Result::fail(juce::String::fromUTF8("Chặn: thu/phát khác thiết bị, khác clock (loopback yêu cầu cùng soundcard)"));
 config=cfg; analyzer.prepare(cfg.sampleRate); analyzer.clear(); for(auto&e:spectrumEngines)e.prepare(cfg.sampleRate);for(auto&e:tfEngines)e.prepare(cfg.sampleRate);
 switch(cfg.input.backend){
  case BackendKind::WinMM: backend=makeWinMmBackend(); break;
  case BackendKind::WasapiShared: backend=makeWasapiBackend(false); break;
  case BackendKind::WasapiExclusive: backend=makeWasapiBackend(true); break;
  case BackendKind::Asio: backend=makeAsioBackend(); break;
 }
 if(!backend) return juce::Result::fail(juce::String::fromUTF8("Backend không khả dụng trên hệ điều hành này"));
 auto r=backend->open(cfg,[this](auto* a,auto* b,auto* c,auto* d,int n,double t){process(a,b,c,d,n,t);});
 lastStatus=r.wasOk()?backend->status():r.getErrorMessage(); return r;
}
juce::Result AudioEngine::start(){ if(!backend) return juce::Result::fail(juce::String::fromUTF8("Chưa mở thiết bị"));
 auto r=backend->start(); meter.running=r.wasOk(); lastStatus=r.wasOk()?juce::String::fromUTF8("Đang chạy: ")+backend->status():r.getErrorMessage(); return r;}
void AudioEngine::stop(){ if(backend)backend->stop(); meter.running=false; pinkOn=false; lastStatus=juce::String::fromUTF8("Đã dừng (Pink tắt)"); }
void AudioEngine::close(){ stop(); if(backend){backend->close();backend.reset();} }
void AudioEngine::setPinkEnabled(bool on,double levelDbfs){
 pinkDb=juce::jlimit(-60.0,-6.0,levelDbfs); pinkOn=on;
 gen.levelDb=pinkDb.load(); gen.on=on; if(on){gen.reset();analyzer.clear();} }
juce::String AudioEngine::status() const{return backend?lastStatus+" | "+backend->status():lastStatus;}
void AudioEngine::process(const float* inL,const float* inR,float* outL,float* outR,int frames,double){
 float peakL=0,peakR=0; double sumL=0,sumR=0;
 bool on=pinkOn.load(); gen.on=on; gen.levelDb=pinkDb.load();
 float outPeakL=0,outPeakR=0;
 for(int i=0;i<frames;++i){
  peakL=juce::jmax(peakL,std::abs(inL[i])); peakR=juce::jmax(peakR,std::abs(inR[i]));
  sumL+=(double)inL[i]*inL[i]; sumR+=(double)inR[i]*inR[i];
  float s=on?gen.next(config.sampleRate):0.0f; int om=genOutMask.load();
  float gL=(float)std::pow(10.0,trimDb[0].load()/20.0),gR=(float)std::pow(10.0,trimDb[1].load()/20.0);
  outL[i]=((om&1)?s:0.0f)*gL; outR[i]=((om&2)?s:0.0f)*gR;
  if(loopbackOn.load()){outR[i]=s*gR;} // Make Noise Loopback: Ref phai la tin hieu phat goc
  outPeakL=juce::jmax(outPeakL,std::abs(outL[i])); outPeakR=juce::jmax(outPeakR,std::abs(outR[i]));
 }
 meter.inPeakL=peakL; meter.inPeakR=peakR;
 meter.inRmsL=(float)std::sqrt(sumL/juce::jmax(1,frames)); meter.inRmsR=(float)std::sqrt(sumR/juce::jmax(1,frames));
 meter.outPeakL=outPeakL; meter.outPeakR=outPeakR; meter.frames+=(uint64_t)frames; if(backend) meter.xruns.store(backend->xruns());
 {double xy=0,xx=0,yy=0;for(int i=0;i<frames;++i){xy+=(double)inL[i]*inR[i];xx+=(double)inL[i]*inL[i];yy+=(double)inR[i]*inR[i];}
  polCorr=(xx>1e-12&&yy>1e-12)?xy/std::sqrt(xx*yy):0;
  ring.push(inL,inR,frames); } // ring co dinh, khong cap phat trong callback
 analyzer.push(inL,inR,frames); // Mea=In1, Ref=In2
 for(int i=0;i<4;++i){spectrumEngines[i].push(tfSettings[i].specChan?inR:inL,frames);
  tfEngines[i].push(tfSettings[i].meaCh?inR:inL,tfSettings[i].refCh?inR:inL,frames);} // RTA tu In1 Mea
}
}
