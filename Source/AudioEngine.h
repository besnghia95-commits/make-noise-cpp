#pragma once
#include "AudioTypes.h"
#include "Backends.h"
#include "PinkNoise.h"
#include "Stage5.h"
#include "LoopbackAnalyzer.h"
#include "SpectrumEngine.h"
#include "TFEngine.h"
#include "LiveIR.h"
namespace mn {
class AudioEngine{
public:
 LiveIrResult liveIr(int idx=0){return tfEngines[idx&3].liveIr();}
 AudioEngine();
 std::vector<DeviceInfo> listAllDevices();
 juce::Result open(const StreamConfig&);
 juce::Result start(); void stop(); void close();
 void setPinkEnabled(bool,double levelDbfs=-48.0);
 void setGenerator(int type,double freqHz,double levelDbfs){
   gen.type=type;gen.freq=freqHz;gen.levelDb=levelDbfs;}
 int generatorType() const {return gen.type.load();}
 double generatorFreq() const {return gen.freq.load();}
 double generatorLevelDb() const {return gen.levelDb.load();}
 bool sweepFinished(){bool d=gen.sweepDone.load(); if(d)gen.sweepDone=false; return d;}
 void setWav(std::vector<float> s,double rate){gen.wav=std::move(s);gen.wavRate=rate;
   double e=0; for(auto v:gen.wav)e+=(double)v*v;
   gen.wavNorm=(e>0&&!gen.wav.empty())?1.0/std::sqrt(e/gen.wav.size()):1.0; gen.wavPos=0;}
 ScopeRing& scopeRing(){return ring;}
 double polarityCorrelation() const {return polCorr.load();}
 std::pair<std::vector<float>,std::vector<float>> scopePair() const {return ring.window(1024,0.0,true);}
 bool pinkEnabled() const {return pinkOn.load();}
 // Chi push ring cho engine dang khai (mac dinh 1/1): callback ASIO
 // khong copy du lieu cho 4 Spectrum + 4 TF khi chi dung 1/1.
 void setActiveEngineCounts(int spec,int tf){
   specActive=juce::jlimit(0,4,spec); tfActive=juce::jlimit(0,4,tf);}
 void setGeneratorOutputMask(int m){genOutMask=m&3;}
 void setOutputTrimDb(int ch,double db){trimDb[ch&1]=juce::jlimit(-24.0,24.0,db);}
 double outputTrimDb(int ch) const {return trimDb[ch&1].load();}
 void setLoopbackEnabled(bool on){loopbackOn=on;} bool loopbackEnabled() const {return loopbackOn.load();}
 int generatorOutputMask() const {return genOutMask.load();}
 double pinkLevelDbfs() const {return pinkDb.load();}
 MeterState& meters(){return meter;}
 LoopbackResult analyzeLoopback(){return analyzer.analyze();}
 LoopbackResult goldenSelfTest(){return analyzer.goldenSelfTest();}
 struct TFSettings{double delayMs=0; int bandsPerOctave=6; int phaseBandsPerOctave=12; int avgDepth=16; bool enabled=true; int meaCh=0,refCh=1,specBands=48; juce::String deviceId; juce::String specName; int specColor=0,specChan=0,specWeight=0,specAvg=4,specFft=8192; int tfTopMode=0;}; // tfTopMode: 0 Lin,1 Log,2 ETC theo tung TF engine
 TFSettings tfSettings[4];
 TFFrame tf(int idx=0){auto&st=tfSettings[idx&3]; return tfEngines[idx&3].compute(st.bandsPerOctave,st.delayMs,st.avgDepth);}
 void tfPair(int idx,TFFrame& mag,TFFrame& phase){auto&st=tfSettings[idx&3]; tfEngines[idx&3].computePair(st.bandsPerOctave,st.phaseBandsPerOctave,st.delayMs,st.avgDepth,mag,phase);}
 juce::String tfGolden(){TFEngine e;e.prepare(48000);return juce::String(e.goldenSelfTest());}
 SpectrumFrame spectrum(int bandsPerOctave,int idx=0){auto fr=spectrumEngines[idx&3].compute(bandsPerOctave,tfSettings[idx&3].specFft);int w=tfSettings[idx&3].specWeight;if(w&&fr.valid)for(size_t i=0;i<fr.bandDb.size();++i){double a=SpectrumEngine::aWeightDb(fr.centerHz[i]);double c=SpectrumEngine::cWeightDb(fr.centerHz[i]);fr.bandDb[i]+=w==1?a:c;if(i<fr.peakDb.size())fr.peakDb[i]+=w==1?a:c;}return fr;}
 void resetSpectrumPeak(int idx=-1){if(idx>=0)spectrumEngines[idx&3].resetPeak();else for(auto&e:spectrumEngines)e.resetPeak();}
 juce::String spectrumGolden(){SpectrumEngine e;e.prepare(48000);return juce::String(e.goldenSelfTest());}
 juce::String status() const;
 bool isOpen() const {return backend!=nullptr;}
 bool deviceLost() const {return backend&&backend->deviceLost();}
 const StreamConfig& openConfig() const {return config;}
private:
 void process(const float*,const float*,float*,float*,int,double);
 std::unique_ptr<IAudioBackend> backend; StreamConfig config; MeterState meter;
 Generator gen; ScopeRing ring;
 std::atomic<bool> pinkOn{false}; std::atomic<double> polCorr{0};
 std::atomic<double> pinkDb{-48.0}; std::atomic<int> genOutMask{3};
 std::atomic<double> trimDb[2]{{0.0},{0.0}}; std::atomic<bool> loopbackOn{false};
 std::atomic<int> specActive{1},tfActive{1}; double maskGainL=0,maskGainR=0;
 LoopbackAnalyzer analyzer; SpectrumEngine spectrumEngines[4]; TFEngine tfEngines[4]; juce::String lastStatus{juce::String::fromUTF8("Chưa mở thiết bị")};
};
bool audioBackendSelfTest(juce::String& log);
}
