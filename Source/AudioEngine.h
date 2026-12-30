#pragma once
#include <array>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include "AudioTypes.h"
#include "Backends.h"
#include "PinkNoise.h"
#include "Stage5.h"
#include "LoopbackAnalyzer.h"
#include "SpectrumEngine.h"
#include "TFEngine.h"
#include "LiveIR.h"
namespace mn {
// Tran mau vao truoc meter/ring/FFT/TF/analyzer/ghi Sweep: float
// ASIO/WASAPI co the vuot 1.0 hop le (headroom), nhung mau huu han
// cuc lon (1e30, driver loi) qua sanitizeSample (chi NaN/inf->0)
// se lam tran FFT float, EMA TF/Spectrum hong vinh vien va RMS
// meter vo nghia. Kep +/-4 (+12 dBFS) giu headroom that, chan
// huge-finite; NaN/inf thanh 0 nhu sanitizeSample.
inline constexpr float kMaxInputSample=4.0f;
inline float clampInputSample(float v){
 return std::isfinite(v)?juce::jlimit(-kMaxInputSample,kMaxInputSample,v):0.0f;}
inline bool inputSampleBad(float v){
 return !std::isfinite(v)||std::abs(v)>kMaxInputSample;}
class AudioEngine{
public:
 LiveIrResult liveIr(int idx=0);
 AudioEngine();
 // Huy engine trong khi thread phan tich dang chay: danh dau het
 // song, cho analyze xong roi moi dong backend/huy member. Caller
 // van phai giu engine song toi khi vao duoc ham (SafePointer o
 // Main) hoac dung analyzeLoopbackAsync (giu analyzer song bang
 // shared_ptr, khong cham this sau khi khoi dong thread).
 ~AudioEngine();
 AudioEngine(const AudioEngine&)=delete;
 AudioEngine& operator=(const AudioEngine&)=delete;
 std::vector<DeviceInfo> listAllDevices();
 juce::Result open(const StreamConfig&);
 juce::Result start(); void stop(); void close();
 void setPinkEnabled(bool,double levelDbfs=-48.0);
 // Kep moi tham so ngay o cua vao; doi loai khi dang phat thi giu
 // phat (tru sweep da xong: chi bat lai khi setPinkEnabled/reset,
 // process khong tu bat lai sweep).
 void setGenerator(int type,double freqHz,double levelDbfs,
                   bool keepHold=false){
   // Chi doi thong so, KHONG tu bat phat: doi loai/muc sau khi sweep
   // xong hay sau Stop khong duoc tu phat lai. Bat/tat duy nhat qua
   // setPinkEnabled (nut Play + canh bao muc o UI).
   // keepHold=true: duong cho canh bao xac nhan, RMS dang phat giu
   // nguyen tran hold cu, khong tu nang len truoc khi anh xac nhan.
   double req=clampGenLevelDb(levelDbfs);
   // Doi loai/tan so/muc yeu cau giua luot ghi Sweep: ban ghi cu
   // stale, huy ngay o UI thread (callback cung kiem snapshot).
   if(recording.load()&&(clampGenType(type)!=recGenType.load()
      ||std::abs(clampGenFreqHz(freqHz)-recGenFreq.load())>0.01
      ||std::abs(req-recGenLevelDb.load())>0.01))
     invalidateSweepRecord(4);
   if(keepHold)captureGenHoldOutput();
   // Chi chinh muc tay CUNG loai (o muc/applyGen) moi duoc keo tran
   // hold theo; doi loai kem muc yeu cau khac (nap WAV crest thap
   // yeu cau 0 khi dang phat Pink -30) khong phai xac nhan tang
   // tieng: hold giu tran phien cu toi Play/xac nhan/chinh tay.
   bool manualStep=clampGenType(type)==gen.type.load();
   bool manualChanged=manualStep&&genHoldRmsDb.load()<1e8
    &&std::abs(req-genHoldRequestedDb.load())>0.01;
   noteExplicitGenLevel(req,clampGenType(type),keepHold,manualStep);
   gen.type=clampGenType(type);gen.freq=clampGenFreqHz(freqHz);
   genRequestedLevelDb=req;
   applyGenLevel();
   if(!keepHold&&manualChanged)refreshGenHoldOutput(clampGenType(type));}
 // API doi muc rieng: +/-/sua o khi dang phat chi fade gain, khong
 // reset, khong epoch moi, va sau sweep xong KHONG tu phat lai.
 double setGeneratorLevel(double levelDbfs){
   double req=clampGenLevelDb(levelDbfs);
   if(recording.load()&&std::abs(req-recGenLevelDb.load())>0.01)
     invalidateSweepRecord(4);
   noteExplicitGenLevel(req,gen.type.load(),false,true);
   genRequestedLevelDb=req;
   applyGenLevel(); refreshGenHoldOutput(gen.type.load());
   return genRequestedLevelDb.load();}
 // Nap WAV crest thap hon khi dang phat: giu tran RMS cua phien phat,
 // khong tu tang tieng. Anh chinh muc tay tung buoc thi tran hold di
 // theo muc tay do (khong ket o muc cu roi nhay khi xac nhan); Play
 // moi/Pink -24 da xac nhan/xac nhan canh bao moi go hold han.
 void releaseGeneratorHold(){clearGenHold();applyGenLevel();}
 // Xac nhan canh bao/Pink -24: dat muc moi VA go hold trong mot lan
 // ap duy nhat, khong lo muc yeu cau cu (0) giua release va set.
 void setGeneratorAndReleaseHold(int type,double freqHz,double levelDbfs){
   if(recording.load()&&(clampGenType(type)!=recGenType.load()
      ||std::abs(clampGenFreqHz(freqHz)-recGenFreq.load())>0.01
      ||std::abs(clampGenLevelDb(levelDbfs)-recGenLevelDb.load())>0.01))
     invalidateSweepRecord(4);
   gen.type=clampGenType(type);gen.freq=clampGenFreqHz(freqHz);
   genRequestedLevelDb=clampGenLevelDb(levelDbfs);
   clearGenHold();applyGenLevel();}
 bool generatorHoldActive() const {return genHoldRmsDb.load()<1e8
   ||genHoldOutputDb.load()<1e8;}
 double generatorHoldDb() const {return genHoldRmsDb.load();}
 double generatorHoldOutputDb() const {return genHoldOutputDb.load();}
 double generatorEffectiveTrimDb(double trimDb) const {
   return effectiveTrimDbForActualRmsCapped(gen.levelDb.load(),
     generatorTrimCrestDb(),trimDb,genHoldOutputDb.load());}
 uint64_t wavGeneration() const {return gen.wavGen.load();}
 double crestDbForType(int t) const {return gen.crestForType(t);}
 uint64_t generatorEpoch() const {return genEpoch.load();}
 int generatorType() const {return gen.type.load();}
 double generatorFreq() const {return gen.freq.load();}
 double generatorLevelDb() const {return gen.levelDb.load();} // RMS that
 double generatorRequestedLevelDb() const {return genRequestedLevelDb.load();}
 double generatorCrestDb() const {return crestDbForType(gen.type.load());}
 // Trung thuc capped: applyGenLevel da kep gen.levelDb truoc callback
 // nen Stage5::levelCappedByCrest() mot minh se false du muc yeu cau
 // vuot tran. Wrapper xet muc yeu cau so tran -0,1-crest cua loai
 // hien tai, cong co callback (caller ghi thang levelDb). Doc lai
 // type sau requested de tranh ghep type cu/muc moi khi doi loai
 // dong thoi; toi da 4 vong, van doi thi lay snapshot cuoi.
 bool levelCappedByCrest() const {
   if(gen.levelCappedByCrest())return true;
   for(int i=0;i<4;++i){
     int t=gen.type.load();
     double req=genRequestedLevelDb.load();
     if(gen.type.load()==t)
       return req>-0.1-crestDbForType(t)+0.01;
   }
   return genRequestedLevelDb.load()>-0.1-generatorCrestDb()+0.01;}
 // Crest tran Trim DUNG CHUNG callback + UI: lon hon giua ban WAV
 // cached dang phat that va loai sap chuyen. UI dung crestDbForType
 // (WAV moi nap crest thap) rieng thi nhan/canh bao/xac nhan Trim
 // lech callback dang tran theo cached crest cao (Electro v7).
 double generatorTrimCrestDbForType(int t) const {
   // Dang phat/con fade: max cached+dich. Da tat han: crest dich
   // that (WAV moi nap crest thap), khong an tran xac nhan cu.
   return genTrimCrestDbForState(gen.activeCachedCrestDb(),
       crestDbForType(t),(pinkOn.load()&&gen.on.load())||gen.audible());}
 double generatorTrimCrestDb() const {
   return generatorTrimCrestDbForType(gen.type.load());}
 // Crest canh bao Play/tran xac nhan: crest DICH that, ke ca dang
 // fade ban cu crest cao hay callback dung (audible treo). Khong
 // dung crest Trim max o tren cho canh bao (Electro v9).
 double generatorWarningCrestDbForType(int t) const {
   return genWarningCrestDb(crestDbForType(t));}
 // Crest ban dang nghe that (cached callback) de xet dau ra hien
 // tai/crosses; tat han thi crest loai hien tai.
 double generatorActiveCrestDb() const {
   return (pinkEnabled()||gen.audible())
       ?gen.activeCachedCrestDb():crestDbForType(gen.type.load());}
 // Chi bao sweep xong cua dung epoch dang cho: Play moi/Stop sau khi
 // sweep xong tang epoch nen timer cu khong tat duoc luot phat moi.
 struct SweepRecord{std::vector<float> mea,ref;int count=0;double sampleRate=48000;int engine=0;bool valid=false;double meaRmsDb=-120,refRmsDb=-120;juce::String error;uint64_t generation=0;bool stale=false;};
 // Ghi Mea/Ref Quet 10s: cap phat truoc o UI thread (12s), callback
 // chi ghi mau+tang count, khong cap phat/khoa/UI/file.
 // Huy luot ghi dang chay vi stale (discontinuity/bo Use/mat thiet
 // bi/doi Generator/view/mau khong huu han): recording tat ngay,
 // stopSweepRecord tra valid=false+stale+ly do, khong Capture duoc.
 // reason: 1 discontinuity,2 bo Use/thieu kenh,3 mat thiet bi,
 // 4 doi Generator/view,5 mau NaN/inf. Goi duoc tu UI lan callback
 // (chi ghi atomic, khong khoa/cap phat).
 void invalidateSweepRecord(int reason=4){
   if(!recording.load())return;
   int none=0;recInvalidReason.compare_exchange_strong(none,reason);
   // Tang generation TRUOC khi tat recording: callback dang ghi
   // chunk cu thay generation lech thi khong publish recCount vao
   // head cua luot moi; stop/cancel cho recInFlight roi moi doc.
   recGeneration.fetch_add(1,std::memory_order_release);
   recording=false;}
 uint64_t sweepRecordGeneration() const {return recGeneration.load();}
 bool startSweepRecord(int idx){cancelSweepRecord();syncTfMirror();syncConfigMirror();auto&st=tfSettings[idx&3];
  recMeaCh=st.meaCh;recRefCh=st.refCh;recEngine=idx&3;
  double sr=config.sampleRate;recSampleRate=sr;
  // Chi ghi khi engine dang chay that va thiet bi chua mat: ghi
  // truoc Run/Play-before-Run khong tao ban ghi stale ngay tu dau.
  if(!streamRunning.load()||deviceLost()
   ||!std::isfinite(sr)||sr<8000||sr>384000||recMeaCh<0||recMeaCh>7||recRefCh<0||recRefCh>7||recMeaCh==recRefCh||recMeaCh>=actualInputChannels.load()||recRefCh>=actualInputChannels.load()
   ||!(channelPresentMask.load()>>recMeaCh&1)||!(channelPresentMask.load()>>recRefCh&1)
   ||!(inUseMask.load()>>recMeaCh&1)||!(inUseMask.load()>>recRefCh&1)){recording=false;recCount=0;return false;}
  recMea.assign((size_t)(12*sr),0.0f);recRef.assign((size_t)(12*sr),0.0f);
  recGenType=gen.type.load();recGenFreq=gen.freq.load();
  recGenLevelDb=genRequestedLevelDb.load();recWavGen=gen.wavGen.load();
  recStreamGen=streamGen.load();recInvalidReason=0;
  recTrimDb[0]=trimDb[0].load();recTrimDb[1]=trimDb[1].load();
  recGenOutMask=genOutMask.load();recOutUseMask=outUseMask.load();
  recLoopbackOn=loopbackOn.load();
  // Moc timestamp block ke tiep ky vong: callback cu bi tre (da
  // vao ham truoc khi start nhung chua claim ghi) mang timestamp
  // cu hon moc nay thi bi bo, khong ghi vao head luot moi.
  recStartNextTimestamp=lastTimestamp.load()>=0
    ?lastTimestamp.load()+(double)lastBlockFrames.load()/sr:-1.0;
  recCount=0;
  recGeneration.fetch_add(1,std::memory_order_release);
  recording=true;return true;}
 void cancelSweepRecord(){recGeneration.fetch_add(1,std::memory_order_release);
  recording=false;while(recInFlight.load()>0)std::this_thread::yield();recCount=0;recInvalidReason=0;}
 SweepRecord stopSweepRecord(){recGeneration.fetch_add(1,std::memory_order_release);
  recording=false;while(recInFlight.load()>0)std::this_thread::yield();SweepRecord r;
  r.count=recCount.load();r.sampleRate=recSampleRate;r.engine=recEngine;
  r.generation=recGeneration.load();
  r.mea.assign(recMea.begin(),recMea.begin()+juce::jmin(r.count,(int)recMea.size()));
  r.ref.assign(recRef.begin(),recRef.begin()+juce::jmin(r.count,(int)recRef.size()));
  // RMS khong huu han (mau NaN/inf lot vao ban ghi) khong bao gio
  // valid: NaN<-70 la false nen ban cu roi xuong valid=true.
  bool finite=true;
  auto rms=[&](std::vector<float>&v){double e=0;for(float x:v){if(inputSampleBad(x))finite=false;else e+=(double)x*x;}
   return v.empty()?-120.0:10*std::log10(juce::jmax(1e-12,e/(double)v.size()));};
  r.meaRmsDb=rms(r.mea);r.refRmsDb=rms(r.ref);
  int reason=recInvalidReason.load();recInvalidReason=0;
  if(reason!=0){r.stale=true;
   r.error=juce::String::fromUTF8(reason==1?"Ghi Sweep bị hủy: mất mẫu/discontinuity giữa lượt — không Capture"
     :reason==2?"Ghi Sweep bị hủy: bỏ tick Use/thiếu kênh Mea/Ref giữa lượt — không Capture"
     :reason==3?"Ghi Sweep bị hủy: thiết bị mất kết nối giữa lượt — không Capture"
     :reason==5?"Ghi Sweep bị hủy: mẫu Mea/Ref không hữu hạn (NaN/inf) — không Capture"
     :"Ghi Sweep bị hủy: đổi Generator/view giữa lượt (stale) — không Capture");}
  else if(!finite||!std::isfinite(r.meaRmsDb)||!std::isfinite(r.refRmsDb))
   r.error=juce::String::fromUTF8("Mẫu ghi Mea/Ref không hữu hạn (NaN/inf) — không Capture");
  else if(r.count<(int)(10*r.sampleRate))r.error=juce::String::fromUTF8("Thiếu mẫu ghi Mea/Ref");
  else if(r.refRmsDb<-60)r.error=juce::String::fromUTF8("Ref dưới -60 dBFS");
  else if(r.meaRmsDb<-70)r.error=juce::String::fromUTF8("Mea dưới -70 dBFS");
  else r.valid=true; return r;}
 bool sweepRecording() const {return recording.load();}
 bool sweepFinished(){
   if(!gen.sweepDone.load()||gen.on.load()||!pinkOn.load())return false;
   if(gen.sweepDoneEpoch.load()!=genEpoch.load())return false;
   gen.sweepDone=false; gen.sweepDoneEpoch=0;
   pinkOn=false; genEpoch.fetch_add(1); return true;}
 void setWav(std::vector<float> s,double rate){
   // Nap WAV moi giua luot ghi Sweep: ban ghi cu stale.
   if(recording.load())invalidateSweepRecord(4);
   bool wasOn=pinkOn.load()&&gen.on.load(); double oldRms=gen.levelDb.load();
   if(wasOn)captureGenHoldOutput(); // khoa dau ra truoc khi crest doi
   gen.setWavData(std::move(s),rate);
   // Dang phat: WAV crest thap khong duoc tu nang RMS; crest cao thi
   // RMS ha ngay theo crest that. Muc yeu cau giu nguyen cho Play sau.
   if(wasOn){genHoldRmsDb=juce::jmin(genHoldRmsDb.load(),oldRms);
     genHoldRequestedDb=genRequestedLevelDb.load();}
   else clearGenHold();
   applyGenLevel();}
 ScopeRing& scopeRing(){return ring;}
 // Stereo that chi khi KHAI >=2 kenh VA callback bao >=2 kenh: khai
 // mono ma callback bao stereo (WASAPI nhan doi) van la mono, khai
 // stereo ma callback mono cung mono. Khong co Ref rieng thi
 // polarity/TF/analyzer khong duoc dung kenh nhan doi.
 bool inputIsMono() const{
   if(config.input.inputChannels<2) return backend!=nullptr||seenCallback.load();
   return seenCallback.load()&&actualInputChannels.load()<2;}
 bool pairMissing() const{
   return seenCallback.load()&&(config.pairStart<0
     ||config.pairStart+1>=actualInputChannels.load());}
 int inputChannelsActual() const {return actualInputChannels.load();}
 double polarityCorrelation() const {return inputIsMono()?0.0:polCorr.load();}
 double lastCallbackTimestamp() const {return lastTimestamp.load();}
 uint64_t timestampXruns() const {return tsXruns.load();}
 std::pair<std::vector<float>,std::vector<float>> scopePair() const {return ring.window(1024,0.0,true);}
 bool pinkEnabled() const {return pinkOn.load()&&gen.on.load();}
 // Chi push ring cho engine dang khai (mac dinh 1/1): callback ASIO
 // khong copy du lieu cho 4 Spectrum + 4 TF khi chi dung 1/1.
 void setActiveEngineCounts(int spec,int tf){
   int ns=juce::jlimit(0,4,spec),nt=juce::jlimit(0,4,tf);
   // Doi so engine dang khai giua luot ghi = doi view, ban ghi stale.
   // Goi lap cung gia tri (timer UI) khong huy.
   if(recording.load()&&(ns!=specActive.load()||nt!=tfActive.load()))
     invalidateSweepRecord(4);
   specActive=ns; tfActive=nt;}
 void setGeneratorOutputMask(int m){int nm=m&3;
   if(recording.load()&&nm!=recGenOutMask.load())invalidateSweepRecord(4);
   genOutMask=nm;}
 // Tick Use I-O that: kenh vao bo tick -> im lang vao meter/Spectrum/
 // TF/scope; kenh ra bo tick -> Generator khong ra kenh do.
 void setChannelUse(bool in0,bool in1,bool out0,bool out1){
   int oldIn=inUseMask.load();
   inUseMask=(oldIn&0xFC)|((in0?1:0)|(in1?2:0)); outUseMask=(out0?1:0)|(out1?2:0);
   if(inUseMask.load()!=oldIn)specUseGeneration.fetch_add(1,std::memory_order_release);
   if(recording.load()&&(!(inUseMask.load()>>recMeaCh&1)||!(inUseMask.load()>>recRefCh&1)))
     invalidateSweepRecord(2);
   else if(recording.load()&&outUseMask.load()!=recOutUseMask.load())
     invalidateSweepRecord(4);}
 void setChannelUseMask8(int inMask,int outMask){
   int oldIn=inUseMask.load();
   inUseMask=inMask&0xFF; outUseMask=outMask&3;
   if(inUseMask.load()!=oldIn)specUseGeneration.fetch_add(1,std::memory_order_release);
   if(recording.load()&&(!(inUseMask.load()>>recMeaCh&1)||!(inUseMask.load()>>recRefCh&1)))
     invalidateSweepRecord(2);
   else if(recording.load()&&outUseMask.load()!=recOutUseMask.load())
     invalidateSweepRecord(4);}
 int channelUseInMask() const {return inUseMask.load();}
 int channelUseOutMask() const {return outUseMask.load();}
 void setOutputTrimDb(int ch,double db){double nd=clampTrimDb(db); // -60..12 dB, khop Stage5/UI/Config (vong E)
   if(recording.load()&&std::abs(nd-recTrimDb[ch&1].load())>0.01)
     invalidateSweepRecord(4);
   trimDb[ch&1]=nd;}
 double outputTrimDb(int ch) const {return trimDb[ch&1].load();}
 void setLoopbackEnabled(bool on){
   if(recording.load()&&on!=recLoopbackOn.load())invalidateSweepRecord(4);
   loopbackOn=on;} bool loopbackEnabled() const {return loopbackOn.load();}
 int generatorOutputMask() const {return genOutMask.load();}
 double pinkLevelDbfs() const {return gen.levelDb.load();}
 // UI doc meter: lay xruns MOI NHAT tu backend ngay tai day, khong
 // cho status() tick ke tiep moi cap nhat cache (UI chi doc meter
 // thi xruns cu dung yen du backend da dem them). Callback van chi
 // doc cache atomic, khong deref backend.
 MeterState& meters(){refreshBackendCounters();return meter;}
 uint64_t backendXruns() const {refreshBackendCounters();
  return backendXrunsCached.load(std::memory_order_acquire);}
 LoopbackResult analyzeLoopback();
 // Phan tich tren thread rieng an toan vong doi: thread giu
 // shared_ptr analyzer + khoa + generation, khong cham this sau
 // khi khoi dong, engine huy giua chung khong UAF (destructor cho
 // khoa). done goi TREN THREAD PHAN TICH: caller phai tu marshal
 // ve UI bang SafePointer/MessageManager, khong cham Component
 // trong done. Tra false neu done rong (khong khoi dong thread).
 bool analyzeLoopbackAsync(std::function<void(LoopbackResult)> done);
 LoopbackResult goldenSelfTest(){return analyzer.goldenSelfTest();}
 struct TFSettings{double delayMs=0; int bandsPerOctave=6; int phaseBandsPerOctave=12; int avgDepth=16; bool enabled=true; int meaCh=0,refCh=1,specBands=48; juce::String deviceId; juce::String specName; int specColor=0,specChan=0,specWeight=0,specAvg=4,specFft=8192; int tfTopMode=0;}; // tfTopMode: 0 Lin,1 Log,2 ETC theo tung TF engine
 TFSettings tfSettings[4];
 // TF chi hop le khi co 2 kenh vao that va Mea!=Ref; mono/Mea==Ref
 // tra frame invalid thay vi Mag 0dB/Coh 100% gia tao.
 bool tfUsable(int idx=0) const{
   auto&st=tfSettings[idx&3]; int mea=st.meaCh,ref=st.refCh;
   // TF live chi khi dang chay that, da co callback stereo, thiet bi
   // chua mat, va ca Mea lan Ref deu tick Use. Stop/Close/rut USB/
   // bo tick -> frame cu khong con usable (khong ve nhu live).
   return streamRunning.load()&&seenCallback.load()
     &&!(backend&&backend->deviceLost())
     &&mea>=0&&mea<=7&&ref>=0&&ref<=7&&mea!=ref
     &&mea<actualInputChannels.load()&&ref<actualInputChannels.load()
     &&(channelPresentMask.load()>>mea&1)&&(channelPresentMask.load()>>ref&1)
     &&(inUseMask.load()>>mea&1)&&(inUseMask.load()>>ref&1);}
 // Doi cap kenh Mea/Ref: reset EMA TFEngine neu cap that su doi.
 void setTfChannels(int idx,int mea,int ref);
 void resetTfAverage(int idx){tfEngines[idx&3].reset();}
 TFFrame tf(int idx=0);
 void tfPair(int idx,TFFrame& mag,TFFrame& phase);
 juce::String tfGolden(){TFEngine e;e.prepare(48000);return juce::String(e.goldenSelfTest());}
 // Spectrum chi live khi dang chay that, da co callback, thiet bi
 // chua mat, engine dang khai, specChan co mat that + tick Use.
 // Bo tick/vuot kenh/Stop/rut USB: frame dong bang khong con valid
 // cho chong hu/SPL (giong tfUsable).
 bool spectrumLive(int idx=0) const{
   int i=idx&3; int ch=tfSettings[i].specChan;
   return i<specActive.load()&&streamRunning.load()&&seenCallback.load()
     &&!(backend&&backend->deviceLost())
     &&ch>=0&&ch<=7&&ch<actualInputChannels.load()
     &&(channelPresentMask.load()>>ch&1)
     &&(inUseMask.load()>>ch&1);}
 SpectrumFrame spectrum(int bandsPerOctave,int idx=0){syncTfMirror();
   if(!spectrumLive(idx)||!spectrumFresh(idx))return SpectrumFrame{};
   auto fr=spectrumEngines[idx&3].compute(bandsPerOctave,tfSettings[idx&3].specFft);int w=tfSettings[idx&3].specWeight;if(w&&fr.valid)SpectrumEngine::applyWeight(fr,w);return fr;}
 // Khung do chong hu CO DINH: 1/12 Oct, FFT8192, Z (khong A/C), tho
 // truoc mic-correction/Averaging hien thi. Doi Oct/Weighting/Avg/FFT
 // tren giao dien khong doi nguong -18dB cua detector. Khong cham
 // peak-hold hien thi (updatePeakHold=false).
 SpectrumFrame feedbackSpectrum(int idx=0){syncTfMirror();
  if(!spectrumLive(idx)||!spectrumFresh(idx))return SpectrumFrame{};
  return spectrumEngines[idx&3].compute(12,8192,false);}
 void resetSpectrumPeak(int idx=-1){if(idx>=0)spectrumEngines[idx&3].resetPeak();else for(auto&e:spectrumEngines)e.resetPeak();}
 juce::String spectrumGolden(){SpectrumEngine e;e.prepare(48000);return juce::String(e.goldenSelfTest());}
 juce::String status() const;
 bool isOpen() const {return backend!=nullptr;}
 bool deviceLost() const {bool lost=backend&&backend->deviceLost();
   deviceLostCached.store(lost,std::memory_order_release);
   refreshBackendCounters();return lost;}
 const StreamConfig& openConfig() const {return config;}
 uint64_t streamGeneration() const {return streamGen.load();}
private:
 friend bool audioBackendSelfTest(juce::String&);
 void process(const float*,const float*,float*,float*,int,double,int,bool discontinuity=false);
 // Da kenh that In1..In8: Spectrum dung specChan tuyet doi,
 // TF Mea/Ref = meaCh/refCh tuyet doi 0..7, thieu kenh khong do.
 void processMulti(const float* const* ins,int inCount,float* outL,float* outR,
                   int frames,double timestampSec,bool discontinuity=false);
 std::unique_ptr<IAudioBackend> backend; StreamConfig config; mutable MeterState meter;
 Generator gen; ScopeRing ring;
 std::vector<float> recMea,recRef;std::atomic<int> recCount{0};
 std::atomic<bool> recording{false};std::atomic<int> recInFlight{0};int recMeaCh=-1,recRefCh=-1,recEngine=0;double recSampleRate=48000;
 // Snapshot luc bat dau ghi: callback doi chieu moi block, lech la
 // stale (doi Generator/WAV/stream) thi huy, khong ghi tiep.
 std::atomic<int> recInvalidReason{0};std::atomic<uint64_t> recGeneration{0};
 std::atomic<int> recGenType{0};std::atomic<double> recGenFreq{1000},recGenLevelDb{-48};
 std::atomic<uint64_t> recWavGen{0},recStreamGen{0};
 std::atomic<double> recTrimDb[2]{{0.0},{0.0}};
 std::atomic<int> recGenOutMask{3},recOutUseMask{3};
 std::atomic<bool> recLoopbackOn{false};
 std::atomic<double> recStartNextTimestamp{-1.0};
 // Kenh vao co con tro that o callback gan nhat (bit 0..7): kenh
 // null khong tinh la kenh that cho TF/Spectrum/ghi Sweep.
 std::atomic<int> channelPresentMask{0};
 // Mirror atomic cho callback: UI ghi tfSettings/config (struct
 // thuong) thi callback chi doc mirror, khong race struct. Mirror
 // lam moi o spectrum/feedback/tf/tfPair/startSweepRecord/start
 // (UI thread, moi tick timer) nen doi specChan/Mea/Ref co hieu
 // luc cham nhat tick UI ke tiep. Cac truong chi UI doc (delay/
 // bands/avg/weight/fft) khong can mirror.
 std::atomic<int> specChanMirror[4]{{0},{0},{0},{0}};
 std::atomic<int> meaChMirror[4]{{0},{0},{0},{0}};
 std::atomic<int> refChMirror[4]{{1},{1},{1},{1}};
 std::atomic<int> cfgPairStartMirror{0},cfgInputChannelsMirror{2};
 std::atomic<double> cfgSampleRateMirror{48000};
 void syncTfMirror(){for(int i=0;i<4;++i){
   specChanMirror[i].store(tfSettings[i].specChan,std::memory_order_release);
   meaChMirror[i].store(tfSettings[i].meaCh,std::memory_order_release);
   refChMirror[i].store(tfSettings[i].refCh,std::memory_order_release);}}
 void syncConfigMirror(){
   cfgPairStartMirror.store(config.pairStart,std::memory_order_release);
   cfgInputChannelsMirror.store(config.input.inputChannels,std::memory_order_release);
   cfgSampleRateMirror.store(config.sampleRate,std::memory_order_release);}
 // Cache trang thai backend cho callback: callback khong deref con
 // tro backend (UI open/close reset sau stop; backend chua bao dam
 // callback dung han o WinMM/ASIO). UI cap nhat cache o status/
 // deviceLost moi tick; callback chi doc atomic.
 mutable std::atomic<bool> deviceLostCached{false};
 mutable std::atomic<uint64_t> backendXrunsCached{0};
 // Tuoi frame Spectrum: seq push moi engine (callback tang), UI
 // kiem tra seq con doi trong 600ms; callback dung (rut USB ma
 // backend chua bao deviceLost) thi frame het valid cho chong hu.
 std::atomic<uint64_t> specPushSeq[4]{{0},{0},{0},{0}};
 // Freshness trung thuc: callback ghi danh tinh (kenh/stream/Use
 // generation) + so frame da push ke tu khi danh tinh doi + moc
 // push gan nhat. UI lan dau quan sat KHONG tu cap fresh cho du
 // lieu cu: chi fresh khi danh tinh khop hien tai, da du frame
 // moi cho cua FFT (ring khong con mau kenh cu trong cua), va
 // push gan nhat trong 600ms.
 std::atomic<int> specPushChannel[4]{{-1},{-1},{-1},{-1}};
 std::atomic<uint64_t> specPushStreamGen[4]{{0},{0},{0},{0}};
 std::atomic<uint64_t> specPushUseGen[4]{{0},{0},{0},{0}};
 std::atomic<uint64_t> specPushFrames[4]{{0},{0},{0},{0}};
 std::atomic<uint32_t> specLastPushMs[4]{{0},{0},{0},{0}};
 std::atomic<uint64_t> specUseGeneration{0};
 void noteSpecPush(int i,int ch,int n){
   uint64_t sg=streamGen.load(std::memory_order_acquire);
   uint64_t ug=specUseGeneration.load(std::memory_order_acquire);
   if(specPushChannel[i].load(std::memory_order_relaxed)!=ch
      ||specPushStreamGen[i].load(std::memory_order_relaxed)!=sg
      ||specPushUseGen[i].load(std::memory_order_relaxed)!=ug){
     specPushChannel[i]=ch;specPushStreamGen[i]=sg;
     specPushUseGen[i]=ug;specPushFrames[i]=0;}
   specPushFrames[i].fetch_add((uint64_t)juce::jmax(0,n),
                                std::memory_order_release);
   specLastPushMs[i].store(juce::Time::getMillisecondCounter(),
                            std::memory_order_release);
   specPushSeq[i].fetch_add(1,std::memory_order_release);}
 bool spectrumFresh(int idx){int i=idx&3;
   int ch=tfSettings[i].specChan;
   if(specPushChannel[i].load(std::memory_order_acquire)!=ch)return false;
   if(specPushStreamGen[i].load(std::memory_order_acquire)
      !=streamGen.load(std::memory_order_acquire))return false;
   if(specPushUseGen[i].load(std::memory_order_acquire)
      !=specUseGeneration.load(std::memory_order_acquire))return false;
   int fftNeed=juce::jlimit(4096,32768,tfSettings[i].specFft);
   if(specPushFrames[i].load(std::memory_order_acquire)
      <(uint64_t)fftNeed)return false;
   uint32_t last=specLastPushMs[i].load(std::memory_order_acquire);
   uint32_t now=juce::Time::getMillisecondCounter();
   return specPushSeq[i].load(std::memory_order_acquire)>0
     &&(uint32_t)(now-last)<=600;}
 std::atomic<bool> pinkOn{false}; std::atomic<uint64_t> genEpoch{0};
 std::atomic<double> polCorr{0};
 std::atomic<int> actualInputChannels{0}; std::atomic<bool> multiDownstream{false}; std::atomic<bool> seenCallback{false};
 std::atomic<bool> streamRunning{false}; std::atomic<uint64_t> streamGen{0};
 std::atomic<int> inUseMask{3},outUseMask{3};
 std::atomic<uint64_t> tfGeneration{0}; uint64_t appliedTfGen=0; bool wasStereo=false;
 // Timestamp callback: ky vong don dieu theo frames block truoc;
 // lech lon/lui/NaN dem xrun rieng, khong chan audio.
 std::atomic<double> lastTimestamp{-1.0}; std::atomic<int> lastBlockFrames{0};
 std::atomic<uint64_t> tsXruns{0};
 std::atomic<double> pinkDb{-48.0},genRequestedLevelDb{-48.0},genHoldRmsDb{1e9};
 std::atomic<double> genHoldOutputDb{1e9}; // tran RMS+Trim phien cu (Electro v10)
 // Muc yeu cau tai thoi diem dat hold: chinh tay doi muc khac gia tri
 // nay = anh chu dong doi muc, tran hold di theo RMS muc tay (tang
 // dan tung buoc khong ket). Doi loai/tan so ma muc giu nguyen thi
 // hold giu nguyen (nap WAV/doi loai khong tu nang tieng).
 std::atomic<double> genHoldRequestedDb{1e9};
 void clearGenHold(){genHoldRmsDb=1e9;genHoldRequestedDb=1e9;
  genHoldOutputDb=1e9;}
 void captureGenHoldOutput(){
  if(!pinkOn.load()||!gen.on.load())return;
  double out=genTrimOutputDbCapped(gen.levelDb.load(),
    generatorTrimCrestDb(),
    juce::jmax(trimDb[0].load(),trimDb[1].load()),
    genHoldOutputDb.load());
  genHoldOutputDb=juce::jmin(genHoldOutputDb.load(),out);}
 void refreshGenHoldOutput(int type){
  // Duong chinh tay da qua canh bao UI: tran dau ra cap nhat theo
  // dau ra dich da xet, khong ket o tran phien cu; crest doi sau
  // do van khong vuot tran nay.
  if(!pinkOn.load()||!gen.on.load())return;
  if(genHoldOutputDb.load()>=1e8&&genHoldRmsDb.load()>=1e8)return;
  genHoldOutputDb=genTrimOutputDb(gen.levelDb.load(),
    crestDbForType(type),
    juce::jmax(trimDb[0].load(),trimDb[1].load()));}
 void noteExplicitGenLevel(double req,int type,bool keepHold,
                           bool manualStep){
  if(keepHold||!manualStep||!pinkOn.load()||!gen.on.load())return;
  if(genHoldRmsDb.load()>=1e8)return;
  if(std::abs(req-genHoldRequestedDb.load())<=0.01)return;
  genHoldRequestedDb=req;
  genHoldRmsDb=clampGenLevelDbForCrest(req,crestDbForType(type));
  // Chinh muc tay tung buoc: tran dau ra di theo muc tay + Trim
  // hieu dung crest dich, khong ket o tran phien cu.
  genHoldOutputDb=genTrimOutputDb(genHoldRmsDb.load(),
    crestDbForType(type),
    juce::jmax(trimDb[0].load(),trimDb[1].load()));}
 void applyGenLevel(){double rms=clampGenLevelDbForCrest(genRequestedLevelDb.load(),generatorCrestDb());
  if(pinkOn.load()&&gen.on.load())rms=juce::jmin(rms,genHoldRmsDb.load());
  gen.levelDb=rms;pinkDb=rms;} std::atomic<int> genOutMask{3};
 std::atomic<double> trimDb[2]{{0.0},{0.0}}; std::atomic<bool> loopbackOn{false};
 std::atomic<int> specActive{1},tfActive{1}; double maskGainL=0,maskGainR=0;
 // Analyzer chia se: analyzeLoopbackAsync giu shared_ptr nen
 // analyzer song qua ca khi engine huy; analyzeMutex (recursive,
 // chia se cung) tuan tu hoa analyze voi open/start/stop/close/
 // destructor de prepare() doi sampleRate/ring khong race phan
 // tich dang doc sampleRate ngoai khoa ring cua LoopbackAnalyzer.
 std::shared_ptr<LoopbackAnalyzer> analyzerShared{
   std::make_shared<LoopbackAnalyzer>()};
 LoopbackAnalyzer& analyzer{*analyzerShared};
 std::shared_ptr<std::recursive_mutex> analyzeMutex{
   std::make_shared<std::recursive_mutex>()};
 std::shared_ptr<std::atomic<uint64_t>> analyzeGen{
   std::make_shared<std::atomic<uint64_t>>(0)};
 std::shared_ptr<std::atomic<bool>> aliveToken{
   std::make_shared<std::atomic<bool>>(true)};
 void refreshBackendCounters() const {
   if(backend)backendXrunsCached.store(backend->xruns(),
     std::memory_order_release);
   meter.xruns.store(backendXrunsCached.load(std::memory_order_acquire)
     +tsXruns.load(),std::memory_order_release);}
 SpectrumEngine spectrumEngines[4]; TFEngine tfEngines[4]; juce::String lastStatus{juce::String::fromUTF8("Chưa mở thiết bị")};
 // Scratch sanitize khi block vao co NaN/inf: chi callback dung,
 // khong cap phat; block sach di thang con tro goc nhu cu.
 std::array<float,8192> cleanL{},cleanR{};
};
bool audioBackendSelfTest(juce::String& log);
}
