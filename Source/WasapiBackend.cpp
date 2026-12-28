#include "Backends.h"
#if JUCE_WINDOWS
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
// INITGUID phai co truoc devpkey.h trong dung TU nay de DEVPKEY_* duoc
// dinh nghia (selectany); thieu no chi co khai bao extern -> LNK2019
// DEVPKEY_Device_Parent (CI186). Khong TU nao khac include devpkey.h.
#define INITGUID
#include <devpkey.h>
#undef INITGUID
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
 if(SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName,&v))&&v.vt==VT_LPWSTR&&v.pwszVal) name=juce::String(v.pwszVal);
 PropVariantClear(&v); return name;
}
// IPropertyStore::GetValue nhan PROPERTYKEY, con DEVPKEY_* la DEVPROPKEY
// (kieu khac nhau du cung fmtid/pid) -> truyen thang la C2664. Chuyen doi
// giu nguyen fmtid/pid de doc dung khoa trong property store cua endpoint.
static PROPERTYKEY toPropertyKey(const DEVPROPKEY& k){
 PROPERTYKEY pk{}; pk.fmtid=k.fmtid; pk.pid=k.pid; return pk;
}
static juce::String deviceIdentity(IMMDevice* dev){
 ComPtr<IPropertyStore> store; if(FAILED(dev->OpenPropertyStore(STGM_READ,store.put()))) return {};
 // ContainerId gom cac endpoint cua cung mot thiet bi vat ly; Parent la
 // devnode cha chung. KHONG dung InstanceId cua endpoint: thu/phat la
 // hai endpoint khac nhau nen fallback do chan moi cap hop le. Thieu ca
 // hai thi tra rong de ghep bang ten + kiem mo ho trong danh sach.
 {PROPVARIANT v; PropVariantInit(&v); juce::String id;
  if(SUCCEEDED(store->GetValue(toPropertyKey(DEVPKEY_Device_ContainerId),&v))){
   if(v.vt==VT_CLSID&&v.puuid){
    static const GUID zeroGuid{}; // GUID toan 0 = khong co container, coi rong
    if(!IsEqualGUID(*v.puuid,zeroGuid)){
     wchar_t buf[64]{}; if(StringFromGUID2(*v.puuid,buf,64)>0) id=juce::String(buf);}}
   else if(v.vt==VT_LPWSTR&&v.pwszVal) id=juce::String(v.pwszVal);}
  PropVariantClear(&v);
  if(id.isNotEmpty()&&!isZeroGuidIdentity(id)) return "wasapi:container:"+id;}
 {PROPVARIANT v; PropVariantInit(&v); juce::String id;
  if(SUCCEEDED(store->GetValue(toPropertyKey(DEVPKEY_Device_Parent),&v))
     &&v.vt==VT_LPWSTR&&v.pwszVal)
   id=juce::String(v.pwszVal);
  PropVariantClear(&v); if(id.isNotEmpty()) return "wasapi:parent:"+id;}
 return {};
}
static DWORD channelMaskFor(int channels){
 static const DWORD bits[]={SPEAKER_FRONT_LEFT,SPEAKER_FRONT_RIGHT,
  SPEAKER_FRONT_CENTER,SPEAKER_LOW_FREQUENCY,SPEAKER_BACK_LEFT,
  SPEAKER_BACK_RIGHT,SPEAKER_SIDE_LEFT,SPEAKER_SIDE_RIGHT};
 if(channels<=1) return SPEAKER_FRONT_CENTER;
 DWORD mask=0; for(int i=0;i<channels&&i<8;++i) mask|=bits[i];
 return mask;
}
static bool probeFormat(IAudioClient* client,bool exclusive,int rate,int channels,int bits,bool isFloat){
 WAVEFORMATEXTENSIBLE f{}; f.Format.wFormatTag=WAVE_FORMAT_EXTENSIBLE;
 f.Format.nChannels=(WORD)channels; f.Format.nSamplesPerSec=(DWORD)rate;
 f.Format.wBitsPerSample=(WORD)bits; f.Format.nBlockAlign=(WORD)(channels*bits/8);
 f.Format.nAvgBytesPerSec=f.Format.nSamplesPerSec*f.Format.nBlockAlign; f.Format.cbSize=22;
 f.Samples.wValidBitsPerSample=(WORD)(bits==32&&!isFloat?24:bits);
 f.dwChannelMask=channelMaskFor(channels);
 f.SubFormat=isFloat?KSDATAFORMAT_SUBTYPE_IEEE_FLOAT:KSDATAFORMAT_SUBTYPE_PCM;
 WAVEFORMATEX* closest=nullptr;
 HRESULT hr=client->IsFormatSupported(exclusive?AUDCLNT_SHAREMODE_EXCLUSIVE:AUDCLNT_SHAREMODE_SHARED,
                                      &f.Format,exclusive?nullptr:&closest);
 if(closest)CoTaskMemFree(closest);
 return hr==S_OK;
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
    d.name=deviceName(dev.p); d.identity=deviceIdentity(dev.p);
    ComPtr<IAudioClient> client; WAVEFORMATEX* mix=nullptr;
    if(SUCCEEDED(dev->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,(void**)client.put()))
       &&SUCCEEDED(client->GetMixFormat(&mix))&&mix){
     int mixCh=(int)mix->nChannels, mixRate=(int)mix->nSamplesPerSec;
     if(flow==eCapture)d.inputChannels=mixCh; else d.outputChannels=mixCh;
     // Do format THAT theo backend: Shared autoconvert nhan rate yeu cau,
     // Exclusive chi rate/kenh driver chap nhan (IsFormatSupported).
     for(int rate:{44100,48000,96000}){
      bool ok=false;
      if(exclusive){
       // Mono mix=1 khong probe stereo nhan doi de khai rate gia.
       for(int ch:{1,2,mixCh}) for(auto cand:{std::pair<int,bool>{32,true},{32,false},{16,false}})
        if(probeFormat(client.p,true,rate,ch,cand.first,cand.second)) ok=true;
      }else{
       // Shared: probe THAT bang Initialize AUTOCONVERTPCM+SRC tren
       // client rieng (khong Start), khong tu khai moi rate deu duoc.
       ComPtr<IAudioClient> probe;
       if(SUCCEEDED(dev->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,(void**)probe.put()))){
        int probeCh=mixCh>=1?mixCh:2;
        WAVEFORMATEXTENSIBLE f{};f.Format.wFormatTag=WAVE_FORMAT_EXTENSIBLE;
        f.Format.nChannels=(WORD)probeCh;f.Format.nSamplesPerSec=(DWORD)rate;
        f.Format.wBitsPerSample=32;f.Format.nBlockAlign=(WORD)(probeCh*4);
        f.Format.nAvgBytesPerSec=(DWORD)rate*probeCh*4;f.Format.cbSize=22;
        f.Samples.wValidBitsPerSample=32;f.dwChannelMask=channelMaskFor(probeCh);
        f.SubFormat=KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
        REFERENCE_TIME dur=(REFERENCE_TIME)(10000000.0*512.0/rate+0.5);
        ok=SUCCEEDED(probe->Initialize(AUDCLNT_SHAREMODE_SHARED,
          AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
          dur,0,&f.Format,nullptr));
        if(ok)probe->Stop();}}
      if(ok)d.sampleRates.push_back(rate);}
     if(d.sampleRates.empty())d.sampleRates={mixRate};
     d.note=juce::String(mixCh)+juce::String::fromUTF8(" kênh mix ")+juce::String(mixRate)+" Hz "+juce::String(mix->wBitsPerSample)+"-bit "
      +(exclusive?juce::String::fromUTF8("Exclusive hỗ trợ: "):juce::String::fromUTF8("Shared autoconvert: "));
     for(size_t ri=0;ri<d.sampleRates.size();++ri)d.note+=juce::String(d.sampleRates[ri])+(ri+1<d.sampleRates.size()?"/":" Hz");
     CoTaskMemFree(mix);
    }else{d.note=juce::String::fromUTF8("Không đọc được mix format thật");}
    out.push_back(d);}
  }
  return out;
 }
 juce::Result open(const StreamConfig& cfg,AudioCallback cb) override{
  close(); config=cfg; callback=std::move(cb); lost=false; lostHr=0; xruns_=0; framesDone=0;
  auto result=initEndpoint(cfg.input.id,true); if(result.failed()) return result;
  result=initEndpoint(cfg.output.id,false); if(result.failed()){close();return result;}
  statusText=backendName(kind())+juce::String::fromUTF8(" đã mở ")+cfg.input.name+" "+juce::String(cfg.sampleRate)+juce::String::fromUTF8(" Hz thu ")+juce::String(captureChannels)+juce::String::fromUTF8(" kênh ")+(captureFloat?"float32":juce::String(captureBytes*8)+"-bit")+juce::String::fromUTF8("/phát ")+juce::String(renderChannels)+juce::String::fromUTF8(" kênh ")+(renderFloat?"float32":juce::String(renderBytes*8)+"-bit"); return juce::Result::ok();
 }
 juce::Result start() override{
  if(!captureClient.p||!renderClient.p) return juce::Result::fail(juce::String::fromUTF8("WASAPI chưa mở"));
  if(running.load()) return juce::Result::ok();
  lost=false; lostHr=0; framesDone=0;
  {BYTE* dst=nullptr; if(SUCCEEDED(renderService->GetBuffer(renderFrames,&dst))&&dst)
    renderService->ReleaseBuffer(renderFrames,AUDCLNT_BUFFERFLAGS_SILENT);} // prefill im lang
  running=true; thread=std::thread([this]{runLoop();});
  HRESULT hr=renderClient->Start(); if(SUCCEEDED(hr)) hr=captureClient->Start();
  if(FAILED(hr)){running=false; if(captureEvent)SetEvent(captureEvent);
   if(renderEvent)SetEvent(renderEvent); if(thread.joinable())thread.join();
   // Start do dang: render da Start ma capture hong (hoac nguoc lai)
   // phai Stop ca hai, khong de mot phia chay tiep.
   if(captureClient.p)captureClient->Stop();
   if(renderClient.p)renderClient->Stop();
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
  // Thu dinh dang that: float32 -> int32 -> int24(trong 32) -> int16.
  // So kenh mo bi kep boi KHAI cfg VA mix that: mono khai/mix 1 kenh
  // khong mo stereo nhan doi (Shared autoconvert se nhan doi L thanh
  // Ref gia). Exclusive card nhieu kenh bat dung so kenh driver thi
  // moi fallback mixChannels (>2), lay 2 kenh dau, thua de im.
  int declared=capture?config.input.inputChannels
                       :config.output.outputChannels;
  int mixChannels=2; bool mixKnown=false; {WAVEFORMATEX* mix=nullptr;
   if(SUCCEEDED(client->GetMixFormat(&mix))&&mix){mixChannels=juce::jmax(1,(int)mix->nChannels);mixKnown=true;CoTaskMemFree(mix);}}
  // Mix Windows khong phai su that phan cung: khai mono/mix stereo
  // van mo duoc Spectrum (stereoIn gate theo khai, R khong nhan doi
  // lam Ref); khai stereo/mix mono mo mono that; mix>2 lay 2 kenh dau.
  (void)mixKnown;
  int preferred=juce::jlimit(1,2,juce::jmin(declared,mixChannels));
  struct Cand{int bits;int valid;bool isFloat;};
  Cand cands[]={{32,32,true},{32,32,false},{32,24,false},{16,16,false}};
  WAVEFORMATEXTENSIBLE fmt{}; bool fmtOk=false; int chosenBytes=4,chosenChannels=2; bool chosenFloat=true;
  auto buildFmt=[&](Cand c,int channels){WAVEFORMATEXTENSIBLE f{};f.Format.wFormatTag=WAVE_FORMAT_EXTENSIBLE;
   f.Format.nChannels=(WORD)channels;f.Format.nSamplesPerSec=(DWORD)config.sampleRate;
   f.Format.wBitsPerSample=(WORD)c.bits;f.Format.nBlockAlign=(WORD)(channels*c.bits/8);
   f.Format.nAvgBytesPerSec=f.Format.nSamplesPerSec*f.Format.nBlockAlign;f.Format.cbSize=22;
   f.Samples.wValidBitsPerSample=(WORD)c.valid;
   f.dwChannelMask=channelMaskFor(channels);
   f.SubFormat=c.isFloat?KSDATAFORMAT_SUBTYPE_IEEE_FLOAT:KSDATAFORMAT_SUBTYPE_PCM;return f;};
  for(int channels:{preferred,mixChannels}){
   if(fmtOk)break;
   if(channels!=preferred&&channels<=2) continue; // khong vuot khai/mix <=2
   for(auto c:cands){auto f=buildFmt(c,channels);WAVEFORMATEX* closest=nullptr;
    HRESULT hr=client->IsFormatSupported(exclusive?AUDCLNT_SHAREMODE_EXCLUSIVE:AUDCLNT_SHAREMODE_SHARED,
                                         &f.Format,exclusive?nullptr:&closest);
    if(closest)CoTaskMemFree(closest);
    if(hr==S_OK){fmt=f;fmtOk=true;chosenBytes=c.bits/8;chosenFloat=c.isFloat;chosenChannels=channels;break;}}}
  REFERENCE_TIME bufferDuration=(REFERENCE_TIME)((double)juce::jmax(128,config.bufferFrames)*10000000.0/config.sampleRate+0.5);
  if(exclusive){REFERENCE_TIME def=0,minP=0;
   if(SUCCEEDED(client->GetDevicePeriod(&def,&minP))&&bufferDuration<minP)bufferDuration=minP;}
  DWORD flags=AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
  if(!exclusive)flags|=AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
  auto tryInitialize=[&](WAVEFORMATEXTENSIBLE& f)->HRESULT{
   // Initialize chi goi 1 lan/client: kich hoat client moi cho moi lan thu.
   client.reset();
   if(FAILED(device->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,(void**)client.put())))
    return E_FAIL;
   HRESULT hr=client->Initialize(exclusive?AUDCLNT_SHAREMODE_EXCLUSIVE:AUDCLNT_SHAREMODE_SHARED,
                         flags,bufferDuration,exclusive?bufferDuration:0,&f.Format,nullptr);
   if(hr==AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED&&exclusive){
    UINT32 aligned=0; if(SUCCEEDED(client->GetBufferSize(&aligned))&&aligned>0){
     REFERENCE_TIME alignedDuration=(REFERENCE_TIME)((double)aligned*10000000.0/config.sampleRate+0.5);
     hr=client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE,AUDCLNT_STREAMFLAGS_EVENTCALLBACK,alignedDuration,alignedDuration,&f.Format,nullptr);}}
   return hr;};
  HRESULT hr=E_FAIL;
  if(fmtOk) hr=tryInitialize(fmt);
  if(FAILED(hr)&&!exclusive){
   // Shared autoconvert phai phat huy that: mix rate khac van
   // Initialize dinh dang yeu cau voi AUTOCONVERTPCM+SRC, nhung so
   // kenh van kep preferred (mono khong thanh stereo nhan doi).
   for(auto c:cands){auto f=buildFmt(c,preferred); hr=tryInitialize(f);
    if(SUCCEEDED(hr)){fmt=f;fmtOk=true;chosenBytes=c.bits/8;chosenFloat=c.isFloat;chosenChannels=preferred;break;}}}
  if(!fmtOk||FAILED(hr)) return juce::Result::fail(juce::String::fromUTF8("WASAPI ")+(exclusive?"Exclusive":"Shared")
   +juce::String::fromUTF8(" không hỗ trợ ")+juce::String(config.sampleRate)
   +juce::String::fromUTF8(" Hz trên ")+(capture?config.input.name:config.output.name)
   +juce::String::fromUTF8(" (mix ")+juce::String(mixChannels)+juce::String::fromUTF8(" kênh")
   +(FAILED(hr)?", Initialize HRESULT 0x"+juce::String::toHexString((int)hr):juce::String())+")"
   +(exclusive?juce::String::fromUTF8(" — đặt tốc độ thiết bị trong Windows đúng ")+juce::String(config.sampleRate)+juce::String::fromUTF8(" Hz hoặc thử ASIO/WinMM")
              :juce::String::fromUTF8(" — thử ASIO/WinMM"))
   +(hr==(HRESULT)AUDCLNT_E_DEVICE_IN_USE?juce::String::fromUTF8(" (thiết bị đang bị chương trình khác giữ Exclusive)"):juce::String()));
  (capture?captureBytes:renderBytes)=chosenBytes;(capture?captureFloat:renderFloat)=chosenFloat;
  (capture?captureChannels:renderChannels)=chosenChannels;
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
   const BYTE* q=data+(frame*(size_t)captureChannels+(size_t)ch)*(size_t)captureBytes;
   if(captureFloat){float v;memcpy(&v,q,4);return sanitizeSample(v);}
   if(captureBytes==2){int16_t v;memcpy(&v,q,2);return v/32768.0f;}
   int32_t v;memcpy(&v,q,4);return (float)(v/2147483648.0);};
  auto writeSample=[this](BYTE* data,size_t frame,int ch,float v){
   BYTE* q=data+(frame*(size_t)renderChannels+(size_t)ch)*(size_t)renderBytes;
   v=limitSample(v); // NaN/inf -> 0 truoc convert int (UB neu de NaN)
   if(renderFloat){memcpy(q,&v,4);return;}
   if(renderBytes==2){int16_t x=(int16_t)(v*32767.0f);memcpy(q,&x,2);return;}
   int32_t x=(int32_t)((double)v*2147483647.0);memcpy(q,&x,4);};
  while(running.load()&&!lost.load()){
   UINT32 packet=0; bool didWork=false;
   HRESULT phr=captureService.p?captureService->GetNextPacketSize(&packet):E_FAIL;
   if(FAILED(phr)){lost=true;lostHr.store((int)phr);break;} // rut USB / endpoint mat
   while(packet>0&&running.load()){
    BYTE* data=nullptr; UINT32 frames=0; DWORD flags=0;
    UINT64 devPos=0,qpcPos=0;
    HRESULT gh=captureService->GetBuffer(&data,&frames,&flags,&devPos,&qpcPos);
    if(FAILED(gh)){lost=true;lostHr.store((int)gh);break;}
    bool disc=(flags&(AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY
                      |AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR))!=0;
    if(disc)xruns_.fetch_add(1);
    {
     // Packet lon hon scratch thi chia chunk, khong bo ca packet
     // (bo packet = dap tieng tung doan). Render ghi theo tung chunk.
     bool silent=(flags&AUDCLNT_BUFFERFLAGS_SILENT)!=0;
     bool renderFailed=false;
     for(UINT32 off=0;off<frames&&!renderFailed;off+=8192){
      UINT32 n=juce::jmin<UINT32>(8192,frames-off);
      std::fill(outL.begin(),outL.begin()+n,0.0f);
      std::fill(outR.begin(),outR.begin()+n,0.0f);
      // Stereo that = mo >=2 VA khai >=2; khai mono thi R=0 du
      // endpoint mo nhieu kenh (khong nhan doi lam Ref gia).
      bool stereoIn=captureChannels>1&&config.input.inputChannels>1;
      for(UINT32 i=0;i<n;++i){inL[i]=silent?0:readSample(data,off+i,0);
       inR[i]=(silent||!stereoIn)?0:readSample(data,off+i,1);}
      if(callback){double ts=config.sampleRate>0
         ?(double)(devPos+off)/config.sampleRate:0; // device position that
       callback(inL.data(),inR.data(),outL.data(),outR.data(),(int)n,ts,
                stereoIn?2:1,(disc||pendingDisc)&&off==0);}
      pendingDisc=false; framesDone+=(uint64_t)n;
      UINT32 padding=0; HRESULT padHr=renderClient->GetCurrentPadding(&padding);
      if(FAILED(padHr)){lost=true;lostHr.store((int)padHr);renderFailed=true;break;}
      UINT32 available=renderFrames>padding?renderFrames-padding:0;
      UINT32 toWrite=juce::jmin(n,available);
      if(toWrite<n){xruns_.fetch_add(1);pendingDisc=true;} // render ghi thieu: block sau discontinuity
      if(toWrite>0){ BYTE* dstBytes=nullptr;
       HRESULT rh=renderService->GetBuffer(toWrite,&dstBytes);
       if(FAILED(rh)){lost=true;lostHr.store((int)rh);renderFailed=true;break;}
       memset(dstBytes,0,(size_t)toWrite*(size_t)renderChannels*(size_t)renderBytes);
       for(UINT32 i=0;i<toWrite;++i){writeSample(dstBytes,i,0,outL[i]);
        if(renderChannels>1&&config.output.outputChannels>1)writeSample(dstBytes,i,1,outR[i]);}
       renderService->ReleaseBuffer(toWrite,0);} }
     captureService->ReleaseBuffer(frames); didWork=true;
     if(renderFailed)break;
    }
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
 std::thread thread; UINT32 captureFrames=0,renderFrames=0; int captureBytes=4,renderBytes=4,captureChannels=2,renderChannels=2; bool captureFloat=true,renderFloat=true; int captureLatency=0,renderLatency=0; HANDLE captureEvent=nullptr,renderEvent=nullptr; std::atomic<uint64_t> xruns_{0}; uint64_t framesDone=0; bool pendingDisc=false; std::atomic<bool> lost{false}; std::atomic<int> lostHr{0}; juce::String statusText{juce::String::fromUTF8("WASAPI chưa mở")};
 ComPtr<IMMDevice> captureDevice,renderDevice; ComPtr<IAudioClient> captureClient,renderClient;
 ComPtr<IAudioCaptureClient> captureService; ComPtr<IAudioRenderClient> renderService;
};
std::unique_ptr<IAudioBackend> makeWasapiBackend(bool ex){return std::make_unique<WasapiBackend>(ex);}
}
#else
namespace mn{std::unique_ptr<IAudioBackend> makeWasapiBackend(bool){return nullptr;}}
#endif
