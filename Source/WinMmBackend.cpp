#include "Backends.h"
#if JUCE_WINDOWS
#include <windows.h>
#include <mmsystem.h>
#include <thread>
#pragma comment(lib,"winmm.lib")
namespace mn {
class WinMmBackend final:public IAudioBackend{
public:
 ~WinMmBackend() override{close();}
 BackendKind kind() const override{return BackendKind::WinMM;}
 std::vector<DeviceInfo> listDevices() override{
  std::vector<DeviceInfo> out;
  for(UINT i=0;i<waveInGetNumDevs();++i){WAVEINCAPSW c{}; if(waveInGetDevCapsW(i,&c,sizeof(c))==MMSYSERR_NOERROR){
   DeviceInfo d; d.backend=kind(); d.id="winmm-in:"+juce::String((int)i)+"|"+juce::String(c.szPname); d.name=juce::String(c.szPname);
   d.inputChannels=(int)c.wChannels; d.sampleRates={44100,48000,96000}; d.note="Thu WinMM"; out.push_back(d);}}
  for(UINT i=0;i<waveOutGetNumDevs();++i){WAVEOUTCAPSW c{}; if(waveOutGetDevCapsW(i,&c,sizeof(c))==MMSYSERR_NOERROR){
   DeviceInfo d; d.backend=kind(); d.id="winmm-out:"+juce::String((int)i)+"|"+juce::String(c.szPname); d.name=juce::String(c.szPname);
   d.outputChannels=(int)c.wChannels; d.sampleRates={44100,48000,96000}; d.note=juce::String::fromUTF8("Phát WinMM"); out.push_back(d);}}
  return out;
 }
 juce::Result open(const StreamConfig& cfg,AudioCallback cb) override{
  close(); config=cfg; callback=std::move(cb);
  WAVEFORMATEX fmt{}; fmt.wFormatTag=WAVE_FORMAT_PCM; fmt.nChannels=2; fmt.nSamplesPerSec=(DWORD)cfg.sampleRate;
  fmt.wBitsPerSample=16; fmt.nBlockAlign=4; fmt.nAvgBytesPerSec=fmt.nSamplesPerSec*4;
  UINT inId=(UINT)cfg.input.id.fromFirstOccurrenceOf(":",false,false).getIntValue();
  UINT outId=(UINT)cfg.output.id.fromFirstOccurrenceOf(":",false,false).getIntValue();
  inEvent=CreateEventW(nullptr,FALSE,FALSE,nullptr); outEvent=CreateEventW(nullptr,FALSE,FALSE,nullptr);
  if(!inEvent||!outEvent){close();return juce::Result::fail(juce::String::fromUTF8("WinMM không tạo được event"));}
  if(waveInOpen(&inHandle,inId,&fmt,(DWORD_PTR)inEvent,0,CALLBACK_EVENT)!=MMSYSERR_NOERROR)
   return juce::Result::fail(juce::String::fromUTF8("Không mở được WinMM thu: ")+cfg.input.name);
  if(waveOutOpen(&outHandle,outId,&fmt,(DWORD_PTR)outEvent,0,CALLBACK_EVENT)!=MMSYSERR_NOERROR){
   close(); return juce::Result::fail(juce::String::fromUTF8("Không mở được WinMM phát: ")+cfg.output.name);}
  framesPerBuffer=juce::jmax(256,cfg.bufferFrames); inL.assign(framesPerBuffer,0);inR.assign(framesPerBuffer,0);outL.assign(framesPerBuffer,0);outR.assign(framesPerBuffer,0);
  for(int i=0;i<numBuffers;++i){
   inData[i].assign((size_t)framesPerBuffer*2,0); outData[i].assign((size_t)framesPerBuffer*2,0);
   inHdr[i]={}; inHdr[i].lpData=(LPSTR)inData[i].data(); inHdr[i].dwBufferLength=(DWORD)(inData[i].size()*sizeof(int16_t));
   if(waveInPrepareHeader(inHandle,&inHdr[i],sizeof(WAVEHDR))!=MMSYSERR_NOERROR||waveInAddBuffer(inHandle,&inHdr[i],sizeof(WAVEHDR))!=MMSYSERR_NOERROR){close();return juce::Result::fail(juce::String::fromUTF8("WinMM chuẩn bị buffer thu lỗi"));}
   outHdr[i]={}; outHdr[i].lpData=(LPSTR)outData[i].data(); outHdr[i].dwBufferLength=(DWORD)(outData[i].size()*sizeof(int16_t));
   if(waveOutPrepareHeader(outHandle,&outHdr[i],sizeof(WAVEHDR))!=MMSYSERR_NOERROR){close();return juce::Result::fail(juce::String::fromUTF8("WinMM chuẩn bị buffer phát lỗi"));}
  }
  statusText=juce::String::fromUTF8("WinMM đã mở ")+juce::String(cfg.sampleRate)+" Hz"; return juce::Result::ok();
 }
 juce::Result start() override{ if(!inHandle||!outHandle) return juce::Result::fail(juce::String::fromUTF8("WinMM chưa mở"));
  if(running.load()) return juce::Result::ok();
  running=true; thread=std::thread([this]{runLoop();});
  if(waveInStart(inHandle)!=MMSYSERR_NOERROR){running=false; if(inEvent)SetEvent(inEvent); if(thread.joinable())thread.join(); return juce::Result::fail(juce::String::fromUTF8("WinMM start thu lỗi"));}
  return juce::Result::ok(); }
 void stop() override{ bool was=running.exchange(false); if(inHandle) waveInStop(inHandle); if(outHandle) waveOutReset(outHandle);
  if(inEvent)SetEvent(inEvent); if(thread.joinable())thread.join(); (void)was; }
 void close() override{ stop();
  if(inHandle){waveInReset(inHandle); for(auto&h:inHdr) if(h.dwFlags&WHDR_PREPARED) waveInUnprepareHeader(inHandle,&h,sizeof(WAVEHDR)); waveInClose(inHandle); inHandle=nullptr;}
  if(outHandle){waveOutReset(outHandle); for(auto&h:outHdr) if(h.dwFlags&WHDR_PREPARED) waveOutUnprepareHeader(outHandle,&h,sizeof(WAVEHDR)); waveOutClose(outHandle); outHandle=nullptr;}
  if(inEvent){CloseHandle(inEvent);inEvent=nullptr;} if(outEvent){CloseHandle(outEvent);outEvent=nullptr;}
 }
 juce::String status() const override{return statusText+" latency~"+juce::String(framesPerBuffer*numBuffers)+" frames xrun="+juce::String((juce::int64)xruns_.load());}
 int latencyFrames() const override{return framesPerBuffer*numBuffers;} uint64_t xruns() const override{return xruns_.load();}
 bool deviceLost() const override{return lost.load();}
private:
 void runLoop(){ HANDLE events[2]={inEvent,outEvent};
  while(running.load()){
   DWORD w=WaitForMultipleObjects(2,events,FALSE,50);
   if(w==WAIT_FAILED){lost=true;break;}
   for(auto& hdr:inHdr) if(hdr.dwFlags&WHDR_DONE){ hdr.dwFlags&=~WHDR_DONE;
     if(running.load()) processBuffer(&hdr);
     if(inHandle&&running.load()) waveInAddBuffer(inHandle,&hdr,sizeof(WAVEHDR)); }
  } }
 void processBuffer(WAVEHDR* hdr){
  int frames=(int)(hdr->dwBytesRecorded/4); if(frames<=0) return;
  auto* src=(int16_t*)hdr->lpData;
  if(frames>framesPerBuffer){xruns_.fetch_add(1);return;} // scratch preallocated in open(), no alloc in callback
  for(int i=0;i<frames;++i){inL[(size_t)i]=src[i*2]/32768.0f; inR[(size_t)i]=src[i*2+1]/32768.0f;}
  if(callback) callback(inL.data(),inR.data(),outL.data(),outR.data(),frames,0);
  int idx=outIndex.fetch_add(1)%numBuffers; auto& dst=outData[idx];
  for(int i=0;i<frames;++i){dst[(size_t)i*2]=(int16_t)juce::jlimit(-32768,32767,(int)(outL[(size_t)i]*32767));
   dst[(size_t)i*2+1]=(int16_t)juce::jlimit(-32768,32767,(int)(outR[(size_t)i]*32767));}
  outHdr[idx].dwBufferLength=(DWORD)(frames*4); if(outHdr[idx].dwFlags&WHDR_INQUEUE){xruns_.fetch_add(1); return;} if(waveOutWrite(outHandle,&outHdr[idx],sizeof(WAVEHDR))!=MMSYSERR_NOERROR){lost=true;xruns_.fetch_add(1);}
 }
 StreamConfig config; AudioCallback callback; HWAVEIN inHandle=nullptr; HWAVEOUT outHandle=nullptr; HANDLE inEvent=nullptr,outEvent=nullptr; std::thread thread;
 static constexpr int numBuffers=4; int framesPerBuffer=512; std::atomic<bool> running{false},lost{false}; std::atomic<uint64_t> xruns_{0}; std::vector<float> inL,inR,outL,outR; std::atomic<int> outIndex{0};
 std::vector<int16_t> inData[numBuffers],outData[numBuffers]; WAVEHDR inHdr[numBuffers]{},outHdr[numBuffers]{};
 juce::String statusText{juce::String::fromUTF8("WinMM chưa mở")};
};
std::unique_ptr<IAudioBackend> makeWinMmBackend(){return std::make_unique<WinMmBackend>();}
}
#else
namespace mn{std::unique_ptr<IAudioBackend> makeWinMmBackend(){return nullptr;}}
#endif
