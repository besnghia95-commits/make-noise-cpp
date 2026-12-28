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
template<class T> struct ComPtr{ T* p=nullptr; ~ComPtr(){if(p)p->Release();}
 T** put(){if(p){p->Release();p=nullptr;} return &p;} T* operator->() const{return p;} explicit operator bool() const{return p!=nullptr;} };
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
  std::vector<DeviceInfo> out; CoInitializeEx(nullptr,COINIT_MULTITHREADED);
  ComPtr<IMMDeviceEnumerator> en; if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(en.put())))) return out;
  for(auto flow:{eCapture,eRender}){
   ComPtr<IMMDeviceCollection> col; if(FAILED(en->EnumAudioEndpoints(flow,DEVICE_STATE_ACTIVE,col.put()))) continue;
   UINT count=0; col->GetCount(&count);
   for(UINT i=0;i<count;++i){ComPtr<IMMDevice> dev; if(FAILED(col->Item(i,dev.put()))) continue;
    LPWSTR id=nullptr; dev->GetId(&id); DeviceInfo d; d.backend=kind();
    d.id=(flow==eCapture?"wasapi-in:":"wasapi-out:")+juce::String(id?id:L""); if(id)CoTaskMemFree(id);
    d.name=deviceName(dev.p);
    if(flow==eCapture){d.inputChannels=0;
     ComPtr<IAudioClient> ac;
     if(SUCCEEDED(dev->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,(void**)ac.put()))){
      WAVEFORMATEX* mix=nullptr;
      if(SUCCEEDED(ac->GetMixFormat(&mix))&&mix){d.inputChannels=juce::jmin(8,(int)mix->nChannels);CoTaskMemFree(mix);}}
     if(d.inputChannels<=0)d.note="WASAPI không đọc được số kênh vào";}
    else d.outputChannels=2;
    d.sampleRates={44100,48000,96000}; if(d.note.isEmpty())d.note=exclusive?"Exclusive tự viết":"Shared tự viết"; else d.note+=(exclusive?" | Exclusive":" | Shared"); out.push_back(d);}
  }
  return out;
 }
 juce::Result openMulti(const StreamConfig& cfg,AudioCallbackMulti cb) override{
  close(); config=cfg; callbackMulti=std::move(cb); callback=nullptr;
  auto result=initEndpoint(cfg.input.id,true); if(result.failed()) return result;
  result=initEndpoint(cfg.output.id,false); if(result.failed()){close();return result;}
  statusText=backendName(kind())+" đã mở "+juce::String(cfg.sampleRate)+" Hz"; return juce::Result::ok();
 }
 juce::Result open(const StreamConfig& cfg,AudioCallback cb) override{
  close(); config=cfg; callback=std::move(cb); callbackMulti=nullptr;
  auto result=initEndpoint(cfg.input.id,true); if(result.failed()) return result;
  result=initEndpoint(cfg.output.id,false); if(result.failed()){close();return result;}
  statusText=backendName(kind())+" đã mở "+juce::String(cfg.sampleRate)+" Hz"; return juce::Result::ok();
 }
 juce::Result start() override{
  if(!captureClient.p||!renderClient.p) return juce::Result::fail("WASAPI chưa mở");
  running=true; captureClient->Start(); renderClient->Start();
  thread=std::thread([this]{runLoop();}); return juce::Result::ok();
 }
 void stop() override{ running=false; if(thread.joinable()) thread.join();
  if(captureClient.p)captureClient->Stop(); if(renderClient.p)renderClient->Stop(); }
 void close() override{ stop();
  captureService.p=nullptr; renderService.p=nullptr; captureClient.p=nullptr; renderClient.p=nullptr;
  captureDevice.p=nullptr; renderDevice.p=nullptr; }
 juce::String status() const override{return statusText;}
