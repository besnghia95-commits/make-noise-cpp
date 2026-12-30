#include "AudioEngine.h"
#include <cmath>
#include <limits>
namespace mn {

AudioEngine::AudioEngine(){analyzer.prepare(48000);for(auto&e:spectrumEngines)e.prepare(48000);for(auto&e:tfEngines)e.prepare(48000);}
AudioEngine::~AudioEngine(){
 // Danh dau het song truoc, cho analyze dang chay xong (khoa dung
 // chung voi analyzeLoopbackAsync) roi moi dong backend: thread
 // phan tich khong doc backend/config/sampleRate da huy.
 aliveToken->store(false,std::memory_order_release);
 std::lock_guard<std::recursive_mutex> lock(*analyzeMutex);
 analyzeGen->fetch_add(1,std::memory_order_release);
 close();}
std::vector<DeviceInfo> AudioEngine::listAllDevices(){
 std::vector<DeviceInfo> all;
 std::unique_ptr<IAudioBackend> backends[]={makeAsioBackend(),makeWasapiBackend(false),makeWasapiBackend(true),makeWinMmBackend()}; // ASIO -> WASAPI -> Wave/Win
 for(auto& b:backends){ if(!b) continue; auto list=b->listDevices(); all.insert(all.end(),list.begin(),list.end()); }
 sortDevicesByBackendPriority(all); return all;
}
juce::Result AudioEngine::open(const StreamConfig& cfg){
 // Tuan tu hoa voi analyze: prepare() doi sampleRate/ring o cuoi
 // ham khong race phan tich dang chay (recursive: open goi
 // close/start ben trong van qua duoc).
 std::lock_guard<std::recursive_mutex> analyzeLock(*analyzeMutex);
 analyzeGen->fetch_add(1,std::memory_order_release);
 // Validate TOAN BO TRUOC khi dong thiet bi dang chay: chon sai
 // (khac backend/clock, ASIO khac id, rate khong ho tro, kenh sai,
 // buffer loi, cap mo ho) khong lam mat thiet bi cu dang do tot.
 if(auto err=validateStreamConfig(cfg,{});err.isNotEmpty())
  return juce::Result::fail(err);
 // Chon tay cung phai qua kiem mo ho trong danh sach that: hai ung
 // vien cung khop ten/identity thi khong mo doan. ASIO bo qua liet
 // ke lai o day de khong probe driver dang chay (da kiem cung id/
 // kenh/rate/buffer o tren; id trung trong danh sach ASIO khong xay
 // ra vi ten driver la duy nhat trong JUCE).
 if(cfg.input.backend!=BackendKind::Asio){
  if(auto err=validateStreamConfig(cfg,listAllDevices());err.isNotEmpty())
   return juce::Result::fail(err);}
 auto makeBackend=[](BackendKind k)->std::unique_ptr<IAudioBackend>{
  switch(k){case BackendKind::WinMM:return makeWinMmBackend();
   case BackendKind::WasapiShared:return makeWasapiBackend(false);
   case BackendKind::WasapiExclusive:return makeWasapiBackend(true);
   case BackendKind::Asio:return makeAsioBackend();
   case BackendKind::Unknown:return nullptr;}return nullptr;};
 // Unknown = chua chon backend: bao loi ro, khong mo thiet bi nao
 // (validate o tren da chan, day la lop phong thu thu hai).
 if(cfg.input.backend==BackendKind::Unknown||cfg.output.backend==BackendKind::Unknown){
  lastStatus=juce::String::fromUTF8("Chưa chọn backend (Unknown): khai I-O rồi mới mở thiết bị");
  return juce::Result::fail(lastStatus);}
 auto trial=makeBackend(cfg.input.backend);
 if(!trial){lastStatus=juce::String::fromUTF8("Backend không khả dụng trên hệ điều hành này");return juce::Result::fail(lastStatus);}
 bool hadOld=backend!=nullptr,wasRunning=meter.running.load(); StreamConfig old=config;
 juce::String prevStatus=lastStatus;
 // Giu TOAN BO trang thai Generator/Pink qua doi cong + khoi phuc:
 // close() goi stop() tat Pink. Khoi phuc khong reset Generator,
 // khong xoa analyzer (setPinkEnabled co analyzer.clear()).
 struct GenState{bool pinkOn;double pinkDb;int type;double freq,levelDb,requestedDb;bool on;
  std::shared_ptr<const Generator::WavData> wav;
  int outMask;double trim[2];bool loopback;};
 GenState keep{pinkOn.load(),pinkDb.load(),gen.type.load(),gen.freq.load(),
  gen.levelDb.load(),genRequestedLevelDb.load(),gen.on.load(),gen.wavSnapshot(),
  genOutMask.load(),{trimDb[0].load(),trimDb[1].load()},
  loopbackOn.load()};
 auto restorePink=[this,keep]{
  // Doi/khoi phuc thiet bi: Generator EP TAT, khong tu phat tren loa
  // moi khong canh bao lai. Chi giu thong so/mask/trim.
  genEpoch.fetch_add(1);gen.epoch=genEpoch.load();
  pinkOn=false;gen.type=keep.type;gen.freq=keep.freq;
  genRequestedLevelDb=clampGenLevelDb(keep.requestedDb);
  if(gen.wavSnapshot()!=keep.wav)gen.restoreWavSnapshot(keep.wav);
  clearGenHold();gen.levelDb=clampGenLevelDbForCrest(genRequestedLevelDb.load(),generatorCrestDb());
  pinkDb=gen.levelDb.load();gen.on=false;
  gen.sweepDone=false;gen.sweepDoneEpoch=0;
  genOutMask=keep.outMask;trimDb[0]=keep.trim[0];trimDb[1]=keep.trim[1];
  loopbackOn=keep.loopback;};
 close(); // dong cu de tranh Exclusive/ASIO tu chan chinh minh khi mo thu
 auto r=trial->openMulti(cfg,[this](const float* const* ins,int inCount,float* c,float* d,int n,double t,bool disc){processMulti(ins,inCount,c,d,n,t,disc);});
 if(r.failed()){
  trial->close(); juce::String err=r.getErrorMessage();
  if(hadOld){auto restore=makeBackend(old.input.backend);
   juce::Result rr=restore?restore->openMulti(old,[this](const float* const* ins,int inCount,float* c,float* d,int n,double t,bool disc){processMulti(ins,inCount,c,d,n,t,disc);})
                          :juce::Result::fail(juce::String::fromUTF8("backend cũ không khả dụng"));
   if(rr.wasOk()){
    backend=std::move(restore);config=old;streamGen.fetch_add(1); restorePink();
    syncConfigMirror();syncTfMirror();channelPresentMask=0;
    deviceLostCached=false;backendXrunsCached=0;meter.xruns.store(tsXruns.load());
    actualInputChannels=0;seenCallback=false;lastTimestamp=-1.0;lastBlockFrames=0;
    // Analyzer/status khong bi reset boi restore: giu trang thai truoc
    // trong thong bao de nguoi dung biet dang do gi.
    lastStatus=err+juce::String::fromUTF8(" — đã khôi phục thiết bị cũ (trước đó: ")
     +prevStatus+")";
    if(wasRunning){auto sr=start();
     if(sr.failed()) lastStatus+=juce::String::fromUTF8(" nhưng chạy lại lỗi: ")+sr.getErrorMessage();
     else lastStatus+=juce::String::fromUTF8(", đang chạy lại");}
    return juce::Result::fail(lastStatus);}
   meter.running=false;
   lastStatus=err+juce::String::fromUTF8(" — khôi phục thiết bị cũ cũng hỏng: ")+rr.getErrorMessage()
    +juce::String::fromUTF8(". Kiểm tra USB rồi Làm mới, chọn lại I-O, bấm Chạy");
   return juce::Result::fail(lastStatus);}
  meter.running=false;lastStatus=err;return r;}
 backend=std::move(trial);config=cfg;streamGen.fetch_add(1);restorePink();
 syncConfigMirror();syncTfMirror();channelPresentMask=0;
 deviceLostCached=false;backendXrunsCached=0;meter.xruns.store(tsXruns.load());
 actualInputChannels=0;seenCallback=false;lastTimestamp=-1.0;lastBlockFrames=0;
 bool sameStream=hadOld&&old.input.id==cfg.input.id&&old.output.id==cfg.output.id
  &&old.sampleRate==cfg.sampleRate&&old.input.backend==cfg.input.backend
  &&old.output.backend==cfg.output.backend
  &&old.input.inputChannels==cfg.input.inputChannels
  &&old.output.outputChannels==cfg.output.outputChannels;
 if(!sameStream){analyzer.prepare(cfg.sampleRate);analyzer.clear();
  for(auto&e:spectrumEngines)e.prepare(cfg.sampleRate);
  for(auto&e:tfEngines)e.prepare(cfg.sampleRate);}
 lastStatus=backend->status(); return r;
}
juce::Result AudioEngine::start(){
 std::lock_guard<std::recursive_mutex> analyzeLock(*analyzeMutex);
 analyzeGen->fetch_add(1,std::memory_order_release);
 if(!backend) return juce::Result::fail(juce::String::fromUTF8("Chưa mở thiết bị"));
 // Start hai lan: khong cham trang thai dang chay (reset TF/
 // seenCallback/actual roi backend bao loi lam streamRunning=false
 // trong khi stream that van chay). Idempotent: dang chay thi ok.
 if(streamRunning.load())return juce::Result::ok();
 streamGen.fetch_add(1);
 // Play bam truoc Run khong duoc phat ngay khi Run: ep tat
 // Generator nhu stop/open, phai bam Play lai sau khi dang chay.
 // Giu thong so/muc yeu cau, mac dinh -48 khong doi.
 cancelSweepRecord();
 genEpoch.fetch_add(1);gen.epoch=genEpoch.load();
 pinkOn=false;gen.on=false;clearGenHold();
 gen.audibleAtomic.store(false,std::memory_order_release);
 gen.sweepDone=false;gen.sweepDoneEpoch=0;
 syncConfigMirror();syncTfMirror();channelPresentMask=0;
 deviceLostCached=false;backendXrunsCached=0;meter.xruns.store(tsXruns.load());
 lastTimestamp=-1.0;lastBlockFrames=0; // timestamp reset theo luot chay moi
 // Chay lai sau Stop: EMA TF/analyzer cua luot cu khong noi qua
 // khoang dung (phase/coherence cu khong phai so do hien tai).
 for(auto&e:tfEngines)e.reset(); analyzer.clear(); seenCallback=false;
 actualInputChannels=0; streamRunning=true; // callback co the den truoc start() tra ve
 auto r=backend->start(); meter.running=r.wasOk(); streamRunning=r.wasOk(); lastStatus=r.wasOk()?juce::String::fromUTF8("Đang chạy: ")+backend->status():r.getErrorMessage(); return r;}
void AudioEngine::stop(){
 std::lock_guard<std::recursive_mutex> analyzeLock(*analyzeMutex);
 analyzeGen->fetch_add(1,std::memory_order_release);
 cancelSweepRecord(); streamRunning=false; if(backend)backend->stop(); meter.running=false;
 genEpoch.fetch_add(1);gen.epoch=genEpoch.load();
 pinkOn=false; gen.on=false; clearGenHold();
 // Callback da dung: khong con fade nghe duoc, audible cu treo lam
 // crest Trim/canh bao theo ban cu (Electro v9).
 gen.audibleAtomic.store(false,std::memory_order_release);
 gen.sweepDone=false; gen.sweepDoneEpoch=0;
 lastStatus=juce::String::fromUTF8("Đã dừng (Pink tắt)"); }
void AudioEngine::close(){
 std::lock_guard<std::recursive_mutex> analyzeLock(*analyzeMutex);
 analyzeGen->fetch_add(1,std::memory_order_release);
 stop(); streamGen.fetch_add(1); if(backend){backend->close();backend.reset();}
 channelPresentMask=0;deviceLostCached=false;backendXrunsCached=0;meter.xruns.store(tsXruns.load());
 actualInputChannels=0;seenCallback=false;lastTimestamp=-1.0;lastBlockFrames=0; }
void AudioEngine::setPinkEnabled(bool on,double levelDbfs){
 // Tat KHONG ghi de muc (Nguyen 28/12: tat o -3 bat lai nho nhu -48).
 // Dang phat ma goi true lai = chi doi muc qua API level, khong epoch/
 // reset (khong khut nhip). Epoch chi tang o chuyen trang thai that:
 // tat->phat, phat->tat, sweep xong->Play lai. Timer sweepFinished cua
 // epoch cu khong tat duoc luot moi.
 if(on&&pinkOn.load()&&gen.on.load()&&!gen.sweepDone.load()){
   setGeneratorLevel(levelDbfs); return; }
 // Play truoc Run (chua chay/chua mo): khong arm phat, chi nho muc
 // yeu cau. Run sau do khong phat ngay; phai bam Play khi dang chay.
 if(on&&!streamRunning.load()){
   genRequestedLevelDb=clampGenLevelDb(levelDbfs);
   gen.levelDb=clampGenLevelDbForCrest(genRequestedLevelDb.load(),generatorCrestDb());
   pinkDb=gen.levelDb.load();pinkOn=false;gen.on=false;return; }
 // Tat phat giua luot ghi Sweep (dang phat that) = huy ban ghi.
 // Sweep xong tu nhien: pinkOn/gen.on da tat truoc khi UI goi tat,
 // khong huy ban ghi vua xong.
 if(!on&&recording.load()&&(pinkOn.load()||gen.on.load()))
   invalidateSweepRecord(4);
 uint64_t epoch=genEpoch.fetch_add(1)+1; gen.epoch=epoch;
 clearGenHold(); // phien Play/tat moi: hold WAV phien cu het hieu luc
 if(on){
   genRequestedLevelDb=clampGenLevelDb(levelDbfs);
   gen.levelDb=clampGenLevelDbForCrest(genRequestedLevelDb.load(),generatorCrestDb());
   pinkDb=gen.levelDb.load();
   bool sweepType=gen.type.load()==4||gen.type.load()==6;
   gen.sweepDone=false; gen.sweepDoneEpoch=0;
   if(sweepType){gen.reset();gen.epoch=epoch;analyzeGen->fetch_add(1,std::memory_order_release);analyzer.clear();}
   gen.on=true; pinkOn=true; // gen.on truoc: pinkEnabled khong bao gia
 }else{
   gen.on=false; pinkOn=false;
   // Callback khong chay thi khong co fade nghe duoc de cho: xoa
   // audible treo, Play lai xet theo dich (Electro v9). Callback
   // dang chay thi giu audible den khi fade het that o next().
   if(!streamRunning.load()&&!meter.running.load())
     gen.audibleAtomic.store(false,std::memory_order_release);
   gen.sweepDone=false; gen.sweepDoneEpoch=0;
 } }
LiveIrResult AudioEngine::liveIr(int idx){
 return tfUsable(idx)?tfEngines[idx&3].liveIr():LiveIrResult{};}
void AudioEngine::setTfChannels(int idx,int mea,int ref){
 auto&st=tfSettings[idx&3]; mea=juce::jlimit(0,7,mea); ref=juce::jlimit(0,7,ref);if(mea==ref)return;
 if(st.meaCh!=mea||st.refCh!=ref){
  if(recording.load()&&(idx&3)==recEngine)invalidateSweepRecord(4);
  st.meaCh=mea;st.refCh=ref;syncTfMirror();
  // Chi tang generation: audio thread reset TFEngine truoc block
  // dau tien cua cap kenh moi, tranh race fill ring/EMA tu UI.
  tfGeneration.fetch_add(1,std::memory_order_release);}}
TFFrame AudioEngine::tf(int idx){syncTfMirror();
 auto&st=tfSettings[idx&3];
 if(!tfUsable(idx)){TFFrame out;out.delayMs=st.delayMs;return out;}
 return tfEngines[idx&3].compute(st.bandsPerOctave,st.delayMs,st.avgDepth);}
void AudioEngine::tfPair(int idx,TFFrame& mag,TFFrame& phase){syncTfMirror();
 auto&st=tfSettings[idx&3];
 if(!tfUsable(idx)){mag=TFFrame();phase=TFFrame();
  mag.delayMs=st.delayMs;phase.delayMs=st.delayMs;return;}
 tfEngines[idx&3].computePair(st.bandsPerOctave,st.phaseBandsPerOctave,
                              st.delayMs,st.avgDepth,mag,phase);}
LoopbackResult AudioEngine::analyzeLoopback(){
 // Khoa vong doi: open/start/stop/close/destructor cho khoa nay,
 // prepare() khong doi sampleRate/ring giua phan tich. Generation
 // chup truoc, discontinuity/clear o callback (khong khoa duoc)
 // tang generation thi ket qua cu bi danh stale, khong bao valid.
 std::lock_guard<std::recursive_mutex> lock(*analyzeMutex);
 uint64_t gen0=analyzeGen->load(std::memory_order_acquire);
 if(pairMissing()){LoopbackResult r; r.summary=juce::String::fromUTF8("Thiếu cặp L/R theo pairStart (vượt số kênh vào thật): không phân tích loopback cặp L/R đó"); return r;}
 if(inputIsMono()){LoopbackResult r;
  r.summary=juce::String::fromUTF8("Thiết bị thu mono (1 kênh): không phân tích loopback cặp L/R — chọn soundcard 2 kênh vào");
  return r;}
 auto r=analyzer.analyze();
 if(analyzeGen->load(std::memory_order_acquire)!=gen0){
  r.valid=false;
  r.summary=juce::String::fromUTF8("Phân tích loopback bị hủy: dữ liệu/stream đổi giữa lúc phân tích (discontinuity/Stop/mở lại) — phát Pink lại rồi phân tích lại");}
 return r;}
bool AudioEngine::analyzeLoopbackAsync(
    std::function<void(LoopbackResult)> done){
 if(!done)return false;
 // Chup trang thai chan phan tich gia + shared state duoi khoa;
 // thread chi giu shared_ptr (analyzer/khoa/generation/alive),
 // khong cham this: engine huy giua chung khong UAF, destructor
 // cho khoa nen thread xong truoc khi member huy.
 LoopbackResult blocked; bool isBlocked=false;
 {
  std::lock_guard<std::recursive_mutex> lock(*analyzeMutex);
  if(pairMissing()){isBlocked=true;
   blocked.summary=juce::String::fromUTF8("Thiếu cặp L/R theo pairStart (vượt số kênh vào thật): không phân tích loopback cặp L/R đó");}
  else if(inputIsMono()){isBlocked=true;
   blocked.summary=juce::String::fromUTF8("Thiết bị thu mono (1 kênh): không phân tích loopback cặp L/R — chọn soundcard 2 kênh vào");}
 }
 auto analyzerPtr=analyzerShared;
 auto mutexPtr=analyzeMutex;
 auto genPtr=analyzeGen;
 std::thread([analyzerPtr,mutexPtr,genPtr,isBlocked,blocked,
              done=std::move(done)]() mutable {
  LoopbackResult r=blocked;
  if(!isBlocked){
   std::lock_guard<std::recursive_mutex> lock(*mutexPtr);
   uint64_t gen0=genPtr->load(std::memory_order_acquire);
   r=analyzerPtr->analyze();
   if(genPtr->load(std::memory_order_acquire)!=gen0){
    r.valid=false;
    r.summary=juce::String::fromUTF8("Phân tích loopback bị hủy: dữ liệu/stream đổi giữa lúc phân tích (discontinuity/Stop/mở lại) — phát Pink lại rồi phân tích lại");}
  }
  done(std::move(r));
 }).detach();
 return true;}

void AudioEngine::processMulti(const float* const* ins,int inCount,
 float* outL,float* outR,int frames,double timestampSec,bool discontinuity){
 if(frames<=0||!outL||!outR) return;
 // Claim ghi Sweep ngay dau callback: cancel/stop/start cho claim
 // nay xong moi cap phat lai buffer, callback cu khong ghi de
 // head luot moi. Generation chup tai claim de doi chieu luc ghi.
 recInFlight.fetch_add(1);
 struct RecClaim{AudioEngine&e;~RecClaim(){e.recInFlight.fetch_sub(1);}};
 RecClaim recClaim{*this};
 uint64_t recClaimGen=recGeneration.load(std::memory_order_acquire);
 if(!ins) inCount=0;
 inCount=juce::jlimit(0,8,inCount);
 // Kenh co mat that = con tro khac null; kenh null khong tinh la
 // kenh that cho TF/Spectrum/ghi (tfUsable/spectrumLive kiem mask).
 int present=0;for(int ch=0;ch<inCount;++ch)if(ins[ch])present|=1<<ch;
 channelPresentMask=present;
 actualInputChannels=inCount; seenCallback=true;
 int ps=cfgPairStartMirror.load(std::memory_order_acquire);
 bool pairOk=(ps>=0&&ps+1<inCount&&ins[ps]&&ins[ps+1]);
 static const float silence[8192]={0};
 double srCfg=cfgSampleRateMirror.load(std::memory_order_acquire);
 double sr=srCfg>0?srCfg:48000;
 bool tsInvalid=!std::isfinite(timestampSec)||timestampSec<0;
 double tsBase=tsInvalid?(lastTimestamp.load()>=0?lastTimestamp.load()+(double)lastBlockFrames.load()/sr:0.0):timestampSec;
 // Ghi Sweep: kiem stale moi block truoc khi ghi mau nao. Dut mau/
 // bo Use/thieu kenh/mat thiet bi/doi Generator-WAV-stream giua
 // luot thi huy ca ban ghi, khong noi mau hai phia cho dut.
 // Callback cu (generation khac luot dang ghi) khong duoc huy
 // luot moi bang discontinuity/NaN cua block cu, cung khong ghi.
 bool recClaimCurrent=recording.load()
   &&recClaimGen==recGeneration.load(std::memory_order_acquire);
 double recStartNext=recStartNextTimestamp.load();
 // Ke thua cay CI262 aa180a79: recStartNext=lastTimestamp+
 // lastBlockFrames/sr (startSweepRecord), block cu khi timestamp
 // nho hon moc ke tiep qua dung sai 2ms. Khong dung cong thuc
 // 1.5 block cua ban F cu, khong tron lineage fix260.
 bool recBlockOld=recStartNext>=0&&!tsInvalid
   &&timestampSec<recStartNext-0.002;
 if(recClaimCurrent&&!recBlockOld){
  if(discontinuity||tsInvalid)invalidateSweepRecord(1);
  else if(deviceLostCached.load(std::memory_order_acquire))
   invalidateSweepRecord(3);
  else if(recMeaCh<0||recRefCh<0||recMeaCh>=inCount||recRefCh>=inCount
   ||!ins[recMeaCh]||!ins[recRefCh]
   ||!(inUseMask.load()>>recMeaCh&1)||!(inUseMask.load()>>recRefCh&1))
   invalidateSweepRecord(2);
  else if(gen.type.load()!=recGenType.load()
   ||gen.wavGen.load()!=recWavGen.load()
   ||streamGen.load()!=recStreamGen.load()
   ||std::abs(trimDb[0].load()-recTrimDb[0].load())>0.01
   ||std::abs(trimDb[1].load()-recTrimDb[1].load())>0.01
   ||genOutMask.load()!=recGenOutMask.load()
   ||outUseMask.load()!=recOutUseMask.load()
   ||loopbackOn.load()!=recLoopbackOn.load())
   invalidateSweepRecord(4);}
 for(int off=0;off<frames;off+=8192){
  int n=juce::jmin(8192,frames-off);
  const float* l=pairOk?ins[ps]+off:silence;
  const float* r=pairOk?ins[ps+1]+off:silence;
  multiDownstream=true;
  process(l,r,outL+off,outR+off,n,tsBase+(double)off/sr,pairOk?2:0,off==0&&(discontinuity||tsInvalid));
  multiDownstream=false;
  actualInputChannels=inCount;channelPresentMask=present;
  int ns=specActive.load(),nt=tfActive.load();
  // Spectrum theo specChan tuyet doi (mirror atomic): block co
  // NaN/inf thi day ban sanitize, khong de mau hong vao FFT/EMA
  // ke ca kenh ngoai cap pairStart.
  for(int i=0;i<ns;++i){
   int ch=specChanMirror[i].load(std::memory_order_acquire);
   if(ch<0||ch>=inCount||!ins[ch]||!(inUseMask.load()>>ch&1))continue;
   const float* src=ins[ch]+off;bool bad=false;
   for(int k=0;k<n;++k)if(inputSampleBad(src[k])){bad=true;break;}
   if(!bad)spectrumEngines[i].push(src,n);
   else{for(int k=0;k<n;++k)cleanL[(size_t)k]=clampInputSample(src[k]);
    spectrumEngines[i].push(cleanL.data(),n);}
   noteSpecPush(i,ch,n);
  }
  if(recClaimCurrent&&!recBlockOld&&recording.load()
     &&recClaimGen==recGeneration.load(std::memory_order_acquire)
     &&recMeaCh>=0&&recRefCh>=0&&recMeaCh<inCount&&recRefCh<inCount
     &&ins[recMeaCh]&&ins[recRefCh]){
   int pos=recCount.load();int room=(int)recMea.size()-pos;int m=juce::jmin(n,juce::jmax(0,room));
   bool bad=false;
   for(int k=0;k<m;++k){
    float a=ins[recMeaCh][off+k],b=ins[recRefCh][off+k];
    if(inputSampleBad(a)||inputSampleBad(b)){bad=true;break;}
    recMea[(size_t)pos+k]=a;recRef[(size_t)pos+k]=b;}
   // Chi publish count khi generation con nguyen: invalidate/
   // cancel/start giua chunk thi mau vua ghi nam ngoai count,
   // khong lot vao ban ghi luot moi.
   if(recClaimGen!=recGeneration.load(std::memory_order_acquire)
      ||!recording.load()){ /* bo chunk cu, khong publish */ }
   else if(bad)invalidateSweepRecord(5);
   else recCount=pos+m;
  }
  // TF Mea/Ref tuyet doi (mirror atomic) + sanitize tung kenh.
  for(int i=0;i<nt;++i){
   int mea=meaChMirror[i].load(std::memory_order_acquire);
   int ref=refChMirror[i].load(std::memory_order_acquire);
   if(mea==ref||mea<0||ref<0||mea>7||ref>7||mea>=inCount||ref>=inCount) continue;
   if(!ins[mea]||!ins[ref]||!(inUseMask.load()>>mea&1)||!(inUseMask.load()>>ref&1))continue;
   const float* ms=ins[mea]+off;const float* rs=ins[ref]+off;
   bool badM=false,badR=false;
   for(int k=0;k<n;++k){if(inputSampleBad(ms[k]))badM=true;
    if(inputSampleBad(rs[k]))badR=true;if(badM&&badR)break;}
   if(badM){for(int k=0;k<n;++k)cleanL[(size_t)k]=clampInputSample(ms[k]);ms=cleanL.data();}
   if(badR){for(int k=0;k<n;++k)cleanR[(size_t)k]=clampInputSample(rs[k]);rs=cleanR.data();}
   tfEngines[i].push(ms,rs,n);
  }
 }
}

juce::String AudioEngine::status() const{
 // UI thread: cap nhat cache cho callback (deviceLost/xruns backend)
 // de callback khong deref con tro backend.
 deviceLostCached.store(backend&&backend->deviceLost(),std::memory_order_release);
 backendXrunsCached.store(backend?backend->xruns():0,std::memory_order_release);
 if(backend&&backend->deviceLost())
  return juce::String::fromUTF8("Thiết bị đã rút/mất kết nối — cắm lại rồi bấm Làm mới thiết bị, Mở thiết bị, Chạy");
 juce::String s=backend?lastStatus+" | "+backend->status():lastStatus;
 if(tsXruns.load()>0)
  s+=juce::String::fromUTF8(" | timestamp xrun=")
    +juce::String((juce::int64)tsXruns.load());
 if(pairMissing())
  s+=juce::String::fromUTF8(" | thiếu cặp L/R: pairStart=")+juce::String(config.pairStart)
    +juce::String::fromUTF8(" nhưng chỉ có ")+juce::String(actualInputChannels.load())
    +juce::String::fromUTF8(" kênh vào thật — meter/scope/loopback cặp L/R đó không có dữ liệu");
 else if(inputIsMono())
  s+=juce::String::fromUTF8(" | thu mono 1 kênh (TF cần Mea+Ref 2 kênh)");
 return s;}
void AudioEngine::process(const float* inL,const float* inR,float* outL,float* outR,
                          int frames,double timestampSec,int inputChannels,bool discontinuity){
 // Callback (nhat la ASIO buffer nho): khong cap phat, khong khoa
 // nang, mot vong duy nhat cho meter+Generator+polarity. FFT/
 // feedback/repaint o UI thread, khong o day. KHONG ghi de gen.on/
 // gen.levelDb o day: setPinkEnabled/setGenerator la noi duy nhat
 // dieu khien, sweep tu tat thi o tat den khi nguoi dung phat lai.
 if(!inL||!outL||!outR||frames<=0) return;
 double srCfg=cfgSampleRateMirror.load(std::memory_order_acquire);
 double sr=(srCfg>=8000&&srCfg<=384000)?srCfg:48000;
 // Stereo that = khai >=2 VA callback >=2 VA hai con tro rieng.
 // Khai mono ma callback bao stereo (nhan doi) -> mono, R=0.
 int cfgInCh=cfgInputChannelsMirror.load(std::memory_order_acquire);
 bool stereo=cfgInCh>=2&&inputChannels>=2
             &&inR!=nullptr&&inR!=inL;
 if(!multiDownstream.load()){actualInputChannels=stereo?2:((inputChannels>=1
             ||cfgInCh>=1)?1:0);
  channelPresentMask=stereo?3:(actualInputChannels.load()>=1?1:0);}
 seenCallback=true;
 {uint64_t g=tfGeneration.load(std::memory_order_acquire);
  if(g!=appliedTfGen){appliedTfGen=g;for(auto&e:tfEngines)e.reset();}}
 if(stereo!=wasStereo){wasStereo=stereo;
  analyzeGen->fetch_add(1,std::memory_order_release);
  for(auto&e:tfEngines)e.reset(); analyzer.clear();}
 if(discontinuity){tsXruns.fetch_add(1);
  analyzeGen->fetch_add(1,std::memory_order_release);
  for(auto&e:tfEngines)e.reset(); analyzer.clear();
  lastTimestamp=-1.0;lastBlockFrames=0;}
 // Timestamp don dieu: ky vong = block truoc + frames truoc/sr.
 // Lui/nhay lon/NaN dem xrun + dong bo lai, audio van xu ly tiep.
 if(!std::isfinite(timestampSec)||timestampSec<0){
  tsXruns.fetch_add(1); analyzeGen->fetch_add(1,std::memory_order_release);
  lastTimestamp=-1.0;lastBlockFrames=0;
  for(auto&e:tfEngines)e.reset(); analyzer.clear();
 }else{
  double last=lastTimestamp.load();
  if(last>=0){
   double expected=last+(double)lastBlockFrames.load()/sr;
   double tol=1.5*frames/sr+0.002; // ~1 block + lam tron, khong nuot 50ms
   if(timestampSec<last||std::abs(timestampSec-expected)>tol){
    tsXruns.fetch_add(1); analyzeGen->fetch_add(1,std::memory_order_release);
    for(auto&e:tfEngines)e.reset(); analyzer.clear();}
  }
  lastTimestamp=timestampSec; lastBlockFrames=frames;
 }
 float peakL=0,peakR=0,outPeakL=0,outPeakR=0;
 double sumL=0,sumR=0,xy=0;
 int om=genOutMask.load(); bool loop=loopbackOn.load();
 // Tran trim theo crest: trim +24 khong day Generator qua peak tran,
 // limiter cuoi chi la luoi an toan, khong phai cach chuan hoa muc.
 double genLv=gen.levelDb.load(); int genTy=gen.type.load();
 // Trim tran theo crest lon hon giua WAV dang phat that (cached o
 // callback, khong phai crest WAV moi nap chua chuyen) va loai sap
 // chuyen: nap WAV crest thap khi cached crest cao dang phat khong
 // lam Trim day peak cached xen; sap chuyen crest cao cung bi tran.
 double crest=generatorTrimCrestDb(); // UI dung cung cong thuc nay
 // Electro v10: hold khoa dau ra RMS+Trim. Trim tho tang luc cached
 // crest cao (hieu dung ~0) roi cached chuyen WAV crest thap thi
 // Trim hieu dung khong duoc nhay +12 lam dau ra nhay cao khong
 // canh bao; kep theo tran hold toi khi xac nhan/Play moi go hold.
 double holdOut=genHoldOutputDb.load();
 auto trimEff=[&](double raw){
   double eff=effectiveTrimDbForCrest(genLv,crest,raw);
   if(holdOut<1e8)eff=juce::jmin(eff,holdOut-genLv);
   return eff;};
 float gL=(float)std::pow(10.0,trimEff(trimDb[0].load())/20.0);
 float gR=(float)std::pow(10.0,trimEff(trimDb[1].load())/20.0);
 double aMask=1.0-std::exp(-1.0/(sr*0.005));
 int outUse=outUseMask.load();
 double targetL=((om&1)&&(outUse&1))?1.0:0.0, targetR=((loop||(om&2))&&(outUse&2))?1.0:0.0;
 int pairBit=multiDownstream.load()?juce::jlimit(0,6,cfgPairStartMirror.load(std::memory_order_acquire)):0;
 auto pairUse=[&]{int m=inUseMask.load();return ((m>>pairBit&1)?1:0)|((m>>(pairBit+1)&1)?2:0);};
 bool inputBad=(pairUse()!=3);
 for(int i=0;i<frames;++i){
  int inUse=pairUse();
  float rawL=(inUse&1)?inL[i]:0.0f,rawR=(stereo&&(inUse&2))?inR[i]:0.0f; // bo tick Use = im lang
  if(inputSampleBad(rawL)||inputSampleBad(rawR)) inputBad=true;
  float l=clampInputSample(rawL),r=clampInputSample(rawR);
  peakL=juce::jmax(peakL,std::abs(l)); peakR=juce::jmax(peakR,std::abs(r));
  sumL+=(double)l*l; sumR+=(double)r*r; xy+=(double)l*r;
  float s=sanitizeSample(gen.next(sr)); // tu fade on/off/doi muc/loai
  maskGainL+=aMask*(targetL-maskGainL); // doi Output fade 5ms, khong click
  maskGainR+=aMask*(targetR-maskGainR);
  if(!std::isfinite(maskGainL)) maskGainL=targetL;
  if(!std::isfinite(maskGainR)) maskGainR=targetR;
  // Gioi han cuoi SAU trim: trim +24dB khong duoc day qua +/-0.99,
  // NaN/inf o bat ky tang nao thanh 0, khong vo loa/convert UB.
  outL[i]=limitSample((float)(s*maskGainL)*gL);
  outR[i]=limitSample((float)(s*maskGainR)*gR);
  outPeakL=juce::jmax(outPeakL,std::abs(outL[i]));
  outPeakR=juce::jmax(outPeakR,std::abs(outR[i]));
 }
 meter.inPeakL=peakL; meter.inPeakR=stereo?peakR:0.0f;
 meter.inRmsL=(float)std::sqrt(sumL/juce::jmax(1,frames));
 meter.inRmsR=stereo?(float)std::sqrt(sumR/juce::jmax(1,frames)):0.0f;
 meter.outPeakL=outPeakL; meter.outPeakR=outPeakR;
 meter.frames+=(uint64_t)frames;
 meter.xruns.store(backendXrunsCached.load(std::memory_order_acquire)+tsXruns.load());
 polCorr=(stereo&&sumL>1e-12&&sumR>1e-12)?xy/std::sqrt(sumL*sumR):0;
 int ns=specActive.load(),nt=tfActive.load();
 auto pushDownstream=[&](const float* l,const float* r,int n){
  if(stereo){
   ring.push(l,r,n); // ring co dinh, khong cap phat trong callback
   analyzer.push(l,r,n); // try_lock: UI dang phan tich thi bo qua
  }else{
   ring.pushMono(l,n); // scope R=0, polarity chua ro
   // analyzer/TF khong nhan du lieu mono gia (Mea==Ref nhan doi)
  }
  // Spectrum mono van chay: chon kenh R ma chi co mono thi lay kenh
  // mono that, khong lay R im lang/nhan doi.
  for(int i=0;!multiDownstream.load()&&i<ns;++i){
   int ch=specChanMirror[i].load(std::memory_order_acquire);
   if(ch<0||ch>=actualInputChannels.load()) continue; // thieu kenh: khong do, khong lay R gia
   if(!(inUseMask.load()>>ch&1)) continue; // bo tick Use: khong push, frame het live
   spectrumEngines[i].push(ch?r:l,n);
   noteSpecPush(i,ch,n);}
  if(stereo&&!multiDownstream.load()) for(int i=0;i<nt;++i){
   int mea=meaChMirror[i].load(std::memory_order_acquire);
   int ref=refChMirror[i].load(std::memory_order_acquire);
   if(!((mea==0&&ref==1)||(mea==1&&ref==0))) continue;
   tfEngines[i].push(mea?r:l,ref?r:l,n);}
 };
 if(!inputBad){
  pushDownstream(inL,stereo?inR:inL,frames);
 }else{
  // Block co NaN/inf: day ban sanitize theo chunk scratch, khong
  // de mau hong vao ring/FFT/TF lam hong vinh vien.
  for(int off=0;off<frames;off+=8192){
   int n=juce::jmin(8192,frames-off);
   int inUse=pairUse();
   for(int i=0;i<n;++i){cleanL[(size_t)i]=(inUse&1)?clampInputSample(inL[off+i]):0.0f;
    cleanR[(size_t)i]=(stereo&&(inUse&2))?clampInputSample(inR[off+i]):0.0f;}
   pushDownstream(cleanL.data(),cleanR.data(),n);
  }
 }
}

bool audioBackendSelfTest(juce::String& log){
 // CI207 stack overflow 0xC00000FD: AudioEngine ~200KB (ScopeRing
 // 128KB + cleanL/R 64KB), 11 locals trong ham nay vuot stack 1MB
 // Windows du moi local o scope rieng (MSVC cap slot rieng). Moi
 // AudioEngine selftest phai make_unique tren heap, khong stack.
 bool all=true; auto check=[&](const juce::String& n,bool ok){
  log+=juce::String(ok?"PASS ":"FAIL ")+n+"\n"; all=all&&ok;};
 auto U=[](const char*t){return juce::String::fromUTF8(t);};
 // Ghep thu/phat cung soundcard (khong can phan cung)
 std::vector<DeviceInfo> devs;
 auto mk=[&](BackendKind b,const char*id,const char*name,int in,int out){
  DeviceInfo d;d.backend=b;d.id=id;d.name=name;d.inputChannels=in;d.outputChannels=out;devs.push_back(d);};
 mk(BackendKind::WinMM,"winmm-in:0|Line (UMC204HD 192k)","Line (UMC204HD 192k)",2,0);
 mk(BackendKind::WinMM,"winmm-out:0|Speakers (UMC204HD 192k)","Speakers (UMC204HD 192k)",0,2);
 mk(BackendKind::WasapiShared,"wasapi-in:{A}","Line (UMC204HD 192k)",2,0);
 mk(BackendKind::WasapiShared,"wasapi-out:{B}","Speakers (UMC204HD 192k)",0,2);
 mk(BackendKind::Asio,"asio:UMC204HD","UMC204HD",2,2);
 mk(BackendKind::WinMM,"winmm-in:1|Microphone","Microphone",2,0);
 mk(BackendKind::WinMM,"winmm-out:1|Speakers","Speakers",0,2);
 check(U("WinMM ghép thu->phát cùng UMC204HD"),findPairedDevice(devs,0,false)==1);
 check(U("WinMM ghép phát->thu cùng UMC204HD"),findPairedDevice(devs,1,true)==0);
 check(U("WASAPI không ghép chéo sang WinMM"),findPairedDevice(devs,2,false)==3);
 check(U("ASIO thu/phát cùng driver"),findPairedDevice(devs,4,true)==4&&findPairedDevice(devs,4,false)==4);
 {auto sorted=devs;sortDevicesByBackendPriority(sorted);
  check(U("I-O ưu tiên hiển thị ASIO -> WASAPI -> Wave/Win"),
   sorted[0].backend==BackendKind::Asio&&sorted[1].backend==BackendKind::WasapiShared
   &&sorted[3].backend==BackendKind::WinMM);
  int pin=-1,pout=-1;
  check(U("Mặc định chưa chọn: cặp ASIO trước WASAPI/Wave"),
   preferredPairedDevice(devs,pin,pout)&&pin==4&&pout==4);
  std::vector<DeviceInfo> noAsio(devs.begin(),devs.begin()+4);
  check(U("Không ASIO: mặc định WASAPI trước Wave"),
   preferredPairedDevice(noAsio,pin,pout)&&pin==2&&pout==3);
  std::vector<DeviceInfo> waveOnly(devs.begin(),devs.begin()+2);
  check(U("Chỉ Wave: mặc định cặp Wave cùng soundcard"),
   preferredPairedDevice(waveOnly,pin,pout)&&pin==0&&pout==1);
  // WASAPI Exclusive dung thu tu Exclusive -> Shared -> Wave, va la
  // mac dinh khi khong ASIO/Shared.
  std::vector<DeviceInfo> excl;
  {DeviceInfo d;d.backend=BackendKind::WinMM;d.id="winmm-in:9|Line (UMC204HD)";
   d.name="Line (UMC204HD)";d.inputChannels=2;excl.push_back(d);
   d.id="winmm-out:9|Speakers (UMC204HD)";d.name="Speakers (UMC204HD)";
   d.inputChannels=0;d.outputChannels=2;excl.push_back(d);
   d.backend=BackendKind::WasapiExclusive;d.id="wasapi-ex-in:{E}";
   d.name="Line (UMC204HD)";d.inputChannels=2;d.outputChannels=0;excl.push_back(d);
   d.id="wasapi-ex-out:{F}";d.name="Speakers (UMC204HD)";
   d.inputChannels=0;d.outputChannels=2;excl.push_back(d);}
  {auto sortedEx=excl;sortDevicesByBackendPriority(sortedEx);
   check(U("I-O thứ tự WASAPI Exclusive trước Wave/Win"),
    sortedEx[0].backend==BackendKind::WasapiExclusive
    &&sortedEx[2].backend==BackendKind::WinMM);
   check(U("Không ASIO/Shared: mặc định WASAPI Exclusive trước Wave"),
    preferredPairedDevice(excl,pin,pout)&&pin==2&&pout==3);}
  // Cap 1/1 ASIO khong thang cap 2/2 du TF o WASAPI; trong cung backend
  // cap 2/2 thang cap 1/1 dung truoc.
  std::vector<DeviceInfo> monoVsTf;
  {DeviceInfo d;d.backend=BackendKind::Asio;d.id="asio:MonoCard";
   d.name="MonoCard";d.inputChannels=1;d.outputChannels=1;monoVsTf.push_back(d);
   d.backend=BackendKind::WasapiShared;d.id="wasapi-in:{T}";
   d.name="Line (UMC204HD)";d.inputChannels=2;d.outputChannels=0;monoVsTf.push_back(d);
   d.id="wasapi-out:{U}";d.name="Speakers (UMC204HD)";
   d.inputChannels=0;d.outputChannels=2;monoVsTf.push_back(d);}
  check(U("Cặp 1/1 không thắng cặp 2/2 đủ TF"),
   preferredPairedDevice(monoVsTf,pin,pout)&&pin==1&&pout==2);
  {std::vector<DeviceInfo> sameBackend(monoVsTf.begin()+1,monoVsTf.end());
   DeviceInfo m; m.backend=BackendKind::WasapiShared;m.id="wasapi-in:{M}";
   m.name="Line (MonoCard2)";m.inputChannels=1;m.outputChannels=0;
   sameBackend.insert(sameBackend.begin(),m);
   m.id="wasapi-out:{N}";m.name="Speakers (MonoCard2)";
   m.inputChannels=0;m.outputChannels=1;sameBackend.insert(sameBackend.begin()+1,m);
   check(U("Cùng backend: cặp 2/2 TF thắng cặp 1/1 đứng trước"),
    preferredPairedDevice(sameBackend,pin,pout)&&pin==2&&pout==3);}
  // Khong cap hoan chinh: fallback backend con thiet bi, khong de ASIO trong.
  std::vector<DeviceInfo> noPair;
  {DeviceInfo d;d.backend=BackendKind::WinMM;d.id="winmm-in:8|Microphone";
   d.name="Microphone";d.inputChannels=1;noPair.push_back(d);
   d.id="winmm-out:8|Speakers";d.name="Speakers";
   d.inputChannels=0;d.outputChannels=2;noPair.push_back(d);}
  {BackendKind wanted=BackendKind::Asio;int fi=-1,fo=-1;bool fb=false;
   check(U("Không cặp hoàn chỉnh: fallback Wave/Win còn thiết bị"),
    resolveIoDefaultBackend(noPair,false,BackendKind::Asio,{},{},wanted,fi,fo,fb)
    &&wanted==BackendKind::WinMM&&fi==-1&&fo==-1&&!fb);
   // Khoa con ghep duoc: giu nguyen. Khoa ASIO da mat: fallback uu tien.
   wanted=BackendKind::WinMM;
   check(U("Khóa còn ghép được: Refresh không tự nhảy backend"),
    !resolveIoDefaultBackend(devs,true,BackendKind::WinMM,
      "winmm-in:0|Line (UMC204HD 192k)","winmm-out:0|Speakers (UMC204HD 192k)",
      wanted,fi,fo,fb)&&wanted==BackendKind::WinMM&&!fb);
   wanted=BackendKind::Asio;
   check(U("ASIO đã khóa nhưng mất: fallback cặp ưu tiên, báo fellBack"),
    resolveIoDefaultBackend(devs,true,BackendKind::Asio,
      "asio:DaMat","asio:DaMat",wanted,fi,fo,fb)
    &&fb&&wanted==BackendKind::WasapiShared&&fi==2&&fo==3);}
  // TF/delay: Exclusive thang Shared khi cung cap 2/2.
  {std::vector<DeviceInfo> both;
   auto mk2=[&](BackendKind b,const char*id,const char*n,int i,int o){
    DeviceInfo d;d.backend=b;d.id=id;d.name=n;d.inputChannels=i;d.outputChannels=o;both.push_back(d);};
   mk2(BackendKind::WasapiShared,"wasapi-in:{S}","Line (UMC204HD)",2,0);
   mk2(BackendKind::WasapiShared,"wasapi-out:{T}","Speakers (UMC204HD)",0,2);
   mk2(BackendKind::WasapiExclusive,"wasapi-ex-in:{E}","Line (UMC204HD)",2,0);
   mk2(BackendKind::WasapiExclusive,"wasapi-ex-out:{F}","Speakers (UMC204HD)",0,2);
   int pi=-1,po=-1;auto sorted=both;sortDevicesByBackendPriority(sorted);
   check(U("TF/delay ưu tiên ASIO->Exclusive->Shared->Wave"),
    sorted[0].backend==BackendKind::WasapiExclusive
    &&preferredPairedDevice(both,pi,po)&&pi==2&&po==3
    &&backendName(BackendKind::WasapiExclusive)=="WASAPI Exclusive"
    &&backendName(BackendKind::WasapiShared)=="WASAPI Shared");}
  // Settings cu chi co backend mac dinh: khong khoa. Co id/tick: khoa.
  check(U("Settings cũ thiếu id/tick không khóa ưu tiên"),
   !settingsBackendChoiceLocked(false,false,false,false));
  check(U("Settings có id thiết bị đã khai thì khóa chọn tay"),
   settingsBackendChoiceLocked(true,false,false,false)
   &&settingsBackendChoiceLocked(false,false,true,false));}
 check(U("Tên chung chung Microphone/Speakers không tự ghép khác clock"),findPairedDevice(devs,5,false)==-1);
 check(U("Ghép index sai bị từ chối"),findPairedDevice(devs,99,false)==-1);
 // Video 27/12: WinMM cat ten thu "Headset Microphone (XS SoundCar"
 // phat "Speakers (XS SoundCard)" -> phai ghep duoc, khong im lang khong mo.
 mk(BackendKind::WinMM,"winmm-in:2|Headset Microphone (XS SoundCar","Headset Microphone (XS SoundCar",2,0);
 mk(BackendKind::WinMM,"winmm-out:2|Speakers (XS SoundCard)","Speakers (XS SoundCard)",0,2);
 check(U("WinMM tên cắt XS SoundCar/SoundCard ghép thu->phát"),findPairedDevice(devs,7,false)==8);
 check(U("WinMM tên cắt XS ghép phát->thu"),findPairedDevice(devs,8,true)==7);
 check(U("XS không ghép nhầm UMC204HD"),findPairedDevice(devs,7,false)!=1);
 mk(BackendKind::WinMM,"winmm-in:3|Line (USB HD 192k)","Line (USB HD 192k)",2,0);
 mk(BackendKind::WinMM,"winmm-out:3|Speakers (USB HD 192k)","Speakers (USB HD 192k)",0,2);
 check(U("Token chung USB/HD/192k không ghép"),findPairedDevice(devs,9,false)==-1);
 mk(BackendKind::WinMM,"winmm-out:4|Speakers (XS SoundCard)","Speakers (XS SoundCard)",0,2);
 check(U("Ghép mơ hồ hai ứng viên bị chặn"),findPairedDevice(devs,7,false)==-1);
 check(U("Một token hãng Behringer không ghép khác model"),!sameDeviceName("Line (Behringer)","Speakers (Behringer)"));
 check(U("Scarlett 2i2 không ghép Scarlett 4i4"),!sameDeviceName("Line (Scarlett 2i2)","Speakers (Scarlett 4i4)"));
 {DeviceInfo a=devs[0],b=devs[1];a.identity="hw:1:2";b.identity="hw:1:3";
  check(U("Identity khác nhau chặn ghép"),!samePhysicalDevice(a,b));
  b.identity="hw:1:2";check(U("Identity giống nhau ghép đúng clock"),samePhysicalDevice(a,b));}
 check(U("Chọn tay cặp mơ hồ XS bị chặn ở validate"),!validateDevicePair(devs,devs[7],devs[8]));
 check(U("Chọn tay cặp UMC rõ ràng qua validate"),validateDevicePair(devs,devs[0],devs[1]));
 // Mo cau hinh sai bi chan, khong de backend nua vo
 auto engOwned=std::make_unique<AudioEngine>(); AudioEngine& eng=*engOwned; StreamConfig bad; bad.input=devs[0]; bad.output=devs[3];
 check(U("Mở khác backend bị chặn"),eng.open(bad).failed()&&!eng.isOpen());
 StreamConfig bad2; bad2.input=devs[5]; bad2.output=devs[6];
 check(U("Mở khác thiết bị/clock bị chặn"),eng.open(bad2).failed()&&!eng.isOpen());
 StreamConfig bad3; bad3.input=devs[4]; bad3.output=devs[4]; bad3.sampleRate=22050;
 check(U("Mở sai tốc độ lấy mẫu bị chặn"),eng.open(bad3).failed()&&!eng.isOpen());
 check(U("Chạy khi chưa mở báo lỗi rõ"),eng.start().failed());
 eng.close(); eng.close();
 check(U("Đóng hai lần an toàn"),!eng.isOpen()&&!eng.deviceLost());
 // run188: identity/name/validate chat hon
 check(U("Hai token hãng/dòng không đủ ghép khác dòng"),!sameDeviceName("Line (Behringer UMC)","Speakers (Behringer Xenyx)"));
 check(U("Scarlett không model không ghép Scarlett 2i2"),!sameDeviceName("Line (Focusrite Scarlett)","Speakers (Focusrite Scarlett 2i2)"));
 {DeviceInfo a=devs[0],b=devs[1];a.identity="winmm:10:20";b.identity="winmm:10:20";
  a.name="Line (Behringer)";b.name="Speakers (Behringer)";
  check(U("WinMM wMid/wPid giống nhau chưa đủ ghép"),!samePhysicalDevice(a,b));
  a.name="Line (UMC204HD)";b.name="Speakers (UMC204HD)";
  check(U("WinMM model giống + tên model khớp thì ghép"),samePhysicalDevice(a,b));}
 {DeviceInfo a=devs[2],b=devs[3];a.identity="wasapi:{container-A}";b.identity="wasapi:{container-A}";
  check(U("WASAPI container giống ghép cùng chiếc"),samePhysicalDevice(a,b));
  b.identity="wasapi:{container-B}";
  check(U("WASAPI container khác chặn"),!samePhysicalDevice(a,b));}
 {DeviceInfo a=devs[2],b=devs[3];
  a.identity="wasapi:container:{00000000-0000-0000-0000-000000000000}";
  b.identity=a.identity; a.name="Line (Behringer)"; b.name="Speakers (Behringer)";
  check(U("WASAPI ContainerId GUID toàn 0 coi rỗng, không ghép"),!samePhysicalDevice(a,b));
  a.name="Line (UMC204HD)"; b.name="Speakers (UMC204HD)";
  check(U("GUID toàn 0 + tên model khớp thì ghép theo tên"),samePhysicalDevice(a,b));}
 {DeviceInfo ghostIn=devs[0],ghostOut=devs[1];
  ghostIn.id="winmm-in:99|Line (UMC204HD 192k)";ghostOut.id="winmm-out:99|Speakers (UMC204HD 192k)";
  check(U("Validate cặp ngoài danh sách bị chặn"),!validateDevicePair(devs,ghostIn,ghostOut));}
 // Generator state giu nguyen qua open hong (restore khong reset)
 {auto gOwned=std::make_unique<AudioEngine>(); AudioEngine& g=*gOwned;g.streamRunning=true;g.setGenerator(2,1234.0,-30.0);g.setPinkEnabled(true,-30.0);
  g.setGeneratorOutputMask(1);g.setOutputTrimDb(0,-3.0);g.setLoopbackEnabled(true);
  StreamConfig bad4;bad4.input=devs[0];bad4.output=devs[3];
  bool failed=g.open(bad4).failed();
  check(U("Open hỏng giữ nguyên Generator/Pink/trim/loopback"),
   failed&&g.generatorType()==2&&g.generatorFreq()==1234.0
   &&g.pinkEnabled()&&g.pinkLevelDbfs()==-30.0&&g.generatorOutputMask()==1
   &&g.outputTrimDb(0)==-3.0&&g.loopbackEnabled());}
 // levelCappedByCrest wrapper: Pink crest 14 tran RMS -14,1.
 {auto cOwned=std::make_unique<AudioEngine>(); AudioEngine& c=*cOwned;
  c.setGenerator(0,1000.0,-48.0);
  check(U("Crest capped: Pink -48 khong kep"),!c.levelCappedByCrest());
  c.setGenerator(0,1000.0,-14.1);
  check(U("Crest capped: Pink dung tran -14,1 khong kep"),!c.levelCappedByCrest());
  c.setGenerator(0,1000.0,0.0);
  check(U("Crest capped: Pink yeu cau 0 kep RMS -14,1"),
   c.levelCappedByCrest()&&std::abs(c.generatorLevelDb()+14.1)<0.01);
  c.setGenerator(3,1000.0,0.0); // Vuong crest 0 tran -0,1
  check(U("Crest capped: Vuong yeu cau 0 kep RMS -0,1"),
   c.levelCappedByCrest()&&std::abs(c.generatorLevelDb()+0.1)<0.01);
  c.setGeneratorLevel(-48.0);
  check(U("Crest capped: ha muc -48 het kep"),!c.levelCappedByCrest());}
 // Validate stream config day du truoc khi dong thiet bi cu
 {StreamConfig good;good.input=devs[0];good.output=devs[1];
  check(U("Validate cặp WinMM đúng qua"),validateStreamConfig(good,devs).isEmpty());
  StreamConfig c=good;c.bufferFrames=500;
  check(U("Validate buffer không lũy thừa 2 bị chặn"),validateStreamConfig(c,devs).isNotEmpty());
  c=good;c.bufferFrames=32;
  check(U("Validate buffer quá nhỏ bị chặn"),validateStreamConfig(c,devs).isNotEmpty());
  c=good;c.input.sampleRates={44100};
  check(U("Validate rate thu không hỗ trợ bị chặn"),validateStreamConfig(c,{}).isNotEmpty());
  c=good;c.output.sampleRates={96000};
  check(U("Validate rate phát không hỗ trợ bị chặn"),validateStreamConfig(c,{}).isNotEmpty());
  c=good;c.input.inputChannels=0;
  check(U("Validate thu 0 kênh bị chặn"),validateStreamConfig(c,{}).isNotEmpty());
  c=good;c.output.outputChannels=0;
  check(U("Validate phát 0 kênh bị chặn"),validateStreamConfig(c,{}).isNotEmpty());
  c=good;c.output=c.input;
  check(U("Validate thu=phát cùng endpoint bị chặn"),validateStreamConfig(c,{}).isNotEmpty());
  StreamConfig asio;asio.input=devs[4];asio.output=devs[4];
  check(U("Validate ASIO cùng id qua"),validateStreamConfig(asio,devs).isEmpty());
  asio.output.id="asio:Khac";
  check(U("Validate ASIO khác id bị chặn"),validateStreamConfig(asio,{}).isNotEmpty());
  asio.input.id="asio:";asio.output.id="asio:";
  check(U("Validate ASIO id rỗng bị chặn"),validateStreamConfig(asio,{}).isNotEmpty());
  // Danh sach that: trung id = mo ho, rate trong danh sach khong khop
  auto dup=devs;dup.push_back(devs[0]);
  check(U("Validate trùng id trong danh sách bị chặn"),
        validateStreamConfig(good,dup).isNotEmpty());
  auto rated=devs;rated[0].sampleRates={44100};
  check(U("Validate rate không khớp danh sách thật bị chặn"),
        validateStreamConfig(good,rated).isNotEmpty());
  check(U("Validate cặp mơ hồ XS bị chặn"),
        validateStreamConfig(StreamConfig{devs[7],devs[8],48000,512},devs).isNotEmpty());}
 // TF hop-gate truc tiep: compute khong mau moi khong doi average
 {TFEngine e;e.prepare(48000);
  std::vector<float> mea(16384),ref(16384);uint32_t s=99;
  for(int i=0;i<16384;++i){s=s*1664525u+1013904223u;
   ref[(size_t)i]=((s>>8)&0xffff)/32768.0f-1.0f;mea[(size_t)i]=ref[(size_t)i]*0.5f;}
  e.push(mea.data(),ref.data(),8192);
  auto f1=e.compute(6,0,16);uint64_t u1=e.averageUpdateCount();
  auto f2=e.compute(6,0,16);
  // 1 update depth16 chua du trung binh hieu dung: coherence NaN
  // (khong bia 100%), va NaN!=NaN nen so sanh phai NaN-aware.
  auto sameCoh=[](const std::vector<double>& a,
                  const std::vector<double>& b){
   if(a.size()!=b.size())return false;
   for(size_t i=0;i<a.size();++i)
    if(a[i]!=b[i]&&!(std::isnan(a[i])&&std::isnan(b[i])))return false;
   return true;};
  bool cohNan=true;
  for(double c:f1.coherence)if(std::isfinite(c))cohNan=false;
  check(U("TF compute không mẫu mới giữ nguyên mag/coh"),
        f1.valid&&cohNan&&f2.magDb==f1.magDb
        &&sameCoh(f2.coherence,f1.coherence)
        &&e.averageUpdateCount()==u1);
  e.push(mea.data(),ref.data(),1024);
  auto f3=e.compute(6,0,16);
  check(U("TF thêm <hop mẫu vẫn giữ nguyên average"),
        f3.magDb==f1.magDb&&e.averageUpdateCount()==u1);
  e.push(mea.data()+1024,ref.data()+1024,TFEngine::hopSize-1024);
  e.compute(6,0,16);
  check(U("TF đủ hop mẫu mới mới cập nhật average"),
        e.averageUpdateCount()==u1+1);
  check(U("TF golden hop-gate PASS"),
        eng.tfGolden().contains("hop-gate PASS"));}
 // Mono + timestamp + Generator cuc tri qua process() that
 {auto mOwned=std::make_unique<AudioEngine>(); AudioEngine& m=*mOwned;m.setActiveEngineCounts(1,1);
  const int n=8192;std::vector<float> in(n),outL(n),outR(n);
  for(int i=0;i<n;++i)in[(size_t)i]=(float)(0.1*std::sin(i*0.13));
  // Mono: backend bao 1 kenh, inR trung con tro inL (nhan doi cu)
  m.process(in.data(),in.data(),outL.data(),outR.data(),n,0.0,1);
  auto scope=m.scopePair();bool rZero=true;
  for(float v:scope.second)if(v!=0.0f)rZero=false;
  check(U("Mono: meter R=0, polarity 0, scope R im lặng"),
        m.inputIsMono()&&m.meters().inPeakR.load()==0
        &&m.meters().inRmsR.load()==0&&m.polarityCorrelation()==0&&rZero);
  check(U("Mono: TF invalid, không Mag/Coh giả"),!m.tf(0).valid&&!m.tfUsable(0));
  TFFrame mag,phase;m.tfPair(0,mag,phase);
  check(U("Mono: TF pair invalid"),!mag.valid&&!phase.valid);
  check(U("Mono: analyzer không phân tích giả"),!m.analyzeLoopback().valid);
  m.streamRunning=true;
  check(U("Mono: Spectrum vẫn chạy khi live"),m.spectrum(6,0).valid&&m.spectrumLive(0));
  m.setChannelUseMask8(0,3);
  check(U("Mono: bỏ tick Use specChan thì Spectrum đóng băng invalid"),!m.spectrum(6,0).valid&&!m.feedbackSpectrum(0).valid);
  m.setChannelUseMask8(3,3);m.streamRunning=false;
  check(U("Mono: Stop thì Spectrum frame cũ invalid"),!m.spectrum(6,0).valid);
  check(U("Mono: LiveIR invalid"),!m.liveIr(0).valid);
  // Timestamp don dieu dung nhip: khong xrun; lui/nhay/NaN: xrun
  uint64_t x0=m.timestampXruns();
  m.process(in.data(),in.data(),outL.data(),outR.data(),512,8192.0/48000,1);
  check(U("Timestamp đúng nhịp không xrun"),m.timestampXruns()==x0);
  m.process(in.data(),in.data(),outL.data(),outR.data(),512,0.0,1);
  check(U("Timestamp lùi bị đếm xrun"),m.timestampXruns()==x0+1);
  m.process(in.data(),in.data(),outL.data(),outR.data(),512,100.0,1);
  check(U("Timestamp nhảy lớn bị đếm xrun, audio vẫn xử lý"),
        m.timestampXruns()==x0+2&&m.meters().frames.load()>0);
  m.process(in.data(),in.data(),outL.data(),outR.data(),512,
            std::numeric_limits<double>::quiet_NaN(),1);
  check(U("Timestamp NaN bị đếm xrun"),m.timestampXruns()==x0+3);}
 {auto stOwned=std::make_unique<AudioEngine>(); AudioEngine& st=*stOwned;st.setActiveEngineCounts(1,1);
  st.config.input.inputChannels=2;st.syncConfigMirror(); // khai stereo + callback stereo
  const int n=8192;std::vector<float> l(n),r(n),outL(n),outR(n);
  uint32_t s=7;for(int i=0;i<n;++i){s=s*1664525u+1013904223u;
   r[(size_t)i]=((s>>8)&0xffff)/32768.0f-1.0f;l[(size_t)i]=r[(size_t)i]*0.5f;}
  st.tfSettings[0].meaCh=0;st.tfSettings[0].refCh=0; // Mea==Ref
  st.process(l.data(),r.data(),outL.data(),outR.data(),n,0.0,2);
  check(U("Stereo Mea==Ref: TF invalid, không nhận dữ liệu giả"),
        !st.inputIsMono()&&!st.tfUsable(0)&&!st.tf(0).valid);
  st.tfSettings[0].refCh=1; st.streamRunning=true;
  st.process(l.data(),r.data(),outL.data(),outR.data(),n,n/48000.0,2);
  check(U("Stereo Mea!=Ref dang chay: TF hợp lệ"),st.tfUsable(0)&&st.tf(0).valid);
  st.streamRunning=false;
  check(U("Stop: TF cu khong usable, khong ve nhu live"),
        !st.tfUsable(0)&&!st.tf(0).valid&&!st.liveIr(0).valid);
  st.streamRunning=true; st.setChannelUse(true,false,true,true);
  check(U("Bo tick Use Ref: TF khong usable"),!st.tfUsable(0));
  st.setChannelUse(true,true,false,true);
  std::vector<float> zi(n,0),zoL(n),zoR(n);
  st.setGenerator(2,1000,-20);st.setPinkEnabled(true,-20);
  for(int b=0;b<20;++b)st.process(zi.data(),zi.data(),zoL.data(),zoR.data(),512,b*512/48000.0,2);
  double pkL=0,pkR=0;for(int i=0;i<512;++i){pkL=std::max(pkL,(double)std::abs(zoL[i]));pkR=std::max(pkR,(double)std::abs(zoR[i]));}
  check(U("Bo tick Use Output L: L im, R co tieng"),pkL<1e-4&&pkR>0.01);
  st.setPinkEnabled(false,-48);st.setGenerator(0,1000,-20);
  check(U("Doi loai Generator sau tat khong tu bat"),!st.pinkEnabled()&&!st.gen.on.load());}
 {auto gOwned=std::make_unique<AudioEngine>(); AudioEngine& g=*gOwned;const double nan=std::numeric_limits<double>::quiet_NaN();
  const double inf=std::numeric_limits<double>::infinity();
  g.setGenerator(99,inf,100);
  check(U("setGenerator kẹp type/freq/level cực trị"),
        g.generatorType()==7&&g.generatorFreq()==1000&&g.generatorRequestedLevelDb()==0&&std::abs(g.generatorLevelDb()+4.8)<0.01);
  g.setGenerator(-5,nan,-100);
  check(U("setGenerator kẹp type âm/freq NaN/level thấp"),
        g.generatorType()==0&&g.generatorFreq()==1000&&g.generatorLevelDb()==-60);
  g.streamRunning=true;g.setPinkEnabled(true,nan);
  check(U("setPink NaN về -48"),g.pinkLevelDbfs()==-48&&g.generatorLevelDb()==-48);
  g.setOutputTrimDb(0,nan);g.setOutputTrimDb(1,inf);
  check(U("Trim NaN về 0, inf/24 kẹp +12, -inf kẹp -60"),
        g.outputTrimDb(0)==0&&g.outputTrimDb(1)==12
        &&clampTrimDb(24)==12&&clampTrimDb(-inf)==-60);
  // WAV qua AudioEngine + doi giua luc phat khong race/crash
  g.setGenerator(5,1000,-20);
  std::vector<float> w(4800,0.25f);w[3]=std::numeric_limits<float>::quiet_NaN();
  g.setWav(w,nan);
  std::vector<float> in(512,0),oL(512),oR(512);bool fin=true;
  for(int b=0;b<20;++b){if(b==10)g.setWav(std::vector<float>(2400,0.5f),48000);
   g.process(in.data(),in.data(),oL.data(),oR.data(),512,b*512/48000.0,1);
   for(float v:oL)fin=fin&&std::isfinite(v);}
  check(U("WAV đổi giữa lúc phát qua process hữu hạn"),fin);
  // Sweep da tu tat: process khong duoc bat lai
  g.setGenerator(4,1000,-20);g.setPinkEnabled(true,-20);
  // Mo phong dung Generator::next khi sweep xong: tat + done +
  // epoch cua luot phat hien tai (thieu epoch thi timer cu/moi
  // khong phan biet duoc, sweepFinished phai tu choi).
  g.gen.on=false;g.gen.sweepDoneEpoch=g.gen.epoch.load();
  g.gen.sweepDone=true;
  for(int b=0;b<10;++b)
   g.process(in.data(),in.data(),oL.data(),oR.data(),512,1.0+b*512/48000.0,1);
  check(U("Sweep đã tắt không bị process bật lại"),
        !g.gen.on.load()&&g.sweepFinished()&&!g.sweepFinished());
  // Bam Phat lai sau sweep xong: reset + chay lai
  g.gen.sweepDone=true;g.setPinkEnabled(true,-20);
  check(U("Phát lại sau sweep xong reset sweepDone"),
        g.gen.on.load()&&!g.gen.sweepDone.load());
  // Sweep xong +/- (API level) khong tu phat; Play moi truoc timer thi
  // sweepFinished epoch cu khong tat luot moi.
  g.gen.on=false;g.gen.sweepDone=true;g.gen.sweepDoneEpoch=g.generatorEpoch();
  g.setGeneratorLevel(-10);
  check(U("Sweep xong doi muc khong tu phat lai"),
        !g.gen.on.load()&&!g.pinkEnabled()&&g.generatorLevelDb()==-10
        &&g.pinkLevelDbfs()==-10);
  g.setPinkEnabled(true,-10); // Play lai truoc khi timer xu ly done cu
  check(U("Play moi sau sweep: timer epoch cu khong tat"),
        g.gen.on.load()&&g.pinkEnabled()&&!g.sweepFinished());
  g.gen.on=false;g.gen.sweepDone=true;g.gen.sweepDoneEpoch=g.generatorEpoch();
  check(U("Sweep xong dung epoch bao mot lan"),
        g.sweepFinished()&&!g.sweepFinished()&&!g.pinkEnabled());
  // Snapshot API: setGenerator khi tat dong bo pinkDb/gen level/editor
  g.setGenerator(0,1000,0);
  check(U("Snapshot Pink yeu cau 0, RMS that -14.1 (crest Stage5 successor 14dB), khong tu phat"),
        g.generatorRequestedLevelDb()==0
        &&std::abs(g.generatorLevelDb()+14.1)<0.01
        &&g.pinkLevelDbfs()==g.generatorLevelDb()&&!g.pinkEnabled());
  g.setGenerator(2,1000,0);
  check(U("Sine yeu cau 0 RMS that -3.11"),
        g.generatorRequestedLevelDb()==0&&std::abs(g.generatorLevelDb()+3.11)<0.01);
  { // Nap WAV crest thap khi dang phat khong tu tang RMS; Play moi go hold
   g.setGenerator(0,1000,-30);g.setPinkEnabled(true,-30);
   double before=g.generatorLevelDb();
   g.setWav(std::vector<float>(4800,0.25f),48000);g.setGenerator(5,1000,0);
   check(U("Nap WAV dang phat giu tran RMS phien, khong tu tang"),
         g.generatorRequestedLevelDb()==0&&g.generatorLevelDb()<=before+0.01);
   g.setPinkEnabled(false,0);g.setPinkEnabled(true,0);
   check(U("Play moi go hold WAV, RMS theo crest file"),
         std::abs(g.generatorLevelDb()+0.1)<0.01);
   std::vector<float> imp(1000000,0.0f);imp[0]=1.0f;
   g.setPinkEnabled(false,0);g.setWav(imp,48000);g.setGenerator(5,1000,0);
   check(U("WAV crest 60 qua engine: RMS/nhan -60.1 khong kep 24"),
         g.generatorCrestDb()>59&&std::abs(g.generatorLevelDb()+60.1)<0.05);}
  { // Hold WAV: chinh tay tang dan di theo tung buoc, cho canh bao
    // giu nguyen, Pink -24 xac nhan go hold dung -24.
   auto hOwned=std::make_unique<AudioEngine>(); AudioEngine& h=*hOwned;h.config.input.inputChannels=2;h.syncConfigMirror();h.setActiveEngineCounts(1,1);h.streamRunning=true;
   h.setGenerator(0,1000,-30);h.setPinkEnabled(true,-30);
   h.setWav(std::vector<float>(4800,0.25f),48000);h.setGenerator(5,1000,0);
   bool held=h.generatorHoldActive()&&std::abs(h.generatorLevelDb()+30)<0.01;
   h.setGeneratorLevel(-29);bool step1=std::abs(h.generatorLevelDb()+29)<0.01;
   h.setGeneratorLevel(-28);bool step2=std::abs(h.generatorLevelDb()+28)<0.01;
   h.setGenerator(5,1000,-10,true); // cho canh bao: giu RMS cu
   bool keep=std::abs(h.generatorLevelDb()+28)<0.01;
   check(U("Hold WAV tang dan theo muc tay, cho canh bao giu nguyen"),
         held&&step1&&step2&&keep);
   h.setGeneratorAndReleaseHold(0,1000,-24);h.setPinkEnabled(true,-24);
   check(U("Pink -24 xac nhan go hold WAV, RMS dung -24"),
         !h.generatorHoldActive()&&std::abs(h.generatorLevelDb()+24)<0.01);
   h.setGenerator(1,1000,0);
   check(U("White yeu cau 0 crest 4.77 RMS -4.87 engine khop callback"),
         std::abs(h.generatorCrestDb()-4.77)<0.01
         &&std::abs(h.generatorLevelDb()+4.87)<0.01);
   // WAV crest thap qua process that: RMS -0.1, khong -12.1 callback
   h.setPinkEnabled(false,0);h.setWav(std::vector<float>(4800,0.25f),48000);
   h.setGenerator(5,1000,0);h.setPinkEnabled(true,0);
   std::vector<float> zi(512,0),zoL(512),zoR(512);double e=0;long cnt=0;
   for(int b=0;b<100;++b){h.process(zi.data(),zi.data(),zoL.data(),zoR.data(),
     512,b*512/48000.0,2);
     if(b>=50)for(int i=0;i<512;++i){e+=(double)zoL[(size_t)i]*zoL[(size_t)i];++cnt;}}
   check(U("WAV crest 0 qua process RMS -0.1 khop nhan"),
         std::abs(h.generatorLevelDb()+0.1)<0.01
         &&std::abs(10*std::log10(e/juce::jmax(1L,cnt))+0.1)<0.5);
   // Electro v9: phat WAV crest cao, tat (fade chua chay callback
   // tiep = callback dung/audible treo), nap WAV crest thap yeu cau
   // 0: crest canh bao phai la dich thap de Play canh bao lai, ke
   // ca crest Trim con max cached cao.
   { std::vector<float> imp(4800,0.01f);imp[0]=1.0f;
     h.setPinkEnabled(false,0);h.setWav(imp,48000);
     h.setGenerator(5,1000,-20);h.setPinkEnabled(true,-20);
     for(int b=0;b<20;++b)h.process(zi.data(),zi.data(),zoL.data(),zoR.data(),
       512,b*512/48000.0,2);
     double cachedHi=h.generatorActiveCrestDb();
     h.setPinkEnabled(false,-20); // tat, khong process fade tiep
     h.setWav(std::vector<float>(4800,0.25f),48000);
     h.setGenerator(5,1000,0);
     h.gen.audibleAtomic.store(true); // mo phong con fade ban cu
     check(U("Play lai fade/callback dung canh bao crest dich thap, khong an cached cao"),
           cachedHi>30&&h.generatorTrimCrestDbForType(5)>30
           &&h.generatorWarningCrestDbForType(5)<0.01
           &&genNeedsWarningCrest(0,5,h.generatorWarningCrestDbForType(5),0)
           &&!genConfirmedAllows(0,5,h.generatorWarningCrestDbForType(5),0,-12.1,-1e9)); }
   // Electro v10 qua process that: phat WAV crest cao yeu cau 0
   // (RMS ~-35), tang Trim tho +12 (hieu dung ~0), nap WAV crest
   // thap: dau ra RMS process phai giu ~-35, khong nhay -11.
   { std::vector<float> imp(4800,0.01f);imp[0]=1.0f;
     h.setPinkEnabled(false,0);h.setWav(imp,48000);
     h.setGenerator(5,1000,0);h.setPinkEnabled(true,0);
     h.setOutputTrimDb(0,12);h.setOutputTrimDb(1,12);
     for(int b=0;b<20;++b)h.process(zi.data(),zi.data(),zoL.data(),zoR.data(),
       512,b*512/48000.0,2);
     double rmsHi=h.generatorLevelDb();
     h.setWav(std::vector<float>(4800,0.25f),48000);
     h.setGenerator(5,1000,0,true); // cho canh bao: giu phien cu
     e=0;cnt=0;
     for(int b=0;b<100;++b){h.process(zi.data(),zi.data(),zoL.data(),zoR.data(),
       512,b*512/48000.0,2);
       if(b>=50)for(int i=0;i<512;++i){e+=(double)zoL[(size_t)i]*zoL[(size_t)i];++cnt;}}
     double outRms=10*std::log10(e/juce::jmax(1L,cnt));
     check(U("Hold output la RMS sau Trim hieu dung"),std::abs(h.generatorHoldOutputDb()-rmsHi)<1.0&&std::abs(h.generatorEffectiveTrimDb(12))<1.0);
     check(U("Trim +12 crest cao chuyen WAV crest thap dau ra giu hold, khong nhay"),
           rmsHi<-30&&h.generatorHoldOutputDb()<1e8
           &&outRms<rmsHi+1.0&&outRms>-60);
     h.setOutputTrimDb(0,0);h.setOutputTrimDb(1,0);} }
  g.stop();
  check(U("Stop ep tat Generator, giu muc yeu cau"),
        !g.pinkEnabled()&&!g.gen.on.load()&&g.generatorRequestedLevelDb()==0);}
 { // Nguyen 28/12: -3 tat/bat lai khong roi ve -48; +/- lien tuc
   auto gOwned=std::make_unique<AudioEngine>(); AudioEngine& g=*gOwned;g.config.input.inputChannels=2;g.syncConfigMirror();g.setActiveEngineCounts(1,1);g.streamRunning=true;
   g.setGenerator(2,1000,-3);g.setPinkEnabled(true,-3);
   const int n=512;std::vector<float> in(n,0),oL(n),oR(n);
   auto rmsBlocks=[&](int blocks){double e=0;long cnt=0;
     for(int b=0;b<blocks;++b){g.process(in.data(),in.data(),oL.data(),oR.data(),n,b*n/48000.0,2);
       for(int i=0;i<n;++i){e+=(double)oL[(size_t)i]*oL[(size_t)i];++cnt;}}
     return 10*std::log10(e/juce::jmax(1L,cnt));};
   rmsBlocks(20);
   double rmsOn=rmsBlocks(50);
   check(U("Generator -3 qua process dung RMS -3"),std::abs(rmsOn+3)<1.0);
   g.setPinkEnabled(false,-48); // duong tat cu truyen -48
   // Muc YEU CAU giu -3; RMS that Sine bi tran crest -3,11
   // (peak -0,1 dBFS, nhu Sine yeu cau 0 o tren), khong ve -48.
   check(U("Tat Generator khong ghi de muc -3 thanh -48"),
         !g.pinkEnabled()&&g.generatorRequestedLevelDb()==-3
         &&std::abs(g.pinkLevelDbfs()+3.11)<0.01
         &&std::abs(g.generatorLevelDb()+3.11)<0.01);
   rmsBlocks(20); // fade tat
   g.setPinkEnabled(true,g.generatorRequestedLevelDb()); // bat lai muc da giu
   rmsBlocks(10);
   double rmsBack=rmsBlocks(50);
   check(U("Bat lai Generator -3 dung RMS, khong nho nhu -48"),
         std::abs(rmsBack+3)<1.0);
   bool cont=true;double prevRms=rmsBack;
   for(double lv=-4;lv>=-8;lv-=1){g.setPinkEnabled(true,lv);rmsBlocks(5);
     double r=rmsBlocks(25);cont=cont&&std::abs(r-lv)<1.2&&r<prevRms+0.3;prevRms=r;}
   check(U("Giam dB lien tuc khi dang phat dung muc tung buoc"),cont);}
 // Listed != cfg bi chan (kenh/ten/identity), du id trung
 {StreamConfig good;good.input=devs[0];good.output=devs[1];
  StreamConfig c=good;c.input.inputChannels=1;
  check(U("Validate khai mono, danh sách stereo bị chặn"),
        validateStreamConfig(c,devs).isNotEmpty());
  c=good;c.output.outputChannels=1;
  check(U("Validate khai phát mono, danh sách stereo bị chặn"),
        validateStreamConfig(c,devs).isNotEmpty());
  c=good;c.input.outputChannels=2;
  check(U("Validate kênh chéo khai sai bị chặn"),
        validateStreamConfig(c,devs).isNotEmpty());
  c=good;c.input.name="Line (Khac)";
  check(U("Validate tên khai khác danh sách bị chặn"),
        validateStreamConfig(c,devs).isNotEmpty());
  auto listed=devs;listed[0].identity="wasapi:container:{X}";
  check(U("Validate identity danh sách khác cfg bị chặn"),
        validateStreamConfig(good,listed).isNotEmpty());
  c=good;c.input.identity=listed[0].identity;
  check(U("Validate identity khớp danh sách qua"),
        validateStreamConfig(c,listed).isEmpty());}
 // Khai mono ma callback bao stereo (nhan doi): van mono that
 {auto mOwned=std::make_unique<AudioEngine>(); AudioEngine& m=*mOwned;m.setActiveEngineCounts(1,1);
  m.config.input.inputChannels=1;m.syncConfigMirror();
  const int n=8192;std::vector<float> l(n),r(n),oL(n),oR(n);
  for(int i=0;i<n;++i){l[(size_t)i]=(float)(0.2*std::sin(i*0.11));
   r[(size_t)i]=l[(size_t)i];} // R nhan doi L nhu WASAPI mono->stereo
  m.process(l.data(),r.data(),oL.data(),oR.data(),n,0.0,2);
  auto scope=m.scopePair();bool rZero=true;
  for(float v:scope.second)if(v!=0.0f)rZero=false;
  check(U("Khai mono + callback stereo: mono, R=0, TF invalid"),
        m.inputIsMono()&&m.inputChannelsActual()==1
        &&m.meters().inPeakR.load()==0&&m.polarityCorrelation()==0
        &&rZero&&!m.tfUsable(0)&&!m.tf(0).valid
        &&!m.analyzeLoopback().valid);
  m.streamRunning=true;
  check(U("Khai mono + callback stereo: Spectrum vẫn chạy khi live"),
        m.spectrum(6,0).valid);
  // Khai stereo ma callback mono: cung mono
  auto s2Owned=std::make_unique<AudioEngine>(); AudioEngine& s2=*s2Owned;s2.setActiveEngineCounts(1,1);
  s2.config.input.inputChannels=2;s2.syncConfigMirror();
  s2.process(l.data(),r.data(),oL.data(),oR.data(),n,0.0,1);
  check(U("Khai stereo + callback mono: mono, TF invalid"),
        s2.inputIsMono()&&s2.inputChannelsActual()==1&&!s2.tfUsable(0));}
 // Trim +12 qua muc: gioi han cuoi +/-0.99 sau trim, khong vo loa
 {auto gOwned=std::make_unique<AudioEngine>(); AudioEngine& g=*gOwned;g.config.input.inputChannels=2;g.syncConfigMirror();g.streamRunning=true;
  g.setGenerator(2,1000,-6);g.setPinkEnabled(true,-6);
  g.setGeneratorOutputMask(3);g.setOutputTrimDb(0,12);g.setOutputTrimDb(1,12);
  const int n=8192;std::vector<float> in(n,0),oL(n),oR(n);
  float peak=0;bool fin=true,limited=false;
  for(int b=0;b<20;++b){
   g.process(in.data(),in.data(),oL.data(),oR.data(),n,b*n/48000.0,1);
   for(int i=0;i<n;++i){fin=fin&&std::isfinite(oL[(size_t)i])
     &&std::isfinite(oR[(size_t)i]);
    peak=juce::jmax(peak,std::abs(oL[(size_t)i]));
    if(std::abs(oL[(size_t)i])>=0.989f)limited=true;}}
  check(U("Trim +12 tran crest: peak duoi tran, khong dua limiter xen"),
        fin&&peak<=0.99f&&!limited&&g.meters().outPeakL.load()<=0.99f);}
 // Sanitize: vao NaN/inf + trim cuc tri khong lam hong meter/scope/ra
 {auto gOwned=std::make_unique<AudioEngine>(); AudioEngine& g=*gOwned;g.config.input.inputChannels=2;g.syncConfigMirror();g.setActiveEngineCounts(1,1);g.streamRunning=true;
  g.setGenerator(2,1000,-20);g.setPinkEnabled(true,-20);
  g.setOutputTrimDb(0,12);g.setOutputTrimDb(1,-24);
  const int n=8192;std::vector<float> l(n),r(n),oL(n),oR(n);
  const float nanf=std::numeric_limits<float>::quiet_NaN();
  const float inff=std::numeric_limits<float>::infinity();
  for(int i=0;i<n;++i){l[(size_t)i]=(float)(0.1*std::sin(i*0.13));
   r[(size_t)i]=(float)(0.1*std::cos(i*0.13));}
  l[8100]=nanf;l[8101]=inff;r[8102]=-inff;r[8103]=nanf;
  g.process(l.data(),r.data(),oL.data(),oR.data(),n,0.0,2);
  bool fin=std::isfinite(g.meters().inPeakL.load())
   &&std::isfinite(g.meters().inPeakR.load())
   &&std::isfinite(g.meters().inRmsL.load())
   &&std::isfinite(g.meters().inRmsR.load())
   &&std::isfinite(g.polarityCorrelation());
  for(int i=0;i<n;++i)fin=fin&&std::isfinite(oL[(size_t)i])
   &&std::isfinite(oR[(size_t)i])&&std::abs(oL[(size_t)i])<=0.99f
   &&std::abs(oR[(size_t)i])<=0.99f;
  auto scope=g.scopePair();
  for(float v:scope.first)fin=fin&&std::isfinite(v);
  for(float v:scope.second)fin=fin&&std::isfinite(v);
  check(U("Sanitize NaN/inf vào: meter/scope/ra hữu hạn, kẹp 0.99"),fin);
  check(U("Sanitize helper NaN/inf về 0, quá mức kẹp 0.99"),
        sanitizeSample(nanf)==0&&sanitizeSample(inff)==0
        &&limitSample(nanf)==0&&limitSample(inff)==0
        &&limitSample(15.0f)==0.99f&&limitSample(-15.0f)==-0.99f
        &&limitSample(0.5f)==0.5f);}
 // Liet ke that 3 cong: CI co the khong co soundcard, chi doi khong crash
 // va moi thiet bi liet ke deu dung backend/kenh; so luong ghi log de doi chieu.
 auto allDevs=eng.listAllDevices(); int counts[5]={0,0,0,0,0}; bool sane=true;
 for(auto&d:allDevs){if(!isKnownBackend(d.backend))sane=false;else counts[(int)d.backend]++;
  if(d.id.isEmpty()||d.name.isEmpty()||(d.inputChannels<=0&&d.outputChannels<=0))sane=false;}
 log+=U("INFO thiết bị WinMM=")+juce::String(counts[0])+" WASAPI Shared="+juce::String(counts[1])
     +" WASAPI Exclusive="+juce::String(counts[2])+" ASIO="+juce::String(counts[3])+"\n";
 check(U("Liệt kê WinMM/WASAPI/ASIO không crash, dữ liệu hợp lệ"),sane);
 {auto gOwned=std::make_unique<AudioEngine>();AudioEngine&g=*gOwned;
  g.config.pairStart=0;g.config.sampleRate=48000;g.config.input.inputChannels=2;g.syncConfigMirror();g.actualInputChannels=2;
  g.streamRunning=true;g.channelPresentMask=0xFF;g.setChannelUseMask8(0xFF,3);
  g.lastTimestamp=-1.0;g.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  check(U("Ghi Mea/Ref bat dau"),g.startSweepRecord(0));
  std::vector<float> l(4800,0.1f),r(4800,0.2f),oL(4800),oR(4800);
  const float* ins[2]={l.data(),r.data()};
  g.processMulti(ins,2,oL.data(),oR.data(),4800,0.0);
  auto rec=g.stopSweepRecord();
  check(U("Ghi Mea/Ref dung count/thu tu"),rec.count==4800&&rec.mea[0]==0.1f&&rec.ref[0]==0.2f&&!rec.valid);
  g.lastTimestamp=-1.0;g.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  g.startSweepRecord(0);g.cancelSweepRecord();
  check(U("Ghi Mea/Ref huy xoa count"),g.stopSweepRecord().count==0);
  g.lastTimestamp=-1.0;g.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  g.config.pairStart=5;check(U("Ghi Mea/Ref pairStart khong chan kenh tuyet doi"),g.startSweepRecord(0));g.cancelSweepRecord();g.config.pairStart=0;
  g.tfSettings[0].meaCh=2;g.tfSettings[0].refCh=3;g.actualInputChannels=4;g.channelPresentMask=0xF;g.setChannelUseMask8(0x0c,3);
  g.lastTimestamp=-1.0;g.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  check(U("Ghi Mea3/Ref4 bat dau"),g.startSweepRecord(0));
  {std::vector<float> c0(4800,0.01f),c1(4800,0.02f),c2(4800,0.3f),c3(4800,0.4f),x(4800),y(4800);
   const float* ii[4]={c0.data(),c1.data(),c2.data(),c3.data()};
   g.processMulti(ii,4,x.data(),y.data(),4800,0.0);auto rr=g.stopSweepRecord();
   check(U("Ghi Mea3/Ref4 dung In3/In4"),rr.count==4800&&rr.mea[0]==0.3f&&rr.ref[0]==0.4f);}
  g.lastTimestamp=-1.0;g.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  g.actualInputChannels=3;check(U("Ghi kenh vuot actual tu choi"),!g.startSweepRecord(0));g.actualInputChannels=4;
  g.lastTimestamp=-1.0;g.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  g.tfSettings[0].meaCh=8;check(U("Ghi kenh >7 tu choi"),!g.startSweepRecord(0));g.tfSettings[0].meaCh=2;
  g.lastTimestamp=-1.0;g.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  g.setChannelUseMask8(0x04,3);check(U("Ghi Ref tat Use tu choi"),!g.startSweepRecord(0));
  g.tfSettings[0].meaCh=0;g.tfSettings[0].refCh=1;g.actualInputChannels=2;g.setChannelUseMask8(3,3);
  g.lastTimestamp=-1.0;g.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  g.tfSettings[0].meaCh=1;g.tfSettings[0].refCh=1;check(U("Ghi Mea/Ref cung kenh tu choi"),!g.startSweepRecord(0));
  g.tfSettings[0].meaCh=1;g.tfSettings[0].refCh=0;g.setChannelUseMask8(3,3);
  g.lastTimestamp=-1.0;g.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  check(U("Ghi Mea/Ref dao kenh bat dau"),g.startSweepRecord(0));
  {std::vector<float> a(480000,0.1f),b(480000,0.2f),x(480000),y(480000);const float* ii[2]={a.data(),b.data()};
   g.processMulti(ii,2,x.data(),y.data(),480000,0.0);auto rr=g.stopSweepRecord();
   check(U("Ghi Mea/Ref du 10s valid dao dung"),rr.valid&&rr.count==480000&&rr.mea[0]==0.2f&&rr.ref[0]==0.1f);}
  g.tfSettings[0].meaCh=0;g.tfSettings[0].refCh=1;g.setChannelUseMask8(1,3);
  g.lastTimestamp=-1.0;g.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  check(U("Ghi Mea/Ref tat Use tu choi"),!g.startSweepRecord(0));g.setChannelUseMask8(3,3);
  g.lastTimestamp=-1.0;g.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  g.startSweepRecord(0);g.stop();check(U("Ghi Mea/Ref stop xoa count"),!g.sweepRecording()&&g.stopSweepRecord().count==0);
  g.streamRunning=true;g.channelPresentMask=0xFF;g.actualInputChannels=2;g.setChannelUseMask8(3,3);
  g.lastTimestamp=-1.0;g.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  g.startSweepRecord(0);{std::vector<float> a(600000,0.1f),b(600000,0.0001f),x(600000),y(600000);a[575999]=0.3f;a[576000]=0.4f;const float* ii[2]={a.data(),b.data()};
   g.processMulti(ii,2,x.data(),y.data(),600000,0.0);auto rr=g.stopSweepRecord();
   check(U("Ghi Mea/Ref tran 12s + Ref yeu gate"),rr.count==576000&&!rr.valid&&rr.mea.back()==0.3f);}
  g.lastTimestamp=-1.0;g.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  g.actualInputChannels=2;g.startSweepRecord(0);{std::vector<float> a(480000,0.00001f),b(480000,0.2f),x(480000),y(480000);const float* ii[2]={a.data(),b.data()};
   g.processMulti(ii,2,x.data(),y.data(),480000,0.0);check(U("Ghi Mea yeu gate"),!g.stopSweepRecord().valid);}
  g.lastTimestamp=-1.0;g.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  g.actualInputChannels=2;g.streamRunning=true;g.channelPresentMask=0xFF;g.startSweepRecord(0);g.close();check(U("Ghi Mea/Ref close xoa count"),!g.sweepRecording()&&g.stopSweepRecord().count==0);
  g.config.pairStart=6;g.actualInputChannels=4;g.tfSettings[0].meaCh=2;g.tfSettings[0].refCh=3;
  g.setChannelUseMask8(0x0c,3);g.streamRunning=true;g.seenCallback=true;g.channelPresentMask=0xF;
  check(U("TF tuyet doi usable du pairStart thieu cap L/R"),g.tfUsable(0));
  check(U("Status thieu cap L/R khong ket luan khong do TF"),
   g.status().contains(U("thiếu cặp L/R"))&&!g.status().contains(U("không đo TF")));
  check(U("Loopback thieu cap L/R khong ket luan TF"),
   g.analyzeLoopback().summary.contains(U("loopback cặp L/R"))&&!g.analyzeLoopback().summary.contains("/TF"));}

 // ---- Vong B tranche 2: AudioEngine muc re (B-M07) ----
 { // Play-before-Run + start hai lan + Unknown, backend gia
  struct FakeBackend:IAudioBackend{int starts=0;bool lost=false;
   BackendKind kind() const override{return BackendKind::WinMM;}
   std::vector<DeviceInfo> listDevices() override{return{};}
   juce::Result open(const StreamConfig&,AudioCallback) override{return juce::Result::ok();}
   juce::Result start() override{++starts;return juce::Result::ok();}
   void stop() override{} void close() override{}
   juce::String status() const override{return "fake";}
   bool deviceLost() const override{return lost;}};
  auto eOwned=std::make_unique<AudioEngine>();AudioEngine&e=*eOwned;
  StreamConfig unknownCfg; // backend Unknown mac dinh
  check(U("Open backend Unknown bi chan, khong mo thiet bi"),
        e.open(unknownCfg).failed()&&!e.isOpen());
  e.backend=std::make_unique<FakeBackend>();
  auto* fake=static_cast<FakeBackend*>(e.backend.get());
  e.setGenerator(0,1000,-20);e.setPinkEnabled(true,-20);
  check(U("Play truoc Run khong arm phat, chi nho muc"),
        !e.pinkEnabled()&&!e.gen.on.load()&&e.generatorRequestedLevelDb()==-20);
  check(U("Run sau Play truoc khong phat ngay"),
        e.start().wasOk()&&fake->starts==1&&!e.pinkEnabled()&&!e.gen.on.load());
  e.setPinkEnabled(true,-20);
  check(U("Play khi dang chay moi phat"),e.pinkEnabled()&&e.gen.on.load());
  check(U("Start hai lan idempotent, khong pha trang thai"),
        e.start().wasOk()&&fake->starts==1&&e.streamRunning.load()&&e.pinkEnabled());
  e.stop();e.setPinkEnabled(true,-20);
  check(U("Play sau Stop chua Run van khong arm"),!e.pinkEnabled());
  check(U("Run lai sau Stop khong tu phat, starts tang dung 1"),
        e.start().wasOk()&&fake->starts==2&&!e.pinkEnabled());
  e.close();}
 { // NaN/inf da kenh ngoai pairStart + ghi Sweep stale cac duong
  auto eOwned=std::make_unique<AudioEngine>();AudioEngine&e=*eOwned;
  e.config.pairStart=0;e.config.sampleRate=48000;
  e.config.input.inputChannels=4;e.syncConfigMirror();
  e.setActiveEngineCounts(1,1);e.streamRunning=true;
  e.actualInputChannels=4;e.channelPresentMask=0xF;
  e.setChannelUseMask8(0xF,3);
  e.tfSettings[0].specChan=3;e.tfSettings[0].meaCh=2;e.tfSettings[0].refCh=3;
  e.syncTfMirror();
  const int n=16384;std::vector<float> c0(n,0.01f),c1(n,0.01f),c2(n),c3(n),oL(n),oR(n);
  const float nanf=std::numeric_limits<float>::quiet_NaN();
  const float inff=std::numeric_limits<float>::infinity();
  // Ke thua CI261: Ref broadband (khong sine hep de lai dai TF
  // NaN hop le), NaN/inf nam trong cua so FFT cuoi de sanitize
  // that su duoc kiem, Mea=Ref/2.
  uint32_t seedTf=12345;
  for(int i=0;i<n;++i){seedTf=seedTf*1664525u+1013904223u;
   c3[(size_t)i]=((seedTf>>8)&0xffff)/32768.0f-1.0f;
   c2[(size_t)i]=c3[(size_t)i]*0.5f;}
  c2[10000]=nanf;c2[11000]=inff;c3[12000]=-inff;c3[13000]=nanf;
  const float* ins[4]={c0.data(),c1.data(),c2.data(),c3.data()};
  e.processMulti(ins,4,oL.data(),oR.data(),n,0.0);
  auto fr=e.spectrum(6,0);bool fin=fr.valid;
  for(double v:fr.bandDb)fin=fin&&std::isfinite(v);
  check(U("NaN/inf kenh specChan ngoai pairStart khong hong Spectrum"),fin);
  auto fb=e.feedbackSpectrum(0);bool finFb=fb.valid;
  for(double v:fb.bandDb)finFb=finFb&&std::isfinite(v);
  check(U("NaN/inf da kenh khong hong feedback Spectrum chong hu"),finFb);
  auto tfFr=e.tf(0);bool magFin=tfFr.valid&&!tfFr.magDb.empty();
  for(double v:tfFr.magDb)magFin=magFin&&std::isfinite(v);
  check(U("NaN/inf Mea/Ref ngoai pairStart khong hong TF Mag"),magFin);
  e.setChannelUseMask8(0x7,3); // bo Use In4 = specChan+Ref
  check(U("Bo tick Use specChan: Spectrum/feedback invalid, TF khong usable"),
        !e.spectrum(6,0).valid&&!e.feedbackSpectrum(0).valid&&!e.tfUsable(0));
  e.setChannelUseMask8(0xF,3);
  // Ghi Sweep: discontinuity giua luot huy ban ghi
  std::vector<float> a(4800,0.1f),b(4800,0.2f),x(4800),y(4800);
  const float* ii[4]={a.data(),b.data(),a.data(),b.data()};
  e.lastTimestamp=-1.0;e.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  check(U("Ghi Sweep tranche2 bat dau"),e.startSweepRecord(0));
  e.processMulti(ii,4,x.data(),y.data(),4800,0.0);
  e.processMulti(ii,4,x.data(),y.data(),4800,4800/48000.0,true);
  auto r1=e.stopSweepRecord();
  check(U("Sweep discontinuity giua luot: stale, khong valid/Capture"),
        !r1.valid&&r1.stale&&r1.error.contains("discontinuity"));
  // Bo tick Use giua luot
  e.lastTimestamp=-1.0;e.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  e.startSweepRecord(0);e.processMulti(ii,4,x.data(),y.data(),4800,0.0);
  e.setChannelUseMask8(0x7,3);
  auto r2=e.stopSweepRecord();
  check(U("Sweep bo tick Use giua luot: stale, khong valid"),
        !r2.valid&&r2.stale);
  e.setChannelUseMask8(0xF,3);
  // Doi loai Generator giua luot
  e.lastTimestamp=-1.0;e.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  e.setGenerator(4,1000,-20);e.startSweepRecord(0);
  e.processMulti(ii,4,x.data(),y.data(),4800,0.0);
  e.setGenerator(0,1000,-20);
  auto r3=e.stopSweepRecord();
  check(U("Sweep doi Generator giua luot: stale, khong valid"),
        !r3.valid&&r3.stale);
  // Mau NaN trong ban ghi huy luot
  e.lastTimestamp=-1.0;e.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  e.startSweepRecord(0);
  std::vector<float> badA=a;badA[10]=nanf;
  const float* ib[4]={a.data(),b.data(),badA.data(),b.data()};
  e.processMulti(ib,4,x.data(),y.data(),4800,0.0);
  auto r4=e.stopSweepRecord();
  check(U("Sweep mau NaN Mea: stale, khong valid"),!r4.valid&&r4.stale);
  // RMS khong huu han o stop khong valid du du mau
  e.lastTimestamp=-1.0;e.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  e.startSweepRecord(0);
  std::vector<float> big(480000,0.1f),bigR(480000,0.2f),bx(480000),by(480000);
  const float* ibig[4]={big.data(),bigR.data(),big.data(),bigR.data()};
  e.processMulti(ibig,4,bx.data(),by.data(),480000,0.0);
  e.recMea[10]=nanf; // mo phong mau hong lot vao ban ghi
  auto r5=e.stopSweepRecord();
  check(U("Sweep RMS khong huu han du 10s van khong valid"),
        !r5.valid&&r5.count==480000);
  // Mat thiet bi (cache UI) giua luot
  e.lastTimestamp=-1.0;e.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  e.startSweepRecord(0);e.processMulti(ii,4,x.data(),y.data(),4800,0.0);
  e.deviceLostCached=true;
  e.processMulti(ii,4,x.data(),y.data(),4800,4800/48000.0);
  auto r6=e.stopSweepRecord();
  check(U("Sweep mat thiet bi giua luot: stale, khong valid"),
        !r6.valid&&r6.stale);
  e.deviceLostCached=false;
  // Callback cu old-block theo cay CI262: block truoc moc ke tiep
  // qua 2ms bi bo (khong ghi, khong huy), block dung moc ghi that.
  e.lastTimestamp=-1.0;e.lastBlockFrames=0;
  e.processMulti(ii,4,x.data(),y.data(),4800,10.0);
  check(U("Sweep old-block bat dau"),e.startSweepRecord(0));
  {std::vector<float> oldA(4800,0.9f),oldB(4800,0.9f);
   const float* io[4]={oldA.data(),oldB.data(),oldA.data(),oldB.data()};
   e.processMulti(io,4,x.data(),y.data(),4800,10.0,true);}
  e.processMulti(ii,4,x.data(),y.data(),4800,10.1);
  auto rOld=e.stopSweepRecord();
  check(U("Sweep callback cu old-block bi bo, block moi ghi dung"),
        rOld.count==4800&&!rOld.stale&&rOld.mea[0]==0.1f);
  // View/doi so engine giua luot
  e.lastTimestamp=-1.0;e.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  e.startSweepRecord(0);e.processMulti(ii,4,x.data(),y.data(),4800,0.0);
  e.invalidateSweepRecord(4);
  auto r7=e.stopSweepRecord();
  check(U("Sweep doi view (invalidate) giua luot: stale, khong valid"),
        !r7.valid&&r7.stale);
  // Vong D: Trim/output-mask giua Sweep invalidate, cung gia tri khong
  e.setGeneratorOutputMask(3);e.setOutputTrimDb(0,0);e.setOutputTrimDb(1,0);
  e.lastTimestamp=-1.0;e.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  e.startSweepRecord(0);e.processMulti(ii,4,x.data(),y.data(),4800,0.0);
  e.setOutputTrimDb(0,0);e.setGeneratorOutputMask(3);
  check(U("Sweep Trim/mask cung gia tri khong huy"),e.sweepRecording());
  e.setOutputTrimDb(0,3.0);
  auto r8=e.stopSweepRecord();
  check(U("Sweep doi Trim giua luot: stale, khong valid"),!r8.valid&&r8.stale);
  e.lastTimestamp=-1.0;e.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  e.setOutputTrimDb(0,0);e.startSweepRecord(0);
  e.processMulti(ii,4,x.data(),y.data(),4800,0.0);
  e.setGeneratorOutputMask(1);
  auto r9=e.stopSweepRecord();
  check(U("Sweep doi output-mask giua luot: stale, khong valid"),!r9.valid&&r9.stale);
  e.lastTimestamp=-1.0;e.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  e.setGeneratorOutputMask(3);e.startSweepRecord(0);
  e.processMulti(ii,4,x.data(),y.data(),4800,0.0);
  e.setChannelUseMask8(0xF,1);
  auto r10=e.stopSweepRecord();
  check(U("Sweep doi Out Use mask giua luot: stale, khong valid"),!r10.valid&&r10.stale);
  e.setChannelUseMask8(0xF,3);
  // Callback cu timestamp cu sau restart khong ghi vao head moi
  e.lastTimestamp=-1.0;e.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  e.startSweepRecord(0);e.processMulti(ii,4,x.data(),y.data(),4800,0.0);
  e.lastTimestamp=-1.0;e.lastBlockFrames=0; // moc ghi moi, tranh block test cu bi coi old-block
  e.cancelSweepRecord();e.startSweepRecord(0);
  std::vector<float> oldA(4800,0.9f),oldB(4800,0.9f);
  const float* iold[4]={oldA.data(),oldB.data(),oldA.data(),oldB.data()};
  e.processMulti(iold,4,x.data(),y.data(),4800,0.0); // block cu tre
  check(U("Sweep callback cu khong ghi head luot moi"),e.recCount.load()==0&&e.sweepRecording());
  e.processMulti(ii,4,x.data(),y.data(),4800,4800/48000.0);
  auto r11=e.stopSweepRecord();
  check(U("Sweep luot moi chi chua mau moi sau callback cu"),
        r11.count==4800&&r11.mea[0]==0.1f&&r11.ref[0]==0.2f);
  // Freshness: du lieu cu >600ms khong fresh o lan quan sat dau
  e.specLastPushMs[0]=juce::Time::getMillisecondCounter()-1000;
  check(U("Spectrum du lieu cu >600ms khong fresh"),!e.spectrum(6,0).valid);
  // Doi kenh: chua du frame FFT moi thi khong fresh du push vua xong
  e.tfSettings[0].specChan=2;e.syncTfMirror();
  e.processMulti(ins,4,oL.data(),oR.data(),4800,1.0);
  check(U("Spectrum doi kenh chua du frame FFT khong fresh"),!e.spectrum(6,0).valid);
  e.processMulti(ins,4,oL.data(),oR.data(),4800,1.1);
  check(U("Spectrum doi kenh du frame FFT moi fresh"),e.spectrum(6,0).valid);
  e.tfSettings[0].specChan=3;e.syncTfMirror();}
 // Vong F: huge-finite clamp truoc FFT/meter, xruns backend qua
 // meters(), analyze async an toan vong doi.
 {const float nanf=std::numeric_limits<float>::quiet_NaN();
  const float inff=std::numeric_limits<float>::infinity();
  check(U("Clamp mau vao: huge-finite kep 4, NaN/inf 0, headroom 2 giu"),
        clampInputSample(1e30f)==kMaxInputSample
        &&clampInputSample(-1e30f)==-kMaxInputSample
        &&clampInputSample(nanf)==0&&clampInputSample(inff)==0
        &&clampInputSample(2.0f)==2.0f&&inputSampleBad(1e30f)
        &&!inputSampleBad(2.0f));
  auto gOwned=std::make_unique<AudioEngine>();AudioEngine&g=*gOwned;
  g.config.input.inputChannels=2;g.syncConfigMirror();
  g.setActiveEngineCounts(1,1);g.streamRunning=true;
  const int n=8192;std::vector<float>l(n,1e30f),r(n,-1e30f),oL(n),oR(n);
  g.process(l.data(),r.data(),oL.data(),oR.data(),n,0.0,2);
  bool bounded=g.meters().inPeakL.load()<=kMaxInputSample
   &&g.meters().inPeakR.load()<=kMaxInputSample
   &&std::isfinite(g.meters().inRmsL.load())
   &&g.meters().inRmsL.load()<=kMaxInputSample
   &&std::isfinite(g.polarityCorrelation());
  auto scope=g.scopePair();
  for(float v:scope.first)bounded=bounded&&std::abs(v)<=kMaxInputSample;
  for(float v:scope.second)bounded=bounded&&std::abs(v)<=kMaxInputSample;
  auto fr=g.spectrum(6,0);
  for(double v:fr.bandDb)bounded=bounded&&std::isfinite(v);
  auto tf=g.tf(0);
  for(double v:tf.magDb)bounded=bounded&&std::isfinite(v);
  check(U("Mau huge-finite: meter/scope/Spectrum/TF huu han, kep 4"),
        bounded&&fr.valid&&tf.valid);}
 {struct FakeBackend:IAudioBackend{
   std::atomic<uint64_t> x{0};
   BackendKind kind() const override{return BackendKind::WinMM;}
   std::vector<DeviceInfo> listDevices() override{return{};}
   juce::Result open(const StreamConfig&,AudioCallback) override{
    return juce::Result::fail("fake");}
   juce::Result start() override{return juce::Result::ok();}
   void stop() override{} void close() override{}
   juce::String status() const override{return "fake";}
   uint64_t xruns() const override{return x.load();}};
  auto gOwned=std::make_unique<AudioEngine>();AudioEngine&g=*gOwned;
  auto fake=std::make_unique<FakeBackend>();FakeBackend* fp=fake.get();
  fp->x=7;g.backend=std::move(fake);
  bool first=g.meters().xruns.load()==7+g.timestampXruns();
  fp->x=19;
  check(U("meter.xruns lay tu backend qua meters(), khong cho status()"),
        first&&g.meters().xruns.load()==19+g.timestampXruns()
        &&g.backendXruns()==19);}
 {auto doneFlag=std::make_shared<std::atomic<bool>>(false);
  auto validFlag=std::make_shared<std::atomic<bool>>(true);
  {
   auto gOwned=std::make_unique<AudioEngine>();AudioEngine&g=*gOwned;
   g.config.input.inputChannels=2;g.syncConfigMirror();
   check(U("Analyze async done rong bi chan"),
         !g.analyzeLoopbackAsync(nullptr));
   bool started=g.analyzeLoopbackAsync(
     [doneFlag,validFlag](LoopbackResult r){
       validFlag->store(r.valid);doneFlag->store(true);});
   check(U("Analyze async khoi dong"),started);
   // Huy engine ngay khi thread phan tich co the dang chay:
   // shared analyzer/khoa/generation giu thread an toan.
  }
  for(int i=0;i<200000&&!doneFlag->load();++i)std::this_thread::yield();
  check(U("Analyze async xong sau khi huy engine, khong valid gia"),
        doneFlag->load()&&!validFlag->load());}
 return all;
}
}
