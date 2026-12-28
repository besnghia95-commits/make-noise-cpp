#include "AudioEngine.h"
#include <cmath>
#include <limits>
namespace mn {

AudioEngine::AudioEngine(){analyzer.prepare(48000);for(auto&e:spectrumEngines)e.prepare(48000);for(auto&e:tfEngines)e.prepare(48000);}
std::vector<DeviceInfo> AudioEngine::listAllDevices(){
 std::vector<DeviceInfo> all;
 std::unique_ptr<IAudioBackend> backends[]={makeAsioBackend(),makeWasapiBackend(false),makeWasapiBackend(true),makeWinMmBackend()}; // ASIO -> WASAPI -> Wave/Win
 for(auto& b:backends){ if(!b) continue; auto list=b->listDevices(); all.insert(all.end(),list.begin(),list.end()); }
 sortDevicesByBackendPriority(all); return all;
}
juce::Result AudioEngine::open(const StreamConfig& cfg){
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
   case BackendKind::Asio:return makeAsioBackend();}return nullptr;};
 auto trial=makeBackend(cfg.input.backend);
 if(!trial){lastStatus=juce::String::fromUTF8("Backend không khả dụng trên hệ điều hành này");return juce::Result::fail(lastStatus);}
 bool hadOld=backend!=nullptr,wasRunning=meter.running.load(); StreamConfig old=config;
 juce::String prevStatus=lastStatus;
 // Giu TOAN BO trang thai Generator/Pink qua doi cong + khoi phuc:
 // close() goi stop() tat Pink. Khoi phuc khong reset Generator,
 // khong xoa analyzer (setPinkEnabled co analyzer.clear()).
 struct GenState{bool pinkOn;double pinkDb;int type;double freq,levelDb;bool on;
  std::shared_ptr<const Generator::WavData> wav;
  int outMask;double trim[2];bool loopback;};
 GenState keep{pinkOn.load(),pinkDb.load(),gen.type.load(),gen.freq.load(),
  gen.levelDb.load(),gen.on.load(),gen.wavSnapshot(),
  genOutMask.load(),{trimDb[0].load(),trimDb[1].load()},
  loopbackOn.load()};
 auto restorePink=[this,keep]{
  // Doi/khoi phuc thiet bi: Generator EP TAT, khong tu phat tren loa
  // moi khong canh bao lai. Chi giu thong so/mask/trim.
  pinkOn=false;pinkDb=keep.pinkDb;gen.type=keep.type;gen.freq=keep.freq;
  gen.levelDb=keep.levelDb;gen.on=false;
  if(gen.wavSnapshot()!=keep.wav)gen.restoreWavSnapshot(keep.wav);
  genOutMask=keep.outMask;trimDb[0]=keep.trim[0];trimDb[1]=keep.trim[1];
  loopbackOn=keep.loopback;};
 close(); // dong cu de tranh Exclusive/ASIO tu chan chinh minh khi mo thu
 auto r=trial->open(cfg,[this](auto* a,auto* b,auto* c,auto* d,int n,double t,int ch,bool disc){process(a,b,c,d,n,t,ch,disc);});
 if(r.failed()){
  trial->close(); juce::String err=r.getErrorMessage();
  if(hadOld){auto restore=makeBackend(old.input.backend);
   juce::Result rr=restore?restore->open(old,[this](auto* a,auto* b,auto* c,auto* d,int n,double t,int ch,bool disc){process(a,b,c,d,n,t,ch,disc);})
                          :juce::Result::fail(juce::String::fromUTF8("backend cũ không khả dụng"));
   if(rr.wasOk()){
    backend=std::move(restore);config=old; restorePink();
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
 backend=std::move(trial);config=cfg;restorePink();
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
juce::Result AudioEngine::start(){ if(!backend) return juce::Result::fail(juce::String::fromUTF8("Chưa mở thiết bị"));
 lastTimestamp=-1.0;lastBlockFrames=0; // timestamp reset theo luot chay moi
 // Chay lai sau Stop: EMA TF/analyzer cua luot cu khong noi qua
 // khoang dung (phase/coherence cu khong phai so do hien tai).
 for(auto&e:tfEngines)e.reset(); analyzer.clear(); seenCallback=false;
 actualInputChannels=0; streamRunning=true; // callback co the den truoc start() tra ve
 auto r=backend->start(); meter.running=r.wasOk(); streamRunning=r.wasOk(); lastStatus=r.wasOk()?juce::String::fromUTF8("Đang chạy: ")+backend->status():r.getErrorMessage(); return r;}
void AudioEngine::stop(){ streamRunning=false; if(backend)backend->stop(); meter.running=false; pinkOn=false; gen.on=false; lastStatus=juce::String::fromUTF8("Đã dừng (Pink tắt)"); }
void AudioEngine::close(){ stop(); if(backend){backend->close();backend.reset();}
 actualInputChannels=0;seenCallback=false;lastTimestamp=-1.0;lastBlockFrames=0; }
void AudioEngine::setPinkEnabled(bool on,double levelDbfs){
 pinkDb=clampGenLevelDb(levelDbfs);
 bool was=pinkOn.exchange(on);
 gen.levelDb=pinkDb.load();
 // Sweep da tu tat (gen.on=false, sweepDone=true) ma bam Phat lai
 // thi reset chay lai tu dau; doi muc +/- khi dang phat that thi
 // khong reset (dap tieng video ASIO 28/12).
 bool sweepRestart=on&&(gen.type.load()==4||gen.type.load()==6)
                   &&gen.sweepDone.load();
 if(on&&(!was||sweepRestart)){gen.reset();analyzer.clear();}
 gen.on=on; } // reset truoc khi bat: callback khong thay sweep cu
LiveIrResult AudioEngine::liveIr(int idx){
 return tfUsable(idx)?tfEngines[idx&3].liveIr():LiveIrResult{};}
void AudioEngine::setTfChannels(int idx,int mea,int ref){
 auto&st=tfSettings[idx&3]; mea=mea?1:0; ref=ref?1:0;
 if(st.meaCh!=mea||st.refCh!=ref){st.meaCh=mea;st.refCh=ref;
  // Chi tang generation: audio thread reset TFEngine truoc block
  // dau tien cua cap kenh moi, tranh race fill ring/EMA tu UI.
  tfGeneration.fetch_add(1,std::memory_order_release);}}
TFFrame AudioEngine::tf(int idx){
 auto&st=tfSettings[idx&3];
 if(!tfUsable(idx)){TFFrame out;out.delayMs=st.delayMs;return out;}
 return tfEngines[idx&3].compute(st.bandsPerOctave,st.delayMs,st.avgDepth);}
void AudioEngine::tfPair(int idx,TFFrame& mag,TFFrame& phase){
 auto&st=tfSettings[idx&3];
 if(!tfUsable(idx)){mag=TFFrame();phase=TFFrame();
  mag.delayMs=st.delayMs;phase.delayMs=st.delayMs;return;}
 tfEngines[idx&3].computePair(st.bandsPerOctave,st.phaseBandsPerOctave,
                              st.delayMs,st.avgDepth,mag,phase);}
LoopbackResult AudioEngine::analyzeLoopback(){
 if(inputIsMono()){LoopbackResult r;
  r.summary=juce::String::fromUTF8("Thiết bị thu mono (1 kênh): không có Ref riêng nên không phân tích loopback/TF — chọn soundcard 2 kênh vào, Mea và Ref khác kênh");
  return r;}
 return analyzer.analyze();}
juce::String AudioEngine::status() const{
 if(backend&&backend->deviceLost())
  return juce::String::fromUTF8("Thiết bị đã rút/mất kết nối — cắm lại rồi bấm Làm mới thiết bị, Mở thiết bị, Chạy");
 juce::String s=backend?lastStatus+" | "+backend->status():lastStatus;
 if(tsXruns.load()>0)
  s+=juce::String::fromUTF8(" | timestamp xrun=")
    +juce::String((juce::int64)tsXruns.load());
 if(inputIsMono())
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
 double sr=(config.sampleRate>=8000&&config.sampleRate<=384000)
  ?config.sampleRate:48000;
 // Stereo that = khai >=2 VA callback >=2 VA hai con tro rieng.
 // Khai mono ma callback bao stereo (nhan doi) -> mono, R=0.
 bool stereo=config.input.inputChannels>=2&&inputChannels>=2
             &&inR!=nullptr&&inR!=inL;
 actualInputChannels=stereo?2:((inputChannels>=1
             ||config.input.inputChannels>=1)?1:0);
 seenCallback=true;
 {uint64_t g=tfGeneration.load(std::memory_order_acquire);
  if(g!=appliedTfGen){appliedTfGen=g;for(auto&e:tfEngines)e.reset();}}
 if(stereo!=wasStereo){wasStereo=stereo;
  for(auto&e:tfEngines)e.reset(); analyzer.clear();}
 if(discontinuity){tsXruns.fetch_add(1);
  for(auto&e:tfEngines)e.reset(); analyzer.clear();
  lastTimestamp=-1.0;lastBlockFrames=0;}
 // Timestamp don dieu: ky vong = block truoc + frames truoc/sr.
 // Lui/nhay lon/NaN dem xrun + dong bo lai, audio van xu ly tiep.
 if(!std::isfinite(timestampSec)||timestampSec<0){
  tsXruns.fetch_add(1); lastTimestamp=-1.0;lastBlockFrames=0;
  for(auto&e:tfEngines)e.reset(); analyzer.clear();
 }else{
  double last=lastTimestamp.load();
  if(last>=0){
   double expected=last+(double)lastBlockFrames.load()/sr;
   double tol=1.5*frames/sr+0.002; // ~1 block + lam tron, khong nuot 50ms
   if(timestampSec<last||std::abs(timestampSec-expected)>tol){
    tsXruns.fetch_add(1);
    for(auto&e:tfEngines)e.reset(); analyzer.clear();}
  }
  lastTimestamp=timestampSec; lastBlockFrames=frames;
 }
 float peakL=0,peakR=0,outPeakL=0,outPeakR=0;
 double sumL=0,sumR=0,xy=0;
 int om=genOutMask.load(); bool loop=loopbackOn.load();
 float gL=(float)std::pow(10.0,clampTrimDb(trimDb[0].load())/20.0);
 float gR=(float)std::pow(10.0,clampTrimDb(trimDb[1].load())/20.0);
 double aMask=1.0-std::exp(-1.0/(sr*0.005));
 int outUse=outUseMask.load();
 double targetL=((om&1)&&(outUse&1))?1.0:0.0, targetR=((loop||(om&2))&&(outUse&2))?1.0:0.0;
 bool inputBad=(inUseMask.load()!=3); // Use bo tick: day ban gated
 for(int i=0;i<frames;++i){
  int inUse=inUseMask.load();
  float rawL=(inUse&1)?inL[i]:0.0f,rawR=(stereo&&(inUse&2))?inR[i]:0.0f; // bo tick Use = im lang
  if(!std::isfinite(rawL)||!std::isfinite(rawR)) inputBad=true;
  float l=sanitizeSample(rawL),r=sanitizeSample(rawR);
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
 meter.xruns.store((backend?backend->xruns():0)+tsXruns.load());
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
  for(int i=0;i<ns;++i)
   spectrumEngines[i].push((stereo&&tfSettings[i].specChan)?r:l,n);
  if(stereo) for(int i=0;i<nt;++i){
   int mea=tfSettings[i].meaCh?1:0,ref=tfSettings[i].refCh?1:0;
   if(mea==ref) continue; // Mea==Ref: TF khong nhan du lieu gia
   tfEngines[i].push(mea?r:l,ref?r:l,n);}
 };
 if(!inputBad){
  pushDownstream(inL,stereo?inR:inL,frames);
 }else{
  // Block co NaN/inf: day ban sanitize theo chunk scratch, khong
  // de mau hong vao ring/FFT/TF lam hong vinh vien.
  for(int off=0;off<frames;off+=8192){
   int n=juce::jmin(8192,frames-off);
   int inUse=inUseMask.load();
   for(int i=0;i<n;++i){cleanL[(size_t)i]=(inUse&1)?sanitizeSample(inL[off+i]):0.0f;
    cleanR[(size_t)i]=(stereo&&(inUse&2))?sanitizeSample(inR[off+i]):0.0f;}
   pushDownstream(cleanL.data(),cleanR.data(),n);
  }
 }
}

bool audioBackendSelfTest(juce::String& log){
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
   preferredPairedDevice(waveOnly,pin,pout)&&pin==0&&pout==1);}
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
 AudioEngine eng; StreamConfig bad; bad.input=devs[0]; bad.output=devs[3];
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
 {AudioEngine g;g.setGenerator(2,1234.0,-30.0);g.setPinkEnabled(true,-30.0);
  g.setGeneratorOutputMask(1);g.setOutputTrimDb(0,-3.0);g.setLoopbackEnabled(true);
  StreamConfig bad4;bad4.input=devs[0];bad4.output=devs[3];
  bool failed=g.open(bad4).failed();
  check(U("Open hỏng giữ nguyên Generator/Pink/trim/loopback"),
   failed&&g.generatorType()==2&&g.generatorFreq()==1234.0
   &&g.pinkEnabled()&&g.pinkLevelDbfs()==-30.0&&g.generatorOutputMask()==1
   &&g.outputTrimDb(0)==-3.0&&g.loopbackEnabled());}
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
  check(U("TF compute không mẫu mới giữ nguyên mag/coh"),
        f1.valid&&f2.magDb==f1.magDb&&f2.coherence==f1.coherence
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
 {AudioEngine m;m.setActiveEngineCounts(1,1);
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
  check(U("Mono: Spectrum vẫn chạy"),m.spectrum(6,0).valid);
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
 {AudioEngine st;st.setActiveEngineCounts(1,1);
  st.config.input.inputChannels=2; // khai stereo + callback stereo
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
 {AudioEngine g;const double nan=std::numeric_limits<double>::quiet_NaN();
  const double inf=std::numeric_limits<double>::infinity();
  g.setGenerator(99,inf,100);
  check(U("setGenerator kẹp type/freq/level cực trị"),
        g.generatorType()==7&&g.generatorFreq()==1000&&g.generatorLevelDb()==-6);
  g.setGenerator(-5,nan,-100);
  check(U("setGenerator kẹp type âm/freq NaN/level thấp"),
        g.generatorType()==0&&g.generatorFreq()==1000&&g.generatorLevelDb()==-60);
  g.setPinkEnabled(true,nan);
  check(U("setPink NaN về -48"),g.pinkLevelDbfs()==-48&&g.generatorLevelDb()==-48);
  g.setOutputTrimDb(0,nan);g.setOutputTrimDb(1,inf);
  check(U("Trim NaN về 0, inf kẹp +24"),
        g.outputTrimDb(0)==0&&g.outputTrimDb(1)==24);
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
  g.gen.on=false;g.gen.sweepDone=true; // mo phong sweep vua xong
  for(int b=0;b<10;++b)
   g.process(in.data(),in.data(),oL.data(),oR.data(),512,1.0+b*512/48000.0,1);
  check(U("Sweep đã tắt không bị process bật lại"),
        !g.gen.on.load()&&g.sweepFinished()&&!g.sweepFinished());
  // Bam Phat lai sau sweep xong: reset + chay lai
  g.gen.sweepDone=true;g.setPinkEnabled(true,-20);
  check(U("Phát lại sau sweep xong reset sweepDone"),
        g.gen.on.load()&&!g.gen.sweepDone.load());}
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
 {AudioEngine m;m.setActiveEngineCounts(1,1);
  m.config.input.inputChannels=1;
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
  check(U("Khai mono + callback stereo: Spectrum vẫn chạy"),
        m.spectrum(6,0).valid);
  // Khai stereo ma callback mono: cung mono
  AudioEngine s2;s2.setActiveEngineCounts(1,1);
  s2.config.input.inputChannels=2;
  s2.process(l.data(),r.data(),oL.data(),oR.data(),n,0.0,1);
  check(U("Khai stereo + callback mono: mono, TF invalid"),
        s2.inputIsMono()&&s2.inputChannelsActual()==1&&!s2.tfUsable(0));}
 // Trim +24 qua muc: gioi han cuoi +/-0.99 sau trim, khong vo loa
 {AudioEngine g;g.config.input.inputChannels=2;
  g.setGenerator(2,1000,-6);g.setPinkEnabled(true,-6);
  g.setGeneratorOutputMask(3);g.setOutputTrimDb(0,24);g.setOutputTrimDb(1,24);
  const int n=8192;std::vector<float> in(n,0),oL(n),oR(n);
  float peak=0;bool fin=true,limited=false;
  for(int b=0;b<20;++b){
   g.process(in.data(),in.data(),oL.data(),oR.data(),n,b*n/48000.0,1);
   for(int i=0;i<n;++i){fin=fin&&std::isfinite(oL[(size_t)i])
     &&std::isfinite(oR[(size_t)i]);
    peak=juce::jmax(peak,std::abs(oL[(size_t)i]));
    if(std::abs(oL[(size_t)i])>=0.989f)limited=true;}}
  check(U("Trim +24 quá mức: đỉnh kẹp 0.99, hữu hạn"),
        fin&&peak<=0.99f&&limited&&g.meters().outPeakL.load()<=0.99f);}
 // Sanitize: vao NaN/inf + trim cuc tri khong lam hong meter/scope/ra
 {AudioEngine g;g.config.input.inputChannels=2;g.setActiveEngineCounts(1,1);
  g.setGenerator(2,1000,-20);g.setPinkEnabled(true,-20);
  g.setOutputTrimDb(0,24);g.setOutputTrimDb(1,-24);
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
 auto allDevs=eng.listAllDevices(); int counts[4]={0,0,0,0}; bool sane=true;
 for(auto&d:allDevs){counts[(int)d.backend]++;
  if(d.id.isEmpty()||d.name.isEmpty()||(d.inputChannels<=0&&d.outputChannels<=0))sane=false;}
 log+=U("INFO thiết bị WinMM=")+juce::String(counts[0])+" WASAPI Shared="+juce::String(counts[1])
     +" WASAPI Exclusive="+juce::String(counts[2])+" ASIO="+juce::String(counts[3])+"\n";
 check(U("Liệt kê WinMM/WASAPI/ASIO không crash, dữ liệu hợp lệ"),sane);
 return all;
}
}
