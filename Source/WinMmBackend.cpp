#include "Backends.h"
#if JUCE_WINDOWS
#include <windows.h>
#include <mmsystem.h>
#include <thread>
#include <mutex>
#pragma comment(lib,"winmm.lib")
namespace mn {
class WinMmBackend final:public IAudioBackend{
public:
 ~WinMmBackend() override{close();}
 BackendKind kind() const override{return BackendKind::WinMM;}
 std::vector<DeviceInfo> listDevices() override{
  std::vector<DeviceInfo> out;
  auto realRates=[](DWORD formats,UINT idx,bool input,int channels){
   std::vector<int> rates;
   struct R{int rate;DWORD flag;};
   for(auto r:{R{44100,WAVE_FORMAT_4S16},R{48000,WAVE_FORMAT_48S16},R{96000,WAVE_FORMAT_96S16}}){
    bool listed=(formats&r.flag)!=0;
    WAVEFORMATEX f{};f.wFormatTag=WAVE_FORMAT_PCM;f.nChannels=(WORD)juce::jmax(1,channels);
    f.nSamplesPerSec=(DWORD)r.rate;f.wBitsPerSample=16;f.nBlockAlign=(WORD)(f.nChannels*2);
    f.nAvgBytesPerSec=f.nSamplesPerSec*f.nBlockAlign;
    MMRESULT q=input?waveInOpen(nullptr,idx,&f,0,0,WAVE_FORMAT_QUERY)
                    :waveOutOpen(nullptr,idx,&f,0,0,WAVE_FORMAT_QUERY);
    if(q==MMSYSERR_NOERROR) rates.push_back(r.rate);
    else if(listed&&channels==2){ // thu mono truoc khi bo rate
     f.nChannels=1;f.nBlockAlign=2;f.nAvgBytesPerSec=f.nSamplesPerSec*2;
     q=input?waveInOpen(nullptr,idx,&f,0,0,WAVE_FORMAT_QUERY)
            :waveOutOpen(nullptr,idx,&f,0,0,WAVE_FORMAT_QUERY);
     if(q==MMSYSERR_NOERROR) rates.push_back(r.rate);}}
   return rates;};
  for(UINT i=0;i<waveInGetNumDevs();++i){WAVEINCAPSW c{}; if(waveInGetDevCapsW(i,&c,sizeof(c))==MMSYSERR_NOERROR){
   DeviceInfo d; d.backend=kind(); d.id="winmm-in:"+juce::String((int)i)+"|"+juce::String(c.szPname); d.name=juce::String(c.szPname);
   d.inputChannels=(int)c.wChannels; d.sampleRates=realRates(c.dwFormats,i,true,d.inputChannels); d.note=juce::String::fromUTF8("Thu WinMM ")+juce::String(d.inputChannels)+juce::String::fromUTF8(" kênh"); out.push_back(d);}}
  for(UINT i=0;i<waveOutGetNumDevs();++i){WAVEOUTCAPSW c{}; if(waveOutGetDevCapsW(i,&c,sizeof(c))==MMSYSERR_NOERROR){
   DeviceInfo d; d.backend=kind(); d.id="winmm-out:"+juce::String((int)i)+"|"+juce::String(c.szPname); d.name=juce::String(c.szPname);
   d.outputChannels=(int)c.wChannels; d.sampleRates=realRates(c.dwFormats,i,false,d.outputChannels); d.note=juce::String::fromUTF8("Phát WinMM ")+juce::String(d.outputChannels)+juce::String::fromUTF8(" kênh"); out.push_back(d);}}
  return out;
 }
 juce::Result open(const StreamConfig& cfg,AudioCallback cb) override{
  close(); config=cfg; callback=std::move(cb); lost=false; xruns_=0; framesDone=0;
  auto makeFmt=[&](int channels){WAVEFORMATEX f{};f.wFormatTag=WAVE_FORMAT_PCM;
   f.nChannels=(WORD)channels;f.nSamplesPerSec=(DWORD)cfg.sampleRate;
   f.wBitsPerSample=16;f.nBlockAlign=(WORD)(channels*2);
   f.nAvgBytesPerSec=f.nSamplesPerSec*f.nBlockAlign;return f;};
  inChannels=juce::jlimit(1,2,cfg.input.inputChannels);
  outChannels=juce::jlimit(1,2,cfg.output.outputChannels);
  // id dang winmm-in:<index>|<ten>: index phai con dung ten sau rut/cam,
  // neu khong bao lam moi thay vi mo nham thiet bi khac.
  auto parseId=[&](const juce::String& id,const char* prefix,UINT count,bool input)->int{
   if(!id.startsWith(prefix)) return -1;
   int idx=id.fromFirstOccurrenceOf(":",false,false).getIntValue();
   if(idx<0||(UINT)idx>=count) return -1;
   juce::String want=id.fromFirstOccurrenceOf("|",false,false);
   if(input){WAVEINCAPSW c{}; if(waveInGetDevCapsW((UINT)idx,&c,sizeof(c))!=MMSYSERR_NOERROR||juce::String(c.szPname)!=want) return -1;}
   else{WAVEOUTCAPSW c{}; if(waveOutGetDevCapsW((UINT)idx,&c,sizeof(c))!=MMSYSERR_NOERROR||juce::String(c.szPname)!=want) return -1;}
   return idx;};
  int inIdx=parseId(cfg.input.id,"winmm-in:",waveInGetNumDevs(),true);
  int outIdx=parseId(cfg.output.id,"winmm-out:",waveOutGetNumDevs(),false);
  if(inIdx<0||outIdx<0) return juce::Result::fail(juce::String::fromUTF8("Thiết bị WinMM đã rút/đổi thứ tự — bấm Làm mới thiết bị rồi chọn lại"));
  // Listed=cfg tai caps that: kenh doi khac khai thi Lam moi chon lai,
  // khong mo mono/stereo sai su that.
  {WAVEINCAPSW ic{};WAVEOUTCAPSW oc{};
   if(waveInGetDevCapsW((UINT)inIdx,&ic,sizeof(ic))!=MMSYSERR_NOERROR
      ||(int)ic.wChannels!=cfg.input.inputChannels
      ||waveOutGetDevCapsW((UINT)outIdx,&oc,sizeof(oc))!=MMSYSERR_NOERROR
      ||(int)oc.wChannels!=cfg.output.outputChannels)
    return juce::Result::fail(juce::String::fromUTF8("WinMM kênh thật khác cấu hình khai (thu ")
     +juce::String(cfg.input.inputChannels)+"/"+juce::String((int)ic.wChannels)
     +juce::String::fromUTF8(", phát ")+juce::String(cfg.output.outputChannels)
     +"/"+juce::String((int)oc.wChannels)
     +juce::String::fromUTF8(") — Làm mới thiết bị rồi chọn lại I-O"));}
  UINT inId=(UINT)inIdx, outId=(UINT)outIdx;
  inEvent=CreateEventW(nullptr,FALSE,FALSE,nullptr); outEvent=CreateEventW(nullptr,FALSE,FALSE,nullptr);
  if(!inEvent||!outEvent){close();return juce::Result::fail(juce::String::fromUTF8("WinMM không tạo được event"));}
  auto errText=[](MMRESULT r,bool input){wchar_t buf[256]{}; 
   if(input)waveInGetErrorTextW(r,buf,256);else waveOutGetErrorTextW(r,buf,256);
   return juce::String(buf)+" ("+juce::String((int)r)+")";};
  // Thu 2 kenh truoc, mono thi 1 kenh (Spectrum chay, TF bao thieu Ref).
  MMRESULT mr=MMSYSERR_ERROR;
  for(int ch:{2,1}){ if(ch>inChannels&&inChannels<2) continue;
   auto fmt=makeFmt(ch); mr=waveInOpen(&inHandle,inId,&fmt,(DWORD_PTR)inEvent,0,CALLBACK_EVENT);
   if(mr==MMSYSERR_NOERROR){inChannels=ch;break;} inHandle=nullptr; }
  if(mr!=MMSYSERR_NOERROR){close();
   return juce::Result::fail(juce::String::fromUTF8("Không mở được WinMM thu ")+cfg.input.name+" "+juce::String(cfg.sampleRate)+juce::String::fromUTF8(" Hz 16-bit: ")+errText(mr,true)+juce::String::fromUTF8(" — kiểm tra USB, chương trình khác đang giữ, tốc độ trong Windows"));}
  mr=MMSYSERR_ERROR;
  for(int ch:{2,1}){ if(ch>outChannels&&outChannels<2) continue;
   auto fmt=makeFmt(ch); mr=waveOutOpen(&outHandle,outId,&fmt,(DWORD_PTR)outEvent,0,CALLBACK_EVENT);
   if(mr==MMSYSERR_NOERROR){outChannels=ch;break;} outHandle=nullptr; }
  if(mr!=MMSYSERR_NOERROR){close();
   return juce::Result::fail(juce::String::fromUTF8("Không mở được WinMM phát ")+cfg.output.name+" "+juce::String(cfg.sampleRate)+juce::String::fromUTF8(" Hz 16-bit: ")+errText(mr,false));}
  framesPerBuffer=juce::jmax(256,cfg.bufferFrames); inL.assign(framesPerBuffer,0);inR.assign(framesPerBuffer,0);outL.assign(framesPerBuffer,0);outR.assign(framesPerBuffer,0);
  for(int i=0;i<numBuffers;++i){
   inData[i].assign((size_t)framesPerBuffer*inChannels,0); outData[i].assign((size_t)framesPerBuffer*outChannels,0);
   inHdr[i]={}; inHdr[i].lpData=(LPSTR)inData[i].data(); inHdr[i].dwBufferLength=(DWORD)(inData[i].size()*sizeof(int16_t));
   if(waveInPrepareHeader(inHandle,&inHdr[i],sizeof(WAVEHDR))!=MMSYSERR_NOERROR||waveInAddBuffer(inHandle,&inHdr[i],sizeof(WAVEHDR))!=MMSYSERR_NOERROR){close();return juce::Result::fail(juce::String::fromUTF8("WinMM chuẩn bị buffer thu lỗi"));}
   outHdr[i]={}; outHdr[i].lpData=(LPSTR)outData[i].data(); outHdr[i].dwBufferLength=(DWORD)(outData[i].size()*sizeof(int16_t));
   if(waveOutPrepareHeader(outHandle,&outHdr[i],sizeof(WAVEHDR))!=MMSYSERR_NOERROR){close();return juce::Result::fail(juce::String::fromUTF8("WinMM chuẩn bị buffer phát lỗi"));}
  }
  statusText=juce::String::fromUTF8("WinMM đã mở ")+cfg.input.name+" "+juce::String(cfg.sampleRate)+juce::String::fromUTF8(" Hz 16-bit thu ")+juce::String(inChannels)+juce::String::fromUTF8(" kênh/phát ")+juce::String(outChannels)+juce::String::fromUTF8(" kênh"); return juce::Result::ok();
 }
 juce::Result start() override{ if(!inHandle||!outHandle) return juce::Result::fail(juce::String::fromUTF8("WinMM chưa mở"));
  if(running.load()) return juce::Result::ok();
  lost=false; framesDone=0;
  if(outHandle)waveOutReset(outHandle); outIndex=0;
  for(auto&h:inHdr){if(h.dwFlags&WHDR_INQUEUE)continue; // dang queue: khong xoa DONE
   h.dwFlags&=~WHDR_DONE;h.dwBytesRecorded=0;
   if(waveInAddBuffer(inHandle,&h,sizeof(WAVEHDR))!=MMSYSERR_NOERROR)
    return juce::Result::fail(juce::String::fromUTF8("WinMM nạp lại buffer thu lỗi"));}
  running=true; thread=std::thread([this]{runLoop();});
  if(waveInStart(inHandle)!=MMSYSERR_NOERROR){running=false; if(inEvent)SetEvent(inEvent); if(thread.joinable())thread.join(); return juce::Result::fail(juce::String::fromUTF8("WinMM start thu lỗi"));}
  return juce::Result::ok(); }
 void stop() override{ bool was=running.exchange(false); if(inHandle) waveInStop(inHandle);
  // Race stop/write: processBuffer giu ioMutex khi ghi phat; reset chi
  // chay sau khi write dang do xong, va write moi thay running=false.
  {std::lock_guard<std::recursive_mutex> lock(ioMutex);
   if(outHandle) waveOutReset(outHandle);}
  if(inEvent)SetEvent(inEvent); if(thread.joinable())thread.join();
  if(inHandle) waveInReset(inHandle); // tra moi buffer thu ve, restart nap lai sach
  (void)was; }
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
   if(w==WAIT_TIMEOUT){ // rut USB: buffer khong DONE nua, hoi vi tri de phat hien
    MMTIME mt{}; mt.wType=TIME_SAMPLES;
    if((inHandle&&waveInGetPosition(inHandle,&mt,sizeof(mt))!=MMSYSERR_NOERROR)||
       (outHandle&&waveOutGetPosition(outHandle,&mt,sizeof(mt))!=MMSYSERR_NOERROR)){lost=true;break;}
    continue;}
   for(auto& hdr:inHdr){
     std::lock_guard<std::recursive_mutex> lock(ioMutex);
     if((hdr.dwFlags&WHDR_DONE)&&!(hdr.dwFlags&WHDR_INQUEUE)){
      if(running.load()) processBuffer(&hdr);
      hdr.dwFlags&=~WHDR_DONE; hdr.dwBytesRecorded=0;
      if(inHandle&&running.load()&&waveInAddBuffer(inHandle,&hdr,sizeof(WAVEHDR))!=MMSYSERR_NOERROR){lost=true;break;} }}
  } }
 void processBuffer(WAVEHDR* hdr){
  std::lock_guard<std::recursive_mutex> lock(ioMutex);
  if(!running.load()) return; // stop dang cho mutex: khong ghi phat nua
  int frames=(int)(hdr->dwBytesRecorded/(2*inChannels)); if(frames<=0) return;
  auto* src=(int16_t*)hdr->lpData;
  if(frames>framesPerBuffer){xruns_.fetch_add(1);frames=framesPerBuffer;} // kep, khong bo ca block gay dap // scratch preallocated in open(), no alloc in callback
  for(int i=0;i<frames;++i){inL[(size_t)i]=src[i*inChannels]/32768.0f;
   inR[(size_t)i]=inChannels>1?src[i*inChannels+1]/32768.0f:0.0f;} // mono R=0
  if(callback){double ts=config.sampleRate>0?(double)framesDone/config.sampleRate:0;
   callback(inL.data(),inR.data(),outL.data(),outR.data(),frames,ts,
            (inChannels>1&&config.input.inputChannels>1)?2:1,false);} // WinMM chua timestamp phan cung moi buffer
  framesDone+=(uint64_t)frames;
  int idx=-1; for(int k=0;k<numBuffers;++k){int c=(outIndex.load()+k)%numBuffers;
   if(!(outHdr[c].dwFlags&WHDR_INQUEUE)){idx=c;outIndex=c+1;break;}}
  if(idx<0){xruns_.fetch_add(1);return;}
  auto& dst=outData[idx];
  for(int i=0;i<framesPerBuffer;++i){ // dem im lang phan thieu, khong sua
   // dwBufferLength cua header da prepare (sua la loi WinMM).
   // NaN/inf -> 0, kep +/-0.99 truoc convert int (NaN convert la UB)
   float l=limitSample(i<frames?outL[(size_t)i]:0.0f);
   float r=limitSample(i<frames?outR[(size_t)i]:0.0f);
   dst[(size_t)i*outChannels]=(int16_t)juce::jlimit(-32768,32767,(int)(l*32767));
   if(outChannels>1)dst[(size_t)i*outChannels+1]=(int16_t)juce::jlimit(-32768,32767,(int)(r*32767));}
  outHdr[idx].dwFlags&=~WHDR_DONE; if(waveOutWrite(outHandle,&outHdr[idx],sizeof(WAVEHDR))!=MMSYSERR_NOERROR){lost=true;xruns_.fetch_add(1);}
 }
 StreamConfig config; AudioCallback callback; HWAVEIN inHandle=nullptr; HWAVEOUT outHandle=nullptr; HANDLE inEvent=nullptr,outEvent=nullptr; std::thread thread;
 static constexpr int numBuffers=4; int framesPerBuffer=512; int inChannels=2,outChannels=2; std::atomic<bool> running{false},lost{false}; std::atomic<uint64_t> xruns_{0}; uint64_t framesDone=0; std::vector<float> inL,inR,outL,outR; std::atomic<int> outIndex{0};
 std::vector<int16_t> inData[numBuffers],outData[numBuffers]; WAVEHDR inHdr[numBuffers]{},outHdr[numBuffers]{};
 std::recursive_mutex ioMutex;
 juce::String statusText{juce::String::fromUTF8("WinMM chưa mở")};
};
std::unique_ptr<IAudioBackend> makeWinMmBackend(){return std::make_unique<WinMmBackend>();}
}
#else
namespace mn{std::unique_ptr<IAudioBackend> makeWinMmBackend(){return nullptr;}}
#endif
