#pragma once
#include "AudioTypes.h"
#include "Backends.h"
#include "PinkNoise.h"
#include "LoopbackAnalyzer.h"
#include "SpectrumEngine.h"
#include "TFEngine.h"
namespace mn {
class AudioEngine{
public:
 AudioEngine();
 std::vector<DeviceInfo> listAllDevices();
 juce::Result open(const StreamConfig&);
 juce::Result start(); void stop(); void close();
 void setPinkEnabled(bool,double levelDbfs=-48.0);
 void setGenerator(int type,double freqHz,double levelDbfs){genType=type;genFreq=freqHz;genDb=levelDbfs;}
 int generatorType() const {return genType.load();}
 double polarityCorrelation() const {return polCorr.load();}
 std::vector<float> scopeMea() const {return scopeL;} std::vector<float> scopeRef() const {return scopeR;}
 bool pinkEnabled() const {return pinkOn.load();}
 double pinkLevelDbfs() const {return pinkDb.load();}
 MeterState& meters(){return meter;}
 LoopbackResult analyzeLoopback(){return analyzer.analyze();}
 LoopbackResult goldenSelfTest(){return analyzer.goldenSelfTest();}
 struct TFSettings{double delayMs=0; int bandsPerOctave=6; int avgDepth=16; bool enabled=true; int meaCh=0,refCh=1,specBands=6; juce::String deviceId;};
 TFSettings tfSettings[4];
 TFFrame tf(int idx=0){auto&st=tfSettings[idx&3]; return tfEngines[idx&3].compute(st.bandsPerOctave,st.delayMs,st.avgDepth);}
 juce::String tfGolden(){TFEngine e;e.prepare(48000);return juce::String(e.goldenSelfTest());}
 SpectrumFrame spectrum(int bandsPerOctave,int idx=0){return spectrumEngines[idx&3].compute(bandsPerOctave);}
 void resetSpectrumPeak(int idx=-1){if(idx>=0)spectrumEngines[idx&3].resetPeak();else for(auto&e:spectrumEngines)e.resetPeak();}
 juce::String spectrumGolden(){SpectrumEngine e;e.prepare(48000);return juce::String(e.goldenSelfTest());}
 juce::String status() const;
private:
 void process(const float*,const float*,float*,float*,int,double);
 std::unique_ptr<IAudioBackend> backend; StreamConfig config; MeterState meter;
 PinkNoise pink{42}; // mono, same sample L/R correlated
 std::atomic<bool> pinkOn{false}; std::atomic<int> genType{0}; std::atomic<double> genFreq{1000},genDb{-48},polCorr{0}; double genPhase=0; std::vector<float> scopeL,scopeR; std::atomic<double> pinkDb{-48.0};
 LoopbackAnalyzer analyzer; SpectrumEngine spectrumEngines[4]; TFEngine tfEngines[4]; juce::String lastStatus{"Chưa mở thiết bị"};
};
}
