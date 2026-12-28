#pragma once
#include <array>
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
 LiveIrResult liveIr(int idx=0);
 AudioEngine();
 std::vector<DeviceInfo> listAllDevices();
 juce::Result open(const StreamConfig&);
 juce::Result start(); void stop(); void close();
 void setPinkEnabled(bool,double levelDbfs=-48.0);
 // Kep moi tham so ngay o cua vao; doi loai khi dang phat thi giu
 // phat (tru sweep da xong: chi bat lai khi setPinkEnabled/reset,
 // process khong tu bat lai sweep).
 void setGenerator(int type,double freqHz,double levelDbfs){
   // Chi doi thong so, KHONG tu bat phat: doi loai/muc sau khi sweep
   // xong hay sau Stop khong duoc tu phat lai. Bat/tat duy nhat qua
   // setPinkEnabled (nut Play + canh bao muc o UI).
   gen.type=clampGenType(type);gen.freq=clampGenFreqHz(freqHz);
   gen.levelDb=clampGenLevelDb(levelDbfs);}
 int generatorType() const {return gen.type.load();}
 double generatorFreq() const {return gen.freq.load();}
 double generatorLevelDb() const {return gen.levelDb.load();}
 bool sweepFinished(){bool d=gen.sweepDone.exchange(false); return d;}
 void setWav(std::vector<float> s,double rate){gen.setWavData(std::move(s),rate);}
 ScopeRing& scopeRing(){return ring;}
 // Stereo that chi khi KHAI >=2 kenh VA callback bao >=2 kenh: khai
 // mono ma callback bao stereo (WASAPI nhan doi) van la mono, khai
 // stereo ma callback mono cung mono. Khong co Ref rieng thi
 // polarity/TF/analyzer khong duoc dung kenh nhan doi.
 bool inputIsMono() const{
   if(config.input.inputChannels<2) return backend!=nullptr||seenCallback.load();
   return seenCallback.load()&&actualInputChannels.load()<2;}
 int inputChannelsActual() const {return actualInputChannels.load();}
 double polarityCorrelation() const {return inputIsMono()?0.0:polCorr.load();}
 double lastCallbackTimestamp() const {return lastTimestamp.load();}
 uint64_t timestampXruns() const {return tsXruns.load();}
 std::pair<std::vector<float>,std::vector<float>> scopePair() const {return ring.window(1024,0.0,true);}
 bool pinkEnabled() const {return pinkOn.load();}
 // Chi push ring cho engine dang khai (mac dinh 1/1): callback ASIO
 // khong copy du lieu cho 4 Spectrum + 4 TF khi chi dung 1/1.
 void setActiveEngineCounts(int spec,int tf){
   specActive=juce::jlimit(0,4,spec); tfActive=juce::jlimit(0,4,tf);}
 void setGeneratorOutputMask(int m){genOutMask=m&3;}
 // Tick Use I-O that: kenh vao bo tick -> im lang vao meter/Spectrum/
 // TF/scope; kenh ra bo tick -> Generator khong ra kenh do.
 void setChannelUse(bool in0,bool in1,bool out0,bool out1){
   inUseMask=(in0?1:0)|(in1?2:0); outUseMask=(out0?1:0)|(out1?2:0);}
 int channelUseInMask() const {return inUseMask.load();}
 int channelUseOutMask() const {return outUseMask.load();}
 void setOutputTrimDb(int ch,double db){trimDb[ch&1]=clampTrimDb(db);}
 double outputTrimDb(int ch) const {return trimDb[ch&1].load();}
 void setLoopbackEnabled(bool on){loopbackOn=on;} bool loopbackEnabled() const {return loopbackOn.load();}
 int generatorOutputMask() const {return genOutMask.load();}
 double pinkLevelDbfs() const {return pinkDb.load();}
 MeterState& meters(){return meter;}
 LoopbackResult analyzeLoopback();
 LoopbackResult goldenSelfTest(){return analyzer.goldenSelfTest();}
 struct TFSettings{double delayMs=0; int bandsPerOctave=6; int phaseBandsPerOctave=12; int avgDepth=16; bool enabled=true; int meaCh=0,refCh=1,specBands=48; juce::String deviceId; juce::String specName; int specColor=0,specChan=0,specWeight=0,specAvg=4,specFft=8192; int tfTopMode=0;}; // tfTopMode: 0 Lin,1 Log,2 ETC theo tung TF engine
 TFSettings tfSettings[4];
 // TF chi hop le khi co 2 kenh vao that va Mea!=Ref; mono/Mea==Ref
 // tra frame invalid thay vi Mag 0dB/Coh 100% gia tao.
 bool tfUsable(int idx=0) const{
   auto&st=tfSettings[idx&3]; int mea=st.meaCh?1:0,ref=st.refCh?1:0;
   // TF live chi khi dang chay that, da co callback stereo, thiet bi
   // chua mat, va ca Mea lan Ref deu tick Use. Stop/Close/rut USB/
   // bo tick -> frame cu khong con usable (khong ve nhu live).
   return streamRunning.load()&&seenCallback.load()
     &&actualInputChannels.load()>=2&&!(backend&&backend->deviceLost())
     &&mea!=ref&&(inUseMask.load()>>mea&1)&&(inUseMask.load()>>ref&1);}
 // Doi cap kenh Mea/Ref: reset EMA TFEngine neu cap that su doi.
 void setTfChannels(int idx,int mea,int ref);
 void resetTfAverage(int idx){tfEngines[idx&3].reset();}
 TFFrame tf(int idx=0);
 void tfPair(int idx,TFFrame& mag,TFFrame& phase);
 juce::String tfGolden(){TFEngine e;e.prepare(48000);return juce::String(e.goldenSelfTest());}
 SpectrumFrame spectrum(int bandsPerOctave,int idx=0){auto fr=spectrumEngines[idx&3].compute(bandsPerOctave,tfSettings[idx&3].specFft);int w=tfSettings[idx&3].specWeight;if(w&&fr.valid)for(size_t i=0;i<fr.bandDb.size();++i){double a=SpectrumEngine::aWeightDb(fr.centerHz[i]);double c=SpectrumEngine::cWeightDb(fr.centerHz[i]);if(fr.bandDb[i]>-119.999)fr.bandDb[i]+=w==1?a:c;if(i<fr.peakDb.size()&&fr.peakDb[i]>-119.999)fr.peakDb[i]+=w==1?a:c; // sentinel -120 khong bi nang thanh nang luong}return fr;}
 void resetSpectrumPeak(int idx=-1){if(idx>=0)spectrumEngines[idx&3].resetPeak();else for(auto&e:spectrumEngines)e.resetPeak();}
 juce::String spectrumGolden(){SpectrumEngine e;e.prepare(48000);return juce::String(e.goldenSelfTest());}
 juce::String status() const;
 bool isOpen() const {return backend!=nullptr;}
 bool deviceLost() const {return backend&&backend->deviceLost();}
 const StreamConfig& openConfig() const {return config;}
private:
 friend bool audioBackendSelfTest(juce::String&);
 void process(const float*,const float*,float*,float*,int,double,int,bool discontinuity=false);
 std::unique_ptr<IAudioBackend> backend; StreamConfig config; MeterState meter;
 Generator gen; ScopeRing ring;
 std::atomic<bool> pinkOn{false}; std::atomic<double> polCorr{0};
 std::atomic<int> actualInputChannels{0}; std::atomic<bool> seenCallback{false};
 std::atomic<bool> streamRunning{false};
 std::atomic<int> inUseMask{3},outUseMask{3};
 std::atomic<uint64_t> tfGeneration{0}; uint64_t appliedTfGen=0; bool wasStereo=false;
 // Timestamp callback: ky vong don dieu theo frames block truoc;
 // lech lon/lui/NaN dem xrun rieng, khong chan audio.
 std::atomic<double> lastTimestamp{-1.0}; std::atomic<int> lastBlockFrames{0};
 std::atomic<uint64_t> tsXruns{0};
 std::atomic<double> pinkDb{-48.0}; std::atomic<int> genOutMask{3};
 std::atomic<double> trimDb[2]{{0.0},{0.0}}; std::atomic<bool> loopbackOn{false};
 std::atomic<int> specActive{1},tfActive{1}; double maskGainL=0,maskGainR=0;
 LoopbackAnalyzer analyzer; SpectrumEngine spectrumEngines[4]; TFEngine tfEngines[4]; juce::String lastStatus{juce::String::fromUTF8("Chưa mở thiết bị")};
 // Scratch sanitize khi block vao co NaN/inf: chi callback dung,
 // khong cap phat; block sach di thang con tro goc nhu cu.
 std::array<float,8192> cleanL{},cleanR{};
};
bool audioBackendSelfTest(juce::String& log);
}