private:
 juce::Result initEndpoint(const juce::String& fullId,bool capture){
  CoInitializeEx(nullptr,COINIT_MULTITHREADED);
  juce::String id=fullId.fromFirstOccurrenceOf(":",false,false);
  ComPtr<IMMDeviceEnumerator> en;
  if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(en.put()))))
   return juce::Result::fail("Không tạo được WASAPI enumerator");
  auto& device=capture?captureDevice:renderDevice;
  if(FAILED(en->GetDevice(id.toWideCharPointer(),device.put())))
   return juce::Result::fail("Không thấy endpoint WASAPI (đã rút?): "+id);
  auto& client=capture?captureClient:renderClient;
  if(FAILED(device->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,(void**)client.put())))
   return juce::Result::fail("Không kích hoạt được WASAPI client");
  WAVEFORMATEXTENSIBLE fmt{}; fmt.Format.wFormatTag=WAVE_FORMAT_EXTENSIBLE; fmt.Format.nChannels=(WORD)(capture?juce::jlimit(1,8,config.inputChannelCount):2);
  fmt.Format.nSamplesPerSec=(DWORD)config.sampleRate; fmt.Format.wBitsPerSample=32;
  fmt.Format.nBlockAlign=(WORD)(fmt.Format.nChannels*4); fmt.Format.nAvgBytesPerSec=fmt.Format.nSamplesPerSec*fmt.Format.nBlockAlign; fmt.Format.cbSize=22;
  fmt.Samples.wValidBitsPerSample=32; fmt.dwChannelMask=fmt.Format.nChannels==1?SPEAKER_FRONT_CENTER:((1u<<fmt.Format.nChannels)-1);
  fmt.SubFormat=KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
  WAVEFORMATEX* closest=nullptr;
  HRESULT hr=client->IsFormatSupported(exclusive?AUDCLNT_SHAREMODE_EXCLUSIVE:AUDCLNT_SHAREMODE_SHARED,
                                      &fmt.Format,exclusive?nullptr:&closest);
  if(closest) CoTaskMemFree(closest);
  if(hr!=S_OK) return juce::Result::fail("WASAPI không hỗ trợ float32 "+juce::String((int)fmt.Format.nChannels)+" kênh "+juce::String(config.sampleRate)+" Hz ở chế độ "+(exclusive?"Exclusive":"Shared"));
  REFERENCE_TIME bufferDuration=exclusive?30000:100000; // 3ms / 10ms in 100ns
  hr=client->Initialize(exclusive?AUDCLNT_SHAREMODE_EXCLUSIVE:AUDCLNT_SHAREMODE_SHARED,
                        AUDCLNT_STREAMFLAGS_EVENTCALLBACK,bufferDuration,0,&fmt.Format,nullptr);
  if(FAILED(hr)) return juce::Result::fail("WASAPI Initialize lỗi HRESULT "+juce::String::toHexString((int)hr));
  UINT32 frames=0; client->GetBufferSize(&frames); (capture?captureFrames:renderFrames)=frames;
  if(capture){ if(FAILED(client->GetService(IID_PPV_ARGS(captureService.put())))) return juce::Result::fail("WASAPI capture service lỗi"); }
  else { if(FAILED(client->GetService(IID_PPV_ARGS(renderService.put())))) return juce::Result::fail("WASAPI render service lỗi"); }
  return juce::Result::ok();
 }
 void runLoop(){
  CoInitializeEx(nullptr,COINIT_MULTITHREADED);
  DWORD taskIndex=0; HANDLE task=AvSetMmThreadCharacteristicsW(L"Pro Audio",&taskIndex);
  std::vector<float> outL,outR; std::vector<float> insBuf[8];
  while(running.load()){
   UINT32 packet=0; bool didWork=false;
   while(captureService.p&&SUCCEEDED(captureService->GetNextPacketSize(&packet))&&packet>0){
    BYTE* data=nullptr; UINT32 frames=0; DWORD flags=0;
    if(FAILED(captureService->GetBuffer(&data,&frames,&flags,nullptr,nullptr))) break;
    int nCh=juce::jlimit(1,8,config.inputChannelCount);
    for(int c=0;c<nCh;++c)insBuf[c].assign(frames,0);
    outL.assign(frames,0); outR.assign(frames,0);
    auto* src=(float*)data;
    for(UINT32 i=0;i<frames;++i)for(int c=0;c<nCh;++c)
     insBuf[c][i]=(flags&AUDCLNT_BUFFERFLAGS_SILENT)?0:src[i*(UINT32)nCh+(UINT32)c];
    if(callbackMulti){const float* ptrs[8];for(int c=0;c<nCh;++c)ptrs[c]=insBuf[c].data();
     callbackMulti(ptrs,nCh,outL.data(),outR.data(),(int)frames,0,false);}
    else if(callback) callback(insBuf[0].data(),nCh>1?insBuf[1].data():insBuf[0].data(),outL.data(),outR.data(),(int)frames,0,nCh,false);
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
   if(!didWork) Sleep(1);
  }
  if(task) AvRevertMmThreadCharacteristics(task);
  CoUninitialize();
 }
 bool exclusive; StreamConfig config; AudioCallback callback; AudioCallbackMulti callbackMulti; std::atomic<bool> running{false};
 std::thread thread; UINT32 captureFrames=0,renderFrames=0; juce::String statusText{"WASAPI chưa mở"};
 ComPtr<IMMDevice> captureDevice,renderDevice; ComPtr<IAudioClient> captureClient,renderClient;
 ComPtr<IAudioCaptureClient> captureService; ComPtr<IAudioRenderClient> renderService;
};
std::unique_ptr<IAudioBackend> makeWasapiBackend(bool ex){return std::make_unique<WasapiBackend>(ex);}
}
#else
namespace mn{std::unique_ptr<IAudioBackend> makeWasapiBackend(bool){return nullptr;}}
#endif
