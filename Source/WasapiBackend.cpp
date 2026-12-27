#include "Backends.h"
#if JUCE_WINDOWS
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <avrt.h>
#include <cstring>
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
    d.name=deviceName(dev.p);
    ComPtr<IAudioClient> client; WAVEFORMATEX* mix=nullptr;
    if(SUCCEEDED(dev->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,(void**)client.put()))
       &&SUCCEEDED(client->GetMixFormat(&mix))&&mix){
     if(flow==eCapture)d.inputChannels=(int)mix->nChannels; else d.outputChannels=(int)mix->nChannels;
     d.sampleRates={(int)mix->nSamplesPerSec};
     d.note=juce::String(mix->nChannels)+juce::String::fromUTF8(" kênh mix ")+juce::String((int)mix->nSamplesPerSec)+" Hz "+juce::String(mix->wBitsPerSample)+"-bit";
     CoTaskMemFree(mix);
    }else{d.note=juce::String::fromUTF8("Không đọc được mix format thật");}
    out.push_back(d);}
  }
  return out;
 }
 juce::Result open(const StreamConfig& cfg,AudioCallback cb) override{
  close(); config=cfg; callback=std::move(cb); lost=false; lostHr=0; xruns_=0;
  auto result=initEndpoint(cfg.input.id,true); if(result.failed()) return result;
  result=initEndpoint(cfg.output.id,false); if(result.failed()){close();return result;}
  statusText=backendName(kind())+juce::String::fromUTF8(" đã mở ")+cfg.input.name+" "+juce::String(cfg.sampleRate)+juce::String::fromUTF8(" Hz thu ")+(captureFloat?"float32":juce::String(captureBytes*8)+"-bit")+juce::String::fromUTF8("/phát ")+(renderFloat?"float32":juce::String(renderBytes*8)+"-bit"); return juce::Result::ok();
 }
 juce::Result start() override{
  if(!captureClient.p||!renderClient.p) return juce::Result::fail(juce::String::fromUTF8("WASAPI chưa mở"));
  if(running.load()) return juce::Result::ok();
  lost=false; lostHr=0;
  {BYTE* dst=nullptr; if(SUCCEEDED(renderService->GetBuffer(renderFrames,&dst))&&dst)
    renderService->ReleaseBuffer(renderFrames,AUDCLNT_BUFFERFLAGS_SILENT);} // prefill im lang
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
  // Thu dinh dang that cua endpoint: float32 -> int32 -> int24(trong 32) -> int16.
  // Exclusive nhieu soundcard chi nhan int, Shared phai dung mix format.
  struct Cand{int bits;int valid;bool isFloat;};
  Cand cands[]={{32,32,true},{32,32,false},{32,24,false},{16,16,false}};
  WAVEFORMATEXTENSIBLE fmt{}; bool fmtOk=false; int chosenBytes=4; bool chosenFloat=true;
  auto buildFmt=[&](Cand c){WAVEFORMATEXTENSIBLE f{};f.Format.wFormatTag=WAVE_FORMAT_EXTENSIBLE;
   f.Format.nChannels=2;f.Format.nSamplesPerSec=(DWORD)config.sampleRate;
   f.Format.wBitsPerSample=(WORD)c.bits;f.Format.nBlockAlign=(WORD)(2*c.bits/8);
   f.Format.nAvgBytesPerSec=f.Format.nSamplesPerSec*f.Format.nBlockAlign;f.Format.cbSize=22;
   f.Samples.wValidBitsPerSample=(WORD)c.valid;
   f.dwChannelMask=SPEAKER_FRONT_LEFT|SPEAKER_FRONT_RIGHT;
   f.SubFormat=c.isFloat?KSDATAFORMAT_SUBTYPE_IEEE_FLOAT:KSDATAFORMAT_SUBTYPE_PCM;return f;};
  for(auto c:cands){auto f=buildFmt(c);WAVEFORMATEX* closest=nullptr;
   HRESULT hr=client->IsFormatSupported(exclusive?AUDCLNT_SHAREMODE_EXCLUSIVE:AUDCLNT_SHAREMODE_SHARED,
                                        &f.Format,exclusive?nullptr:&closest);
   if(closest)CoTaskMemFree(closest);
   if(hr==S_OK){fmt=f;fmtOk=true;chosenBytes=c.bits/8;chosenFloat=c.isFloat;break;}}
  if(!fmtOk&&!exclusive){ // Shared: dung mix format Windows neu dung rate/2kenh
   WAVEFORMATEX* mix=nullptr;
   if(SUCCEEDED(client->GetMixFormat(&mix))&&mix){
    bool isFloat=false;int bytes=mix->wBitsPerSample/8;
    if(mix->wFormatTag==WAVE_FORMAT_IEEE_FLOAT)isFloat=true;
    else if(mix->wFormatTag==WAVE_FORMAT_EXTENSIBLE&&mix->cbSize>=22)
     isFloat=reinterpret_cast<WAVEFORMATEXTENSIBLE*>(mix)->SubFormat==KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    if(mix->nChannels==2&&(int)mix->nSamplesPerSec==config.sampleRate&&(bytes==2||bytes==4)){
     fmt.Format=*mix; if(mix->cbSize>=22)fmt=*(WAVEFORMATEXTENSIBLE*)mix;
     fmtOk=true;chosenBytes=bytes;chosenFloat=isFloat;}
    CoTaskMemFree(mix);}}
  if(!fmtOk) return juce::Result::fail(juce::String::fromUTF8("WASAPI ")+(exclusive?"Exclusive":"Shared")
   +juce::String::fromUTF8(" không hỗ trợ 2 kênh ")+juce::String(config.sampleRate)
   +juce::String::fromUTF8(" Hz trên ")+(capture?config.input.name:config.output.name)
   +juce::String::fromUTF8(" — đặt tốc độ thiết bị trong Windows đúng ")+juce::String(config.sampleRate)
   +juce::String::fromUTF8(" Hz hoặc thử ASIO/WinMM"));
  (capture?captureBytes:renderBytes)=chosenBytes;(capture?captureFloat:renderFloat)=chosenFloat;
  REFERENCE_TIME bufferDuration=(REFERENCE_TIME)((double)juce::jmax(128,config.bufferFrames)*10000000.0/config.sampleRate+0.5);
  if(exclusive){REFERENCE_TIME def=0,minP=0;
   if(SUCCEEDED(client->GetDevicePeriod(&def,&minP))&&bufferDuration<minP)bufferDuration=minP;}
  // Exclusive event-callback: periodicity phai bang buffer duration.
  DWORD flags=AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
  if(!exclusive)flags|=AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
  HRESULT hr=client->Initialize(exclusive?AUDCLNT_SHAREMODE_EXCLUSIVE:AUDCLNT_SHAREMODE_SHARED,
                        flags,bufferDuration,exclusive?bufferDuration:0,&fmt.Format,nullptr);
  if(hr==AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED){
   UINT32 aligned=0; if(SUCCEEDED(client->GetBufferSize(&aligned))&&aligned>0){
    REFERENCE_TIME alignedDuration=(REFERENCE_TIME)((double)aligned*10000000.0/config.sampleRate+0.5);
    hr=client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE,AUDCLNT_STREAMFLAGS_EVENTCALLBACK,alignedDuration,alignedDuration,&fmt.Format,nullptr);
   }
  }
  if(FAILED(hr)) return juce::Result::fail(juce::String::fromUTF8("WASAPI Initialize lỗi HRESULT 0x")+juce::String::toHexString((int)hr)
   +(hr==(HRESULT)AUDCLNT_E_DEVICE_IN_USE?juce::String::fromUTF8(" (thiết bị đang bị chương trình khác giữ Exclusive)"):juce::String()));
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
  std::vector<float> inL(8192),inR(8192),outL(8192),outR(8192);
  auto readSample=[this](const BYTE* data,size_t frame,int ch)->float{
   const BYTE* q=data+(frame*2+(size_t)ch)*(size_t)captureBytes;
   if(captureFloat){float v;memcpy(&v,q,4);return v;}
   if(captureBytes==2){int16_t v;memcpy(&v,q,2);return v/32768.0f;}
   int32_t v;memcpy(&v,q,4);return (float)(v/2147483648.0);};
  auto writeSample=[this](BYTE* data,size_t frame,int ch,float v){
   BYTE* q=data+(frame*2+(size_t)ch)*(size_t)renderBytes;
   v=juce::jlimit(-1.0f,1.0f,v);
   if(renderFloat){memcpy(q,&v,4);return;}
   if(renderBytes==2){int16_t x=(int16_t)(v*32767.0f);memcpy(q,&x,2);return;}
   int32_t x=(int32_t)((double)v*2147483647.0);memcpy(q,&x,4);};
  while(running.load()&&!lost.load()){
   UINT32 packet=0; bool didWork=false;
   HRESULT phr=captureService.p?captureService->GetNextPacketSize(&packet):E_FAIL;
   if(FAILED(phr)){lost=true;lostHr.store((int)phr);break;} // rut USB / endpoint mat
   while(packet>0&&running.load()){
    BYTE* data=nullptr; UINT32 frames=0; DWORD flags=0;
    HRESULT gh=captureService->GetBuffer(&data,&frames,&flags,nullptr,nullptr);
    if(FAILED(gh)){lost=true;lostHr.store((int)gh);break;}
    if(flags&AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)xruns_.fetch_add(1);
    if(frames>8192){xruns_.fetch_add(1);captureService->ReleaseBuffer(frames);}
    else{
     std::fill(outL.begin(),outL.begin()+frames,0.0f);std::fill(outR.begin(),outR.begin()+frames,0.0f);
     bool silent=(flags&AUDCLNT_BUFFERFLAGS_SILENT)!=0;
     for(UINT32 i=0;i<frames;++i){inL[i]=silent?0:readSample(data,i,0);inR[i]=silent?0:readSample(data,i,1);}
     if(callback) callback(inL.data(),inR.data(),outL.data(),outR.data(),(int)frames,0);
     captureService->ReleaseBuffer(frames); didWork=true;
     UINT32 padding=0; HRESULT padHr=renderClient->GetCurrentPadding(&padding);
     if(FAILED(padHr)){lost=true;lostHr.store((int)padHr);break;}
     UINT32 available=renderFrames>padding?renderFrames-padding:0;
     UINT32 toWrite=juce::jmin(frames,available);
     if(toWrite<frames)xruns_.fetch_add(1); // render day: mat mau phat, dem xrun
     if(toWrite>0){ BYTE* dstBytes=nullptr;
      HRESULT rh=renderService->GetBuffer(toWrite,&dstBytes);
      if(FAILED(rh)){lost=true;lostHr.store((int)rh);break;}
      for(UINT32 i=0;i<toWrite;++i){writeSample(dstBytes,i,0,outL[i]);writeSample(dstBytes,i,1,outR[i]);}
      renderService->ReleaseBuffer(toWrite,0);} }
    phr=captureService->GetNextPacketSize(&packet);
    if(FAILED(phr)){lost=true;lostHr.store((int)phr);break;}
   }
   if(!didWork&&running.load()&&!lost.load()){
    HANDLE events[2]={captureEvent,renderEvent};
    if(WaitForMultipleObjects(2,events,FALSE,10)==WAIT_FAILED){lost=true;break;}}
  }
  if(task) AvRevertMmThreadCharacteristics(task);
 }
 bool exclusive; StreamConfig config; AudioCallback callback; std::atomic<bool> running{false};
 std::thread thread; UINT32 captureFrames=0,renderFrames=0; int captureBytes=4,renderBytes=4; bool captureFloat=true,renderFloat=true; int captureLatency=0,renderLatency=0; HANDLE captureEvent=nullptr,renderEvent=nullptr; std::atomic<uint64_t> xruns_{0}; std::atomic<bool> lost{false}; std::atomic<int> lostHr{0}; juce::String statusText{juce::String::fromUTF8("WASAPI chưa mở")};
 ComPtr<IMMDevice> captureDevice,renderDevice; ComPtr<IAudioClient> captureClient,renderClient;
 ComPtr<IAudioCaptureClient> captureService; ComPtr<IAudioRenderClient> renderService;
};
std::unique_ptr<IAudioBackend> makeWasapiBackend(bool ex){return std::make_unique<WasapiBackend>(ex);}
}
#else
namespace mn{std::unique_ptr<IAudioBackend> makeWasapiBackend(bool){return nullptr;}}
#endif
