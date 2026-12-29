#include "Backends.h"
#if JUCE_WINDOWS
#include <windows.h>
#include <mmsystem.h>
#include <cstdint>
#include <mutex>
#include <thread>
#pragma comment(lib,"winmm.lib")
namespace mn {
namespace {
juce::String U(const char* t){ return juce::String::fromUTF8(t); }

// Identity WinMM chi la MODEL (wMid/wPid + ten szPname bi cat 32 ky tu
// cua WinMM): nhieu chiec cung model cho identity giong nhau, KHONG
// chung minh cung mot chiec/clock (strongIdentity() trong AudioTypes
// cung khong coi "winmm:" la manh). id mo thiet bi van la index
// winmm-in/out:<index> va index DOI khi cam/rut thiet bi khac, nen
// open() doi chieu caps tai index voi identity+ten+kenh da khai,
// lech la loi ro, khong mo nham im lang.
juce::String winMmIdentity(WORD mid,WORD pid,const juce::String& name){
 return "winmm:"+juce::String((int)mid)+":"+juce::String((int)pid)+":"+name;
}
bool parseWinMmId(const juce::String& s,const char* prefix,UINT maxDev,UINT& out){
 if(!s.startsWith(prefix)) return false;
 auto t=s.fromFirstOccurrenceOf(":",false,false).trim();
 if(t.isEmpty()||t.length()>6||!t.containsOnly("0123456789")) return false;
 out=(UINT)t.getIntValue();
 return out<maxDev;
}

// Hang doi su kien callback -> worker: ring MPSC bounded, lock-free
// (CAS claim o producer, mot consumer duy nhat la worker). Callback
// driver chi push ma hoa (index buffer + msg + generation) roi
// SetEvent; khong DSP, khong waveInAddBuffer/waveOutWrite, khong cap
// phat/khoa/file/UI trong callback. Suc chua 64 >> 4 buffer moi
// chieu (moi buffer chi hoan thanh mot lan truoc khi worker xep lai)
// nen tran ring chi xay ra khi loi vong doi; tran thi dem xrun+gap,
// khong ghi de su kien chua xu ly.
struct EventRing{
 static constexpr uint32_t capacity=64;
 static constexpr uint32_t emptyCode=0xFFFFFFFFu;
 std::atomic<uint32_t> head{0},tail{0};
 std::atomic<uint32_t> slots[capacity];
 EventRing(){ for(auto& s:slots) s.store(emptyCode,std::memory_order_relaxed); }
 bool push(uint32_t code){
  uint32_t pos=head.load(std::memory_order_acquire);
  for(;;){
   if(pos-tail.load(std::memory_order_acquire)>=capacity) return false;
   if(head.compare_exchange_weak(pos,pos+1,std::memory_order_acq_rel,
                                 std::memory_order_acquire)) break;
  }
  slots[pos&(capacity-1)].store(code,std::memory_order_release);
  return true;
 }
 bool pop(uint32_t& code){
  uint32_t pos=tail.load(std::memory_order_relaxed);
  uint32_t v=slots[pos&(capacity-1)].load(std::memory_order_acquire);
  if(v==emptyCode) return false;
  slots[pos&(capacity-1)].store(emptyCode,std::memory_order_relaxed);
  tail.store(pos+1,std::memory_order_release);
  code=v;
  return true;
 }
 bool isEmpty() const{
  return head.load(std::memory_order_acquire)
      ==tail.load(std::memory_order_acquire);
 }
};

// Toan bo trang thai stream nam trong State dung shared_ptr: callback
// driver nhan con tro State qua dwInstance. Neu close() het timeout ma
// callback/worker van ket (inFlight>0 hoac worker khong xong), backend
// CO Y leak mot shared_ptr giu State song mai thay vi huy State dang
// bi callback cham vao (use-after-free). Gioi han nen tang ghi ro:
// neu driver goi callback sau waveInClose/waveOutClose (khong dung
// chuan WinMM) thi khong co cach nao an toan tuyet doi; o day giam
// bang accepting=false + generation doi khi close + chi unprepare/
// close sau khi worker join va inFlight ve 0, va leak State khi ket.
struct WinMmState{
 static constexpr int numBuffers=4;
 static constexpr int drainTimeoutMs=2000;

 StreamConfig config;
 AudioCallback callback;
 AudioCallbackMulti callbackMulti;
 HWAVEIN inHandle=nullptr;
 HWAVEOUT outHandle=nullptr;
 UINT inId=0,outId=0;
 juce::String expectedInIdentity,expectedOutIdentity;
 juce::String expectedInName,expectedOutName;
 int framesPerBuffer=512;

 std::atomic<bool> accepting{false};   // callback chi xep hang khi true
 std::atomic<bool> running{false};
 std::atomic<bool> opened{false};
 std::atomic<bool> lostFlag{false};
 std::atomic<bool> gapPending{false};
 std::atomic<uint32_t> generation{1};  // epoch 24-bit: bump moi stop/start/close (N3)
 std::atomic<int> inFlight{0};         // callback dang chay trong driver
 std::atomic<int> workerBusy{0};       // worker dang xu ly mot buffer thu
 std::atomic<int> outIndex{0};
 std::atomic<uint64_t> frameCounter{0};
 std::atomic<uint64_t> xrunCount{0};
 std::atomic<bool> outInUse[numBuffers]{};
 // Trang thai buffer thu: 0 stranded/free, 1 queued (INQUEUE),
 // 2 pending (WIM_DATA da xep hang cho worker), 3 processing (N2).
 std::atomic<int> inState[numBuffers]{};
 std::atomic<uint64_t> lastInCallbackMs{0};
 std::atomic<bool> stallGapReported{false};
 std::atomic<bool> startedOnce{false};
 // N1: vi tri driver luc start de doi chieu frame da giao.
 std::atomic<bool> posBaselineValid{false};
 std::atomic<uint32_t> posBaseline{0};
 std::atomic<uint64_t> lastPosXrunMs{0};

 EventRing inRing,outRing;
 HANDLE wakeEvent=nullptr;
 bool eventClosed=false;
 std::thread worker;
 std::atomic<bool> workerStop{false};
 std::atomic<bool> workerDone{false};
 std::thread::id workerId{};
 std::atomic<int> consecutiveInErrors{0};   // N2: counter rieng tung chieu
 std::atomic<int> consecutiveOutErrors{0};
 std::atomic<uint64_t> lastWatchdogMs{0};

 std::vector<int16_t> inData[numBuffers],outData[numBuffers];
 std::vector<float> insBuf[8],outL,outR,zeroR;
 WAVEHDR inHdr[numBuffers]{},outHdr[numBuffers]{};

 mutable std::mutex statusMutex;
 juce::String statusText{U("WinMM chưa mở")};
 std::atomic<bool> closeAborted{false}; // close ket: retry duoc khi quiescent (N5)
 bool workerDetached=false;
 std::mutex lifecycleMutex;            // start/stop/close khong chen nhau (N5)

