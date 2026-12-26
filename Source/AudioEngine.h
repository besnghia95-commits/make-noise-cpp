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
 std::vector<float> scopeMea() const {for(int t=0;t<8;++t){unsigned a=scopeSeq.load(); if(a&1)continue;int idx=scopeIdx.load();int n=scopeCount.load();auto&b=scopeBufL[idx&1];auto out=std::vector<float>(b.begin(),b.begin()+juce::jmin(n,(int)b.size()));if(scopeSeq.load()==a)return out;}return {};} std::vector<float> scopeRef() const {for(int t=0;t<8;++t){unsigned a=scopeSeq.load(); if(a&1)continue;int idx=scopeIdx.load();int n=scopeCount.load();auto&b=scopeBufR[idx&1];auto out=std::vector<float>(b.begin(),b.begin()+juce::jmin(n,(int)b.size()));if(scopeSeq.load()==a)return out;}return {};} std::pair<std::vector<float>,std::vector<float>> scopePair() const {for(int t=0;t<8;++t){unsigned a=scopeSeq.load(); if(a&1)continue;int idx=scopeIdx.load();int n=scopeCount.load();auto&bl=scopeBufL[idx&1];auto&br=scopeBufR[idx&1];int m=juce::jmin(n,1024);auto o1=std::vector<float>(bl.begin(),bl.begin()+m);auto o2=std::vector<float>(br.begin(),br.begin()+m);if(scopeSeq.load()==a)return {o1,o2};}return {{},{}};}
 bool pinkEnabled() const {return pinkOn.load();}
 double pinkLevelDbfs() const {return pinkDb.load();}
 MeterState& meters(){return meter;}
 LoopbackResult analyzeLoopback(){return analyzer.analyze();}
 LoopbackResult goldenSelfTest(){return analyzer.goldenSelfTest();}
 struct TFSettings{double delayMs=0; int bandsPerOctave=6; int avgDepth=16; bool enabled=true; int meaCh=0,refCh=1,specBands=6; juce::String deviceId; juce::String specName; int specColor=0,specChan=0,specWeight=0,specAvg=4,specFft=8192;};
 TFSettings tfSettings[4];
 TFFrame tf(int idx=0){auto&st=tfSettings[idx&3]; return tfEngines[idx&3].compute(st.bandsPerOctave,st.delayMs,st.avgDepth);}
 juce::String tfGolden(){TFEngine e;e.prepare(48000);return juce::String(e.goldenSelfTest());}
 SpectrumFrame spectrum(int bandsPerOctave,int idx=0){auto fr=spectrumEngines[idx&3].compute(bandsPerOctave,tfSettings[idx&3].specFft);int w=tfSettings[idx&3].specWeight;if(w&&fr.valid)for(size_t i=0;i<fr.bandDb.size();++i){double a=SpectrumEngine::aWeightDb(fr.centerHz[i]);double c=SpectrumEngine::cWeightDb(fr.centerHz[i]);fr.bandDb[i]+=w==1?a:c;if(i<fr.peakDb.size())fr.peakDb[i]+=w==1?a:c;}return fr;}
 void resetSpectrumPeak(int idx=-1){if(idx>=0)spectrumEngines[idx&3].resetPeak();else for(auto&e:spectrumEngines)e.resetPeak();}
 juce::String spectrumGolden(){SpectrumEngine e;e.prepare(48000);return juce::String(e.goldenSelfTest());}
 juce::String status() const;
private:
 void process(const float*,const float*,float*,float*,int,double);
 std::unique_ptr<IAudioBackend> backend; StreamConfig config; MeterState meter;
 PinkNoise pink{42}; // mono, same sample L/R correlated
 std::atomic<bool> pinkOn{false}; std::atomic<int> genType{0}; std::atomic<double> genFreq{1000},genDb{-48},polCorr{0}; double genPhase=0; std::vector<float> scopeBufL[2]{{std::vector<float>(1024,0.0f)},{std::vector<float>(1024,0.0f)}}; std::vector<float> scopeBufR[2]{{std::vector<float>(1024,0.0f)},{std::vector<float>(1024,0.0f)}}; std::atomic<int> scopeCount{0},scopeIdx{0}; mutable std::atomic<unsigned> scopeSeq{0}; std::atomic<double> pinkDb{-48.0};
 LoopbackAnalyzer analyzer; SpectrumEngine spectrumEngines[4]; TFEngine tfEngines[4]; juce::String lastStatus{"Chưa mở thiết bị"};
};
}
