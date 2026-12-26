#include "Backends.h"
#if JUCE_WINDOWS
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <avrt.h>
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"avrt.lib")
namespace mn {
template<class T> struct ComPtr{ T* p=nullptr; ComPtr()=default; ComPtr(const ComPtr&)=delete; ComPtr& operator=(const ComPtr&)=delete;
 ~ComPtr(){reset();} void reset(){if(p){p->Release();p=nullptr;}}
 T** put(){reset(); return &p;} T* operator->() const{return p;} explicit operator bool() const{return p!=nullptr;} };
struct ComInit{ HRESULT hr; ComInit():hr(CoInitializeEx(nullptr,COINIT_MULTITHREADED)){}
 ~ComInit(){if(hr==S_OK||hr==S_FALSE)CoUninitialize();} };
static juce::String deviceName(IMMDevice* dev){
 ComPtr<IPropertyStore> store; if(FAILED(dev->OpenPropertyStore(STGM_READ,store.put()))) return "WASAPI";
 PROPVARIANT v; PropVariantInit(&v); juce::String name="WASAPI";
 if(SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName,&v))&&v.pwszVal) name=juce::String(v.pwszVal);
 PropVariantClear(&v); return name;
}
class WasapiBackend final:public IAudioBackend{
public:
 explicit WasapiBackend(bool ex):exclusive(ex){}
 ~WasapiBackend() override{close();}
 BackendKind kind() const override{return exclusive?BackendKind::WasapiExclusive:BackendKind::WasapiShared;}
 std::vector<DeviceInfo> listDevices() override{
  std::vector<DeviceInfo> out; ComInit com;
  ComPtr<IMMDeviceEnumerator> en; if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(en.put())))) return out;
  for(auto flow:{eCapture,eRender}){
   ComPtr<IMMDeviceCollection> col; if(FAILED(en->EnumAudioEndpoints(flow,DEVICE_STATE_ACTIVE,col.put()))) continue;
   UINT count=0; col->GetCount(&count);
   for(UINT i=0;i<count;++i){ComPtr<IMMDevice> dev; if(FAILED(col->Item(i,dev.put()))) continue;
    LPWSTR id=nullptr; dev->GetId(&id); DeviceInfo d; d.backend=kind();
    d.id=(flow==eCapture?"wasapi-in:":"wasapi-out:")+juce::String(id?id:L""); if(id)CoTaskMemFree(id);
    d.name=deviceName(dev.p); if(flow==eCapture)d.inputChannels=2; else d.outputChannels=2;
    d.sampleRates={44100,48000,96000}; d.note=exclusive?juce::String::fromUTF8("Exclusive tự viết"):juce::String::fromUTF8("Shared tự viết"); out.push_back(d);}
  }
  return out;
 }
 juce::Result open(const StreamConfig& cfg,AudioCallback cb) override{
  close(); config=cfg; callback=std::move(cb);
  auto result=initEndpoint(cfg.input.id,true); if(result.failed()) return result;
  result=initEndpoint(cfg.output.id,false); if(result.failed()){close();return result;}
  statusText=backendName(kind())+juce::String::fromUTF8(" đã mở ")+juce::String(cfg.sampleRate)+" Hz"; return juce::Result::ok();
 }
 juce::Result start() override{
  if(!captureClient.p||!renderClient.p) return juce::Result::fail(juce::String::fromUTF8("WASAPI chưa mở"));
  if(running.load()) return juce::Result::ok();
  running=true; thread=std::thread([this]{runLoop();});
  HRESULT hr=renderClient->Start(); if(SUCCEEDED(hr)) hr=captureClient->Start();
  if(FAILED(hr)){running=false; if(captureEvent)SetEvent(captureEvent); if(thread.joinable())thread.join();
   return juce::Result::fail(juce::String::fromUTF8("WASAPI Start lỗi HRESULT ")+juce::String::toHexString((int)hr));}
  return juce::Result::ok();
 }
 void stop() override{ running=false; if(captureEvent)SetEvent(captureEvent); if(renderEvent)SetEvent(renderEvent);
  if(thread.joinable()) thread.join();
  if(captureClient.p)captureClient->Stop(); if(renderClient.p)renderClient->Stop(); }
 void close() override{ stop();
  captureService.reset(); renderService.reset(); captureClient.reset(); renderClient.reset();
  captureDevice.reset(); renderDevice.reset();
  if(captureEvent){CloseHandle(captureEvent);captureEvent=nullptr;}
  if(renderEvent){CloseHandle(renderEvent);renderEvent=nullptr;} }
 juce::String status() const override{return statusText+" latency="+juce::String(latencyFrames())+" frames xrun="+juce::String((juce::int64)xruns_.load());}
 int latencyFrames() const override{return captureLatency+renderLatency;} uint64_t xruns() const override{return xruns_.load();}
 bool deviceLost() const override{return lost.load();}