 ~WinMmState(){
  if(worker.joinable()) worker.detach();
  if(wakeEvent&&!eventClosed) CloseHandle(wakeEvent);
 }
 void setStatus(const juce::String& s){
  std::lock_guard<std::mutex> lock(statusMutex);
  statusText=s;
 }
 juce::String status() const{
  juce::String s;
  { std::lock_guard<std::mutex> lock(statusMutex); s=statusText; }
  if(opened.load(std::memory_order_acquire))
   s+=U(" | đệm ")+juce::String(framesPerBuffer)+"x"+juce::String(numBuffers)
     +U(" frame (tổng đệm thu xếp hàng ")
     +juce::String(framesPerBuffer*numBuffers)+")";
  if(xrunCount.load()) s+=" | xrun "+juce::String((int64_t)xrunCount.load());
  if(lostFlag.load()) s+=U(" | MẤT THIẾT BỊ (deviceLost)");
  if(closeAborted.load(std::memory_order_acquire))
   s+=U(" | ĐÓNG KẸT: thread/handle cũ còn bị chiếm, gọi đóng lại để thử lại"
        " khi callback/worker đã xong; mở thiết bị khác sẽ leak trạng thái"
        " cũ (giữ lost/xrun) và thiết bị cũ có thể vẫn bị chiếm");
  return s;
 }
 // latencyFrames = tong dem thu xep hang (framesPerBuffer x
 // numBuffers): phan dem backend tu xep, KHONG gom dem driver/USB
 // cua WinMM (khong doc duoc), nen la can duoi cua do tre thu that.
 int latencyFrames() const{
  return opened.load(std::memory_order_acquire)
       ? framesPerBuffer*numBuffers : 0;
 }

 // ---- Callback driver: CHI xep hang + SetEvent ----
 // Khong DSP/processBuffer, khong waveInAddBuffer/waveOutWrite, khong
 // cap phat/khoa/file/UI. dwUser cua header ma hoa index+generation
 // luc prepare; callback muon cua lan mo truoc (generation khac) hoac
 // sau stop (accepting=false) bi bo, chi dem inFlight roi thoat.
 static void CALLBACK inProc(HWAVEIN,UINT msg,DWORD_PTR inst,DWORD_PTR p1,DWORD_PTR){
  auto* self=(WinMmState*)inst;
  if(!self) return;
  self->inFlight.fetch_add(1,std::memory_order_acq_rel);
  if(msg==WIM_DATA&&p1&&self->accepting.load(std::memory_order_acquire)){
   uint32_t user=(uint32_t)((WAVEHDR*)p1)->dwUser;
   uint32_t idx=user&0xFFu,gen=(user>>8)&0xFFFFFFu;
   if(idx<(uint32_t)numBuffers
      &&gen==(self->generation.load(std::memory_order_acquire)&0xFFFFFFu)){
    self->inState[idx].store(2,std::memory_order_release); // pending
    self->lastInCallbackMs.store((uint64_t)GetTickCount64(),
                                 std::memory_order_relaxed);
    if(!self->inRing.push(idx|(gen<<8))){
     self->inState[idx].store(0,std::memory_order_release); // stranded, worker phuc hoi
     self->xrunCount.fetch_add(1,std::memory_order_relaxed);
     self->gapPending.store(true,std::memory_order_release);
    }
    if(self->wakeEvent) SetEvent(self->wakeEvent);
   }else{
    // Callback epoch cu lot khi dang chay: bo + gap, khong dung buffer moi.
    self->xrunCount.fetch_add(1,std::memory_order_relaxed);
    self->gapPending.store(true,std::memory_order_release);
   }
  }
  self->inFlight.fetch_sub(1,std::memory_order_acq_rel);
 }
 static void CALLBACK outProc(HWAVEOUT,UINT msg,DWORD_PTR inst,DWORD_PTR p1,DWORD_PTR){
  auto* self=(WinMmState*)inst;
  if(!self) return;
  self->inFlight.fetch_add(1,std::memory_order_acq_rel);
  // N3: outProc cung cong accepting + epoch nhu inProc; WOM_DONE cu
  // sau stop/start bi bo, khong xoa outInUse cua buffer luot moi.
  if(msg==WOM_DONE&&p1&&self->accepting.load(std::memory_order_acquire)){
   uint32_t user=(uint32_t)((WAVEHDR*)p1)->dwUser;
   uint32_t idx=user&0xFFu,gen=(user>>8)&0xFFFFFFu;
   if(idx<(uint32_t)numBuffers
      &&gen==(self->generation.load(std::memory_order_acquire)&0xFFFFFFu)){
    if(!self->outRing.push(idx|(gen<<8))){
     self->xrunCount.fetch_add(1,std::memory_order_relaxed);
     self->gapPending.store(true,std::memory_order_release);
    }
    if(self->wakeEvent) SetEvent(self->wakeEvent);
   }
  }
  self->inFlight.fetch_sub(1,std::memory_order_acq_rel);
 }

