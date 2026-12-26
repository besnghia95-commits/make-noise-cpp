#include "Backends.h"
namespace mn {
class AsioBackend final:public IAudioBackend,public juce::AudioIODeviceCallback{
public:
 ~AsioBackend() override{close();}
 BackendKind kind() const override{return BackendKind::Asio;}
 std::vector<DeviceInfo> listDevices() override{
  std::vector<DeviceInfo> out; ensureType(); if(!type) return out;
  type->scanForDevices();
  for(auto& name:type->getDeviceNames(true)){
   DeviceInfo d; d.backend=kind(); d.id="asio:"+name; d.name=name; d.inputChannels=2; d.outputChannels=2; // provisional 2/2 for UI; real counts read on open
   d.sampleRates={44100,48000,96000}; d.note=juce::String::fromUTF8("ASIO 64-bit; driver 32-bit không nạp trong app 64-bit"); out.push_back(d);}
  return out;
 }
 juce::Result open(const StreamConfig& cfg,AudioCallback cb) override{
  close(); config=cfg; callback=std::move(cb); ensureType(); if(!type) return juce::Result::fail(juce::String::fromUTF8("JUCE_ASIO chưa bật"));
  juce::String name=cfg.input.id.fromFirstOccurrenceOf(":",false,false);
  device.reset(type->createDevice(name,name));
  if(!device) return juce::Result::fail(juce::String::fromUTF8("Không mở được ASIO driver: ")+name);
  juce::BigInteger inMask,outMask; inMask.setRange(0,2,true); outMask.setRange(0,2,true);
  silence.assign(8192,0); auto err=device->open(inMask,outMask,(double)cfg.sampleRate,cfg.bufferFrames);
  if(err.isNotEmpty()){device.reset();return juce::Result::fail(juce::String::fromUTF8("ASIO open lỗi: ")+err);}
  statusText="ASIO "+name+juce::String::fromUTF8(" vào=")+juce::String(device->getInputChannelNames().size())+" ra="+juce::String(device->getOutputChannelNames().size())+" "+" "+juce::String(device->getCurrentSampleRate(),0)+" Hz buffer "+juce::String(device->getCurrentBufferSizeSamples());
  return juce::Result::ok();
 }
 juce::Result start() override{ if(!device) return juce::Result::fail(juce::String::fromUTF8("ASIO chưa mở")); device->start(this); return juce::Result::ok(); }
 void stop() override{ if(device) device->stop(); }
 void close() override{ stop(); if(device){device->close(); device.reset();} }
 juce::String status() const override{return statusText+" latency="+juce::String(latencyFrames())+" xrun="+juce::String((juce::int64)xruns_.load());}
 int latencyFrames() const override{return device?device->getInputLatencyInSamples()+device->getOutputLatencyInSamples():0;}
 uint64_t xruns() const override{return xruns_.load();} bool deviceLost() const override{return lost.load();}
 void audioDeviceIOCallbackWithContext(const float* const* in,int numIn,float* const* out,int numOut,int frames,
                                       const juce::AudioIODeviceCallbackContext&) override{
  if((int)silence.size()<frames){xruns_.fetch_add(1);return;} // preallocated in open
  const float* inL=numIn>0?in[0]:silence.data(); const float* inR=numIn>1?in[1]:silence.data();
  float* outL=numOut>0?out[0]:nullptr; float* outR=numOut>1?out[1]:nullptr;
  for(int ch=0;ch<numOut;++ch) if(out[ch]) std::fill(out[ch],out[ch]+frames,0.0f);
  if(callback&&outL&&outR) callback(inL,inR,outL,outR,frames,0);
 }
 void audioDeviceAboutToStart(juce::AudioIODevice*) override{}
 void audioDeviceStopped() override{}
 void audioDeviceError(const juce::String&) override{lost=true;}
private:
 void ensureType(){ if(type) return; type.reset(juce::AudioIODeviceType::createAudioIODeviceType_ASIO()); }
 std::unique_ptr<juce::AudioIODeviceType> type; std::unique_ptr<juce::AudioIODevice> device;
 StreamConfig config; AudioCallback callback; std::vector<float> silence; std::atomic<uint64_t> xruns_{0}; std::atomic<bool> lost{false}; juce::String statusText{juce::String::fromUTF8("ASIO chưa mở")};
};
std::unique_ptr<IAudioBackend> makeAsioBackend(){return std::make_unique<AsioBackend>();}
}
