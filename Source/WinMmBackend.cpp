#include "Backends.h"
#if JUCE_WINDOWS
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib,"winmm.lib")
namespace mn {
class WinMmBackend final:public IAudioBackend{
public:
 ~WinMmBackend() override{close();}
 BackendKind kind() const override{return BackendKind::WinMM;}
 std::vector<DeviceInfo> listDevices() override{
  std::vector<DeviceInfo> out;
  for(UINT i=0;i<waveInGetNumDevs();++i){WAVEINCAPSW c{}; if(waveInGetDevCapsW(i,&c,sizeof(c))==MMSYSERR_NOERROR){
   DeviceInfo d; d.backend=kind(); d.id="winmm-in:"+juce::String((int)i); d.name=juce::String(c.szPname);
   d.inputChannels=juce::jmin(8,(int)c.wChannels); d.sampleRates.clear(); if(c.dwFormats&WAVE_FORMAT_4S16)d.sampleRates.push_back(44100); if(c.dwFormats&WAVE_FORMAT_48S16)d.sampleRates.push_back(48000); if(c.dwFormats&WAVE_FORMAT_96S16)d.sampleRates.push_back(96000); d.note=d.inputChannels==0?"WinMM không đọc được kênh vào":(d.sampleRates.empty()?"WinMM chưa chứng minh sample rate":"Thu WinMM, rate dwFormats chỉ chứng minh stereo 16-bit"); out.push_back(d);}}
  for(UINT i=0;i<waveOutGetNumDevs();++i){WAVEOUTCAPSW c{}; if(waveOutGetDevCapsW(i,&c,sizeof(c))==MMSYSERR_NOERROR){
   DeviceInfo d; d.backend=kind(); d.id="winmm-out:"+juce::String((int)i); d.name=juce::String(c.szPname);
   d.outputChannels=juce::jmin(8,(int)c.wChannels); d.sampleRates.clear(); if(c.dwFormats&WAVE_FORMAT_4S16)d.sampleRates.push_back(44100); if(c.dwFormats&WAVE_FORMAT_48S16)d.sampleRates.push_back(48000); if(c.dwFormats&WAVE_FORMAT_96S16)d.sampleRates.push_back(96000); d.note=d.outputChannels==0?"WinMM không đọc được kênh ra":(d.sampleRates.empty()?"WinMM chưa chứng minh sample rate":"Phát WinMM, rate dwFormats chỉ chứng minh stereo 16-bit"); out.push_back(d);}}
  return out;
 }
 juce::Result openMulti(const StreamConfig& cfg,AudioCallbackMulti cb) override{
  close(); callbackMulti=std::move(cb); callback=nullptr; return openInternal(cfg);}
 juce::Result open(const StreamConfig& cfg,AudioCallback cb) override{
  close(); callback=std::move(cb); callbackMulti=nullptr; return openInternal(cfg);}
 juce::Result openInternal(const StreamConfig& cfg){
  close(); config=cfg;
  int nCh=juce::jlimit(1,8,juce::jmin(cfg.inputChannelCount,cfg.input.inputChannels>0?cfg.input.inputChannels:cfg.inputChannelCount));
  config.inputChannelCount=nCh;
  WAVEFORMATEX fmt{}; fmt.wFormatTag=WAVE_FORMAT_PCM; fmt.nChannels=(WORD)nCh; fmt.nSamplesPerSec=(DWORD)cfg.sampleRate;
  fmt.wBitsPerSample=16; fmt.nBlockAlign=(WORD)(nCh*2); fmt.nAvgBytesPerSec=fmt.nSamplesPerSec*fmt.nBlockAlign;
  auto parseId=[](const juce::String&s,const char*prefix,UINT maxDev,UINT&out){if(!s.startsWith(prefix))return false;auto t=s.fromFirstOccurrenceOf(":",false,false).trim();if(t.isEmpty()||t.length()>6||!t.containsOnly("0123456789"))return false;out=(UINT)t.getIntValue();return out<maxDev;};
  UINT inId=0,outId=0; if(!parseId(cfg.input.id,"winmm-in:",waveInGetNumDevs(),inId)||!parseId(cfg.output.id,"winmm-out:",waveOutGetNumDevs(),outId))return juce::Result::fail("WinMM ID thiết bị không hợp lệ");
  if(waveInOpen(nullptr,inId,&fmt,0,0,WAVE_FORMAT_QUERY)!=MMSYSERR_NOERROR)return juce::Result::fail("WinMM không hỗ trợ format thu đã chọn");
  {WAVEFORMATEX q=fmt;q.nChannels=2;q.nBlockAlign=4;q.nAvgBytesPerSec=q.nSamplesPerSec*4;if(waveOutOpen(nullptr,outId,&q,0,0,WAVE_FORMAT_QUERY)!=MMSYSERR_NOERROR)return juce::Result::fail("WinMM không hỗ trợ format phát stereo đã chọn");}
  if(waveInOpen(&inHandle,inId,&fmt,(DWORD_PTR)&WinMmBackend::inProc,(DWORD_PTR)this,CALLBACK_FUNCTION)!=MMSYSERR_NOERROR)
   return juce::Result::fail("Không mở được WinMM thu: "+cfg.input.name);
  WAVEFORMATEX fmtOut=fmt; fmtOut.nChannels=2; fmtOut.nBlockAlign=4; fmtOut.nAvgBytesPerSec=fmtOut.nSamplesPerSec*4;
  if(waveOutOpen(&outHandle,outId,&fmtOut,(DWORD_PTR)&WinMmBackend::outProc,(DWORD_PTR)this,CALLBACK_FUNCTION)!=MMSYSERR_NOERROR){
   close(); return juce::Result::fail("Không mở được WinMM phát: "+cfg.output.name);}
  framesPerBuffer=juce::jmax(256,cfg.bufferFrames); for(auto&b:insBuf)b.assign((size_t)framesPerBuffer,0); outL.assign((size_t)framesPerBuffer,0);outR.assign((size_t)framesPerBuffer,0);zeroR.assign((size_t)framesPerBuffer,0);
  for(int i=0;i<numBuffers;++i){
   inData[i].assign((size_t)framesPerBuffer*(size_t)config.inputChannelCount,0); outData[i].assign((size_t)framesPerBuffer*2,0);
   inHdr[i]={}; inHdr[i].lpData=(LPSTR)inData[i].data(); inHdr[i].dwBufferLength=(DWORD)(inData[i].size()*sizeof(int16_t));
   if(waveInPrepareHeader(inHandle,&inHdr[i],sizeof(WAVEHDR))!=MMSYSERR_NOERROR||waveInAddBuffer(inHandle,&inHdr[i],sizeof(WAVEHDR))!=MMSYSERR_NOERROR){close();return juce::Result::fail("WinMM chuẩn bị buffer thu lỗi");}
   outHdr[i]={}; outHdr[i].lpData=(LPSTR)outData[i].data(); outHdr[i].dwBufferLength=(DWORD)(outData[i].size()*sizeof(int16_t));
   if(waveOutPrepareHeader(outHandle,&outHdr[i],sizeof(WAVEHDR))!=MMSYSERR_NOERROR){close();return juce::Result::fail("WinMM chuẩn bị buffer phát lỗi");}
  }
  statusText="WinMM đã mở "+juce::String(cfg.sampleRate)+" Hz"; return juce::Result::ok();
 }
 juce::Result start() override{ if(running.load())return juce::Result::fail("WinMM đang chạy"); if(!inHandle||!outHandle) return juce::Result::fail("WinMM chưa mở");
  if(inFlight.load()>0)return juce::Result::fail("WinMM callback cũ chưa xong");
  gapPending=false;xruns=0;int queued=0;for(auto&h:inHdr){if(h.dwFlags&WHDR_INQUEUE)++queued;else if(h.dwFlags&WHDR_PREPARED){if(waveInAddBuffer(inHandle,&h,sizeof(WAVEHDR))==MMSYSERR_NOERROR)++queued;else ++xruns;}}
  if(queued==0)return juce::Result::fail("WinMM không còn buffer thu, mở lại thiết bị");
  if(queued<numBuffers)gapPending=true;
  outIndex=0;frameCounter=0;running=true; if(waveInStart(inHandle)!=MMSYSERR_NOERROR){running=false;return juce::Result::fail("WinMM Start lỗi");} return juce::Result::ok(); }
 void stop() override{ running=false; if(inHandle) waveInStop(inHandle); if(outHandle) waveOutReset(outHandle); while(inFlight.load()>0)Sleep(1); }
 void close() override{ stop();
  if(inHandle){waveInReset(inHandle); for(auto&h:inHdr) if(h.dwFlags&WHDR_PREPARED) waveInUnprepareHeader(inHandle,&h,sizeof(WAVEHDR)); waveInClose(inHandle); inHandle=nullptr;}
  if(outHandle){waveOutReset(outHandle); for(auto&h:outHdr) if(h.dwFlags&WHDR_PREPARED) waveOutUnprepareHeader(outHandle,&h,sizeof(WAVEHDR)); waveOutClose(outHandle); outHandle=nullptr;}
 }
 juce::String status() const override{return statusText+(xruns.load()?" | xrun "+juce::String((int64_t)xruns.load()):"");}
private:
 static void CALLBACK inProc(HWAVEIN,UINT msg,DWORD_PTR inst,DWORD_PTR p1,DWORD_PTR){
  auto* self=(WinMmBackend*)inst; ++self->inFlight; if(msg!=WIM_DATA||!self->running){--self->inFlight;return;}
  auto* hdr=(WAVEHDR*)p1; self->processBuffer(hdr); if(self->running.load()&&self->inHandle){if(waveInAddBuffer(self->inHandle,hdr,sizeof(WAVEHDR))!=MMSYSERR_NOERROR){++self->xruns;self->gapPending=true;}} --self->inFlight; }
 static void CALLBACK outProc(HWAVEOUT,UINT,DWORD_PTR,DWORD_PTR,DWORD_PTR){}
 void processBuffer(WAVEHDR* hdr){
  int nCh=juce::jlimit(1,8,config.inputChannelCount);
  int frames=(int)(hdr->dwBytesRecorded/(DWORD)(nCh*2)); if(frames<=0) return;
  auto* src=(int16_t*)hdr->lpData;
  if(frames>framesPerBuffer){++xruns;gapPending=true;frameCounter.fetch_add((uint64_t)frames);return;}
  for(int c=0;c<nCh;++c)std::fill(insBuf[c].begin(),insBuf[c].begin()+frames,0.0f);
  std::fill(outL.begin(),outL.begin()+frames,0.0f);std::fill(outR.begin(),outR.begin()+frames,0.0f);
  for(int i=0;i<frames;++i)for(int c=0;c<nCh;++c)insBuf[c][(size_t)i]=src[i*nCh+c]/32768.0f;
  if(callbackMulti){const float* ptrs[8];for(int c=0;c<nCh;++c)ptrs[c]=insBuf[c].data();
   callbackMulti(ptrs,nCh,outL.data(),outR.data(),frames,(double)frameCounter.fetch_add((uint64_t)frames)/config.sampleRate,gapPending);gapPending=false;}
  else if(callback) callback(insBuf[0].data(),nCh>1?insBuf[1].data():zeroR.data(),outL.data(),outR.data(),frames,(double)frameCounter.fetch_add((uint64_t)frames)/config.sampleRate,nCh,gapPending);gapPending=false;
  int idx=outIndex.fetch_add(1)%numBuffers; if(!(outHdr[idx].dwFlags&WHDR_DONE)&&outHdr[idx].dwFlags&WHDR_INQUEUE){++xruns;gapPending=true;return;} auto& dst=outData[idx];
  for(int i=0;i<frames;++i){dst[(size_t)i*2]=(int16_t)juce::jlimit(-32768,32767,(int)(outL[(size_t)i]*32767));
   dst[(size_t)i*2+1]=(int16_t)juce::jlimit(-32768,32767,(int)(outR[(size_t)i]*32767));}
  outHdr[idx].dwBufferLength=(DWORD)(frames*4); if(waveOutWrite(outHandle,&outHdr[idx],sizeof(WAVEHDR))!=MMSYSERR_NOERROR)++xruns;
 }
 StreamConfig config; AudioCallback callback; AudioCallbackMulti callbackMulti; HWAVEIN inHandle=nullptr; HWAVEOUT outHandle=nullptr;
 static constexpr int numBuffers=4; int framesPerBuffer=512; std::atomic<bool> running{false}; std::atomic<int> outIndex{0}; std::atomic<uint64_t> frameCounter{0},xruns{0}; std::atomic<int> inFlight{0}; bool gapPending=false;
 std::vector<int16_t> inData[numBuffers],outData[numBuffers]; std::vector<float> insBuf[8],outL,outR,zeroR; WAVEHDR inHdr[numBuffers]{},outHdr[numBuffers]{};
 juce::String statusText{"WinMM chưa mở"};
};
std::unique_ptr<IAudioBackend> makeWinMmBackend(){return std::make_unique<WinMmBackend>();}
}
#else
namespace mn{std::unique_ptr<IAudioBackend> makeWinMmBackend(){return nullptr;}}
#endif
