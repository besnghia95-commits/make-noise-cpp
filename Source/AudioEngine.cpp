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
 if(cfg.input.backend!=cfg.output.backend) return juce::Result::fail("Chặn: thu/phát khác backend/clock");
 if(cfg.input.backend==BackendKind::Asio&&cfg.input.id!=cfg.output.id) return juce::Result::fail("Chặn: ASIO thu/phát phải cùng driver/clock");
 if(cfg.input.backend!=BackendKind::Asio&&!sameDeviceName(cfg.input.name,cfg.output.name)) return juce::Result::fail("Chặn: thu/phát khác thiết bị, khác clock (loopback GĐ1 yêu cầu cùng soundcard)");
 config=cfg; analyzer.prepare(cfg.sampleRate); analyzer.clear(); for(auto&e:spectrumEngines)e.prepare(cfg.sampleRate);for(auto&e:tfEngines)e.prepare(cfg.sampleRate);
 switch(cfg.input.backend){
  case BackendKind::WinMM: backend=makeWinMmBackend(); break;
  case BackendKind::WasapiShared: backend=makeWasapiBackend(false); break;
  case BackendKind::WasapiExclusive: backend=makeWasapiBackend(true); break;
  case BackendKind::Asio: backend=makeAsioBackend(); break;
 }
 if(!backend) return juce::Result::fail("Backend không khả dụng trên hệ điều hành này");
 auto r=backend->open(cfg,[this](auto* a,auto* b,auto* c,auto* d,int n,double t){process(a,b,c,d,n,t);});
 lastStatus=r.wasOk()?backend->status():r.getErrorMessage(); return r;
}
juce::Result AudioEngine::start(){ if(!backend) return juce::Result::fail("Chưa mở thiết bị");
 auto r=backend->start(); meter.running=r.wasOk(); lastStatus=r.wasOk()?"Đang chạy: "+backend->status():r.getErrorMessage(); return r;}
void AudioEngine::stop(){ if(backend)backend->stop(); meter.running=false; pinkOn=false; lastStatus="Đã dừng (Pink tắt)"; }
void AudioEngine::close(){ stop(); if(backend){backend->close();backend.reset();} }
void AudioEngine::setPinkEnabled(bool on,double levelDbfs){
 pinkDb=juce::jlimit(-60.0,-12.0,levelDbfs); pinkOn=on; if(on){pink.reset(42);analyzer.clear();} }
juce::String AudioEngine::status() const{return backend?lastStatus+" | "+backend->status():lastStatus;}
void AudioEngine::process(const float* inL,const float* inR,float* outL,float* outR,int frames,double){
 float peakL=0,peakR=0; double sumL=0,sumR=0;
 // PinkNoise::next RMS approx 0.33, scale to requested RMS dBFS.
 float gain=dbToGain(pinkDb.load())/0.33f; bool on=pinkOn.load();
 float outPeakL=0,outPeakR=0;
 for(int i=0;i<frames;++i){
  peakL=juce::jmax(peakL,std::abs(inL[i])); peakR=juce::jmax(peakR,std::abs(inR[i]));
  sumL+=(double)inL[i]*inL[i]; sumR+=(double)inR[i]*inR[i];
  float s=0.0f;
  if(on){int gt=genType.load(); double g=dbToGain(genDb.load());
   if(gt==0) s=juce::jlimit(-0.99f,0.99f,pink.next()*gain);
   else if(gt==1){s=(float)(std::sin(genPhase)*g); genPhase+=2*3.141592653589793*genFreq.load()/config.sampleRate; if(genPhase>6.283185307)genPhase-=6.283185307;}
   else if(gt==2){s=(float)((std::sin(genPhase)>=0?1:-1)*g*0.7); genPhase+=2*3.141592653589793*genFreq.load()/config.sampleRate; if(genPhase>6.283185307)genPhase-=6.283185307;}
   else if(gt==3){double f=20*std::pow(1000.0,std::fmod(genPhase,10.0)/10.0); s=(float)(std::sin(2*3.141592653589793*f*genPhase)*g); genPhase+=1.0/config.sampleRate;}
  } outL[i]=s; outR[i]=s; // identical L/R
  outPeakL=juce::jmax(outPeakL,std::abs(outL[i])); outPeakR=juce::jmax(outPeakR,std::abs(outR[i]));
 }
 meter.inPeakL=peakL; meter.inPeakR=peakR;
 meter.inRmsL=(float)std::sqrt(sumL/juce::jmax(1,frames)); meter.inRmsR=(float)std::sqrt(sumR/juce::jmax(1,frames));
 meter.outPeakL=outPeakL; meter.outPeakR=outPeakR; meter.frames+=(uint64_t)frames; if(backend) meter.xruns.store(backend->xruns());
 {double xy=0,xx=0,yy=0;for(int i=0;i<frames;++i){xy+=(double)inL[i]*inR[i];xx+=(double)inL[i]*inL[i];yy+=(double)inR[i]*inR[i];}
  polCorr=(xx>1e-12&&yy>1e-12)?xy/std::sqrt(xx*yy):0;
  int sn=std::min(frames,1024); scopeSeq.fetch_add(1); int nxt=(scopeIdx.load()+1)&1; for(int i=0;i<sn;++i){scopeBufL[nxt][(size_t)i]=inL[i];scopeBufR[nxt][(size_t)i]=inR[i];} scopeCount.store(sn); scopeIdx.store(nxt); scopeSeq.fetch_add(1);}
 analyzer.push(inL,inR,frames); // Mea=In1, Ref=In2
 for(int i=0;i<4;++i){spectrumEngines[i].push(tfSettings[i].specChan?inR:inL,frames);
  tfEngines[i].push(tfSettings[i].meaCh?inR:inL,tfSettings[i].refCh?inR:inL,frames);} // RTA tu In1 Mea
}
}
