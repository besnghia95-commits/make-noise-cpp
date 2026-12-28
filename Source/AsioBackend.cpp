#include "Backends.h"
#if JUCE_WINDOWS
#include <windows.h>
#endif
namespace mn {
class AsioBackend final:public IAudioBackend,public juce::AudioIODeviceCallback{
public:
 ~AsioBackend() override{close();}
 BackendKind kind() const override{return BackendKind::Asio;}
 std::vector<DeviceInfo> listDevices() override{
  std::vector<DeviceInfo> out; ensureType(); if(!type) return out;
  type->scanForDevices();
  for(auto& name:type->getDeviceNames(true)){
   DeviceInfo d; d.backend=kind(); d.id="asio:"+name; d.name=name;
   std::unique_ptr<juce::AudioIODevice> probe(type->createDevice(name,name));
   if(probe){d.inputChannels=probe->getInputChannelNames().size();
    d.outputChannels=probe->getOutputChannelNames().size();
    for(auto r:probe->getAvailableSampleRates())d.sampleRates.push_back((int)r);
    d.note=juce::String(d.inputChannels)+juce::String::fromUTF8(" vào/")+juce::String(d.outputChannels)
     +juce::String::fromUTF8(" ra thật; ASIO 64-bit");}
   else d.note=juce::String::fromUTF8("Không đọc được kênh/Hz ASIO thật — kiểm tra driver 64-bit");
   out.push_back(d);}
  return out;
 }
 juce::Result open(const StreamConfig& cfg,AudioCallback cb) override{
  close(); config=cfg; callback=std::move(cb); lost=false; xruns_=0; framesDone.store(0); seenCallback.store(false); lastError={}; ensureType(); if(!type) return juce::Result::fail(juce::String::fromUTF8("JUCE_ASIO chưa bật"));
  juce::String name=cfg.input.id.fromFirstOccurrenceOf(":",false,false);
  device.reset(type->createDevice(name,name));
  if(!device) return juce::Result::fail(juce::String::fromUTF8("Không mở được ASIO driver: ")+name
   +juce::String::fromUTF8(" — kiểm tra USB, driver 64-bit của hãng, chương trình khác đang giữ"));
  int availIn=device->getInputChannelNames().size(),availOut=device->getOutputChannelNames().size();
  // Listed=cfg tai driver that (engine khong liet ke lai ASIO dang
  // chay): kenh driver doi khac khai thi bao Lam moi, khong mo sai.
  if(availIn!=cfg.input.inputChannels||availOut!=cfg.output.outputChannels){
   auto msg=juce::String::fromUTF8("ASIO ")+name
    +juce::String::fromUTF8(" khai ")+juce::String(cfg.input.inputChannels)
    +juce::String::fromUTF8(" vào/")+juce::String(cfg.output.outputChannels)
    +juce::String::fromUTF8(" ra nhưng driver thật ")
    +juce::String(availIn)+juce::String::fromUTF8(" vào/")
    +juce::String(availOut)
    +juce::String::fromUTF8(" ra — Làm mới thiết bị rồi chọn lại I-O");
   device.reset();return juce::Result::fail(msg);}
  if(availIn<1||availOut<1){
   auto msg=juce::String::fromUTF8("ASIO ")+name+juce::String::fromUTF8(" chỉ có ")
    +juce::String(availIn)+juce::String::fromUTF8(" vào/")
    +juce::String(availOut)
    +juce::String::fromUTF8(" ra, cần ít nhất 1 vào + 1 ra (Spectrum mono chạy, TF cần Mea+Ref)"); device.reset();
   return juce::Result::fail(msg);}
  // Mask kep boi khai cfg: khai mono chi mo 1 kenh, khong mo stereo
  // roi bao callback stereo lam Ref nhan doi/gia.
  juce::BigInteger inMask,outMask;
  inMask.setRange(0,juce::jmin(2,juce::jmin(availIn,cfg.input.inputChannels)),true);
  outMask.setRange(0,juce::jmin(2,juce::jmin(availOut,cfg.output.outputChannels)),true);
  int bufCap=juce::jmax(16384,cfg.bufferFrames*4); silence.assign((size_t)bufCap,0); scratchOut.assign((size_t)bufCap,0); auto err=device->open(inMask,outMask,(double)cfg.sampleRate,cfg.bufferFrames);
  if(err.isNotEmpty()){device.reset();return juce::Result::fail(juce::String::fromUTF8("ASIO open lỗi: ")+err);}
  if((int)device->getCurrentSampleRate()!=cfg.sampleRate){
   auto msg=juce::String::fromUTF8("ASIO ")+name+juce::String::fromUTF8(" đang chạy ")
    +juce::String(device->getCurrentSampleRate(),0)+juce::String::fromUTF8(" Hz, khác ")
    +juce::String(cfg.sampleRate)+juce::String::fromUTF8(" Hz đã chọn — đổi tốc độ trong bảng điều khiển ASIO của hãng rồi mở lại");
   device->close();device.reset();return juce::Result::fail(msg);}
  statusText="ASIO "+name+juce::String::fromUTF8(" vào=")+juce::String(device->getActiveInputChannels().countNumberOfSetBits())+"/"+juce::String(availIn)+juce::String::fromUTF8(" ra=")+juce::String(device->getActiveOutputChannels().countNumberOfSetBits())+"/"+juce::String(availOut)+" "+juce::String(device->getCurrentSampleRate(),0)+" Hz buffer "+juce::String(device->getCurrentBufferSizeSamples());
  return juce::Result::ok();
 }
 juce::Result start() override{ if(!device) return juce::Result::fail(juce::String::fromUTF8("ASIO chưa mở"));
  lost=false; lastError={}; expectStop=false; prioritySet=false; lastCallbackMs=0;
  framesDone.store(0); seenCallback.store(false); device->start(this);
  // isPlaying chua du: cho callback vao that (toi da ~600ms).
  // Khong callback thi bao loi ro, khong de RTA dung -120 im lang.
  for(int i=0;i<120&&framesDone.load()==0&&!lost.load();++i)
   juce::Thread::sleep(5);
  if(framesDone.load()==0){expectStop=true;device->stop();lost=true;
   return juce::Result::fail(juce::String::fromUTF8("ASIO mở được nhưng không có callback — kiểm tra driver UMC, chương trình khác đang giữ ASIO, rồi Làm mới và Chạy lại"));}
  return juce::Result::ok(); }
 void stop() override{ expectStop=true; if(device) device->stop(); }
 void close() override{ stop(); if(device){device->close(); device.reset();} }
 juce::String status() const override{return statusText+" frames="+juce::String((juce::int64)framesDone.load())+(lost.load()&&lastError.isNotEmpty()?" loi:"+lastError:"")+" latency="+juce::String(latencyFrames())+" xrun="+juce::String((juce::int64)xruns_.load());}
 int latencyFrames() const override{return device?device->getInputLatencyInSamples()+device->getOutputLatencyInSamples():0;}
 uint64_t xruns() const override{return xruns_.load();} bool deviceLost() const override{return lost.load();}
 void audioDeviceIOCallbackWithContext(const float* const* in,int numIn,float* const* out,int numOut,int frames,
                                       const juce::AudioIODeviceCallbackContext&) override{
  // Uu tien thread callback ASIO mot lan: UI FFT/repaint 20Hz khong
  // duoc lam callback tre deadline buffer nho gay dap tieng.
#if JUCE_WINDOWS
  if(!prioritySet.exchange(true))
   SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_TIME_CRITICAL);
#endif
  // Dem khoang tre callback >2,5 block = xrun that, hien o status.
  double now=juce::Time::getMillisecondCounterHiRes();
  double expectMs=config.sampleRate>0?1000.0*frames/config.sampleRate:0;
  if(lastCallbackMs>0&&expectMs>0&&now-lastCallbackMs>expectMs*2.5+2.0)
   xruns_.fetch_add(1);
  lastCallbackMs=now;
  for(int ch=0;ch<numOut;++ch) if(out[ch]) std::fill(out[ch],out[ch]+frames,0.0f);
  if(frames<=0) return;
  // Sanitize vao tai cho (buffer host cua JUCE): NaN/inf tu driver
  // thanh 0 truoc khi vao meter/FFT, khong hong vinh vien.
  for(int ch=0;ch<juce::jmin(2,numIn);++ch) if(in[ch]){
   float* p=const_cast<float*>(in[ch]); // buffer host JUCE, ghi duoc
   for(int i=0;i<frames;++i) p[i]=sanitizeSample(p[i]);}
  if(!callback) return;
  // Buffer driver lon hon du tru thi chia chunk xu ly tiep, KHONG
  // dien im lang ca block (dap tieng tung doan nhu ban cu).
  int cap=(int)silence.size();
  // Stereo that = callback >=2 VA khai >=2 (mask da kep, day la dai
  // an toan neu driver tra thua kenh da mo).
  int inCh=(numIn>1&&in[1]&&config.input.inputChannels>1)?2
           :((numIn>0&&in[0])?1:0);
  for(int off=0;off<frames;off+=cap){
   int n=juce::jmin(cap,frames-off);
   const float* inL=numIn>0&&in[0]?in[0]+off:silence.data();
   // Mono: inR la im lang + bao 1 kenh, KHONG nhan doi inL lam Ref gia
   const float* inR=inCh>=2?in[1]+off:silence.data();
   float* outL=numOut>0&&out[0]?out[0]+off:scratchOut.data();
   float* outR=numOut>1&&out[1]?out[1]+off:scratchOut.data();
   double ts=config.sampleRate>0?(double)framesDone.load()/config.sampleRate:0;
   callback(inL,inR,outL,outR,n,ts,inCh,false); // ASIO chua co host timestamp: chi dem tre callback
   seenCallback.store(true);framesDone.fetch_add((uint64_t)n);
  }
  // Gioi han cuoi tai backend + kenh ra vuot khai thi im lang.
  int outCap=juce::jlimit(0,2,config.output.outputChannels);
  for(int ch=0;ch<numOut;++ch) if(out[ch])
   for(int i=0;i<frames;++i)
    out[ch][i]=ch<outCap?limitSample(out[ch][i]):0.0f;
 }
 void audioDeviceAboutToStart(juce::AudioIODevice*) override{}
 void audioDeviceStopped() override{ if(!expectStop.load()) lost=true; } // rut USB/driver dung ngoai y muon
 void audioDeviceError(const juce::String& e) override{lastError=e;lost=true;}
private:
 void ensureType(){ if(type) return; type.reset(juce::AudioIODeviceType::createAudioIODeviceType_ASIO()); }
 std::unique_ptr<juce::AudioIODeviceType> type; std::unique_ptr<juce::AudioIODevice> device;
 StreamConfig config; AudioCallback callback; std::vector<float> silence,scratchOut; std::atomic<uint64_t> xruns_{0}; std::atomic<bool> lost{false},expectStop{true},prioritySet{false}; double lastCallbackMs=0; std::atomic<uint64_t> framesDone{0}; std::atomic<bool> seenCallback{false}; juce::String lastError; juce::String statusText{juce::String::fromUTF8("ASIO chưa mở")};
};
std::unique_ptr<IAudioBackend> makeAsioBackend(){return std::make_unique<AsioBackend>();}
}