private:
 juce::Result initEndpoint(const juce::String& fullId,bool capture){
  ComInit com; // objects are MTA; worker thread also initializes COM
  juce::String id=fullId.fromFirstOccurrenceOf(":",false,false);
  ComPtr<IMMDeviceEnumerator> en;
  if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(en.put()))))
   return juce::Result::fail(juce::String::fromUTF8("Không tạo được WASAPI enumerator"));
  auto& device=capture?captureDevice:renderDevice;
  if(FAILED(en->GetDevice(id.toWideCharPointer(),device.put())))
   return juce::Result::fail(juce::String::fromUTF8("Không thấy endpoint WASAPI (đã rút?): ")+id);
  auto& client=capture?captureClient:renderClient;
  if(FAILED(device->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,(void**)client.put())))
   return juce::Result::fail(juce::String::fromUTF8("Không kích hoạt được WASAPI client"));
  WAVEFORMATEXTENSIBLE fmt{}; fmt.Format.wFormatTag=WAVE_FORMAT_EXTENSIBLE; fmt.Format.nChannels=2;
  fmt.Format.nSamplesPerSec=(DWORD)config.sampleRate; fmt.Format.wBitsPerSample=32;
  fmt.Format.nBlockAlign=8; fmt.Format.nAvgBytesPerSec=fmt.Format.nSamplesPerSec*8; fmt.Format.cbSize=22;
  fmt.Samples.wValidBitsPerSample=32; fmt.dwChannelMask=SPEAKER_FRONT_LEFT|SPEAKER_FRONT_RIGHT;
  fmt.SubFormat=KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
  WAVEFORMATEX* closest=nullptr;
  HRESULT hr=client->IsFormatSupported(exclusive?AUDCLNT_SHAREMODE_EXCLUSIVE:AUDCLNT_SHAREMODE_SHARED,
                                      &fmt.Format,exclusive?nullptr:&closest);
  if(closest) CoTaskMemFree(closest);
  if(hr!=S_OK) return juce::Result::fail(juce::String::fromUTF8("WASAPI không hỗ trợ float32 2 kênh ")+juce::String(config.sampleRate)+juce::String::fromUTF8(" Hz ở chế độ ")+(exclusive?"Exclusive":"Shared"));
  REFERENCE_TIME bufferDuration=exclusive?30000:100000; // 3ms / 10ms in 100ns
  hr=client->Initialize(exclusive?AUDCLNT_SHAREMODE_EXCLUSIVE:AUDCLNT_SHAREMODE_SHARED,
                        AUDCLNT_STREAMFLAGS_EVENTCALLBACK,bufferDuration,0,&fmt.Format,nullptr);
  if(hr==AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED){
   UINT32 aligned=0; if(SUCCEEDED(client->GetBufferSize(&aligned))&&aligned>0){
    REFERENCE_TIME alignedDuration=(REFERENCE_TIME)((double)aligned*10000000.0/config.sampleRate+0.5);
    hr=client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE,AUDCLNT_STREAMFLAGS_EVENTCALLBACK,alignedDuration,0,&fmt.Format,nullptr);
   }
  }
  if(FAILED(hr)) return juce::Result::fail(juce::String::fromUTF8("WASAPI Initialize lỗi HRESULT ")+juce::String::toHexString((int)hr));
  UINT32 frames=0; client->GetBufferSize(&frames); (capture?captureFrames:renderFrames)=frames;
  REFERENCE_TIME lat=0; if(SUCCEEDED(client->GetStreamLatency(&lat))) (capture?captureLatency:renderLatency)=(int)(lat*config.sampleRate/10000000);
  HANDLE ev=CreateEventW(nullptr,FALSE,FALSE,nullptr); (capture?captureEvent:renderEvent)=ev;
  if(FAILED(client->SetEventHandle(ev))) return juce::Result::fail(juce::String::fromUTF8("WASAPI SetEventHandle lỗi"));
  if(capture){ if(FAILED(client->GetService(IID_PPV_ARGS(captureService.put())))) return juce::Result::fail(juce::String::fromUTF8("WASAPI capture service lỗi")); }
  else { if(FAILED(client->GetService(IID_PPV_ARGS(renderService.put())))) return juce::Result::fail(juce::String::fromUTF8("WASAPI render service lỗi")); }
  return juce::Result::ok();
 }
 void runLoop(){
  ComInit com;
  DWORD taskIndex=0; HANDLE task=AvSetMmThreadCharacteristicsW(L"Pro Audio",&taskIndex);
  std::vector<float> inL(8192),inR(8192),outL(8192),outR(8192); // preallocated, callback no alloc
  while(running.load()){
   UINT32 packet=0; bool didWork=false;
   while(captureService.p&&SUCCEEDED(captureService->GetNextPacketSize(&packet))&&packet>0){
    BYTE* data=nullptr; UINT32 frames=0; DWORD flags=0;
    HRESULT gh=captureService->GetBuffer(&data,&frames,&flags,nullptr,nullptr); if(FAILED(gh)){lost=true;lostHr.store((int)gh);break;} if(flags&AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)xruns_.fetch_add(1);
    if(frames>8192){xruns_.fetch_add(1);captureService->ReleaseBuffer(frames);continue;} std::fill(outL.begin(),outL.begin()+frames,0.0f);std::fill(outR.begin(),outR.begin()+frames,0.0f);
    auto* src=(float*)data;
    for(UINT32 i=0;i<frames;++i){inL[i]=(flags&AUDCLNT_BUFFERFLAGS_SILENT)?0:src[i*2];
                                 inR[i]=(flags&AUDCLNT_BUFFERFLAGS_SILENT)?0:src[i*2+1];}
    if(callback) callback(inL.data(),inR.data(),outL.data(),outR.data(),(int)frames,0);
    captureService->ReleaseBuffer(frames); didWork=true;
    // render same frame count if space
    UINT32 padding=0; renderClient->GetCurrentPadding(&padding);
    UINT32 available=renderFrames>padding?renderFrames-padding:0;
    UINT32 toWrite=juce::jmin(frames,available);
    if(toWrite>0){ BYTE* dstBytes=nullptr;
     if(SUCCEEDED(renderService->GetBuffer(toWrite,&dstBytes))){ auto* dst=(float*)dstBytes;
      for(UINT32 i=0;i<toWrite;++i){dst[i*2]=outL[i];dst[i*2+1]=outR[i];}
      renderService->ReleaseBuffer(toWrite,0);} }
   }
   if(!didWork){ HANDLE events[2]={captureEvent,renderEvent}; WaitForMultipleObjects(2,events,FALSE,10); }
  }
  if(task) AvRevertMmThreadCharacteristics(task);
 }
 bool exclusive; StreamConfig config; AudioCallback callback; std::atomic<bool> running{false};
 std::thread thread; UINT32 captureFrames=0,renderFrames=0; int captureLatency=0,renderLatency=0; HANDLE captureEvent=nullptr,renderEvent=nullptr; std::atomic<uint64_t> xruns_{0}; std::atomic<bool> lost{false}; std::atomic<int> lostHr{0}; juce::String statusText{juce::String::fromUTF8("WASAPI chưa mở")};
 ComPtr<IMMDevice> captureDevice,renderDevice; ComPtr<IAudioClient> captureClient,renderClient;
 ComPtr<IAudioCaptureClient> captureService; ComPtr<IAudioRenderClient> renderService;
};
std::unique_ptr<IAudioBackend> makeWasapiBackend(bool ex){return std::make_unique<WasapiBackend>(ex);}
}
#else
namespace mn{std::unique_ptr<IAudioBackend> makeWasapiBackend(bool){return nullptr;}}
#endif
