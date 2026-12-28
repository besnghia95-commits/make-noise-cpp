#include "AudioEngine.h"
#include <cmath>
namespace mn {

AudioEngine::AudioEngine(){analyzer.prepare(48000);for(auto&e:spectrumEngines)e.prepare(48000);for(auto&e:tfEngines)e.prepare(48000);}
std::vector<DeviceInfo> AudioEngine::listAllDevices(){
 std::vector<DeviceInfo> all;
 std::unique_ptr<IAudioBackend> backends[]={makeWinMmBackend(),makeWasapiBackend(false),makeWasapiBackend(true),makeAsioBackend()};
 for(auto& b:backends){ if(!b) continue; auto list=b->listDevices(); all.insert(all.end(),list.begin(),list.end()); }
 return all;
}
juce::Result AudioEngine::open(const StreamConfig& cfg){
 // Kiem tra TRUOC khi dong thiet bi dang chay: chon sai khong lam mat
 // thiet bi cu dang do tot.
 if(cfg.sampleRate!=44100&&cfg.sampleRate!=48000&&cfg.sampleRate!=96000)
  return juce::Result::fail(juce::String::fromUTF8("Tốc độ lấy mẫu không hỗ trợ: ")+juce::String(cfg.sampleRate));
 if(cfg.bufferFrames<64||cfg.bufferFrames>8192)
  return juce::Result::fail(juce::String::fromUTF8("Bộ đệm không hợp lệ: ")+juce::String(cfg.bufferFrames));
 if(cfg.input.inputChannels<1||cfg.output.outputChannels<1)
  return juce::Result::fail(juce::String::fromUTF8("Thiết bị không có kênh thu/phát"));
 if(cfg.input.backend!=cfg.output.backend) return juce::Result::fail(juce::String::fromUTF8("Chặn: thu/phát khác backend/clock — chọn cùng một soundcard"));
 if(cfg.input.backend==BackendKind::Asio&&cfg.input.id!=cfg.output.id) return juce::Result::fail(juce::String::fromUTF8("Chặn: ASIO thu/phát phải cùng driver/clock"));
 if(cfg.input.backend!=BackendKind::Asio&&!samePhysicalDevice(cfg.input,cfg.output)) return juce::Result::fail(juce::String::fromUTF8("Chặn: thu/phát khác thiết bị, khác clock (loopback yêu cầu cùng soundcard): ")+cfg.input.name+" / "+cfg.output.name);
 // Chon tay cung phai qua kiem mo ho trong danh sach that: hai ung vien
 // cung khop ten/identity thi khong mo doan, bao chon lai ro rang.
 if(cfg.input.backend!=BackendKind::Asio&&!validateDevicePair(listAllDevices(),cfg.input,cfg.output))
  return juce::Result::fail(juce::String::fromUTF8("Chặn: cặp thu/phát mơ hồ hoặc khác clock — chọn đúng một soundcard trong I-O Config: ")+cfg.input.name+" / "+cfg.output.name);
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
  std::vector<float> wav;double wavRate,wavNorm;size_t wavPos;
  int outMask;double trim[2];bool loopback;};
 GenState keep{pinkOn.load(),pinkDb.load(),gen.type.load(),gen.freq.load(),
  gen.levelDb.load(),gen.on.load(),gen.wav,gen.wavRate,gen.wavNorm,
  gen.wavPos.load(),genOutMask.load(),{trimDb[0].load(),trimDb[1].load()},
  loopbackOn.load()};
 auto restorePink=[this,keep]{
  pinkOn=keep.pinkOn;pinkDb=keep.pinkDb;gen.type=keep.type;gen.freq=keep.freq;
  gen.levelDb=keep.levelDb;gen.on=keep.on;gen.wav=keep.wav;
  gen.wavRate=keep.wavRate;gen.wavNorm=keep.wavNorm;gen.wavPos=keep.wavPos;
  genOutMask=keep.outMask;trimDb[0]=keep.trim[0];trimDb[1]=keep.trim[1];
  loopbackOn=keep.loopback;};
 close(); // dong cu de tranh Exclusive/ASIO tu chan chinh minh khi mo thu
 auto r=trial->open(cfg,[this](auto* a,auto* b,auto* c,auto* d,int n,double t){process(a,b,c,d,n,t);});
 if(r.failed()){
  trial->close(); juce::String err=r.getErrorMessage();
  if(hadOld){auto restore=makeBackend(old.input.backend);
   juce::Result rr=restore?restore->open(old,[this](auto* a,auto* b,auto* c,auto* d,int n,double t){process(a,b,c,d,n,t);})
                          :juce::Result::fail(juce::String::fromUTF8("backend cũ không khả dụng"));
   if(rr.wasOk()){
    backend=std::move(restore);config=old; restorePink();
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
 bool sameStream=hadOld&&old.input.id==cfg.input.id&&old.output.id==cfg.output.id
  &&old.sampleRate==cfg.sampleRate;
 if(!sameStream){analyzer.prepare(cfg.sampleRate);analyzer.clear();
  for(auto&e:spectrumEngines)e.prepare(cfg.sampleRate);
  for(auto&e:tfEngines)e.prepare(cfg.sampleRate);}
 lastStatus=backend->status(); return r;
}
juce::Result AudioEngine::start(){ if(!backend) return juce::Result::fail(juce::String::fromUTF8("Chưa mở thiết bị"));
 auto r=backend->start(); meter.running=r.wasOk(); lastStatus=r.wasOk()?juce::String::fromUTF8("Đang chạy: ")+backend->status():r.getErrorMessage(); return r;}
void AudioEngine::stop(){ if(backend)backend->stop(); meter.running=false; pinkOn=false; lastStatus=juce::String::fromUTF8("Đã dừng (Pink tắt)"); }
void AudioEngine::close(){ stop(); if(backend){backend->close();backend.reset();} }
void AudioEngine::setPinkEnabled(bool on,double levelDbfs){
 pinkDb=juce::jlimit(-60.0,-6.0,levelDbfs);
 bool was=pinkOn.exchange(on);
 gen.levelDb=pinkDb.load(); gen.on=on;
 // Chi reset khi BAT TU TAT. Doi muc +/- khi dang phat ma reset
 // pink/pha/WAV/sweep tung lan bam la dap tieng (video ASIO 28/12).
 if(on&&!was){gen.reset();analyzer.clear();} }
juce::String AudioEngine::status() const{
 if(backend&&backend->deviceLost())
  return juce::String::fromUTF8("Thiết bị đã rút/mất kết nối — cắm lại rồi bấm Làm mới thiết bị, Mở thiết bị, Chạy");
 return backend?lastStatus+" | "+backend->status():lastStatus;}
void AudioEngine::process(const float* inL,const float* inR,float* outL,float* outR,int frames,double){
 // Callback (nhat la ASIO buffer nho): khong cap phat, khong khoa,
 // khong pow()/exp() tung mau, mot vong duy nhat cho meter+Generator+
 // polarity. FFT/feedback/repaint o UI thread, khong o day.
 float peakL=0,peakR=0,outPeakL=0,outPeakR=0;
 double sumL=0,sumR=0,xy=0;
 bool on=pinkOn.load(); gen.on=on; gen.levelDb=pinkDb.load();
 int om=genOutMask.load(); bool loop=loopbackOn.load();
 float gL=(float)std::pow(10.0,trimDb[0].load()/20.0);
 float gR=(float)std::pow(10.0,trimDb[1].load()/20.0);
 double sr=config.sampleRate;
 double aMask=sr>0?1.0-std::exp(-1.0/(sr*0.005)):1.0;
 double targetL=(om&1)?1.0:0.0, targetR=(loop||(om&2))?1.0:0.0;
 for(int i=0;i<frames;++i){
  float l=inL[i],r=inR[i];
  peakL=juce::jmax(peakL,std::abs(l)); peakR=juce::jmax(peakR,std::abs(r));
  sumL+=(double)l*l; sumR+=(double)r*r; xy+=(double)l*r;
  float s=gen.next(sr); // tu fade on/off/doi muc/doi loai, khong cat cut
  maskGainL+=aMask*(targetL-maskGainL); // doi Output fade 5ms, khong click
  maskGainR+=aMask*(targetR-maskGainR);
  outL[i]=(float)(s*maskGainL)*gL;
  outR[i]=(float)(s*maskGainR)*gR; // Loopback: Ref = tin hieu phat goc
  outPeakL=juce::jmax(outPeakL,std::abs(outL[i]));
  outPeakR=juce::jmax(outPeakR,std::abs(outR[i]));
 }
 meter.inPeakL=peakL; meter.inPeakR=peakR;
 meter.inRmsL=(float)std::sqrt(sumL/juce::jmax(1,frames));
 meter.inRmsR=(float)std::sqrt(sumR/juce::jmax(1,frames));
 meter.outPeakL=outPeakL; meter.outPeakR=outPeakR;
 meter.frames+=(uint64_t)frames; if(backend) meter.xruns.store(backend->xruns());
 polCorr=(sumL>1e-12&&sumR>1e-12)?xy/std::sqrt(sumL*sumR):0;
 ring.push(inL,inR,frames); // ring co dinh, khong cap phat trong callback
 analyzer.push(inL,inR,frames); // try_lock: UI dang phan tich thi bo qua, khong cho
 int ns=specActive.load(),nt=tfActive.load();
 for(int i=0;i<ns;++i) spectrumEngines[i].push(tfSettings[i].specChan?inR:inL,frames);
 for(int i=0;i<nt;++i) tfEngines[i].push(tfSettings[i].meaCh?inR:inL,
                                         tfSettings[i].refCh?inR:inL,frames);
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