 // ---- Worker: processBuffer + xep lai buffer + watchdog ----
 void noteIoError(const char* what,bool isInput){
  // N2: loi chieu nay khong bi thanh cong chieu kia reset.
  auto& counter=isInput?consecutiveInErrors:consecutiveOutErrors;
  int errors=counter.fetch_add(1,std::memory_order_relaxed)+1;
  xrunCount.fetch_add(1,std::memory_order_relaxed);
  gapPending.store(true,std::memory_order_release);
  // WinMM khong co notification mat thiet bi chuan: phat hien qua loi
  // AddBuffer/Write lien tiep o day va watchdog caps o duoi. Chua
  // chung minh tren may that (rut USB giua luc chay).
  if(errors>=numBuffers&&!lostFlag.exchange(true)){
   setStatus(U("WinMM mất thiết bị: lỗi ")+U(what)
             +U(" liên tiếp — kiểm tra cáp/USB rồi mở lại thiết bị"));
  }
 }
 void noteIoOk(bool isInput){
  (isInput?consecutiveInErrors:consecutiveOutErrors)
   .store(0,std::memory_order_relaxed);
 }
 int queuedInCount() const{
  int n=0;
  for(auto& st:inState) if(st.load(std::memory_order_acquire)==1) ++n;
  return n;
 }
 // N2: phuc hoi buffer thu stranded (PREPARED, khong INQUEUE, khong
 // pending/processing). Goi tu worker (watchdog/drain), khong callback.
 void retryStrandedIn(){
  if(!running.load(std::memory_order_acquire)
     ||lostFlag.load(std::memory_order_acquire)||!inHandle) return;
  for(int i=0;i<numBuffers;++i){
   if(inState[i].load(std::memory_order_acquire)!=0) continue;
   if(!(inHdr[i].dwFlags&WHDR_PREPARED)||(inHdr[i].dwFlags&WHDR_INQUEUE))
    continue;
   if(waveInAddBuffer(inHandle,&inHdr[i],sizeof(WAVEHDR))==MMSYSERR_NOERROR){
    inState[i].store(1,std::memory_order_release);
    noteIoOk(true);
   }else{
    noteIoError("waveInAddBuffer (phục hồi buffer stranded)",true);
   }
  }
  int pendingOrProcessing=0;
  for(auto& st:inState){
   int v=st.load(std::memory_order_acquire);
   if(v==2||v==3) ++pendingOrProcessing;
  }
  if(queuedInCount()==0&&pendingOrProcessing==0&&!lostFlag.exchange(true)){
   gapPending.store(true,std::memory_order_release);
   setStatus(U("WinMM mất thiết bị: không còn buffer thu xếp được "
               "(stranded toàn bộ) — đóng/mở lại thiết bị"));
  }
 }
 // N2: buffer phat outInUse ma header khong con INQUEUE (WOM_DONE
 // that lac/stranded) thi giai phong co gap, khong ket vinh vien.
 // Chi worker goi (processBuffer/watchdog cung thread) nen khong
 // chen giua exchange outInUse va waveOutWrite.
 void recoverStrandedOut(){
  for(int i=0;i<numBuffers;++i){
   if(outInUse[i].load(std::memory_order_acquire)
      &&!(outHdr[i].dwFlags&WHDR_INQUEUE)
      &&(outHdr[i].dwFlags&WHDR_DONE)){
    outInUse[i].store(false,std::memory_order_release);
    xrunCount.fetch_add(1,std::memory_order_relaxed);
    gapPending.store(true,std::memory_order_release);
   }
  }
 }
 // N1: doc vi tri thu cua driver (frame). Tra false neu driver
 // khong ho tro TIME_SAMPLES/TIME_BYTES.
 bool driverPositionFrames(uint32_t& outPos) const{
  if(!inHandle) return false;
  MMTIME mt{};
  mt.wType=TIME_SAMPLES;
  if(waveInGetPosition(inHandle,&mt,sizeof(mt))!=MMSYSERR_NOERROR)
   return false;
  if(mt.wType==TIME_SAMPLES){ outPos=mt.u.sample; return true; }
  if(mt.wType==TIME_BYTES){
   int nCh=config.inputChannelCount>0?config.inputChannelCount:1;
   outPos=mt.u.cb/(uint32_t)(nCh*2);
   return true;
  }
  return false;
 }
 // N1: driver chay truoc frame da giao + suc chua moi buffer qua
 // mot dem thi mau da bi bo im lang (worker tre/can buffer): gap +
 // xrun + nhay frameCounter bang so frame uoc tinh bi bo de
 // timestamp khong lien tuc gia. Chi worker goi sau drain.
 void checkDriverPosition(){
  if(!running.load(std::memory_order_acquire)
     ||!posBaselineValid.load(std::memory_order_acquire)) return;
  uint32_t pos=0;
  if(!driverPositionFrames(pos)) return;
  uint32_t driverFrames=pos-posBaseline.load(std::memory_order_acquire);
  uint64_t delivered=frameCounter.load(std::memory_order_acquire);
  uint64_t capacity=(uint64_t)numBuffers*(uint64_t)framesPerBuffer;
  if(driverFrames<=delivered+capacity+(uint64_t)framesPerBuffer/2) return;
  uint64_t dropped=driverFrames-delivered-capacity;
  frameCounter.fetch_add(dropped,std::memory_order_relaxed);
  gapPending.store(true,std::memory_order_release);
  uint64_t now=(uint64_t)GetTickCount64();
  if(now-lastPosXrunMs.load(std::memory_order_relaxed)>100){
   lastPosXrunMs.store(now,std::memory_order_relaxed);
   xrunCount.fetch_add(1,std::memory_order_relaxed);
   setStatus(U("WinMM bỏ mẫu: worker/driver trễ hơn tổng đệm, ước tính mất ")
             +juce::String((int64_t)dropped)
             +U(" frame (gap đã đánh dấu) — tăng bộ đệm nếu lặp lại"));
  }
 }

 bool drainOut(){
  bool any=false;
  uint32_t code=0;
  while(outRing.pop(code)){
   any=true;
   uint32_t idx=code&0xFFu,gen=(code>>8)&0xFFFFFFu;
   if(idx<(uint32_t)numBuffers
      &&gen==(generation.load(std::memory_order_acquire)&0xFFFFFFu)
      &&!(outHdr[idx].dwFlags&WHDR_INQUEUE))
    outInUse[idx].store(false,std::memory_order_release);
  }
  return any;
 }
 bool drainIn(){
  bool any=false;
  int batch=0;
  uint32_t code=0;
  while(inRing.pop(code)){
   any=true;
   ++batch;
   uint32_t idx=code&0xFFu;
   uint32_t gen=(code>>8)&0xFFFFFFu;
   if(idx>=(uint32_t)numBuffers) continue;
   if(gen!=(generation.load(std::memory_order_acquire)&0xFFFFFFu)){
    if(inState[idx].load(std::memory_order_acquire)==2)
     inState[idx].store(0,std::memory_order_release);
    continue;
   }
   if(!accepting.load(std::memory_order_acquire)
      ||!running.load(std::memory_order_acquire)){
    if(inState[idx].load(std::memory_order_acquire)==2)
     inState[idx].store(0,std::memory_order_release);
    continue; // stop/close: bo buffer, khong DSP, khong xep lai
   }
   stallGapReported.store(false,std::memory_order_release);
   inState[idx].store(3,std::memory_order_release); // processing
   workerBusy.fetch_add(1,std::memory_order_acq_rel);
   processBuffer((int)idx);
   if(accepting.load(std::memory_order_acquire)
      &&running.load(std::memory_order_acquire)
      &&!lostFlag.load(std::memory_order_acquire)
      &&inHandle){
    if(waveInAddBuffer(inHandle,&inHdr[idx],sizeof(WAVEHDR))==MMSYSERR_NOERROR){
     inState[idx].store(1,std::memory_order_release);
     noteIoOk(true);
    }else{
     inState[idx].store(0,std::memory_order_release); // stranded, watchdog phuc hoi
     noteIoError("waveInAddBuffer",true);
    }
   }else{
    inState[idx].store(0,std::memory_order_release);
   }
   workerBusy.fetch_sub(1,std::memory_order_acq_rel);
  }
  // N1: ca 4 buffer hoan thanh truoc khi worker xep lai bat ky cai
  // nao nghia la driver da can buffer xep hang: mau sau do bi bo
  // toi luc xep lai. Danh dau gap+xrun, khong lien tuc gia.
  if(batch>=numBuffers&&running.load(std::memory_order_acquire)){
   xrunCount.fetch_add(1,std::memory_order_relaxed);
   gapPending.store(true,std::memory_order_release);
  }
  return any;
 }
 void watchdog(){
  if(!running.load(std::memory_order_acquire)) return;
  uint64_t now=(uint64_t)GetTickCount64();
  if(now-lastWatchdogMs.load(std::memory_order_relaxed)<500) return;
  lastWatchdogMs.store(now,std::memory_order_relaxed);
  retryStrandedIn();   // N2
  recoverStrandedOut();
  // N1: khong callback thu qua lau du dang chay (driver dung/worker
  // ket) thi gap+xrun mot lan cho dot dung, khong im lang.
  {
   uint64_t last=lastInCallbackMs.load(std::memory_order_relaxed);
   uint64_t totalMs=config.sampleRate>0
    ?(uint64_t)numBuffers*(uint64_t)framesPerBuffer*1000
      /(uint64_t)config.sampleRate:0;
   uint64_t threshold=totalMs*3>250?totalMs*3:250;
   if(last!=0&&now>last&&now-last>threshold
      &&!stallGapReported.exchange(true)){
    xrunCount.fetch_add(1,std::memory_order_relaxed);
    gapPending.store(true,std::memory_order_release);
   }
  }
  bool gone=false;
  WAVEINCAPSW ic{};
  if(inId>=waveInGetNumDevs()
     ||waveInGetDevCapsW(inId,&ic,sizeof(ic))!=MMSYSERR_NOERROR
     ||winMmIdentity(ic.wMid,ic.wPid,juce::String(ic.szPname))!=expectedInIdentity)
   gone=true;
  WAVEOUTCAPSW oc{};
  if(!gone&&(outId>=waveOutGetNumDevs()
     ||waveOutGetDevCapsW(outId,&oc,sizeof(oc))!=MMSYSERR_NOERROR
     ||winMmIdentity(oc.wMid,oc.wPid,juce::String(oc.szPname))!=expectedOutIdentity))
   gone=true;
  // Index doi khi cam/rut thiet bi khac cung lam identity tai index
  // lech va watchdog bao mat: bao thu, khong doan thiet bi con dung.
  if(gone&&!lostFlag.load(std::memory_order_acquire)
     &&!lostFlag.exchange(true)){
   gapPending.store(true,std::memory_order_release);
   setStatus(U("WinMM mất thiết bị: thiết bị tại index thu/phát đã biến mất "
               "hoặc đổi (cắm/rút USB) — mở lại thiết bị"));
  }
 }
 void workerLoop(){
  while(!workerStop.load(std::memory_order_acquire)){
   if(wakeEvent) WaitForSingleObject(wakeEvent,100);
   else Sleep(10);
   for(;;){ bool any=drainOut(); any=drainIn()||any; if(!any) break; }
   if(wakeEvent) ResetEvent(wakeEvent);
   // Bat su kien xep vao giua lan drain cuoi va ResetEvent; su kien
   // xep sau do tu SetEvent nen Wait ke tiep khong ngu quen.
   for(;;){ bool any=drainOut(); any=drainIn()||any; if(!any) break; }
   checkDriverPosition(); // N1
   watchdog();
  }
  workerDone.store(true,std::memory_order_release);
 }

