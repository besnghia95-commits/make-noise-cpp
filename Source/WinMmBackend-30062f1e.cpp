#include "Backends.h"
#if JUCE_WINDOWS
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib,"winmm.lib")
namespace mn {
class WinMmBackend final:public IAudioBackend{
public:
 BackendKind kind() const override{return BackendKind::WinMM;}
 std::vector<DeviceInfo> listDevices() override{
  std::vector<DeviceInfo> out;
  for(UINT i=0;i<waveInGetNumDevs();++i){WAVEINCAPSW c{}; if(waveInGetDevCapsW(i,&c,sizeof(c))==MMSYSERR_NOERROR){
   DeviceInfo d; d.backend=kind(); d.id="winmm-in:"+juce::String((int)i); d.name=juce::String(c.szPname);
   d.inputChannels=juce::jmin(8,(int)c.wChannels); d.sampleRates={44100,48000,96000}; d.note="Thu WinMM"; out.push_back(d);}}
  for(UINT i=0;i<waveOutGetNumDevs();++i){WAVEOUTCAPSW c{}; if(waveOutGetDevCapsW(i,&c,sizeof(c))==MMSYSERR_NOERROR){
   DeviceInfo d; d.backend=kind(); d.id="winmm-out:"+juce::String((int)i); d.name=juce::String(c.szPname);
   d.outputChannels=(int)c.wChannels; d.sampleRates={44100,48000,96000}; d.note="Phát WinMM"; out.push_back(d);}}
  return out;
 }
 juce::Result openMulti(const StreamConfig& cfg,AudioCallbackMulti cb) override{
  callbackMulti=std::move(cb); callback=nullptr; return openInternal(cfg);}
 juce::Result open(const StreamConfig& cfg,AudioCallback cb) override{
  callback=std::move(cb); callbackMulti=nullptr; return openInternal(cfg);}
 juce::Result openInternal(const StreamConfig& cfg){
  close(); config=cfg;
  int nCh=juce::jlimit(1,8,juce::jmin(cfg.inputChannelCount,cfg.input.inputChannels>0?cfg.input.inputChannels:cfg.inputChannelCount));
  config.inputChannelCount=nCh;
  WAVEFORMATEX fmt{}; fmt.wFormatTag=WAVE_FORMAT_PCM; fmt.nChannels=(WORD)nCh; fmt.nSamplesPerSec=(DWORD)cfg.sampleRate;
  fmt.wBitsPerSample=16; fmt.nBlockAlign=(WORD)(nCh*2); fmt.nAvgBytesPerSec=fmt.nSamplesPerSec*fmt.nBlockAlign;
  UINT inId=(UINT)cfg.input.id.fromFirstOccurrenceOf(":",false,false).getIntValue();
  UINT outId=(UINT)cfg.output.id.fromFirstOccurrenceOf(":",false,false).getIntValue();
  if(waveInOpen(&inHandle,inId,&fmt,(DWORD_PTR)&WinMmBackend::inProc,(DWORD_PTR)this,CALLBACK_FUNCTION)!=MMSYSERR_NOERROR)
   return juce::Result::fail("Không mở được WinMM thu: "+cfg.input.name);
  WAVEFORMATEX fmtOut=fmt; fmtOut.nChannels=2; fmtOut.nBlockAlign=4; fmtOut.nAvgBytesPerSec=fmtOut.nSamplesPerSec*4;
  if(waveOutOpen(&outHandle,outId,&fmtOut,(DWORD_PTR)&WinMmBackend::outProc,(DWORD_PTR)this,CALLBACK_FUNCTION)!=MMSYSERR_NOERROR){
   close(); return juce::Result::fail("Không mở được WinMM phát: "+cfg.output.name);}
  framesPerBuffer=juce::jmax(256,cfg.bufferFrames);
  for(int i=0;i<numBuffers;++i){
   inData[i].assign((size_t)framesPerBuffer*(size_t)config.inputChannelCount,0); outData[i].assign((size_t)framesPerBuffer*2,0);
   inHdr[i]={}; inHdr[i].lpData=(LPSTR)inData[i].data(); inHdr[i].dwBufferLength=(DWORD)(inData[i].size()*sizeof(int16_t));
   waveInPrepareHeader(inHandle,&inHdr[i],sizeof(WAVEHDR)); waveInAddBuffer(inHandle,&inHdr[i],sizeof(WAVEHDR));
   outHdr[i]={}; outHdr[i].lpData=(LPSTR)outData[i].data(); outHdr[i].dwBufferLength=(DWORD)(outData[i].size()*sizeof(int16_t));
   waveOutPrepareHeader(outHandle,&outHdr[i],sizeof(WAVEHDR));
  }
  statusText="WinMM đã mở "+juce::String(cfg.sampleRate)+" Hz"; return juce::Result::ok();
 }
 juce::Result start() override{ if(!inHandle||!outHandle) return juce::Result::fail("WinMM chưa mở");
  running=true; waveInStart(inHandle); return juce::Result::ok(); }
 void stop() override{ running=false; if(inHandle) waveInStop(inHandle); if(outHandle) waveOutReset(outHandle); }
 void close() override{ stop();
  if(inHandle){waveInReset(inHandle); for(auto&h:inHdr) if(h.dwFlags&WHDR_PREPARED) waveInUnprepareHeader(inHandle,&h,sizeof(WAVEHDR)); waveInClose(inHandle); inHandle=nullptr;}
  if(outHandle){waveOutReset(outHandle); for(auto&h:outHdr) if(h.dwFlags&WHDR_PREPARED) waveOutUnprepareHeader(outHandle,&h,sizeof(WAVEHDR)); waveOutClose(outHandle); outHandle=nullptr;}
 }
 juce::String status() const override{return statusText;}
private:
 static void CALLBACK inProc(HWAVEIN,UINT msg,DWORD_PTR inst,DWORD_PTR p1,DWORD_PTR){
  auto* self=(WinMmBackend*)inst; if(msg!=WIM_DATA||!self->running) return;
  auto* hdr=(WAVEHDR*)p1; self->processBuffer(hdr); waveInAddBuffer(self->inHandle,hdr,sizeof(WAVEHDR)); }
 static void CALLBACK outProc(HWAVEOUT,UINT,DWORD_PTR,DWORD_PTR,DWORD_PTR){}
 void processBuffer(WAVEHDR* hdr){
  int nCh=juce::jlimit(1,8,config.inputChannelCount);
  int frames=(int)(hdr->dwBytesRecorded/(DWORD)(nCh*2)); if(frames<=0) return;
  auto* src=(int16_t*)hdr->lpData;
  thread_local std::vector<float> insBuf[8],outL,outR;
  for(int c=0;c<nCh;++c)insBuf[c].assign((size_t)frames,0);
  outL.assign((size_t)frames,0); outR.assign((size_t)frames,0);
  for(int i=0;i<frames;++i)for(int c=0;c<nCh;++c)insBuf[c][(size_t)i]=src[i*nCh+c]/32768.0f;
  if(callbackMulti){const float* ptrs[8];for(int c=0;c<nCh;++c)ptrs[c]=insBuf[c].data();
   callbackMulti(ptrs,nCh,outL.data(),outR.data(),frames,0,false);}
  else if(callback) callback(insBuf[0].data(),nCh>1?insBuf[1].data():insBuf[0].data(),outL.data(),outR.data(),frames,0,nCh,false);
  int idx=outIndex.fetch_add(1)%numBuffers; auto& dst=outData[idx];
  for(int i=0;i<frames;++i){dst[(size_t)i*2]=(int16_t)juce::jlimit(-32768,32767,(int)(outL[(size_t)i]*32767));
   dst[(size_t)i*2+1]=(int16_t)juce::jlimit(-32768,32767,(int)(outR[(size_t)i]*32767));}
  outHdr[idx].dwBufferLength=(DWORD)(frames*4); waveOutWrite(outHandle,&outHdr[idx],sizeof(WAVEHDR));
 }
 StreamConfig config; AudioCallback callback; AudioCallbackMulti callbackMulti; HWAVEIN inHandle=nullptr; HWAVEOUT outHandle=nullptr;
 static constexpr int numBuffers=4; int framesPerBuffer=512; std::atomic<bool> running{false}; std::atomic<int> outIndex{0};
 std::vector<int16_t> inData[numBuffers],outData[numBuffers]; WAVEHDR inHdr[numBuffers]{},outHdr[numBuffers]{};
 juce::String statusText{"WinMM chưa mở"};
};
std::unique_ptr<IAudioBackend> makeWinMmBackend(){return std::make_unique<WinMmBackend>();}
}
#else
namespace mn{std::unique_ptr<IAudioBackend> makeWinMmBackend(){return nullptr;}}
#endif
