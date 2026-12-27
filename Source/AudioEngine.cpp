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
 if(cfg.input.inputChannels<2||cfg.output.outputChannels<2)
  return juce::Result::fail(juce::String::fromUTF8("Cần thiết bị 2 kênh vào + 2 kênh ra (Mea/Ref + phát L/R)"));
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
 // Giu trang thai Generator/Pink/muc qua doi cong + khoi phuc: close()
 // goi stop() tat Pink, khong duoc lam mat Pink dang phat do.
 bool keepPink=pinkOn.load(); double keepPinkDb=pinkDb.load();
 int keepGenType=gen.type.load(); double keepGenFreq=gen.freq.load();
 double keepGenLevel=gen.levelDb.load();
 auto restorePink=[this,keepPink,keepPinkDb,keepGenType,keepGenFreq,keepGenLevel]{
  gen.type=keepGenType; gen.freq=keepGenFreq; gen.levelDb=keepGenLevel;
  // Khong setPinkEnabled: no reset generator/xoa analyzer, lam sweep
  // chay lai tu dau va mat du lieu do dang tich luy khi doi cong.
  pinkDb=keepPinkDb; pinkOn=keepPink; gen.on=keepPink;};
 close(); // dong cu de tranh Exclusive/ASIO tu chan chinh minh khi mo thu
 auto r=trial->open(cfg,[this](auto* a,auto* b,auto* c,auto* d,int n,double t){process(a,b,c,d,n,t);});
 if(r.failed()){
  trial->close(); juce::String err=r.getErrorMessage();
  if(hadOld){auto restore=makeBackend(old.input.backend);
   juce::Result rr=restore?restore->open(old,[this](auto* a,auto* b,auto* c,auto* d,int n,double t){process(a,b,c,d,n,t);})
                          :juce::Result::fail(juce::String::fromUTF8("backend cũ không khả dụng"));
   if(rr.wasOk()){
    backend=std::move(restore);config=old; restorePink();
    lastStatus=err+juce::String::fromUTF8(" — đã khôi phục thiết bị cũ");
    if(wasRunning){auto sr=start();
     if(sr.failed()) lastStatus+=juce::String::fromUTF8(" nhưng chạy lại lỗi: ")+sr.getErrorMessage();
     else lastStatus+=juce::String::fromUTF8(", đang chạy lại");}
    return juce::Result::fail(lastStatus);}
   meter.running=false;
   lastStatus=err+juce::String::fromUTF8(" — khôi phục thiết bị cũ cũng hỏng: ")+rr.getErrorMessage()
    +juce::String::fromUTF8(". Kiểm tra USB rồi Làm mới, chọn lại I-O, bấm Chạy");
   return juce::Result::fail(lastStatus);}
  meter.running=false;lastStatus=err;return r;}
 backend=std::move(trial);config=cfg;restorePink();analyzer.prepare(cfg.sampleRate);analyzer.clear();
 for(auto&e:spectrumEngines)e.prepare(cfg.sampleRate);for(auto&e:tfEngines)e.prepare(cfg.sampleRate);
 lastStatus=backend->status(); return r;
}
juce::Result AudioEngine::start(){ if(!backend) return juce::Result::fail(juce::String::fromUTF8("Chưa mở thiết bị"));
 auto r=backend->start(); meter.running=r.wasOk(); lastStatus=r.wasOk()?juce::String::fromUTF8("Đang chạy: ")+backend->status():r.getErrorMessage(); return r;}
void AudioEngine::stop(){ if(backend)backend->stop(); meter.running=false; pinkOn=false; lastStatus=juce::String::fromUTF8("Đã dừng (Pink tắt)"); }
void AudioEngine::close(){ stop(); if(backend){backend->close();backend.reset();} }
void AudioEngine::setPinkEnabled(bool on,double levelDbfs){
 pinkDb=juce::jlimit(-60.0,-6.0,levelDbfs); pinkOn=on;
 gen.levelDb=pinkDb.load(); gen.on=on; if(on){gen.reset();analyzer.clear();} }
juce::String AudioEngine::status() const{
 if(backend&&backend->deviceLost())
  return juce::String::fromUTF8("Thiết bị đã rút/mất kết nối — cắm lại rồi bấm Làm mới thiết bị, Mở thiết bị, Chạy");
 return backend?lastStatus+" | "+backend->status():lastStatus;}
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
 {DeviceInfo gone=devs[1];gone.id="winmm-out:9|Da rut";
  check(U("Cặp không còn trong danh sách bị chặn, không mở đoán"),!validateDevicePair(devs,devs[0],gone));}
 check(U("Channel mask mono FC"),channelMaskForChannels(1)==0x4u);
 check(U("Channel mask stereo FL|FR"),channelMaskForChannels(2)==0x3u);
 check(U("Channel mask 4 kênh FL|FR|BL|BR"),channelMaskForChannels(4)==0x33u);
 check(U("Channel mask 6 kênh 5.1 đủ bit"),channelMaskForChannels(6)==0x3fu);
 check(U("Channel mask 8 kênh 7.1 đủ bit"),channelMaskForChannels(8)==0x63fu);
 { // Hai chiec cung model UMC: ten trung -> mo ho -> chan, khong ghep clock nham
  std::vector<DeviceInfo> dup=devs;
  DeviceInfo extra=devs[1];extra.id="winmm-out:7|Speakers (UMC204HD 192k)";dup.push_back(extra);
  check(U("Hai soundcard cùng model mơ hồ bị chặn"),findPairedDevice(dup,0,false)==-1
        &&!validateDevicePair(dup,dup[0],dup[1]));}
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