 void processBuffer(int inIdx){
  WAVEHDR* hdr=&inHdr[inIdx];
  int nCh=config.inputChannelCount; // 1..2, da chan o open, khong giam im lang
  int frames=(int)(hdr->dwBytesRecorded/(DWORD)(nCh*2));
  if(frames<=0) return;
  if(frames>framesPerBuffer){
   xrunCount.fetch_add(1,std::memory_order_relaxed);
   gapPending.store(true,std::memory_order_release);
   frameCounter.fetch_add((uint64_t)frames,std::memory_order_relaxed);
   return;
  }
  auto* src=(int16_t*)hdr->lpData;
  for(int c=0;c<nCh;++c)
   std::fill(insBuf[c].begin(),insBuf[c].begin()+frames,0.0f);
  std::fill(outL.begin(),outL.begin()+frames,0.0f);
  std::fill(outR.begin(),outR.begin()+frames,0.0f);
  for(int i=0;i<frames;++i)
   for(int c=0;c<nCh;++c)
    insBuf[c][(size_t)i]=src[i*nCh+c]/32768.0f;
  bool gap=gapPending.exchange(false,std::memory_order_acq_rel);
  double ts=(double)frameCounter.fetch_add((uint64_t)frames,
                                           std::memory_order_relaxed)
            /(double)config.sampleRate;
  if(callbackMulti){
   const float* ptrs[8];
   for(int c=0;c<nCh;++c) ptrs[c]=insBuf[c].data();
   callbackMulti(ptrs,nCh,outL.data(),outR.data(),frames,ts,gap);
  }else if(callback){
   callback(insBuf[0].data(),nCh>1?insBuf[1].data():zeroR.data(),
            outL.data(),outR.data(),frames,ts,nCh,gap);
  }
  drainOut(); // giai phong buffer phat da xong truoc khi chon
  recoverStrandedOut();
  int idx=-1;
  for(int t=0;t<numBuffers;++t){
   int cand=outIndex.fetch_add(1,std::memory_order_relaxed)%numBuffers;
   // N3: khong bao gio dung lai header con WHDR_INQUEUE.
   if(outHdr[cand].dwFlags&WHDR_INQUEUE) continue;
   if(!outInUse[cand].exchange(true,std::memory_order_acq_rel)){
    idx=cand;
    break;
   }
  }
  if(idx<0){
   // Moi buffer phat chua xong/con INQUEUE: mat mot block phat that.
   xrunCount.fetch_add(1,std::memory_order_relaxed);
   gapPending.store(true,std::memory_order_release);
   return;
  }
  auto& dst=outData[idx];
  for(int i=0;i<frames;++i){
   // Sanitize finite truoc cast int16: NaN/inf -> 0, kep [-1,1];
   // cast thang NaN sang int la UB.
   float l=juce::jlimit(-1.0f,1.0f,sanitizeSample(outL[(size_t)i]));
   float r=juce::jlimit(-1.0f,1.0f,sanitizeSample(outR[(size_t)i]));
   dst[(size_t)i*2]=(int16_t)juce::jlimit(-32768,32767,(int)(l*32767.0f));
   dst[(size_t)i*2+1]=(int16_t)juce::jlimit(-32768,32767,(int)(r*32767.0f));
  }
  outHdr[idx].dwBufferLength=(DWORD)(frames*4);
  if(!outHandle
     ||waveOutWrite(outHandle,&outHdr[idx],sizeof(WAVEHDR))!=MMSYSERR_NOERROR){
   outInUse[idx].store(false,std::memory_order_release);
   noteIoError("waveOutWrite",false);
  }else{
   noteIoOk(false);
  }
 }

 bool waitQuiescent(int timeoutMs){
  for(int waited=0;;waited+=1){
   if(inFlight.load(std::memory_order_acquire)==0
      &&workerBusy.load(std::memory_order_acquire)==0
      &&inRing.isEmpty()&&outRing.isEmpty())
    return true;
   if(waited>=timeoutMs) return false;
   Sleep(1);
  }
 }
 bool waitInFlightZero(int timeoutMs){
  for(int waited=0;;waited+=1){
   if(inFlight.load(std::memory_order_acquire)==0) return true;
   if(waited>=timeoutMs) return false;
   Sleep(1);
  }
 }

 // N4: doi chieu caps tai index voi identity/ten/kenh da khai.
 bool capsStillMatch() const{
  WAVEINCAPSW ic{};
  if(inId>=waveInGetNumDevs()
     ||waveInGetDevCapsW(inId,&ic,sizeof(ic))!=MMSYSERR_NOERROR
     ||winMmIdentity(ic.wMid,ic.wPid,juce::String(ic.szPname))!=expectedInIdentity
     ||juce::String(ic.szPname)!=expectedInName
     ||(int)ic.wChannels!=config.input.inputChannels)
   return false;
  WAVEOUTCAPSW oc{};
  if(outId>=waveOutGetNumDevs()
     ||waveOutGetDevCapsW(outId,&oc,sizeof(oc))!=MMSYSERR_NOERROR
     ||winMmIdentity(oc.wMid,oc.wPid,juce::String(oc.szPname))!=expectedOutIdentity
     ||juce::String(oc.szPname)!=expectedOutName
     ||(int)oc.wChannels!=config.output.outputChannels)
   return false;
  return true;
 }
 // N3: epoch moi + ghi lai dwUser moi header. Chi goi khi quiescent
 // (start sau stop da cho ring/inFlight rong, hoac open chua chay).
 uint32_t bumpEpoch(){
  uint32_t gen=(generation.fetch_add(1,std::memory_order_acq_rel)+1)&0xFFFFFFu;
  if(gen==0) gen=(generation.fetch_add(1,std::memory_order_acq_rel)+1)&0xFFFFFFu;
  for(int i=0;i<numBuffers;++i){
   inHdr[i].dwUser=(DWORD_PTR)((uint32_t)i|(gen<<8));
   outHdr[i].dwUser=(DWORD_PTR)((uint32_t)i|(gen<<8));
  }
  return gen;
 }

 juce::Result startInternal(){
  if(std::this_thread::get_id()==workerId&&workerId!=std::thread::id())
   return juce::Result::fail(U("WinMM start() từ callback audio — không hỗ trợ"));
  std::lock_guard<std::mutex> lifecycle(lifecycleMutex);
  return startLocked();
 }
 juce::Result startLocked(){
  if(running.load(std::memory_order_acquire))
   return juce::Result::fail(U("WinMM đang chạy — dừng trước khi chạy lại"));
  if(!opened.load(std::memory_order_acquire)||!inHandle||!outHandle)
   return juce::Result::fail(U("WinMM chưa mở"));
  if(workerDone.load(std::memory_order_acquire))
   return juce::Result::fail(U("WinMM worker đã dừng — mở lại thiết bị"));
  if(inFlight.load(std::memory_order_acquire)>0)
   return juce::Result::fail(U("WinMM callback cũ chưa xong — chờ rồi chạy lại"));
  if(!inRing.isEmpty()||!outRing.isEmpty()
     ||workerBusy.load(std::memory_order_acquire)>0)
   return juce::Result::fail(U("WinMM hàng đợi cũ chưa rỗng — chờ rồi chạy lại"));
  // N4: lost latch toi dong/mo lai. Start lai tren handle/index cu
  // KHONG xoa lost/xrun/gap; caps lech cung giu lost.
  if(lostFlag.load(std::memory_order_acquire))
   return juce::Result::fail(U("WinMM đã mất thiết bị (deviceLost chốt) — "
                               "đóng rồi mở lại thiết bị, Start lại không xóa cờ mất"));
  if(!capsStillMatch()){
   lostFlag.store(true,std::memory_order_release);
   gapPending.store(true,std::memory_order_release);
   setStatus(U("WinMM mất thiết bị: caps tại index thu/phát đã đổi "
               "(cắm/rút USB) — đóng/mở lại thiết bị"));
   return juce::Result::fail(U("WinMM thiết bị tại index đã đổi — "
                               "đóng/mở lại thiết bị, không Start trên index cũ"));
  }
  // N3: buffer phat cu con INQUEUE thi reset + cho, van con thi chan
  // start, khong dung lai header INQUEUE.
  for(auto& h:outHdr){
   if(h.dwFlags&WHDR_INQUEUE){
    waveOutReset(outHandle);
    waitInFlightZero(1000);
    break;
   }
  }
  for(auto& h:outHdr)
   if(h.dwFlags&WHDR_INQUEUE)
    return juce::Result::fail(U("WinMM buffer phát cũ còn xếp hàng (INQUEUE) — "
                                "chờ/đóng-mở lại, không dùng lại header"));
  bumpEpoch(); // N3: callback epoch cu khong lot luot nay
  // Gap: luot chay sau timestamp reset ve 0 la dut quang that, giu
  // gapPending cho block dau; khong xoa gap/lost vo dieu kien (N4).
  if(startedOnce.load(std::memory_order_acquire))
   gapPending.store(true,std::memory_order_release);
  xrunCount.store(0,std::memory_order_release);
  consecutiveInErrors.store(0,std::memory_order_relaxed);
  consecutiveOutErrors.store(0,std::memory_order_relaxed);
  stallGapReported.store(false,std::memory_order_release);
  int queued=0;
  for(int i=0;i<numBuffers;++i){
   auto& h=inHdr[i];
   if(h.dwFlags&WHDR_INQUEUE){
    inState[i].store(1,std::memory_order_release);
    ++queued;
    continue;
   }
   if(h.dwFlags&WHDR_PREPARED){
    if(waveInAddBuffer(inHandle,&h,sizeof(WAVEHDR))==MMSYSERR_NOERROR){
     inState[i].store(1,std::memory_order_release);
     ++queued;
    }else{
     inState[i].store(0,std::memory_order_release);
     xrunCount.fetch_add(1,std::memory_order_relaxed);
     gapPending.store(true,std::memory_order_release);
    }
   }else{
    inState[i].store(0,std::memory_order_release);
   }
  }
  if(queued==0)
   return juce::Result::fail(U("WinMM không còn buffer thu xếp được — mở lại thiết bị"));
  if(queued<numBuffers)
   gapPending.store(true,std::memory_order_release);
  for(auto& f:outInUse) f.store(false,std::memory_order_release);
  outIndex.store(0,std::memory_order_release);
  frameCounter.store(0,std::memory_order_release);
  lastInCallbackMs.store((uint64_t)GetTickCount64(),std::memory_order_relaxed);
  lastPosXrunMs.store(0,std::memory_order_relaxed);
  {
   uint32_t pos=0;
   bool ok=driverPositionFrames(pos); // N1 baseline truoc waveInStart
   posBaseline.store(pos,std::memory_order_release);
   posBaselineValid.store(ok,std::memory_order_release);
  }
  lastWatchdogMs.store((uint64_t)GetTickCount64(),std::memory_order_relaxed);
  running.store(true,std::memory_order_release);
  accepting.store(true,std::memory_order_release);
  if(waveInStart(inHandle)!=MMSYSERR_NOERROR){
   accepting.store(false,std::memory_order_release);
   running.store(false,std::memory_order_release);
   bumpEpoch();
   return juce::Result::fail(U("WinMM Start lỗi"));
  }
  startedOnce.store(true,std::memory_order_release);
  return juce::Result::ok();
 }

 void stopInternal(){
  if(std::this_thread::get_id()==workerId&&workerId!=std::thread::id()){
   // stop() tu trong callback DSP (worker) khong the cho chinh minh;
   // chi ha co + dung thu, lan stop/close tu thread ngoai se don not.
   running.store(false,std::memory_order_release);
   accepting.store(false,std::memory_order_release);
   generation.fetch_add(1,std::memory_order_acq_rel); // N3 epoch
   if(inHandle) waveInStop(inHandle);
   return;
  }
  std::lock_guard<std::mutex> lifecycle(lifecycleMutex);
  stopLocked();
 }
 void stopLocked(){
  bool wasRunning=running.exchange(false,std::memory_order_acq_rel);
  accepting.store(false,std::memory_order_release);
  generation.fetch_add(1,std::memory_order_acq_rel); // N3: callback cu het epoch
  if(inHandle) waveInStop(inHandle);
  if(outHandle) waveOutReset(outHandle);
  if(!waitQuiescent(drainTimeoutMs)){
   lostFlag.store(true,std::memory_order_release);
   setStatus(U("WinMM dừng bị kẹt: callback/worker chưa xong sau ")
             +juce::String(drainTimeoutMs)
             +U(" ms — giữ nguyên trạng thái, không hủy khi còn callback"));
  }
  // Diet block phat worker co the vua ghi trong luc stop.
  if(outHandle) waveOutReset(outHandle);
  (void)wasRunning;
 }

 // Tra true neu don sach; false neu ket (backend leak State, khong
 // unprepare/close khi worker/callback con cham vao buffer).
 bool closeInternal(){
  if(std::this_thread::get_id()==workerId&&workerId!=std::thread::id()){
   // close() tu trong callback DSP (worker): khong join chinh minh
   // duoc; ha co, dung thu, bao ket de backend leak State an toan.
   accepting.store(false,std::memory_order_release);
   running.store(false,std::memory_order_release);
   generation.fetch_add(1,std::memory_order_acq_rel);
   if(inHandle) waveInStop(inHandle);
   closeAborted.store(true,std::memory_order_release);
   lostFlag.store(true,std::memory_order_release);
   setStatus(U("WinMM close() gọi từ callback audio — không hỗ trợ, "
               "giữ trạng thái, đóng lại từ thread ngoài để thử lại"));
   return false;
  }
  std::lock_guard<std::mutex> lifecycle(lifecycleMutex);
  return closeLocked();
 }
 // N5: close ket KHONG latch vinh vien: moi lan goi lai thu lai tu
 // trang thai hien tai (worker detached xong/inFlight ve 0 thi don
 // tiep duoc). Chi backend moi quyet leak khi bo State (mo thiet bi
 // khac/destructor), va khi leak giu lost/xrun qua weak_ptr.
 bool closeLocked(){
  if(!opened.load(std::memory_order_acquire)&&!inHandle&&!outHandle
     &&(workerDone.load(std::memory_order_acquire)||!worker.joinable())
     &&!closeAborted.load(std::memory_order_acquire))
   return true; // da dong sach truoc do
  closeAborted.store(false,std::memory_order_release);
  generation.fetch_add(1,std::memory_order_acq_rel);
  stopLocked();
  workerStop.store(true,std::memory_order_release);
  if(wakeEvent) SetEvent(wakeEvent);
  bool workerFinished=workerDone.load(std::memory_order_acquire);
  if(worker.joinable()||workerDetached){
   for(int waited=0;!workerDone.load(std::memory_order_acquire);++waited){
    if(waited>=drainTimeoutMs){ workerFinished=false; break; }
    Sleep(1);
   }
   workerFinished=workerDone.load(std::memory_order_acquire);
   if(workerFinished&&worker.joinable()) worker.join();
   else if(worker.joinable()){ worker.detach(); workerDetached=true; }
  }else{
   workerFinished=true;
  }
  if(!workerFinished||!waitInFlightZero(drainTimeoutMs)){
   closeAborted.store(true,std::memory_order_release);
   lostFlag.store(true,std::memory_order_release);
   setStatus(U("WinMM đóng bị kẹt: worker/callback chưa xong — "
               "giữ trạng thái, thread/handle/thiết bị cũ còn bị chiếm — gọi đóng lại để thử lại khi đã xong, không unprepare/close"));
   return false;
  }
  if(inHandle){
   waveInReset(inHandle); // tra buffer dang xep, callback muon bi bo
   if(!waitInFlightZero(1000)){
    closeAborted.store(true,std::memory_order_release);
    lostFlag.store(true,std::memory_order_release);
    setStatus(U("WinMM đóng bị kẹt sau waveInReset — giữ trạng thái, thread/handle còn bị chiếm — gọi đóng lại để thử lại, "
                "không unprepare/close"));
    return false;
   }
   for(auto& h:inHdr)
    if(h.dwFlags&WHDR_PREPARED)
     waveInUnprepareHeader(inHandle,&h,sizeof(WAVEHDR));
   waveInClose(inHandle);
   inHandle=nullptr;
  }
  if(outHandle){
   waveOutReset(outHandle);
   if(!waitInFlightZero(1000)){
    closeAborted.store(true,std::memory_order_release);
    lostFlag.store(true,std::memory_order_release);
    setStatus(U("WinMM đóng bị kẹt sau waveOutReset — giữ trạng thái, thread/handle còn bị chiếm — gọi đóng lại để thử lại, "
                "không unprepare/close"));
    return false;
   }
   for(auto& h:outHdr)
    if(h.dwFlags&WHDR_PREPARED)
     waveOutUnprepareHeader(outHandle,&h,sizeof(WAVEHDR));
   waveOutClose(outHandle);
   outHandle=nullptr;
  }
  opened.store(false,std::memory_order_release);
  closeAborted.store(false,std::memory_order_release);
  if(wakeEvent&&!eventClosed){ CloseHandle(wakeEvent); eventClosed=true; }
  setStatus(U("WinMM đã đóng"));
  return true;
 }
};

// Doi chieu caps tai index voi cau hinh da khai. Lech identity/ten/
// kenh = index da doi (cam/rut) hoac cau hinh cu: loi ro, khong mo.
juce::Result checkCapsMatch(const StreamConfig& cfg,UINT inId,UINT outId){
 WAVEINCAPSW ic{};
 if(inId>=waveInGetNumDevs()
    ||waveInGetDevCapsW(inId,&ic,sizeof(ic))!=MMSYSERR_NOERROR)
  return juce::Result::fail(U("WinMM thiết bị thu tại index ")
                            +juce::String((int)inId)
                            +U(" không còn — Làm mới rồi chọn lại I-O"));
 WAVEOUTCAPSW oc{};
 if(outId>=waveOutGetNumDevs()
    ||waveOutGetDevCapsW(outId,&oc,sizeof(oc))!=MMSYSERR_NOERROR)
  return juce::Result::fail(U("WinMM thiết bị phát tại index ")
                            +juce::String((int)outId)
                            +U(" không còn — Làm mới rồi chọn lại I-O"));
 juce::String inName(ic.szPname),outName(oc.szPname);
 juce::String inIdentity=winMmIdentity(ic.wMid,ic.wPid,inName);
 juce::String outIdentity=winMmIdentity(oc.wMid,oc.wPid,outName);
 if(cfg.input.identity.isEmpty()||cfg.output.identity.isEmpty())
  return juce::Result::fail(U("WinMM cấu hình chưa có identity thiết bị — "
                              "Làm mới rồi chọn lại I-O, không mở theo index trần"));
 if(cfg.input.identity!=inIdentity||cfg.input.name!=inName
    ||cfg.input.inputChannels!=(int)ic.wChannels)
  return juce::Result::fail(U("Chặn WinMM: thiết bị thu tại index đã đổi "
                              "(cắm/rút làm đổi index) — khai: ")+cfg.input.name
                            +U(" / tại index: ")+inName
                            +U(" — Làm mới rồi chọn lại I-O, không mở nhầm"));
 if(cfg.output.identity!=outIdentity||cfg.output.name!=outName
    ||cfg.output.outputChannels!=(int)oc.wChannels)
  return juce::Result::fail(U("Chặn WinMM: thiết bị phát tại index đã đổi "
                              "(cắm/rút làm đổi index) — khai: ")+cfg.output.name
                            +U(" / tại index: ")+outName
                            +U(" — Làm mới rồi chọn lại I-O, không mở nhầm"));
 return juce::Result::ok();
}
} // namespace

class WinMmBackend final:public IAudioBackend{
public:
 ~WinMmBackend() override{
  close();
  if(state) leakState(); // N5: bo state ket thi leak co khai, giu lost/xrun
 }
 BackendKind kind() const override{ return BackendKind::WinMM; }
 std::vector<DeviceInfo> listDevices() override{
  std::vector<DeviceInfo> out;
  for(UINT i=0;i<waveInGetNumDevs();++i){
   WAVEINCAPSW c{};
   if(waveInGetDevCapsW(i,&c,sizeof(c))!=MMSYSERR_NOERROR) continue;
   DeviceInfo d;
   d.backend=kind();
   d.id="winmm-in:"+juce::String((int)i);
   d.name=juce::String(c.szPname);
   d.identity=winMmIdentity(c.wMid,c.wPid,d.name);
   d.inputChannels=(int)c.wChannels; // kenh that caps bao, khong cat
   d.sampleRates.clear();
   if(c.dwFormats&WAVE_FORMAT_4S16) d.sampleRates.push_back(44100);
   if(c.dwFormats&WAVE_FORMAT_48S16) d.sampleRates.push_back(48000);
   if(c.dwFormats&WAVE_FORMAT_96S16) d.sampleRates.push_back(96000);
   d.note=(d.inputChannels==0?U("WinMM không đọc được kênh vào")
          :(d.sampleRates.empty()?U("WinMM chưa chứng minh sample rate")
            :U("Thu WinMM, rate dwFormats chỉ chứng minh stereo 16-bit")))
          +U(" | index có thể đổi khi cắm/rút, identity chỉ là model "
             "(wMid/wPid+tên cắt 32) không chứng minh cùng chiếc"
             " | WinMM chỉ chứng minh In1/In2, In3-In8 cần ASIO");
   out.push_back(d);
  }
  for(UINT i=0;i<waveOutGetNumDevs();++i){
   WAVEOUTCAPSW c{};
   if(waveOutGetDevCapsW(i,&c,sizeof(c))!=MMSYSERR_NOERROR) continue;
   DeviceInfo d;
   d.backend=kind();
   d.id="winmm-out:"+juce::String((int)i);
   d.name=juce::String(c.szPname);
   d.identity=winMmIdentity(c.wMid,c.wPid,d.name);
   d.outputChannels=(int)c.wChannels;
   d.sampleRates.clear();
   if(c.dwFormats&WAVE_FORMAT_4S16) d.sampleRates.push_back(44100);
   if(c.dwFormats&WAVE_FORMAT_48S16) d.sampleRates.push_back(48000);
   if(c.dwFormats&WAVE_FORMAT_96S16) d.sampleRates.push_back(96000);
   d.note=(d.outputChannels==0?U("WinMM không đọc được kênh ra")
          :(d.sampleRates.empty()?U("WinMM chưa chứng minh sample rate")
            :U("Phát WinMM stereo Out1/Out2, rate dwFormats chỉ chứng minh stereo 16-bit")))
          +U(" | index có thể đổi khi cắm/rút, identity chỉ là model "
             "(wMid/wPid+tên cắt 32) không chứng minh cùng chiếc");
   out.push_back(d);
  }
  return out;
 }
 juce::Result openMulti(const StreamConfig& cfg,AudioCallbackMulti cb) override{
  if(!cb) return juce::Result::fail(U("WinMM openMulti: chưa có callback đa kênh"));
  return openInternal(cfg,nullptr,std::move(cb));
 }
 juce::Result open(const StreamConfig& cfg,AudioCallback cb) override{
  if(!cb) return juce::Result::fail(U("WinMM open: chưa có callback"));
  return openInternal(cfg,std::move(cb),nullptr);
 }
 juce::Result start() override{
  if(!state) return juce::Result::fail(U("WinMM chưa mở"));
  return state->startInternal();
 }
 void stop() override{ if(state) state->stopInternal(); }
 void close() override{
  if(!state) return;
  if(state->closeInternal()){
   lastStatus=state->status();
   state.reset();
  }else{
   // N5: dong ket thi GIU state de close() goi lai thu lai khi
   // quiescent; chua leak. Chi leak khi backend buoc bo state
   // (mo thiet bi khac/destructor) qua leakState().
   lastStatus=state->status();
  }
 }
 juce::String status() const override{
  if(state) return state->status();
  if(auto leaked=leakedState.lock()) return leaked->status();
  return lastStatus;
 }
 int latencyFrames() const override{
  return state?state->latencyFrames():0;
 }
 uint64_t xruns() const override{
  // N5: sau leak van doc xrun that tu State da leak (weak_ptr),
  // cong snapshot cac lan leak truoc, khong tra 0 gia.
  uint64_t n=leakedXrunBase;
  if(auto leaked=leakedState.lock())
   n+=leaked->xrunCount.load(std::memory_order_acquire);
  if(state) n+=state->xrunCount.load(std::memory_order_acquire);
  return n;
 }
 bool deviceLost() const override{
  if(leakedLostBase) return true;
  if(auto leaked=leakedState.lock())
   if(leaked->lostFlag.load(std::memory_order_acquire)) return true;
  return state?state->lostFlag.load(std::memory_order_acquire):false;
 }
private:
 // N5: leak co chu y mot shared_ptr giu State song mai (callback
 // muon con cham vao), nhung backend giu weak_ptr + snapshot de
 // status/xruns/deviceLost van that sau leak, khong 0/false gia.
 void leakState(){
  if(!state) return;
  if(auto prev=leakedState.lock()){
   leakedXrunBase+=prev->xrunCount.load(std::memory_order_acquire);
   leakedLostBase=leakedLostBase
    ||prev->lostFlag.load(std::memory_order_acquire);
  }
  leakedState=state;
  lastStatus=state->status()
   +U(" | trạng thái cũ đã leak có chủ ý: thread/handle/thiết bị cũ "
      "có thể vẫn bị chiếm tới khi tiến trình kết thúc");
  (void)new std::shared_ptr<WinMmState>(state);
  state.reset();
 }
 juce::Result openInternal(const StreamConfig& cfg,AudioCallback cb,
                           AudioCallbackMulti cbMulti){
  // Chan kenh/buffer TRUOC khi dong stream cu, khong giam/nang im lang.
  if(cfg.inputChannelCount>2)
   return juce::Result::fail(U("Chặn WinMM: yêu cầu In1..In")
                             +juce::String(cfg.inputChannelCount)
                             +U(" nhưng WinMM chưa chứng minh In3-In8, cần ASIO"
                                " — không cắt kênh im lặng"));
  if(cfg.inputChannelCount<1)
   return juce::Result::fail(U("WinMM số kênh vào yêu cầu không hợp lệ: ")
                             +juce::String(cfg.inputChannelCount));
  if(cfg.input.inputChannels<=0)
   return juce::Result::fail(U("WinMM chưa xác lập số kênh vào thật: ")
                             +cfg.input.name);
  if(cfg.inputChannelCount>cfg.input.inputChannels)
   return juce::Result::fail(U("Chặn WinMM: yêu cầu ")
                             +juce::String(cfg.inputChannelCount)
                             +U(" kênh vào nhưng thiết bị thu chỉ có ")
                             +juce::String(cfg.input.inputChannels)
                             +U(" kênh thật: ")+cfg.input.name);
  if(cfg.pairStart!=0)
   return juce::Result::fail(U("Chặn WinMM: chỉ chứng minh In1/In2 "
                               "(pairStart phải 0), cặp kênh khác cần ASIO"));
  if(cfg.output.outputChannels<2)
   return juce::Result::fail(U("Chặn WinMM: thiết bị phát không phải stereo "
                               "Out1/Out2: ")+cfg.output.name);
  if(cfg.bufferFrames<64||cfg.bufferFrames>8192
     ||(cfg.bufferFrames&(cfg.bufferFrames-1))!=0)
   return juce::Result::fail(U("WinMM bộ đệm không hợp lệ (64..8192, lũy thừa 2): ")
                             +juce::String(cfg.bufferFrames)
                             +U(" — không tự nâng đệm im lặng"));
  UINT inId=0,outId=0;
  if(!parseWinMmId(cfg.input.id,"winmm-in:",waveInGetNumDevs(),inId)
     ||!parseWinMmId(cfg.output.id,"winmm-out:",waveOutGetNumDevs(),outId))
   return juce::Result::fail(U("WinMM ID thiết bị không hợp lệ — Làm mới rồi chọn lại I-O"));
  if(auto r=checkCapsMatch(cfg,inId,outId);r.failed()) return r;

  close(); // thu dong sach/retry dong ket truoc
  if(state) leakState(); // van ket: leak co khai roi moi mo state moi
  auto st=std::make_shared<WinMmState>();
  state=st;
  st->config=cfg;
  st->callback=std::move(cb);
  st->callbackMulti=std::move(cbMulti);
  st->inId=inId;
  st->outId=outId;
  st->expectedInIdentity=cfg.input.identity;
  st->expectedOutIdentity=cfg.output.identity;
  st->expectedInName=cfg.input.name;
  st->expectedOutName=cfg.output.name;
  // Dem that dung cfg.bufferFrames, ke ca <256: khong nang 256 im lang.
  st->framesPerBuffer=cfg.bufferFrames;

  auto fail=[this,st](const juce::String& msg){
   st->setStatus(msg);
   if(!st->closeInternal()){
    if(state==st) leakState(); // giu lost/xrun sau leak (N5)
    else{
     leakedState=st;
     (void)new std::shared_ptr<WinMmState>(st);
    }
    lastStatus=msg;
   }else{
    st->setStatus(msg); // giu loi mo, khong de "da dong" che mat
   }
   return juce::Result::fail(msg);
  };

  st->wakeEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
  if(!st->wakeEvent)
   return fail(U("WinMM không tạo được event worker"));
  st->worker=std::thread([st]{ st->workerLoop(); });
  st->workerId=st->worker.get_id();
  SetThreadPriority(st->worker.native_handle(),THREAD_PRIORITY_HIGHEST);

  // Doi chieu lai ngay truoc khi mo, hep cua so index doi giua chung.
  if(auto r=checkCapsMatch(cfg,inId,outId);r.failed())
   return fail(r.getErrorMessage());

  int nCh=cfg.inputChannelCount;
  WAVEFORMATEX fmt{};
  fmt.wFormatTag=WAVE_FORMAT_PCM;
  fmt.nChannels=(WORD)nCh;
  fmt.nSamplesPerSec=(DWORD)cfg.sampleRate;
  fmt.wBitsPerSample=16;
  fmt.nBlockAlign=(WORD)(nCh*2);
  fmt.nAvgBytesPerSec=fmt.nSamplesPerSec*fmt.nBlockAlign;
  if(waveInOpen(nullptr,inId,&fmt,0,0,WAVE_FORMAT_QUERY)!=MMSYSERR_NOERROR)
   return fail(U("WinMM không hỗ trợ format thu đã chọn"));
  WAVEFORMATEX fmtOut=fmt;
  fmtOut.nChannels=2;
  fmtOut.nBlockAlign=4;
  fmtOut.nAvgBytesPerSec=fmtOut.nSamplesPerSec*4;
  if(waveOutOpen(nullptr,outId,&fmtOut,0,0,WAVE_FORMAT_QUERY)!=MMSYSERR_NOERROR)
   return fail(U("WinMM không hỗ trợ format phát stereo đã chọn"));

  uint32_t gen=st->generation.load(std::memory_order_acquire)&0xFFFFFFu;
  if(waveInOpen(&st->inHandle,inId,&fmt,(DWORD_PTR)&WinMmState::inProc,
                (DWORD_PTR)st.get(),CALLBACK_FUNCTION)!=MMSYSERR_NOERROR)
   return fail(U("Không mở được WinMM thu: ")+cfg.input.name);
  if(waveOutOpen(&st->outHandle,outId,&fmtOut,(DWORD_PTR)&WinMmState::outProc,
                 (DWORD_PTR)st.get(),CALLBACK_FUNCTION)!=MMSYSERR_NOERROR)
   return fail(U("Không mở được WinMM phát: ")+cfg.output.name);

  for(auto& b:st->insBuf) b.assign((size_t)st->framesPerBuffer,0.0f);
  st->outL.assign((size_t)st->framesPerBuffer,0.0f);
  st->outR.assign((size_t)st->framesPerBuffer,0.0f);
  st->zeroR.assign((size_t)st->framesPerBuffer,0.0f);
  for(int i=0;i<WinMmState::numBuffers;++i){
   st->inData[i].assign((size_t)st->framesPerBuffer*(size_t)nCh,0);
   st->outData[i].assign((size_t)st->framesPerBuffer*2,0);
   st->inHdr[i]={};
   st->inHdr[i].lpData=(LPSTR)st->inData[i].data();
   st->inHdr[i].dwBufferLength=(DWORD)(st->inData[i].size()*sizeof(int16_t));
   st->inHdr[i].dwUser=(DWORD_PTR)((uint32_t)i|(gen<<8));
   if(waveInPrepareHeader(st->inHandle,&st->inHdr[i],sizeof(WAVEHDR))!=MMSYSERR_NOERROR
      ||waveInAddBuffer(st->inHandle,&st->inHdr[i],sizeof(WAVEHDR))!=MMSYSERR_NOERROR)
    return fail(U("WinMM chuẩn bị buffer thu lỗi"));
   st->inState[i].store(1,std::memory_order_release); // queued
   st->outHdr[i]={};
   st->outHdr[i].lpData=(LPSTR)st->outData[i].data();
   st->outHdr[i].dwBufferLength=(DWORD)(st->outData[i].size()*sizeof(int16_t));
   st->outHdr[i].dwUser=(DWORD_PTR)((uint32_t)i|(gen<<8));
   if(waveOutPrepareHeader(st->outHandle,&st->outHdr[i],sizeof(WAVEHDR))!=MMSYSERR_NOERROR)
    return fail(U("WinMM chuẩn bị buffer phát lỗi"));
  }
  st->opened.store(true,std::memory_order_release);
  st->setStatus(U("WinMM đã mở ")+juce::String(cfg.sampleRate)+U(" Hz, ")
                +juce::String(nCh)+U(" kênh vào, đệm ")
                +juce::String(st->framesPerBuffer)+"x"
                +juce::String(WinMmState::numBuffers)
                +(st->framesPerBuffer<256
                  ?U(" | đệm nhỏ: nguy cơ gap/xrun WinMM cao, "
                     "gap sẽ được đánh dấu khi bỏ mẫu")
                  :juce::String()));
  return juce::Result::ok();
 }
 std::shared_ptr<WinMmState> state;
 std::weak_ptr<WinMmState> leakedState;
 uint64_t leakedXrunBase=0;
 bool leakedLostBase=false;
 juce::String lastStatus{U("WinMM chưa mở")};
};
std::unique_ptr<IAudioBackend> makeWinMmBackend(){
 return std::make_unique<WinMmBackend>();
}
} // namespace mn
#else
namespace mn{std::unique_ptr<IAudioBackend> makeWinMmBackend(){return nullptr;}}
#endif
