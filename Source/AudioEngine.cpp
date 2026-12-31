#include "AudioEngine.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
namespace mn {

AudioEngine::AudioEngine(){analyzer.prepare(48000);for(auto&e:spectrumEngines)e.prepare(48000);for(auto&e:tfEngines)e.prepare(48000);}
AudioEngine::~AudioEngine(){
 // Danh dau het song truoc, cho analyze dang chay xong (khoa dung
 // chung voi analyzeLoopbackAsync) roi moi dong backend: thread
 // phan tich khong doc backend/config/sampleRate da huy.
 aliveToken->store(false,std::memory_order_release);
 std::lock_guard<std::recursive_mutex> lock(*analyzeMutex);
 analyzeGen->fetch_add(1,std::memory_order_release);
 close();}
std::vector<DeviceInfo> AudioEngine::listAllDevices(){
 std::vector<DeviceInfo> all;
 // Qua makeBackendForKind: factory tra sai kind bi huy, khong liet
 // ke thiet bi cua backend khac duoi ten kind yeu cau.
 std::unique_ptr<IAudioBackend> backends[]={makeBackendForKind(BackendKind::Asio),makeBackendForKind(BackendKind::WasapiShared),makeBackendForKind(BackendKind::WasapiExclusive),makeBackendForKind(BackendKind::WinMM)}; // ASIO -> WASAPI -> Wave/Win
 const BackendKind kinds[]={BackendKind::Asio,BackendKind::WasapiShared,
  BackendKind::WasapiExclusive,BackendKind::WinMM};
 for(int i=0;i<4;++i){auto& b=backends[i]; if(!b) continue;
  // Mot backend loi nem ngoai le khi liet ke (driver hong/het bo
  // nho luc probe) khong duoc lam sap UI Refresh hay an thiet bi
  // cua ba backend con lai: bo qua dung backend do (vong N).
  try{auto list=sanitizeDeviceList(b->listDevices(),kinds[i]);
   all.insert(all.end(),list.begin(),list.end());}
  catch(...){continue;} }
 sortDevicesByBackendPriority(all); return all;
}
std::vector<DeviceInfo> AudioEngine::sanitizeDeviceList(
    std::vector<DeviceInfo> list,BackendKind expected){
 std::vector<DeviceInfo> out;
 int scanned=0;
 for(auto& d:list){
  // Backend loi liet ke hang trieu muc (toan muc sai kind nen out
  // khong cham 512) thi quet vo han treo UI Refresh: chi quet
  // 4096 muc dau, du xa so endpoint that cua mot backend.
  if(++scanned>4096)break;
  if(out.size()>=512)break; // backend loi liet ke vo han khong treo UI
  // Backend tra sai kind/Unknown khong duoc mang ten kind yeu cau.
  if(d.backend!=expected||!isKnownBackend(d.backend))continue;
  // Id/identity tho qua dai la du lieu hong (doi chuoi la doi danh
  // tinh, khong ve sinh duoc): bo. Ten/note chi la hien thi/mo ta:
  // backend loi tra ten/note hang MB khong duoc an ca endpoint that,
  // cleanText ben duoi chi quet 8192 ky tu dau roi kep (ten WinMM
  // 32, con lai 256) nen khong
  // treo UI Refresh (vong M; truoc day ten/note >4096 bi bo ca muc).
  if(d.id.length()>1024||d.identity.length()>1024)continue;
  // Danh sach rate khung khong an ca endpoint (vong N, cung nguyen
  // tac ten/note khung vong M): quet co tran o vong rate ben duoi,
  // sap xep/khu trung bang sort thay vi find O(n^2).
  if(d.inputChannels<0||d.inputChannels>64
     ||d.outputChannels<0||d.outputChannels>64)continue;
  // Ten/note chua ky tu dieu khien (ASIO/JUCE chua ve sinh o nguon
  // nhu WASAPI/WinMM vong H/I): ve sinh thanh khoang trang thay vi
  // an ca endpoint. Dung CHUNG isInvisibleOrControlChar
  // AudioTypes R (mien vong O/P/Q + format Cf con sot vong Q/R
  // U+0600..U+0605/U+06DD/U+070F/U+0890..U+0891/U+08E2/
  // U+110BD/U+110CD/U+13430..U+1343F + surrogate le
  // U+D800..U+DFFF/qua U+10FFFF), isUnicodeSpaceChar va
  // isCombiningMarkChar AudioTypes U (vong S gom them dau
  // Hebrew/Arabic/Indic/Tibetan/kana, vong T gom dau accent
  // Hebrew U+0591..U+05AF + Arabic U+0610..U+061A, vong U gom
  // dau Arabic Extended/Indic stress) thay vi
  // chep lai mien ky tu:
  // chep mien cu thi ten chua format/khoang trang Unicode con tho
  // sau ve sinh va validDeviceIdIdentity R loai ca endpoint thay
  // vi lam sach ten (vong O/P/Q). Khoang trang Unicode chuan hoa
  // thanh khoang trang thuong nhu WASAPI/WinMM N, ten toan khoang
  // trang Unicode ve rong de ASIO lay ten tu id/fallback nhu ten
  // rong.
  // Vong P: dau to hop mo coi dau ten/sau khoang trang thanh
  // khoang trang (tieng Viet phan ra sau chu goc giu nguyen), ten
  // khoang trang lien tiep gop mot dau cach nhu WASAPI/WinMM O
  // (validDeviceIdIdentity chan ten khoang trang doi, note van
  // cho phep nen note khong gop). Quet tho toi 65536 ky tu (vong
  // R nang tu 8192: ten that sau tien to vo hinh/khoang trang
  // dai hon 8192 khong con bi coi nhu rong/fallback id), kep ket
  // qua 256; vong lap chi chay toi khi du 256 ky tu that nen
  // backend loi tra ten hang MB van khong treo UI Refresh.
  // Cat tran 256 lui ca cum chu+dau o bien (ky tu ke tiep la dau
  // to hop cua chu cuoi thi bo ca cum, khong de chu mat dau);
  // cum chiem tron tran cat thi giu phan da cat nhu cutLabel
  // Menu P/Capture Q, khong lui ve rong an ca endpoint (vong Q).
  // Vong Q: ten listed trim khoang trang dau/cuoi (gom khoang
  // trang sinh tu ve sinh format/dau mo coi dau ten) nhu ten
  // friendly/caps WASAPI/WinMM P da trim khi doc, ke ca ten ASIO
  // va ten ASIO lay tu suffix id: " UMC204HD " khong gia mao
  // "UMC204HD" tren UI ma cfg khac nhau, va vong sau
  // validDeviceIdIdentity chan duoc ten ASIO khoang trang dau/cuoi
  // nhu WASAPI/WinMM (AudioTypes Q ghi no nay cho AudioEngine Q).
  // Trim trong cleanText (bo khoang trang dau truoc khi kep,
  // bo khoang trang cuoi khi tra) de tran kep (32 ten WinMM,
  // 256 con lai) dem ky tu that.
  // Note chi hien thi van giu khoang trang dau/cuoi/doi nhu hai
  // backend P validate cho phep.
  // Id/identity dieu khien/dai bat thuong van bo o
  // validDeviceIdIdentity/duoi (khong ve sinh id/identity: doi
  // chuoi la doi danh tinh).
  // CI277: ten WinMM that la szPname[MAXPNAMELEN] toi da 32 ky tu
  // (validDeviceIdIdentity AudioTypes S/U chan ten WinMM >32 va
  // identity phan ten lech ten). Kep ten WinMM o 32 ngay tai
  // sanitize de endpoint ten khung khong bi loai ca muc; WASAPI/
  // ASIO/note van kep 256 nhu cu.
  auto cleanText=[](const juce::String& t,bool collapseSpaces,
                    bool trimEdges=false,int cap=256){
   std::vector<int> out;int scanned=0;
   bool atStartOrSpace=true;
   for(auto ch:t){
    if(++scanned>1048576)break; // CI284: tien to vo hinh dai hon 65536 van giu ten that sau do
    int c=(int)ch;
    // Vong S: fullwidth U+FF01..U+FF5E chuan hoa ASCII dong bo
    // Stage7/Main/Stage5/GraphPaint/Capture S truoc khi xet
    // khoang trang/dau mo coi: ten listed fullwidth khop ten
    // ASCII trong identity WinMM exact AudioTypes S thay vi
    // lech chuoi bi validDeviceIdIdentity loai ca endpoint.
    if(c>=0xFF01&&c<=0xFF5E)c-=0xFEE0;
    bool space=isInvisibleOrControlChar(c)||isUnicodeSpaceChar(c)
      ||(isCombiningMarkChar(c)&&atStartOrSpace);
    int oc=space?' ':c;
    // CI279: khoang trang thuong cung la moc mo coi: dau to hop
    // ngay sau ' ' khong co chu goc de bam, phai sach nhu dau ten
    // (truoc day atStartOrSpace=false sau ' ' nen dau sot lai).
    atStartOrSpace=space||oc==' ';
    if((int)out.size()>=cap){
     // Ky tu ke tiep la dau to hop bam chu cuoi da kep: lui ca
     // cum chu+dau o bien thay vi giu chu mat dau, tru cum chiem
     // tron tran (chu goc o dau chuoi): giu phan da cat, khong
     // lui ve rong/fallback an ca endpoint (vong Q).
     if(isCombiningMarkChar(c)&&!space&&out.back()!=' '){
      size_t j=out.size();
      while(j>0&&isCombiningMarkChar(out[j-1]))--j;
      if(j>=2)out.resize(j-1);}
     break;}
    if(trimEdges&&oc==' '&&out.empty())continue;
    if(collapseSpaces&&oc==' '&&!out.empty()&&out.back()==' ')
     continue;
    out.push_back(oc);}
   if(trimEdges)
    while(!out.empty()&&out.back()==' ')out.pop_back();
   juce::String c;
   for(int oc:out)c+=juce::String::charToString((juce::juce_wchar)oc);
   return c;};
  const int nameCap=d.backend==BackendKind::WinMM?32:256;
  d.name=cleanText(d.name,true,true,nameCap);
  d.note=cleanText(d.note,false);
  // CI279: ten ASIO lay tu id, id/identity chua format Cf/C1/dau
  // mo coi thi ve sinh suffix nhu ten thay vi loai ca driver o
  // validDeviceIdIdentity (hasControlChar id). Identity WinMM
  // phan ten ve sinh khop ten da sach.
  if(d.backend==BackendKind::Asio){
   if(d.id.startsWith("asio:"))
    d.id="asio:"+cleanText(d.id.substring(5),true,true);
   if(d.identity.startsWith("asio:"))
    d.identity="asio:"+cleanText(d.identity.substring(5),true,true);}
  if(d.backend==BackendKind::WinMM&&d.identity.startsWith("winmm:")){
   auto tail=d.identity.substring(6);
   auto midPid=tail.upToFirstOccurrenceOf(":",false,false)+":"
    +tail.fromFirstOccurrenceOf(":",false,false)
         .upToFirstOccurrenceOf(":",false,false);
   if(tail.fromFirstOccurrenceOf(":",false,false).contains(":"))
    d.identity="winmm:"+midPid+":"+d.name;}
  if(d.name.isEmpty()){
   // ASIO: ten driver nam ngay trong id (asio:<driver>), ten rong/
   // toan dieu khien thi lay suffix that thay vi an driver; suffix
   // chua format vo hinh o hai dau ve sinh thanh khoang trang roi
   // trim nhu ten listed (vong Q). Backend khac ten rong la du
   // lieu hong, bo nhu cu (nguon WASAPI/WinMM da co fallback
   // rieng tu vong H/I).
   if(d.backend==BackendKind::Asio&&d.id.startsWith("asio:"))
    d.name=cleanText(d.id.substring(5),true,true);
   if(d.name.isEmpty())continue;}
  // Chieu theo tien to id that, khong theo so kenh khai (WASAPI
  // capture mix>2 khai 0 kenh van la endpoint thu can hien note).
  bool input;
  if(d.backend==BackendKind::Asio)input=true;
  else if(d.id.startsWith("winmm-in:")||d.id.startsWith("wasapi-in:")
          ||(d.backend==BackendKind::WasapiExclusive
             &&d.id.startsWith("wasapi-ex-in:")))
   input=true;
  else if(d.id.startsWith("winmm-out:")||d.id.startsWith("wasapi-out:")
          ||(d.backend==BackendKind::WasapiExclusive
             &&d.id.startsWith("wasapi-ex-out:")))
   input=false;
  else continue;
  if(!validDeviceIdIdentity(d,input))continue;
  // Rate rac/trung: bo. Ngoai ASIO chi rate san pham exact
  // (44,1/48/96k, validDeclaredRates AudioTypes K): giu rate ngoai
  // mien (22,05k...) trong danh sach thi thiet bi hien ma khong
  // ghep/mo duoc, validate chan ca cap. ASIO giu rate driver
  // 8k..768k. Sap xep tang dan chuan hoa: cung tap rate khac thu
  // tu khai khong thanh hai ung vien trung id mo ho.
  std::vector<int> rates;
  // Tran gom 262144 rate dau + quet toi 33554432 rate (vong R
  // nang tu 4194304) de van bat rate san pham nam sau tran gom
  // (vong O; vong N cat thang o
  // 262144 nen 48k o cuoi danh sach khung bi mat, thiet bi hien
  // ma khong ghep/mo duoc o rate san pham). Sau tran gom chi
  // nhan rate san pham, khong gom them rate thuong: vector gom
  // van co tran, backend loi khai hang trieu rate khong treo UI
  // Refresh. Gom roi sort/unique: find tung rate trong vector
  // da gom la O(n^2) khi ASIO khai nhieu rate phan biet.
  size_t scannedRates=0;
  bool productKept[3]={false,false,false};
  for(int r:d.sampleRates){
   ++scannedRates;
   bool product=isSupportedSampleRate(r);
   if(scannedRates>262144){
    // CI284: sau tran gom chi cu rate san pham chua co, quet het
    // danh sach (khong cat o 33554432) de rate san pham nam sau
    // danh sach khung van bat; khu trung ngay de vector gom
    // khong phinh theo so ban trung rate san pham.
    if(!product)continue;
    int pi=r==44100?0:(r==48000?1:2);
    if(productKept[pi])continue;
    productKept[pi]=true;rates.push_back(r);continue;}
   if(d.backend==BackendKind::Asio
        ?(r>=8000&&r<=768000):product){
    if(product)productKept[r==44100?0:(r==48000?1:2)]=true;
    rates.push_back(r);}}
  std::sort(rates.begin(),rates.end());
  rates.erase(std::unique(rates.begin(),rates.end()),rates.end());
  if(rates.size()>64){
   // Kep 64 ma cat thang duoi cung thi ASIO khai nhieu rate thap
   // phan biet se mat 44,1/48/96k o cuoi danh sach: thiet bi hien
   // ma khong ghep/mo duoc o rate san pham. Giu rate san pham truoc,
   // phan con lai lay rate thap nhat, sap xep lai chuan hoa.
   std::vector<int> kept;
   for(int r:rates)if(isSupportedSampleRate(r))kept.push_back(r);
   for(int r:rates){if(kept.size()>=64)break;
    if(!isSupportedSampleRate(r))kept.push_back(r);}
   std::sort(kept.begin(),kept.end());rates=kept;}
  d.sampleRates=rates;
  // Trung y het (backend liet ke hai lan) khu mot ban; trung id
  // khac ten/identity/kenh/rate giu ca hai de kiem mo ho chan.
  // Note chi la mo ta: cung thiet bi liet ke hai lan khac note
  // (vd note rate) khong phai hai ung vien mo ho, khu mot ban
  // giu note ban dau.
  bool exactDup=false;
  for(auto& e:out)
   if(e.backend==d.backend&&e.id==d.id&&e.name==d.name
      &&e.identity==d.identity&&e.inputChannels==d.inputChannels
      &&e.outputChannels==d.outputChannels
      &&e.sampleRates==d.sampleRates){
    exactDup=true;
    // Ban trung sau co note khac (vd canh bao capture mix>2 can
    // ASIO): gop note chua co thay vi chi giu ban dau, ke ca khi
    // ban dau da co note chung chung (vong N; vong M chi giu khi
    // ban dau rong). Kep 256 nhu note ve sinh tai nguon.
    // Trung note xet theo doan "; " nguyen ven, khong theo chuoi
    // con: note "ASIO" nam trong note dai khac khong phai da co
    // canh bao rieng. Gop vuot 256 thi cat note cu, giu nguyen
    // note moi (canh bao) thay vi substring cat mat duoi canh bao
    // (vong O).
    juce::String dn=d.note.trim(),en=e.note.trim();
    bool noteDup=dn.isEmpty()||en==dn
      ||en.startsWith(dn+"; ")||en.endsWith("; "+dn)
      ||en.contains("; "+dn+"; ");
    if(!noteDup){
     if(en.isEmpty())e.note=d.note;
     else if(en.length()+2+dn.length()<=256)e.note=en+"; "+dn;
     else if(dn.length()>=256)e.note=dn.substring(0,256);
     else e.note=en.substring(0,254-dn.length())+"; "+dn;}
    break;}
  if(!exactDup)out.push_back(d);
 }
 return out;
}
juce::Result AudioEngine::open(const StreamConfig& cfg){
 // Tuan tu hoa voi analyze: prepare() doi sampleRate/ring o cuoi
 // ham khong race phan tich dang chay (recursive: open goi
 // close/start ben trong van qua duoc).
 std::lock_guard<std::recursive_mutex> analyzeLock(*analyzeMutex);
 analyzeGen->fetch_add(1,std::memory_order_release);
 // Validate TOAN BO TRUOC khi dong thiet bi dang chay: chon sai
 // (khac backend/clock, ASIO khac id, rate khong ho tro, kenh sai,
 // buffer loi, cap mo ho) khong lam mat thiet bi cu dang do tot.
 if(auto err=validateStreamConfig(cfg,{});err.isNotEmpty())
  return juce::Result::fail(err);
 // Chon tay cung phai qua kiem mo ho trong danh sach that: hai ung
 // vien cung khop ten/identity thi khong mo doan. ASIO bo qua liet
 // ke lai o day de khong probe driver dang chay (da kiem cung id/
 // kenh/rate/buffer o tren; id trung trong danh sach ASIO khong xay
 // ra vi ten driver la duy nhat trong JUCE).
 if(cfg.input.backend!=BackendKind::Asio){
  if(auto err=validateStreamConfig(cfg,listAllDevices());err.isNotEmpty())
   return juce::Result::fail(err);}
 // Dung factory chung makeBackendForKind (Backends.h): Unknown/
 // ngoai mien nullptr, factory tra sai kind bi huy thay vi mo nham.
 // Unknown = chua chon backend: bao loi ro, khong mo thiet bi nao
 // (validate o tren da chan, day la lop phong thu thu hai).
 if(cfg.input.backend==BackendKind::Unknown||cfg.output.backend==BackendKind::Unknown){
  lastStatus=juce::String::fromUTF8("Chưa chọn backend (Unknown): khai I-O rồi mới mở thiết bị");
  return juce::Result::fail(lastStatus);}
 // CI279: identity/id/backend/rate/buffer/kenh khop nguyen thiet bi
 // dang mo va chua mat ket noi thi tai dung engine, khong dong/mo
 // lai (mat dong bo, giat tieng, generation nhay oan). Validate o
 // tren da kiem identity khop danh sach that truoc khi tai dung.
 if(backend&&!deviceLost()
    &&config.input.id==cfg.input.id&&config.output.id==cfg.output.id
    &&config.input.identity==cfg.input.identity
    &&config.output.identity==cfg.output.identity
    &&config.input.backend==cfg.input.backend
    &&config.output.backend==cfg.output.backend
    &&config.sampleRate==cfg.sampleRate
    &&config.bufferFrames==cfg.bufferFrames
    &&config.inputChannelCount==cfg.inputChannelCount
    &&config.pairStart==cfg.pairStart
    &&config.input.inputChannels==cfg.input.inputChannels
    &&config.output.outputChannels==cfg.output.outputChannels){
  lastStatus=backend->status();
  return juce::Result::ok();}
 auto trial=makeBackendForKind(cfg.input.backend);
 if(!trial){lastStatus=juce::String::fromUTF8("Backend không khả dụng trên hệ điều hành này");return juce::Result::fail(lastStatus);}
 bool hadOld=backend!=nullptr,
  wasRunning=streamRunning.load()||meter.running.load(); StreamConfig old=config;
 juce::String prevStatus=lastStatus;
 // Giu TOAN BO trang thai Generator/Pink qua doi cong + khoi phuc:
 // close() goi stop() tat Pink. Khoi phuc khong reset Generator,
 // khong xoa analyzer (setPinkEnabled co analyzer.clear()).
 struct GenState{bool pinkOn;double pinkDb;int type;double freq,levelDb,requestedDb;bool on;
  std::shared_ptr<const Generator::WavData> wav;
  int outMask;double trim[2];bool loopback;};
 GenState keep{pinkOn.load(),pinkDb.load(),gen.type.load(),gen.freq.load(),
  gen.levelDb.load(),genRequestedLevelDb.load(),gen.on.load(),gen.wavSnapshot(),
  genOutMask.load(),{trimDb[0].load(),trimDb[1].load()},
  loopbackOn.load()};
 auto restorePink=[this,keep]{
  // Doi/khoi phuc thiet bi: Generator EP TAT, khong tu phat tren loa
  // moi khong canh bao lai. Chi giu thong so/mask/trim.
  genEpoch.fetch_add(1);gen.epoch=genEpoch.load();
  pinkOn=false;gen.type=keep.type;gen.freq=keep.freq;
  genRequestedLevelDb=clampGenLevelDb(keep.requestedDb);
  if(gen.wavSnapshot()!=keep.wav)gen.restoreWavSnapshot(keep.wav);
  clearGenHold();gen.levelDb=clampGenLevelDbForCrest(genRequestedLevelDb.load(),generatorCrestDb());
  pinkDb=gen.levelDb.load();gen.on=false;
  gen.sweepDone=false;gen.sweepDoneEpoch=0;
  genOutMask=keep.outMask;trimDb[0]=keep.trim[0];trimDb[1]=keep.trim[1];
  loopbackOn=keep.loopback;};
 close(); // dong cu de tranh Exclusive/ASIO tu chan chinh minh khi mo thu
 // CI277: driver loi nem ngoai le khi open (ASIO/WASAPI/WinMM)
 // khong duoc lam sap UI hay de trang thai nua vo: bat loi thanh
 // Result fail ro, roi khoi phuc thiet bi cu + chay lai nhu cu.
 auto tryOpenMulti=[this](IAudioBackend& b,const StreamConfig& c){
  callbackChannels.store(0,std::memory_order_release);
  try{
   return b.openMulti(c,[this](const float* const* ins,int inCount,
     float* oL,float* oR,int n,double t,bool disc){
     handleBackendCallback(ins,inCount,oL,oR,n,t,disc);});
  }catch(const std::exception& ex){
   return juce::Result::fail(
     juce::String::fromUTF8("Backend mở thiết bị lỗi (driver/thread): ")
     +juce::String(ex.what()));
  }catch(...){
   return juce::Result::fail(juce::String::fromUTF8(
     "Backend mở thiết bị lỗi không xác định (driver/thread)"));}};
 auto safeClose=[](IAudioBackend* b){
  if(!b)return; try{b->close();}catch(...){}};
 StreamConfig cfgUsed=cfg; juce::String openNote;
 auto r=tryOpenMulti(*trial,cfgUsed);
 if(r.failed()
    &&cfg.input.backend==BackendKind::WasapiExclusive){
  // CI277: WASAPI Exclusive loi (driver tu choi exclusive/format)
  // thi fallback Shared CUNG endpoint thu/phat, bao ro trong
  // status, khong mat thiet bi dang chon va khong gia danh
  // Exclusive. Shared cung loi thi xuong duong khoi phuc cu.
  juce::String exclusiveErr=r.getErrorMessage();
  safeClose(trial.get());
  StreamConfig sharedCfg=cfg;
  sharedCfg.input.backend=BackendKind::WasapiShared;
  sharedCfg.output.backend=BackendKind::WasapiShared;
  auto sharedTrial=makeBackendForKind(BackendKind::WasapiShared);
  juce::Result sr=sharedTrial?tryOpenMulti(*sharedTrial,sharedCfg)
   :juce::Result::fail(juce::String::fromUTF8(
      "WASAPI Shared không khả dụng trên hệ điều hành này"));
  if(sr.wasOk()){
   trial=std::move(sharedTrial);cfgUsed=sharedCfg;r=sr;
   openNote=juce::String::fromUTF8(
     "WASAPI Exclusive lỗi (")+exclusiveErr
     +juce::String::fromUTF8(
       ") — đã fallback WASAPI Shared giữ nguyên thiết bị thu/phát; ");
  }else{
   safeClose(sharedTrial.get());
   r=juce::Result::fail(exclusiveErr
     +juce::String::fromUTF8(" | fallback WASAPI Shared cũng lỗi: ")
     +sr.getErrorMessage());
  }
 }
 if(r.failed()){
  safeClose(trial.get()); juce::String err=r.getErrorMessage();
  if(hadOld){auto restore=makeBackendForKind(old.input.backend);
   juce::Result rr=restore?tryOpenMulti(*restore,old)
                          :juce::Result::fail(juce::String::fromUTF8("backend cũ không khả dụng"));
   if(rr.wasOk()){
    backend=std::move(restore);config=old;streamGen.fetch_add(1);
    streamError.store(0,std::memory_order_release);restorePink();
    syncConfigMirror();syncTfMirror();channelPresentMask=0;
    deviceLostCached=false;backendXrunsCached=0;meter.xruns.store(tsXruns.load());
    resetMeterLevels();
    actualInputChannels=0;seenCallback=false;lastTimestamp=-1.0;lastBlockFrames=0;lastCallbackMs=0;lastCallbackFrames=0;
    // Analyzer/status khong bi reset boi restore: giu trang thai truoc
    // trong thong bao de nguoi dung biet dang do gi.
    lastStatus=err+juce::String::fromUTF8(" — đã khôi phục thiết bị cũ (trước đó: ")
     +prevStatus+")";
    if(wasRunning){auto sr=start();
     if(sr.failed()) lastStatus+=juce::String::fromUTF8(" nhưng chạy lại lỗi: ")+sr.getErrorMessage();
     else lastStatus+=juce::String::fromUTF8(", đang chạy lại");}
    return juce::Result::fail(lastStatus);}
   meter.running=false;
   lastStatus=err+juce::String::fromUTF8(" — khôi phục thiết bị cũ cũng hỏng: ")+rr.getErrorMessage()
    +juce::String::fromUTF8(". Kiểm tra USB rồi Làm mới, chọn lại I-O, bấm Chạy");
   return juce::Result::fail(lastStatus);}
  meter.running=false;lastStatus=err;return r;}
 backend=std::move(trial);config=cfgUsed;streamGen.fetch_add(1);
 streamError.store(0,std::memory_order_release);restorePink();
 syncConfigMirror();syncTfMirror();channelPresentMask=0;
 deviceLostCached=false;backendXrunsCached=0;meter.xruns.store(tsXruns.load());
 resetMeterLevels();
 actualInputChannels=0;seenCallback=false;lastTimestamp=-1.0;lastBlockFrames=0;lastCallbackMs=0;lastCallbackFrames=0;
 bool sameStream=hadOld&&old.input.id==cfgUsed.input.id
  &&old.output.id==cfgUsed.output.id
  &&old.sampleRate==cfgUsed.sampleRate
  &&old.input.backend==cfgUsed.input.backend
  &&old.output.backend==cfgUsed.output.backend
  &&old.input.inputChannels==cfgUsed.input.inputChannels
  &&old.output.outputChannels==cfgUsed.output.outputChannels;
 if(!sameStream){analyzer.prepare(cfgUsed.sampleRate);analyzer.clear();
  for(auto&e:spectrumEngines)e.prepare(cfgUsed.sampleRate);
  for(auto&e:tfEngines)e.prepare(cfgUsed.sampleRate);}
 lastStatus=openNote+backend->status(); return r;
}
juce::Result AudioEngine::start(){
 std::lock_guard<std::recursive_mutex> analyzeLock(*analyzeMutex);
 analyzeGen->fetch_add(1,std::memory_order_release);
 if(!backend){meter.running=false;streamRunning=false;lastStatus=juce::String::fromUTF8("Chưa mở thiết bị (không ASIO/Shared khả dụng): start trả lỗi, không chạy im lặng — Làm mới, chọn I-O, Mở thiết bị rồi Chạy");return juce::Result::fail(lastStatus);}
 // Start hai lan: khong cham trang thai dang chay (reset TF/
 // seenCallback/actual roi backend bao loi lam streamRunning=false
 // trong khi stream that van chay). Idempotent: dang chay thi ok.
 if(streamRunning.load()){
  // Dang chay ma thiet bi da mat: khong bao ok gia. Mo lai thiet
  // bi (open dong backend cu) roi moi start, khong noi stream cu.
  if(deviceLost()){lastStatus=juce::String::fromUTF8(
    "Thiết bị đã rút/mất kết nối — cắm lại rồi Làm mới, Mở thiết bị, Chạy");
   return juce::Result::fail(lastStatus);}
  return juce::Result::ok();}
 streamGen.fetch_add(1);
 // Play bam truoc Run khong duoc phat ngay khi Run: ep tat
 // Generator nhu stop/open, phai bam Play lai sau khi dang chay.
 // Giu thong so/muc yeu cau, mac dinh -48 khong doi.
 cancelSweepRecord();
 genEpoch.fetch_add(1);gen.epoch=genEpoch.load();
 pinkOn=false;gen.on=false;clearGenHold();
 gen.audibleAtomic.store(false,std::memory_order_release);
 gen.sweepDone=false;gen.sweepDoneEpoch=0;
 syncConfigMirror();syncTfMirror();channelPresentMask=0;
 streamError.store(0,std::memory_order_release);
 callbackChannels.store(0,std::memory_order_release);
 deviceLostCached=false;backendXrunsCached=0;meter.xruns.store(tsXruns.load());
 resetMeterLevels(); // muc cua luot chay cu khong phai muc hien tai
 lastTimestamp=-1.0;lastBlockFrames=0;lastCallbackMs=0;lastCallbackFrames=0; // timestamp reset theo luot chay moi
 // Chay lai sau Stop: EMA TF/analyzer cua luot cu khong noi qua
 // khoang dung (phase/coherence cu khong phai so do hien tai).
 for(auto&e:tfEngines)e.reset(); analyzer.clear(); ring.clear(); seenCallback=false;
 actualInputChannels=0; streamRunning=true; // callback co the den truoc start() tra ve
 streamStartMs=juce::Time::getMillisecondCounter()|1; // expire neu callback khong den
 juce::Result r=juce::Result::ok(); // Result khong co ctor mac dinh (CI278 C2248)
 try{ r=backend->start(); }
 catch(const std::exception& ex){
  r=juce::Result::fail(juce::String::fromUTF8(
    "Audio thread/backend start lỗi: ")+juce::String(ex.what())
    +juce::String::fromUTF8(" — đã dừng an toàn, đóng/mở lại thiết bị"));
 }catch(...){
  r=juce::Result::fail(juce::String::fromUTF8(
    "Audio thread/backend start lỗi không xác định — đã dừng an toàn, đóng/mở lại thiết bị"));
 }
 if(r.wasOk()&&backend->deviceLost())
  r=juce::Result::fail(juce::String::fromUTF8(
   "Thiết bị mất kết nối ngay khi start (không ASIO/Shared khả dụng?) — đã dừng an toàn, Làm mới rồi Mở thiết bị, Chạy"));
 if(r.failed()){try{backend->stop();}catch(...){}}
 meter.running=r.wasOk(); streamRunning=r.wasOk();
 juce::String backendStatus;
 try{backendStatus=backend->status();}catch(...){backendStatus=juce::String::fromUTF8("backend không báo được trạng thái");}
 lastStatus=r.wasOk()?juce::String::fromUTF8("Đang chạy: ")+backendStatus:r.getErrorMessage();
 return r;}
void AudioEngine::stop(){
 std::lock_guard<std::recursive_mutex> analyzeLock(*analyzeMutex);
 analyzeGen->fetch_add(1,std::memory_order_release);
 cancelSweepRecord(); streamRunning=false;
 if(backend){try{backend->stop();}catch(...){}}
 meter.running=false;
 ring.clear(); // callback da dung: scope khong hien song cu nhu live (vong N)
 lastCallbackMs=0;streamStartMs=0;
 resetMeterLevels(); // Stop: khong de muc block cuoi treo nhu live
 genEpoch.fetch_add(1);gen.epoch=genEpoch.load();
 pinkOn=false; gen.on=false; clearGenHold();
 // Callback da dung: khong con fade nghe duoc, audible cu treo lam
 // crest Trim/canh bao theo ban cu (Electro v9).
 gen.audibleAtomic.store(false,std::memory_order_release);
 gen.sweepDone=false; gen.sweepDoneEpoch=0;
 lastStatus=juce::String::fromUTF8("Đã dừng (Pink tắt)"); }
void AudioEngine::close(){
 std::lock_guard<std::recursive_mutex> analyzeLock(*analyzeMutex);
 analyzeGen->fetch_add(1,std::memory_order_release);
 stop(); streamGen.fetch_add(1);
 if(backend){try{backend->close();}catch(...){}backend.reset();}
 streamError.store(0,std::memory_order_release);
 callbackChannels.store(0,std::memory_order_release);
 channelPresentMask=0;deviceLostCached=false;backendXrunsCached=0;meter.xruns.store(tsXruns.load());
 resetMeterLevels();
 actualInputChannels=0;seenCallback=false;lastTimestamp=-1.0;lastBlockFrames=0;lastCallbackMs=0;lastCallbackFrames=0; }
void AudioEngine::setPinkEnabled(bool on,double levelDbfs){
 // Tat KHONG ghi de muc (Nguyen 28/12: tat o -3 bat lai nho nhu -48).
 // Dang phat ma goi true lai = chi doi muc qua API level, khong epoch/
 // reset (khong khut nhip). Epoch chi tang o chuyen trang thai that:
 // tat->phat, phat->tat, sweep xong->Play lai. Timer sweepFinished cua
 // epoch cu khong tat duoc luot moi.
 if(on&&pinkOn.load()&&gen.on.load()&&!gen.sweepDone.load()){
   setGeneratorLevel(levelDbfs); return; }
 // Play truoc Run (chua chay/chua mo): khong arm phat, chi nho muc
 // yeu cau. Run sau do khong phat ngay; phai bam Play khi dang chay.
 if(on&&!streamRunning.load()){
   genRequestedLevelDb=clampGenLevelDb(levelDbfs);
   gen.levelDb=clampGenLevelDbForCrest(genRequestedLevelDb.load(),generatorCrestDb());
   pinkDb=gen.levelDb.load();pinkOn=false;gen.on=false;return; }
 // Tat phat giua luot ghi Sweep (dang phat that) = huy ban ghi.
 // Sweep xong tu nhien: pinkOn/gen.on da tat truoc khi UI goi tat,
 // khong huy ban ghi vua xong.
 if(!on&&recording.load()&&!sweepFinishedNatural()
    &&(pinkOn.load()||gen.on.load()))
   invalidateSweepRecord(4);
 if(on&&recording.load()){
  // Lan Play dau sau startSweepRecord (Main ghi truoc roi phat)
  // la mot phan luot ghi; Play lai lan hai (sweep xong bam phat
  // lai truoc stop) noi hai luot phat vao mot ban ghi -> stale.
  if(recPlayStarted.load())invalidateSweepRecord(4);
  else{recPlayStarted=true;
   // Play dau o muc khac snapshot luc bat dau ghi: callback se
   // stale o block dau, bao stale ngay thay vi ghi im lang roi huy.
   if(std::abs(clampGenLevelDb(levelDbfs)-recGenLevelDb.load())>0.01)
    invalidateSweepRecord(4);}}
 uint64_t epoch=genEpoch.fetch_add(1)+1; gen.epoch=epoch;
 clearGenHold(); // phien Play/tat moi: hold WAV phien cu het hieu luc
 if(on){
   genRequestedLevelDb=clampGenLevelDb(levelDbfs);
   gen.levelDb=clampGenLevelDbForCrest(genRequestedLevelDb.load(),generatorCrestDb());
   pinkDb=gen.levelDb.load();
   bool sweepType=gen.type.load()==4||gen.type.load()==6;
   gen.sweepDone=false; gen.sweepDoneEpoch=0;
   if(sweepType){gen.reset();gen.epoch=epoch;analyzeGen->fetch_add(1,std::memory_order_release);analyzer.clear();}
   gen.on=true; pinkOn=true; // gen.on truoc: pinkEnabled khong bao gia
 }else{
   gen.on=false; pinkOn=false;
   // Callback khong chay thi khong co fade nghe duoc de cho: xoa
   // audible treo, Play lai xet theo dich (Electro v9). Callback
   // dang chay thi giu audible den khi fade het that o next().
   if(!streamRunning.load()&&!meter.running.load())
     gen.audibleAtomic.store(false,std::memory_order_release);
   gen.sweepDone=false; gen.sweepDoneEpoch=0;
 } }
LiveIrResult AudioEngine::liveIr(int idx){
 return tfUsable(idx)?tfEngines[idx&3].liveIr():LiveIrResult{};}
void AudioEngine::setTfChannels(int idx,int mea,int ref){
 auto&st=tfSettings[idx&3]; mea=juce::jlimit(0,7,mea); ref=juce::jlimit(0,7,ref);if(mea==ref)return;
 if(st.meaCh!=mea||st.refCh!=ref){
  if(recording.load()&&!sweepFinishedNatural()
     &&(idx&3)==recEngine.load())invalidateSweepRecord(4);
  st.meaCh=mea;st.refCh=ref;syncTfMirror();
  // Chi tang generation: audio thread reset TFEngine truoc block
  // dau tien cua cap kenh moi, tranh race fill ring/EMA tu UI.
  tfGeneration.fetch_add(1,std::memory_order_release);}}
// CI287: TFEngine de magDb=NaN o band thieu Ref (khoang trong).
// Frame valid (co band do that) qua bien AudioEngine thi magDb
// khong huu han xuong san -120 dB nhu meterLinearToDbfs, de
// meter/scope/Spectrum/TF deu huu han ke ca mau huge-finite kep
// 4 dang DC (chi band thap du Ref). Phase/coherence giu NaN lam
// dau khoang trong; frame invalid (im lang) giu nguyen, khong
// bia valid. Danh doi: do thi Magnitude ve duong san -120 o
// band thieu Ref thay vi dut doan.
static void floorTfMagDb(TFFrame& fr){
 if(!fr.valid)return;
 for(double&v:fr.magDb)if(!std::isfinite(v))v=-120.0;}
TFFrame AudioEngine::tf(int idx){syncTfMirror();
 auto&st=tfSettings[idx&3];
 if(!tfUsable(idx)){TFFrame out;out.delayMs=st.delayMs;return out;}
 auto fr=tfEngines[idx&3].compute(st.bandsPerOctave,st.delayMs,st.avgDepth);
 floorTfMagDb(fr);return fr;}
void AudioEngine::tfPair(int idx,TFFrame& mag,TFFrame& phase){syncTfMirror();
 auto&st=tfSettings[idx&3];
 if(!tfUsable(idx)){mag=TFFrame();phase=TFFrame();
  mag.delayMs=st.delayMs;phase.delayMs=st.delayMs;return;}
 tfEngines[idx&3].computePair(st.bandsPerOctave,st.phaseBandsPerOctave,
                              st.delayMs,st.avgDepth,mag,phase);
 floorTfMagDb(mag);floorTfMagDb(phase);}
LoopbackResult AudioEngine::analyzeLoopback(){
 // Khoa vong doi: open/start/stop/close/destructor cho khoa nay,
 // prepare() khong doi sampleRate/ring giua phan tich. Generation
 // chup truoc, discontinuity/clear o callback (khong khoa duoc)
 // tang generation thi ket qua cu bi danh stale, khong bao valid.
 std::lock_guard<std::recursive_mutex> lock(*analyzeMutex);
 uint64_t gen0=analyzeGen->load(std::memory_order_acquire);
 if(pairMissing()){LoopbackResult r; r.summary=juce::String::fromUTF8("Thiếu cặp L/R theo pairStart (vượt số kênh vào thật): không phân tích loopback cặp L/R đó"); return r;}
 // Callback dung qua nguong meterStale (rut USB/treo driver ma
 // backend chua bao lost): du lieu analyzer dong bang, phan tich
 // ra valid cu nhu dang do la gia (vong R, nhu TF/Spectrum/
 // scope/Sweep). Chua chay/chua callback meterStale=false nhu cu.
 if(meterStale()){LoopbackResult r;
  r.summary=juce::String::fromUTF8("Callback đã dừng quá ngưỡng (mất thiết bị/treo driver?): không phân tích loopback trên dữ liệu đóng băng — kiểm tra soundcard rồi Run lại");
  return r;}
 if(inputIsMono()){LoopbackResult r;
  r.summary=juce::String::fromUTF8("Thiết bị thu mono (1 kênh): không phân tích loopback cặp L/R — chọn soundcard 2 kênh vào");
  return r;}
 auto r=analyzer.analyze();
 if(analyzeGen->load(std::memory_order_acquire)!=gen0){
  r.valid=false;
  r.summary=juce::String::fromUTF8("Phân tích loopback bị hủy: dữ liệu/stream đổi giữa lúc phân tích (discontinuity/Stop/mở lại) — phát Pink lại rồi phân tích lại");}
 return r;}
bool AudioEngine::analyzeLoopbackAsync(
    std::function<void(LoopbackResult)> done){
 if(!done)return false;
 // Chup trang thai chan phan tich gia + shared state duoi khoa;
 // thread chi giu shared_ptr (analyzer/khoa/generation/alive),
 // khong cham this: engine huy giua chung khong UAF, destructor
 // cho khoa nen thread xong truoc khi member huy.
 LoopbackResult blocked; bool isBlocked=false;
 {
  std::lock_guard<std::recursive_mutex> lock(*analyzeMutex);
  if(pairMissing()){isBlocked=true;
   blocked.summary=juce::String::fromUTF8("Thiếu cặp L/R theo pairStart (vượt số kênh vào thật): không phân tích loopback cặp L/R đó");}
  else if(meterStale()){isBlocked=true;
   blocked.summary=juce::String::fromUTF8("Callback đã dừng quá ngưỡng (mất thiết bị/treo driver?): không phân tích loopback trên dữ liệu đóng băng — kiểm tra soundcard rồi Run lại");}
  else if(inputIsMono()){isBlocked=true;
   blocked.summary=juce::String::fromUTF8("Thiết bị thu mono (1 kênh): không phân tích loopback cặp L/R — chọn soundcard 2 kênh vào");}
 }
 auto analyzerPtr=analyzerShared;
 auto mutexPtr=analyzeMutex;
 auto genPtr=analyzeGen;
 // Tao thread/phan tich/callback nem ngoai le (het bo nho, he
 // thong khong cap thread) khong duoc lam sap UI hay terminate
 // thread detached: tao that bai tra false de caller bao loi,
 // phan tich that bai van giao done ket qua invalid ro ly do.
 try{
  std::thread([analyzerPtr,mutexPtr,genPtr,isBlocked,blocked,
               done=std::move(done)]() mutable {
   LoopbackResult r=blocked;
   try{
    if(!isBlocked){
     std::lock_guard<std::recursive_mutex> lock(*mutexPtr);
     uint64_t gen0=genPtr->load(std::memory_order_acquire);
     r=analyzerPtr->analyze();
     if(genPtr->load(std::memory_order_acquire)!=gen0){
      r.valid=false;
      r.summary=juce::String::fromUTF8("Phân tích loopback bị hủy: dữ liệu/stream đổi giữa lúc phân tích (discontinuity/Stop/mở lại) — phát Pink lại rồi phân tích lại");}
    }
   }catch(...){
    r=LoopbackResult{};r.valid=false;
    r.summary=juce::String::fromUTF8("Phân tích loopback thất bại: hết bộ nhớ/lỗi nội bộ — thử lại");}
   try{done(std::move(r));}catch(...){}
  }).detach();
 }catch(...){return false;}
 return true;}

void AudioEngine::noteStreamError(int code){
 // Giu loi dau tien (nguyen nhan goc), dung an toan ngay: tat
 // Generator/Pink, running=false, ban ghi Sweep dang do bi huy
 // (mat thiet bi giua luot), status/deviceLost bao ro o UI tick
 // ke tiep. Chi ghi atomic, goi duoc tu audio callback.
 int expected=0;
 if(!streamError.compare_exchange_strong(
      expected,code,std::memory_order_acq_rel))
  return;
 deviceLostCached.store(true,std::memory_order_release);
 meter.running.store(false,std::memory_order_release);
 streamRunning.store(false,std::memory_order_release);
 pinkOn.store(false,std::memory_order_release);
 gen.on.store(false,std::memory_order_release);
 gen.audibleAtomic.store(false,std::memory_order_release);
 if(recording.load(std::memory_order_acquire)
    &&!sweepFinishedNatural())
  invalidateSweepRecord(3);
}
void AudioEngine::handleBackendCallback(const float* const* ins,
 int inCount,float* outL,float* outR,int frames,
 double timestampSec,bool discontinuity){
 auto silence=[&]{
  if(outL&&frames>0)std::fill(outL,outL+frames,0.0f);
  if(outR&&frames>0)std::fill(outR,outR+frames,0.0f);};
 if(frames<=0||!outL||!outR)return;
 if(streamError.load(std::memory_order_acquire)!=0){
  silence();return;}
 // Kenh vao doi giua chung (driver doi che do/rut cam doi so
 // kenh): block dau tien lap moc kenh that cua luot mo nay, lech
 // moc la dung an toan + bao loi, khong noi mau kenh khac thanh
 // Mea/Ref gia. Rate doi giua chung do backend watchdog/status
 // bao lost (WinMM caps, WASAPI stream error, ASIO driver
 // callback phia Vibe); timestamp dut da danh discontinuity.
 if(inCount<1||inCount>8||!ins){
  noteStreamError(2);silence();return;}
 int baseline=callbackChannels.load(std::memory_order_acquire);
 if(baseline==0)
  callbackChannels.store(inCount,std::memory_order_release);
 else if(inCount!=baseline){
  noteStreamError(2);silence();return;}
 try{
  processMulti(ins,inCount,outL,outR,frames,timestampSec,
               discontinuity);
 }catch(...){
  // Callback loi (het bo nho/loi noi bo DSP): khong thoat ngoai
  // le vao thread driver, dau ra im lang, dung an toan bao ro.
  noteStreamError(1);silence();
 }
}
void AudioEngine::processMulti(const float* const* ins,int inCount,
 float* outL,float* outR,int frames,double timestampSec,bool discontinuity){
 if(frames<=0||!outL||!outR) return;
 lastCallbackMs.store(juce::Time::getMillisecondCounter(),
                      std::memory_order_release);
 lastCallbackFrames=frames;
 // Claim ghi Sweep ngay dau callback: cancel/stop/start cho claim
 // nay xong moi cap phat lai buffer, callback cu khong ghi de
 // head luot moi. Generation chup tai claim de doi chieu luc ghi.
 recInFlight.fetch_add(1);
 struct RecClaim{AudioEngine&e;~RecClaim(){e.recInFlight.fetch_sub(1);}};
 RecClaim recClaim{*this};
 uint64_t recClaimGen=recGeneration.load(std::memory_order_acquire);
 if(!ins) inCount=0;
 inCount=juce::jlimit(0,8,inCount);
 // Kenh co mat that = con tro khac null; kenh null khong tinh la
 // kenh that cho TF/Spectrum/ghi (tfUsable/spectrumLive kiem mask).
 int present=0;for(int ch=0;ch<inCount;++ch)if(ins[ch])present|=1<<ch;
 channelPresentMask=present;
 actualInputChannels=inCount;
 if(!seenCallback.load()){int om0=genOutMask.load(),ou0=outUseMask.load();
  maskGainL=((om0&1)&&(ou0&1))?1.0:0.0;
  maskGainR=((loopbackOn.load()||(om0&2))&&(ou0&2))?1.0:0.0;}
 seenCallback=true;
 int ps=cfgPairStartMirror.load(std::memory_order_acquire);
 bool pairOk=(ps>=0&&ps+1<inCount&&ins[ps]&&ins[ps+1]);
 static const float silence[8192]={0};
 double srCfg=cfgSampleRateMirror.load(std::memory_order_acquire);
 double sr=srCfg>0?srCfg:48000;
 bool tsInvalid=!std::isfinite(timestampSec)||timestampSec<0;
 double tsBase=tsInvalid?(lastTimestamp.load()>=0?lastTimestamp.load()+(double)lastBlockFrames.load()/sr:0.0):timestampSec;
 // Ghi Sweep: kiem stale moi block truoc khi ghi mau nao. Dut mau/
 // bo Use/thieu kenh/mat thiet bi/doi Generator-WAV-stream giua
 // luot thi huy ca ban ghi, khong noi mau hai phia cho dut.
 // Callback cu (generation khac luot dang ghi) khong duoc huy
 // luot moi bang discontinuity/NaN cua block cu, cung khong ghi.
 bool recClaimCurrent=recording.load()
   &&recClaimGen==recGeneration.load(std::memory_order_acquire);
 double recStartNext=recStartNextTimestamp.load();
 // Block cu = block ket thuc truoc/trung moc mau ke tiep luc bat
 // dau ghi (callback block ngay truoc bi tre qua restart). Cong
 // thuc cu tru 1,5 block nen block ngay truoc (ket thuc dung moc)
 // khong bi coi la cu va ghi de head luot moi; block tuoi bat dau
 // o moc thi ket thuc sau moc, khong bi bo oan. Epsilon kep theo
 // do dai block de block nho tuoi khong thanh cu vi lam tron.
 bool recBlockOld=recStartNext>=0&&!tsInvalid
   &&timestampSec+(double)frames/sr
      <=recStartNext+std::min(0.001,0.25*(double)frames/sr);
 // Sweep da xong tu nhien va da du 10s mau: su kien o duoi im
 // lang (dut mau/mat thiet bi/bo Use/mau hong) khong huy ban ghi
 // vua xong, cung nguyen tac mien tru doi Generator vong H/M
 // (vong N). Chua du 10s thi duoi van la phan ban ghi, giu stale.
 bool recDoneTail=recClaimCurrent&&sweepFinishedNatural()
   &&recCount.load()>=(int)(10*recSampleRate.load());
 if(recClaimCurrent&&!recBlockOld&&!recDoneTail){
  if(discontinuity||tsInvalid)invalidateSweepRecord(1);
  else if(deviceLostCached.load(std::memory_order_acquire))
   invalidateSweepRecord(3);
  else if(recMeaCh<0||recRefCh<0||recMeaCh>=inCount||recRefCh>=inCount
   ||!ins[recMeaCh.load()]||!ins[recRefCh.load()]
   ||!(inUseMask.load()>>recMeaCh&1)||!(inUseMask.load()>>recRefCh&1))
   invalidateSweepRecord(2);
  else if(streamGen.load()!=recStreamGen.load())
   invalidateSweepRecord(4);
  // Doi Generator/WAV/Trim/mask sau khi sweep xong tu nhien chi
  // cham im lang duoi ghi, khong huy ban ghi vua xong; Play lai
  // van stale o setPinkEnabled. Stream doi thi van stale o tren.
  else if(!sweepFinishedNatural()
   &&(gen.type.load()!=recGenType.load()
   ||std::abs(gen.freq.load()-recGenFreq.load())>0.01
   ||std::abs(genRequestedLevelDb.load()-recGenLevelDb.load())>0.01
   ||gen.wavGen.load()!=recWavGen.load()
   ||std::abs(trimDb[0].load()-recTrimDb[0].load())>0.01
   ||std::abs(trimDb[1].load()-recTrimDb[1].load())>0.01
   ||genOutMask.load()!=recGenOutMask.load()
   ||outUseMask.load()!=recOutUseMask.load()
   ||loopbackOn.load()!=recLoopbackOn.load()))
   invalidateSweepRecord(4);}
 // Meter ca block callback: process() ghi meter tung chunk 8192,
 // block lon hon thi chunk cuoi (co the 1 mau) ghi de peak/RMS ca
 // block. Cong don peak/RMS co trong so theo chunk, ghi lai cuoi.
 float aggInPeakL=0,aggInPeakR=0,aggOutPeakL=0,aggOutPeakR=0;
 double aggInRmsL2=0,aggInRmsR2=0;
 for(int off=0;off<frames;off+=8192){
  int n=juce::jmin(8192,frames-off);
  // Cap pairStart thieu kenh R (thu mono 1 kenh, pairStart o kenh
  // cuoi): meter/scope kenh L that van phai song, khong day im lang
  // gia lam meter dung yen du Spectrum mono dang nhay. Chi pair
  // stereo that moi vao analyzer/TF cap L/R (process tu chan mono).
  bool monoOk=!pairOk&&ps>=0&&ps<inCount&&ins[ps]!=nullptr;
  const float* l=(pairOk||monoOk)?ins[ps]+off:silence;
  const float* r=pairOk?ins[ps+1]+off:silence;
  multiDownstream=true;
  process(l,r,outL+off,outR+off,n,tsBase+(double)off/sr,pairOk?2:(monoOk?1:0),off==0&&(discontinuity||tsInvalid));
  multiDownstream=false;
  aggInPeakL=juce::jmax(aggInPeakL,meter.inPeakL.load());
  aggInPeakR=juce::jmax(aggInPeakR,meter.inPeakR.load());
  aggOutPeakL=juce::jmax(aggOutPeakL,meter.outPeakL.load());
  aggOutPeakR=juce::jmax(aggOutPeakR,meter.outPeakR.load());
  aggInRmsL2+=(double)meter.inRmsL.load()*meter.inRmsL.load()*n;
  aggInRmsR2+=(double)meter.inRmsR.load()*meter.inRmsR.load()*n;
  actualInputChannels=inCount;channelPresentMask=present;
  int ns=specActive.load(),nt=tfActive.load();
  // Spectrum theo specChan tuyet doi (mirror atomic): block co
  // NaN/inf thi day ban sanitize, khong de mau hong vao FFT/EMA
  // ke ca kenh ngoai cap pairStart.
  for(int i=0;i<ns;++i){
   int ch=specChanMirror[i].load(std::memory_order_acquire);
   if(ch<0||ch>=inCount||!ins[ch]||!(inUseMask.load()>>ch&1))continue;
   const float* src=ins[ch]+off;bool bad=false;
   for(int k=0;k<n;++k)if(inputSampleBad(src[k])){bad=true;break;}
   if(!bad)spectrumEngines[i].push(src,n);
   else{for(int k=0;k<n;++k)cleanL[(size_t)k]=clampInputSample(src[k]);
    spectrumEngines[i].push(cleanL.data(),n);}
   noteSpecPush(i,ch,n);
  }
  if(recClaimCurrent&&!recBlockOld&&recording.load()
     &&recClaimGen==recGeneration.load(std::memory_order_acquire)
     &&recMeaCh>=0&&recRefCh>=0&&recMeaCh<inCount&&recRefCh<inCount
     &&ins[recMeaCh.load()]&&ins[recRefCh.load()]){
   int pos=recCount.load();int room=(int)recMea.size()-pos;int m=juce::jmin(n,juce::jmax(0,room));
   bool bad=false;
   for(int k=0;k<m;++k){
    float a=ins[recMeaCh.load()][off+k],b=ins[recRefCh.load()][off+k];
    if(inputSampleBad(a)||inputSampleBad(b)){bad=true;break;}
    recMea[(size_t)pos+k]=a;recRef[(size_t)pos+k]=b;}
   // Chi publish count khi generation con nguyen: invalidate/
   // cancel/start giua chunk thi mau vua ghi nam ngoai count,
   // khong lot vao ban ghi luot moi.
   if(recClaimGen!=recGeneration.load(std::memory_order_acquire)
      ||!recording.load()){ /* bo chunk cu, khong publish */ }
   else if(bad&&!recDoneTail)invalidateSweepRecord(5);
   else if(bad){/* mau hong o duoi sau sweep xong: bo chunk, giu ban ghi */}
   else{recCount=pos+m;
    // Tran dem 12s ma sweep chua xong tu nhien: duoi ban ghi bi
    // cat, valid o stop la sai (thieu diem cuoi). Sweep da xong
    // tu nhien thi phan im lang tran chi la duoi thua, giu ban ghi.
    if(m<n&&!sweepFinishedNatural())invalidateSweepRecord(6);}
  }
  // TF Mea/Ref tuyet doi (mirror atomic) + sanitize tung kenh.
  for(int i=0;i<nt;++i){
   int mea=meaChMirror[i].load(std::memory_order_acquire);
   int ref=refChMirror[i].load(std::memory_order_acquire);
   if(mea==ref||mea<0||ref<0||mea>7||ref>7||mea>=inCount||ref>=inCount) continue;
   if(!ins[mea]||!ins[ref]||!(inUseMask.load()>>mea&1)||!(inUseMask.load()>>ref&1))continue;
   const float* ms=ins[mea]+off;const float* rs=ins[ref]+off;
   bool badM=false,badR=false;
   for(int k=0;k<n;++k){if(inputSampleBad(ms[k]))badM=true;
    if(inputSampleBad(rs[k]))badR=true;if(badM&&badR)break;}
   if(badM){for(int k=0;k<n;++k)cleanL[(size_t)k]=clampInputSample(ms[k]);ms=cleanL.data();}
   if(badR){for(int k=0;k<n;++k)cleanR[(size_t)k]=clampInputSample(rs[k]);rs=cleanR.data();}
   tfEngines[i].push(ms,rs,n);
  }
 }
 meter.inPeakL=aggInPeakL;meter.inPeakR=aggInPeakR;
 meter.inRmsL=(float)std::sqrt(aggInRmsL2/juce::jmax(1,frames));
 meter.inRmsR=(float)std::sqrt(aggInRmsR2/juce::jmax(1,frames));
 meter.outPeakL=aggOutPeakL;meter.outPeakR=aggOutPeakR;
 // Polarity ca block: process() ghi polCorr tung chunk 8192, block
 // lon hon thi chunk cuoi (co the im lang) ghi de tuong quan ca
 // block. Cong don xy/sum cua cap pairStart nhu process() (kep mau,
 // bo tick Use = 0) chi khi block vuot mot chunk, block thuong
 // khong them vong lap. Khai mono/cap thieu: polCorr=0 nhu process.
 if(frames>8192){
  bool stereo=cfgInputChannelsMirror.load(std::memory_order_acquire)>=2
    &&pairOk;
  if(!stereo)polCorr=0;
  else{
   int use=inUseMask.load();
   double xy=0,sumL=0,sumR=0;
   for(int i=0;i<frames;++i){
    float l=(use>>ps&1)?clampInputSample(ins[ps][i]):0.0f;
    float r=(use>>(ps+1)&1)?clampInputSample(ins[ps+1][i]):0.0f;
    sumL+=(double)l*l;sumR+=(double)r*r;xy+=(double)l*r;}
   polCorr=(sumL>1e-12&&sumR>1e-12)?xy/std::sqrt(sumL*sumR):0;}}
}

juce::String AudioEngine::status() const{
 // UI thread: cap nhat cache cho callback (deviceLost/xruns backend)
 // de callback khong deref con tro backend.
 refreshBackendCounters();expireStaleMeterLevels();
 if(streamError.load(std::memory_order_acquire)!=0)
  return juce::String::fromUTF8(
    streamError.load(std::memory_order_acquire)==2
     ?"Kênh vào đổi giữa chừng — đã dừng an toàn (Generator tắt), "
      "kiểm tra soundcard rồi Làm mới, Mở thiết bị, Chạy"
     :"Callback audio lỗi — đã dừng an toàn (Generator tắt), "
      "kiểm tra soundcard/driver rồi Làm mới, Mở thiết bị, Chạy")
   +(backend?juce::String(" | ")+backend->status():juce::String());
 if(backend&&backend->deviceLost())
  return juce::String::fromUTF8("Thiết bị đã rút/mất kết nối — cắm lại rồi bấm Làm mới thiết bị, Mở thiết bị, Chạy");
 juce::String s=backend?lastStatus+" | "+backend->status():lastStatus;
 if(tsXruns.load()>0)
  s+=juce::String::fromUTF8(" | timestamp xrun=")
    +juce::String((juce::int64)tsXruns.load());
 if(pairMissing())
  s+=juce::String::fromUTF8(" | thiếu cặp L/R: pairStart=")+juce::String(config.pairStart)
    +juce::String::fromUTF8(" nhưng chỉ có ")+juce::String(actualInputChannels.load())
    +juce::String::fromUTF8(" kênh vào thật — meter/scope/loopback cặp L/R đó không có dữ liệu");
 else if(inputIsMono())
  s+=juce::String::fromUTF8(" | thu mono 1 kênh (TF cần Mea+Ref 2 kênh)");
 return s;}
void AudioEngine::process(const float* inL,const float* inR,float* outL,float* outR,
                          int frames,double timestampSec,int inputChannels,bool discontinuity){
 // Callback (nhat la ASIO buffer nho): khong cap phat, khong khoa
 // nang, mot vong duy nhat cho meter+Generator+polarity. FFT/
 // feedback/repaint o UI thread, khong o day. KHONG ghi de gen.on/
 // gen.levelDb o day: setPinkEnabled/setGenerator la noi duy nhat
 // dieu khien, sweep tu tat thi o tat den khi nguoi dung phat lai.
 if(!inL||!outL||!outR||frames<=0) return;
 lastCallbackMs.store(juce::Time::getMillisecondCounter(),
                      std::memory_order_release);
 // Callback den lai sau het han/mat thiet bi: running dung lai
 // (expire/lost da dat false), tru khi stream khong chay/lost.
 if(streamRunning.load()
    &&!deviceLostCached.load(std::memory_order_acquire))
  meter.running=true;
 if(!multiDownstream.load())lastCallbackFrames=frames;
 double srCfg=cfgSampleRateMirror.load(std::memory_order_acquire);
 double sr=(srCfg>=8000&&srCfg<=384000)?srCfg:48000;
 // Stereo that = khai >=2 VA callback >=2 VA hai con tro rieng.
 // Khai mono ma callback bao stereo (nhan doi) -> mono, R=0.
 int cfgInCh=cfgInputChannelsMirror.load(std::memory_order_acquire);
 // CI280: stereo theo so kenh khai + callback bao, khong theo
 // con tro rieng: L/R cung buffer (dual-mono that) van la 2 kenh,
 // polarity/meter R dung du lieu do; khai mono ma callback bao
 // stereo van mono o cfgInCh>=2 nhu cu.
 bool stereo=cfgInCh>=2&&inputChannels>=2&&inR!=nullptr;
 if(!multiDownstream.load()){actualInputChannels=stereo?2:((inputChannels>=1
             ||cfgInCh>=1)?1:0);
  channelPresentMask=stereo?3:(actualInputChannels.load()>=1?1:0);}
 bool firstCallback=!seenCallback.load(); seenCallback=true;
 {uint64_t g=tfGeneration.load(std::memory_order_acquire);
  if(g!=appliedTfGen){appliedTfGen=g;for(auto&e:tfEngines)e.reset();}}
 if(stereo!=wasStereo){wasStereo=stereo;
  analyzeGen->fetch_add(1,std::memory_order_release);
  for(auto&e:tfEngines)e.reset(); analyzer.clear();}
 if(discontinuity){tsXruns.fetch_add(1);
  analyzeGen->fetch_add(1,std::memory_order_release);
  for(auto&e:tfEngines)e.reset(); analyzer.clear();
  lastTimestamp=-1.0;lastBlockFrames=0;}
 // Timestamp don dieu: ky vong = block truoc + frames truoc/sr.
 // Lui/nhay lon/NaN dem xrun + dong bo lai, audio van xu ly tiep.
 if(!std::isfinite(timestampSec)||timestampSec<0){
  tsXruns.fetch_add(1); analyzeGen->fetch_add(1,std::memory_order_release);
  lastTimestamp=-1.0;lastBlockFrames=0;
  for(auto&e:tfEngines)e.reset(); analyzer.clear();
 }else{
  double last=lastTimestamp.load();
  if(last>=0){
   double expected=last+(double)lastBlockFrames.load()/sr;
   double tol=1.5*frames/sr+0.002; // ~1 block + lam tron, khong nuot 50ms
   if(timestampSec<last||std::abs(timestampSec-expected)>tol){
    tsXruns.fetch_add(1); analyzeGen->fetch_add(1,std::memory_order_release);
    for(auto&e:tfEngines)e.reset(); analyzer.clear();}
  }
  lastTimestamp=timestampSec; lastBlockFrames=frames;
 }
 float peakL=0,peakR=0,outPeakL=0,outPeakR=0;
 double sumL=0,sumR=0,xy=0;
 int om=genOutMask.load(); bool loop=loopbackOn.load();
 // Tran trim theo crest: trim +24 khong day Generator qua peak tran,
 // limiter cuoi chi la luoi an toan, khong phai cach chuan hoa muc.
 double genLv=gen.levelDb.load(); int genTy=gen.type.load();
 // Trim tran theo crest lon hon giua WAV dang phat that (cached o
 // callback, khong phai crest WAV moi nap chua chuyen) va loai sap
 // chuyen: nap WAV crest thap khi cached crest cao dang phat khong
 // lam Trim day peak cached xen; sap chuyen crest cao cung bi tran.
 double crest=generatorTrimCrestDb(); // UI dung cung cong thuc nay
 // Electro v10: hold khoa dau ra RMS+Trim. Trim tho tang luc cached
 // crest cao (hieu dung ~0) roi cached chuyen WAV crest thap thi
 // Trim hieu dung khong duoc nhay +12 lam dau ra nhay cao khong
 // canh bao; kep theo tran hold toi khi xac nhan/Play moi go hold.
 double holdOut=genHoldOutputDb.load();
 auto trimEff=[&](double raw){
   double eff=effectiveTrimDbForCrest(genLv,crest,raw);
   if(holdOut<1e8)eff=juce::jmin(eff,holdOut-genLv);
   return eff;};
 float gL=(float)std::pow(10.0,trimEff(trimDb[0].load())/20.0);
 float gR=(float)std::pow(10.0,trimEff(trimDb[1].load())/20.0);
 double aMask=1.0-std::exp(-1.0/(sr*0.005));
 int outUse=outUseMask.load();
 double targetL=((om&1)&&(outUse&1))?1.0:0.0, targetR=((loop||(om&2))&&(outUse&2))?1.0:0.0;
 // CI283: callback dau tien cua luot chay snap maskGain thang
 // dich: fade mask 5ms chi danh cho doi Output khi dang phat,
 // khong de RMS/peak block dau thap gia vi mask khoi tao 0.
 if(firstCallback){maskGainL=targetL;maskGainR=targetR;}
 int pairBit=multiDownstream.load()?juce::jlimit(0,6,cfgPairStartMirror.load(std::memory_order_acquire)):0;
 auto pairUse=[&]{int m=inUseMask.load();return ((m>>pairBit&1)?1:0)|((m>>(pairBit+1)&1)?2:0);};
 bool inputBad=(pairUse()!=3);
 for(int i=0;i<frames;++i){
  int inUse=pairUse();
  float rawL=(inUse&1)?inL[i]:0.0f,rawR=(stereo&&(inUse&2))?inR[i]:0.0f; // bo tick Use = im lang
  if(inputSampleBad(rawL)||inputSampleBad(rawR)) inputBad=true;
  float l=clampInputSample(rawL),r=clampInputSample(rawR);
  peakL=juce::jmax(peakL,std::abs(l)); peakR=juce::jmax(peakR,std::abs(r));
  sumL+=(double)l*l; sumR+=(double)r*r; xy+=(double)l*r;
  float s=sanitizeSample(gen.next(sr)); // tu fade on/off/doi muc/loai
  maskGainL+=aMask*(targetL-maskGainL); // doi Output fade 5ms, khong click
  maskGainR+=aMask*(targetR-maskGainR);
  if(!std::isfinite(maskGainL)) maskGainL=targetL;
  if(!std::isfinite(maskGainR)) maskGainR=targetR;
  // Gioi han cuoi SAU trim: trim +24dB khong duoc day qua +/-0.99,
  // NaN/inf o bat ky tang nao thanh 0, khong vo loa/convert UB.
  outL[i]=limitSample((float)(s*maskGainL)*gL);
  outR[i]=limitSample((float)(s*maskGainR)*gR);
  outPeakL=juce::jmax(outPeakL,std::abs(outL[i]));
  outPeakR=juce::jmax(outPeakR,std::abs(outR[i]));
 }
 meter.inPeakL=peakL; meter.inPeakR=stereo?peakR:0.0f;
 meter.inRmsL=(float)std::sqrt(sumL/juce::jmax(1,frames));
 meter.inRmsR=stereo?(float)std::sqrt(sumR/juce::jmax(1,frames)):0.0f;
 meter.outPeakL=outPeakL; meter.outPeakR=outPeakR;
 meter.frames+=(uint64_t)frames;
 meter.xruns.store(backendXrunsCached.load(std::memory_order_acquire)+tsXruns.load());
 polCorr=(stereo&&sumL>1e-12&&sumR>1e-12)?xy/std::sqrt(sumL*sumR):0;
 int ns=specActive.load(),nt=tfActive.load();
 auto pushDownstream=[&](const float* l,const float* r,int n){
  if(stereo){
   ring.push(l,r,n); // ring co dinh, khong cap phat trong callback
   analyzer.push(l,r,n); // try_lock: UI dang phan tich thi bo qua
  }else{
   ring.pushMono(l,n); // scope R=0, polarity chua ro
   // analyzer/TF khong nhan du lieu mono gia (Mea==Ref nhan doi)
  }
  // Spectrum mono van chay: chon kenh R ma chi co mono thi lay kenh
  // mono that, khong lay R im lang/nhan doi.
  for(int i=0;!multiDownstream.load()&&i<ns;++i){
   int ch=specChanMirror[i].load(std::memory_order_acquire);
   if(ch<0||ch>=actualInputChannels.load()) continue; // thieu kenh: khong do, khong lay R gia
   if(!(inUseMask.load()>>ch&1)) continue; // bo tick Use: khong push, frame het live
   spectrumEngines[i].push(ch?r:l,n);
   noteSpecPush(i,ch,n);}
  if(stereo&&!multiDownstream.load()) for(int i=0;i<nt;++i){
   int mea=meaChMirror[i].load(std::memory_order_acquire);
   int ref=refChMirror[i].load(std::memory_order_acquire);
   if(!((mea==0&&ref==1)||(mea==1&&ref==0))) continue;
   tfEngines[i].push(mea?r:l,ref?r:l,n);}
 };
 if(!inputBad){
  pushDownstream(inL,stereo?inR:inL,frames);
 }else{
  // Block co NaN/inf: day ban sanitize theo chunk scratch, khong
  // de mau hong vao ring/FFT/TF lam hong vinh vien.
  for(int off=0;off<frames;off+=8192){
   int n=juce::jmin(8192,frames-off);
   int inUse=pairUse();
   for(int i=0;i<n;++i){cleanL[(size_t)i]=(inUse&1)?clampInputSample(inL[off+i]):0.0f;
    cleanR[(size_t)i]=(stereo&&(inUse&2))?clampInputSample(inR[off+i]):0.0f;}
   pushDownstream(cleanL.data(),cleanR.data(),n);
  }
 }
}

bool audioBackendSelfTest(juce::String& log){
 // CI207 stack overflow 0xC00000FD: AudioEngine ~200KB (ScopeRing
 // 128KB + cleanL/R 64KB), 11 locals trong ham nay vuot stack 1MB
 // Windows du moi local o scope rieng (MSVC cap slot rieng). Moi
 // AudioEngine selftest phai make_unique tren heap, khong stack.
 bool all=true; auto check=[&](const juce::String& n,bool ok){
  log+=juce::String(ok?"PASS ":"FAIL ")+n+"\n"; all=all&&ok;};
 auto U=[](const char*t){return juce::String::fromUTF8(t);};
 // Ghep thu/phat cung soundcard (khong can phan cung)
 std::vector<DeviceInfo> devs;
 auto mk=[&](BackendKind b,const char*id,const char*name,int in,int out){
  DeviceInfo d;d.backend=b;d.id=id;d.name=name;d.inputChannels=in;d.outputChannels=out;devs.push_back(d);};
 mk(BackendKind::WinMM,"winmm-in:0","Line (UMC204HD 192k)",2,0);
 mk(BackendKind::WinMM,"winmm-out:0","Speakers (UMC204HD 192k)",0,2);
 mk(BackendKind::WasapiShared,"wasapi-in:{0.0.1.00000000}.{11111111-2222-3333-4444-555555555555}","Line (UMC204HD 192k)",2,0);
 mk(BackendKind::WasapiShared,"wasapi-out:{0.0.0.00000000}.{66666666-7777-8888-9999-aaaaaaaaaaaa}","Speakers (UMC204HD 192k)",0,2);
 mk(BackendKind::Asio,"asio:UMC204HD","UMC204HD",2,2);
 mk(BackendKind::WinMM,"winmm-in:1","Microphone",2,0);
 mk(BackendKind::WinMM,"winmm-out:1","Speakers",0,2);
 devs[0].identity="winmm:3409:4105:Line (UMC204HD 192k)";
 devs[1].identity="winmm:3409:4105:Speakers (UMC204HD 192k)";
 devs[2].identity="wasapi:{bbbbbbbb-cccc-dddd-eeee-ffffffffffff}";
 devs[3].identity=devs[2].identity;
 // CI277: listed WinMM that luon co identity exact
 // winmm:<mid>:<pid>:<ten caps> (AudioTypes S/U); fixture thieu
 // identity lam fallback/XS/id synthetic FAIL oan.
 devs[5].identity="winmm:1:1:Microphone";
 devs[6].identity="winmm:1:1:Speakers";
 check(U("WinMM ghép thu->phát cùng UMC204HD"),findPairedDevice(devs,0,false)==1);
 check(U("WinMM ghép phát->thu cùng UMC204HD"),findPairedDevice(devs,1,true)==0);
 check(U("WASAPI không ghép chéo sang WinMM"),findPairedDevice(devs,2,false)==3);
 check(U("ASIO thu/phát cùng driver"),findPairedDevice(devs,4,true)==4&&findPairedDevice(devs,4,false)==4);
 {auto sorted=devs;sortDevicesByBackendPriority(sorted);
  check(U("I-O ưu tiên hiển thị ASIO -> WASAPI -> Wave/Win"),
   sorted[0].backend==BackendKind::Asio&&sorted[1].backend==BackendKind::WasapiShared
   &&sorted[3].backend==BackendKind::WinMM);
  int pin=-1,pout=-1;
  check(U("Mặc định chưa chọn: cặp ASIO trước WASAPI/Wave"),
   preferredPairedDevice(devs,pin,pout)&&pin==4&&pout==4);
  std::vector<DeviceInfo> noAsio(devs.begin(),devs.begin()+4);
  check(U("Không ASIO: mặc định WASAPI trước Wave"),
   preferredPairedDevice(noAsio,pin,pout)&&pin==2&&pout==3);
  std::vector<DeviceInfo> waveOnly(devs.begin(),devs.begin()+2);
  check(U("Chỉ Wave: mặc định cặp Wave cùng soundcard"),
   preferredPairedDevice(waveOnly,pin,pout)&&pin==0&&pout==1);
  // WASAPI Exclusive dung thu tu Exclusive -> Shared -> Wave, va la
  // mac dinh khi khong ASIO/Shared.
  std::vector<DeviceInfo> excl;
  {DeviceInfo d;d.backend=BackendKind::WinMM;d.id="winmm-in:9";
   d.name="Line (UMC204HD)";d.inputChannels=2;
   d.identity="winmm:3409:4105:Line (UMC204HD)";excl.push_back(d);
   d.id="winmm-out:9";d.name="Speakers (UMC204HD)";
   d.identity="winmm:3409:4105:Speakers (UMC204HD)";
   d.inputChannels=0;d.outputChannels=2;excl.push_back(d);
   d.backend=BackendKind::WasapiExclusive;d.id="wasapi-in:{E}";
   d.name="Line (UMC204HD)";d.inputChannels=2;d.outputChannels=0;
   d.identity="wasapi:{bbbbbbbb-cccc-dddd-eeee-ffffffffffff}";
   excl.push_back(d);
   d.id="wasapi-out:{F}";d.name="Speakers (UMC204HD)";
   d.inputChannels=0;d.outputChannels=2;excl.push_back(d);}
  {auto sortedEx=excl;sortDevicesByBackendPriority(sortedEx);
   check(U("I-O thứ tự WASAPI Exclusive trước Wave/Win"),
    sortedEx[0].backend==BackendKind::WasapiExclusive
    &&sortedEx[2].backend==BackendKind::WinMM);
   check(U("Không ASIO/Shared: mặc định WASAPI Exclusive trước Wave"),
    preferredPairedDevice(excl,pin,pout)&&pin==2&&pout==3);}
  // Cap 1/1 ASIO khong thang cap 2/2 du TF o WASAPI; trong cung backend
  // cap 2/2 thang cap 1/1 dung truoc.
  std::vector<DeviceInfo> monoVsTf;
  {DeviceInfo d;d.backend=BackendKind::Asio;d.id="asio:MonoCard";
   d.name="MonoCard";d.inputChannels=1;d.outputChannels=1;monoVsTf.push_back(d);
   d.backend=BackendKind::WasapiShared;d.id="wasapi-in:{T}";
   d.name="Line (UMC204HD)";d.inputChannels=2;d.outputChannels=0;monoVsTf.push_back(d);
   d.id="wasapi-out:{U}";d.name="Speakers (UMC204HD)";
   d.inputChannels=0;d.outputChannels=2;monoVsTf.push_back(d);}
  check(U("Cặp 1/1 không thắng cặp 2/2 đủ TF"),
   preferredPairedDevice(monoVsTf,pin,pout)&&pin==1&&pout==2);
  {std::vector<DeviceInfo> sameBackend(monoVsTf.begin()+1,monoVsTf.end());
   DeviceInfo m; m.backend=BackendKind::WasapiShared;m.id="wasapi-in:{M}";
   m.name="Line (MonoCard2)";m.inputChannels=1;m.outputChannels=0;
   sameBackend.insert(sameBackend.begin(),m);
   m.id="wasapi-out:{N}";m.name="Speakers (MonoCard2)";
   m.inputChannels=0;m.outputChannels=1;sameBackend.insert(sameBackend.begin()+1,m);
   check(U("Cùng backend: cặp 2/2 TF thắng cặp 1/1 đứng trước"),
    preferredPairedDevice(sameBackend,pin,pout)&&pin==2&&pout==3);}
  // Khong cap hoan chinh: fallback backend con thiet bi, khong de ASIO trong.
  std::vector<DeviceInfo> noPair;
  {DeviceInfo d;d.backend=BackendKind::WinMM;d.id="winmm-in:8";
   d.name="Microphone";d.inputChannels=1;
   d.identity="winmm:1:1:Microphone";noPair.push_back(d);
   d.id="winmm-out:8";d.name="Speakers";
   d.identity="winmm:1:1:Speakers";
   d.inputChannels=0;d.outputChannels=2;noPair.push_back(d);}
  {BackendKind wanted=BackendKind::Asio;int fi=-1,fo=-1;bool fb=false;
   check(U("Không cặp hoàn chỉnh: fallback Wave/Win còn thiết bị"),
    resolveIoDefaultBackend(noPair,false,BackendKind::Asio,{},{},wanted,fi,fo,fb)
    &&wanted==BackendKind::WinMM&&fi==-1&&fo==-1&&!fb);
   // Khoa con ghep duoc: giu nguyen. Khoa ASIO da mat: fallback uu tien.
   wanted=BackendKind::WinMM;
   check(U("Khóa còn ghép được: Refresh không tự nhảy backend"),
    !resolveIoDefaultBackend(devs,true,BackendKind::WinMM,
      "winmm-in:0","winmm-out:0",
      wanted,fi,fo,fb)&&wanted==BackendKind::WinMM&&!fb);
   wanted=BackendKind::Asio;
   check(U("ASIO đã khóa nhưng mất: fallback cặp ưu tiên, báo fellBack"),
    resolveIoDefaultBackend(devs,true,BackendKind::Asio,
      "asio:DaMat","asio:DaMat",wanted,fi,fo,fb)
    &&fb&&wanted==BackendKind::WasapiShared&&fi==2&&fo==3);}
  // TF/delay: Exclusive thang Shared khi cung cap 2/2.
  {std::vector<DeviceInfo> both;
   auto mk2=[&](BackendKind b,const char*id,const char*n,int i,int o){
    DeviceInfo d;d.backend=b;d.id=id;d.name=n;d.inputChannels=i;d.outputChannels=o;both.push_back(d);};
   mk2(BackendKind::WasapiShared,"wasapi-in:{S}","Line (UMC204HD)",2,0);
   mk2(BackendKind::WasapiShared,"wasapi-out:{T}","Speakers (UMC204HD)",0,2);
   mk2(BackendKind::WasapiExclusive,"wasapi-in:{E}","Line (UMC204HD)",2,0);
   mk2(BackendKind::WasapiExclusive,"wasapi-out:{F}","Speakers (UMC204HD)",0,2);
   int pi=-1,po=-1;auto sorted=both;sortDevicesByBackendPriority(sorted);
   check(U("TF/delay ưu tiên ASIO->Exclusive->Shared->Wave"),
    sorted[0].backend==BackendKind::WasapiExclusive
    &&preferredPairedDevice(both,pi,po)&&pi==2&&po==3
    &&backendName(BackendKind::WasapiExclusive)=="WASAPI Exclusive"
    &&backendName(BackendKind::WasapiShared)=="WASAPI Shared");}
  // Settings cu chi co backend mac dinh: khong khoa. Co id/tick: khoa.
  check(U("Settings cũ thiếu id/tick không khóa ưu tiên"),
   !settingsBackendChoiceLocked(false,false,false,false));
  check(U("Settings có id thiết bị đã khai thì khóa chọn tay"),
   settingsBackendChoiceLocked(true,false,false,false)
   &&settingsBackendChoiceLocked(false,false,true,false));}
 check(U("Tên chung chung Microphone/Speakers không tự ghép khác clock"),findPairedDevice(devs,5,false)==-1);
 check(U("Ghép index sai bị từ chối"),findPairedDevice(devs,99,false)==-1);
 // Video 27/12: WinMM cat ten thu "Headset Microphone (XS SoundCar"
 // phat "Speakers (XS SoundCard)" -> phai ghep duoc, khong im lang khong mo.
 mk(BackendKind::WinMM,"winmm-in:2","Headset Microphone (XS SoundCar",2,0);
 mk(BackendKind::WinMM,"winmm-out:2","Speakers (XS SoundCard)",0,2);
 devs[7].identity="winmm:2:2:Headset Microphone (XS SoundCar";
 devs[8].identity="winmm:2:2:Speakers (XS SoundCard)";
 check(U("WinMM tên cắt XS SoundCar/SoundCard ghép thu->phát"),findPairedDevice(devs,7,false)==8);
 check(U("WinMM tên cắt XS ghép phát->thu"),findPairedDevice(devs,8,true)==7);
 check(U("XS không ghép nhầm UMC204HD"),findPairedDevice(devs,7,false)!=1);
 mk(BackendKind::WinMM,"winmm-in:3","Line (USB HD 192k)",2,0);
 mk(BackendKind::WinMM,"winmm-out:3","Speakers (USB HD 192k)",0,2);
 devs[9].identity="winmm:3:3:Line (USB HD 192k)";
 devs[10].identity="winmm:3:3:Speakers (USB HD 192k)";
 check(U("Token chung USB/HD/192k không ghép"),findPairedDevice(devs,9,false)==-1);
 mk(BackendKind::WinMM,"winmm-out:4","Speakers (XS SoundCard)",0,2);
 devs[11].identity="winmm:2:2:Speakers (XS SoundCard)";
 check(U("Ghép mơ hồ hai ứng viên bị chặn"),findPairedDevice(devs,7,false)==-1);
 check(U("Một token hãng Behringer không ghép khác model"),!sameDeviceName("Line (Behringer)","Speakers (Behringer)"));
 check(U("Scarlett 2i2 không ghép Scarlett 4i4"),!sameDeviceName("Line (Scarlett 2i2)","Speakers (Scarlett 4i4)"));
 {DeviceInfo a=devs[0],b=devs[1];a.identity="hw:1:2";b.identity="hw:1:3";
  check(U("Identity khác nhau chặn ghép"),!samePhysicalDevice(a,b));
  b.identity="hw:1:2";check(U("Identity giống nhau ghép đúng clock"),samePhysicalDevice(a,b));}
 check(U("Chọn tay cặp mơ hồ XS bị chặn ở validate"),!validateDevicePair(devs,devs[7],devs[8]));
 check(U("Chọn tay cặp UMC rõ ràng qua validate"),validateDevicePair(devs,devs[0],devs[1]));
 // Mo cau hinh sai bi chan, khong de backend nua vo
 auto engOwned=std::make_unique<AudioEngine>(); AudioEngine& eng=*engOwned; StreamConfig bad; bad.input=devs[0]; bad.output=devs[3];
 check(U("Mở khác backend bị chặn"),eng.open(bad).failed()&&!eng.isOpen());
 StreamConfig bad2; bad2.input=devs[5]; bad2.output=devs[6];
 check(U("Mở khác thiết bị/clock bị chặn"),eng.open(bad2).failed()&&!eng.isOpen());
 StreamConfig bad3; bad3.input=devs[4]; bad3.output=devs[4]; bad3.sampleRate=22050;
 check(U("Mở sai tốc độ lấy mẫu bị chặn"),eng.open(bad3).failed()&&!eng.isOpen());
 check(U("Chạy khi chưa mở báo lỗi rõ"),eng.start().failed());
 eng.close(); eng.close();
 check(U("Đóng hai lần an toàn"),!eng.isOpen()&&!eng.deviceLost());
 // run188: identity/name/validate chat hon
 check(U("Hai token hãng/dòng không đủ ghép khác dòng"),!sameDeviceName("Line (Behringer UMC)","Speakers (Behringer Xenyx)"));
 check(U("Scarlett không model không ghép Scarlett 2i2"),!sameDeviceName("Line (Focusrite Scarlett)","Speakers (Focusrite Scarlett 2i2)"));
 {DeviceInfo a=devs[0],b=devs[1];a.identity="winmm:10:20";b.identity="winmm:10:20";
  a.name="Line (Behringer)";b.name="Speakers (Behringer)";
  check(U("WinMM wMid/wPid giống nhau chưa đủ ghép"),!samePhysicalDevice(a,b));
  a.name="Line (UMC204HD)";b.name="Speakers (UMC204HD)";
  check(U("WinMM model giống + tên model khớp thì ghép"),samePhysicalDevice(a,b));}
 {DeviceInfo a=devs[2],b=devs[3];
  // Vong S: identity WASAPI chi GUID exact AudioTypes S
  // (fixture cu {container-A} khong con manh).
  a.identity="wasapi:{aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee}";
  b.identity=a.identity;
  check(U("WASAPI container GUID giống ghép cùng chiếc"),samePhysicalDevice(a,b));
  b.identity="wasapi:{aaaaaaaa-bbbb-cccc-dddd-ffffffffffff}";
  check(U("WASAPI container GUID khác chặn"),!samePhysicalDevice(a,b));
  a.identity="wasapi:{container-A}";b.identity=a.identity;
  a.name="Line (Behringer)";b.name="Speakers (Behringer)";
  check(U("WASAPI suffix lạ không identity mạnh, không ghép"),
   !strongIdentity(a)&&!samePhysicalDevice(a,b));}
 {DeviceInfo a=devs[2],b=devs[3];
  a.identity="wasapi:container:{00000000-0000-0000-0000-000000000000}";
  b.identity=a.identity; a.name="Line (Behringer)"; b.name="Speakers (Behringer)";
  check(U("WASAPI ContainerId GUID toàn 0 coi rỗng, không ghép"),!samePhysicalDevice(a,b));
  a.name="Line (UMC204HD)"; b.name="Speakers (UMC204HD)";
  check(U("GUID toàn 0 + tên model khớp thì ghép theo tên"),samePhysicalDevice(a,b));}
 {DeviceInfo ghostIn=devs[0],ghostOut=devs[1];
  ghostIn.id="winmm-in:99";ghostOut.id="winmm-out:99";
  check(U("Validate cặp ngoài danh sách bị chặn"),!validateDevicePair(devs,ghostIn,ghostOut));}
 {bool idReal=true;
  for(auto&d:devs){
   if(d.id.contains("|")||d.id.startsWith("wasapi-ex-"))idReal=false;
   if(d.backend==BackendKind::WinMM){
    auto suffix=d.id.fromFirstOccurrenceOf(":",false,false);
    if(suffix.isEmpty()||suffix.containsOnly("0123456789")==false)
     idReal=false;}}
  for(auto&d:devs){
   bool input=d.backend==BackendKind::Asio
     ||d.id.startsWith("winmm-in:")||d.id.startsWith("wasapi-in:");
   if(!validDeviceIdIdentity(d,input))idReal=false;
   if((d.backend==BackendKind::WasapiShared
       ||d.backend==BackendKind::WasapiExclusive)
      &&!d.id.contains(".00000000}."))idReal=false;}
  check(U("Id synthetic dung dang danh sach that WinMM index so/WASAPI chung tien to"),idReal);}
 // Loc danh sach backend: sai kind/id rac/trung y het bi bo, trung
 // id khac noi dung giu de kiem mo ho, rate rac/trung bi bo.
 {std::vector<DeviceInfo> raw;
  auto add=[&](BackendKind b,const char*id,const char*name,int in,int out){
   DeviceInfo d;d.backend=b;d.id=id;d.name=name;
   d.inputChannels=in;d.outputChannels=out;raw.push_back(d);};
  add(BackendKind::WinMM,"winmm-in:0","Line (UMC204HD)",2,0);
  raw.back().identity="winmm:3409:4105:Line (UMC204HD)";
  raw.back().sampleRates={48000,48000,0,96000,999999};
  raw.push_back(raw.back()); // trung y het
  add(BackendKind::WinMM,"winmm-in:0","Line (Khac)",2,0); // trung id khac ten
  raw.back().identity="winmm:3409:4105:Line (Khac)";
  add(BackendKind::WasapiShared,"wasapi-in:{0.0.1.00000000}.{11111111-2222-3333-4444-555555555555}","Line",2,0); // sai kind
  add(BackendKind::WinMM,"winmm-in:01","Line",2,0); // index khong chuan
  add(BackendKind::WinMM,"winmm-in:2|Line","Line",2,0);
  add(BackendKind::WinMM,"wasapi-ex-in:{A}","Line",2,0);
  add(BackendKind::WinMM,"winmm-out:0","",0,2); // ten rong
  add(BackendKind::WinMM,"winmm-out:1","Speakers",0,-1); // kenh am
  auto clean=AudioEngine::sanitizeDeviceList(raw,BackendKind::WinMM);
  check(U("Loc danh sach: bo sai kind/id rac/trung y het, giu trung id khac noi dung"),
   clean.size()==2&&clean[0].sampleRates.size()==2
   &&clean[0].sampleRates[0]==48000&&clean[0].sampleRates[1]==96000
   &&clean[1].name=="Line (Khac)");
  // Ten/note dieu khien ve sinh thay vi an endpoint; rate phinh kep.
  std::vector<DeviceInfo> raw2;
  {DeviceInfo d;d.backend=BackendKind::WinMM;d.id="winmm-in:5";
   d.name="Line\n(UMC204HD)";d.note="ghi\tchu";
   d.inputChannels=2;d.identity="winmm:3409:4105:Line (UMC204HD)";
   for(int i=0;i<100;++i)d.sampleRates.push_back(8000+i*100);
   raw2.push_back(d);}
  auto clean2=AudioEngine::sanitizeDeviceList(raw2,BackendKind::WinMM);
  check(U("Loc danh sach: ten/note dieu khien ve sinh, rate ngoai mien san pham bo het"),
   clean2.size()==1&&!hasControlChar(clean2[0].name)
   &&!hasControlChar(clean2[0].note)
   &&clean2[0].sampleRates.empty()
   &&validDeclaredRates(clean2[0]));
  // C1/bidi/BOM trong ten/note ve sinh du mien AudioTypes J, khong
  // an endpoint; ten WinMM dai kep 32 (nhan case goc giu nguyen
  // van "kep 256" de doi chieu CI277); trung chi khac note khu;
  // ASIO ten rong lay suffix driver trong id.
  std::vector<DeviceInfo> raw3;
  {DeviceInfo d;d.backend=BackendKind::WinMM;d.id="winmm-in:6";
   d.name=juce::String::fromUTF8("Line\xc2\x85(UMC204HD)\xe2\x80\xae\xef\xbb\xbf");
   d.note=juce::String::fromUTF8("ghi\xe2\x81\xa6" "chu");
   d.inputChannels=2;d.identity="winmm:3409:4105:Line (UMC204HD)";
   raw3.push_back(d);
   DeviceInfo dup=d;dup.note="note khac";raw3.push_back(dup);
   DeviceInfo a;d=a;d.backend=BackendKind::Asio;d.id="asio:UMC204HD";
   d.name="";d.inputChannels=2;d.outputChannels=2;raw3.push_back(d);
   DeviceInfo big;d=big;d.backend=BackendKind::WinMM;d.id="winmm-in:7";
   d.name=juce::String::repeatedString("A",300);
   d.identity="winmm:1:2:"+juce::String::repeatedString("A",32);
   d.inputChannels=2;raw3.push_back(d);}
  auto clean3=AudioEngine::sanitizeDeviceList(raw3,BackendKind::WinMM);
  auto cleanAsio=AudioEngine::sanitizeDeviceList(raw3,BackendKind::Asio);
  check(U("Loc danh sach: C1/bidi/BOM ve sinh, kep 256, trung khac note khu, ASIO ten tu id"),
   clean3.size()==2&&!hasControlChar(clean3[0].name)
   &&!hasControlChar(clean3[0].note)
   &&clean3[1].name.length()==32
   &&cleanAsio.size()==1&&cleanAsio[0].name=="UMC204HD");
  // Vong K: rate ngoai ASIO chi san pham, ASIO giu rate driver kep
  // 64 + sap xep chuan hoa trung khac thu tu; ten tho qua dai/kenh
  // khung bi bo truoc khi quet.
  std::vector<DeviceInfo> raw4;
  {DeviceInfo d;d.backend=BackendKind::WinMM;d.id="winmm-in:8";
   d.name="Line (UMC204HD)";d.inputChannels=2;
   d.identity="winmm:3409:4105:Line (UMC204HD)";
   d.sampleRates={22050,48000,88200,44100};raw4.push_back(d);
   DeviceInfo dup=d;dup.sampleRates={44100,48000};raw4.push_back(dup);
   DeviceInfo a;a.backend=BackendKind::Asio;a.id="asio:UMC204HD";
   a.name="UMC204HD";a.inputChannels=2;a.outputChannels=2;
   for(int i=0;i<100;++i)a.sampleRates.push_back(192000-i*1000);
   raw4.push_back(a);
   DeviceInfo big=raw4[0];big.id="winmm-in:9";
   big.name=juce::String::repeatedString("A",5000);
   big.identity="winmm:3409:4105:"+juce::String::repeatedString("A",32);
   raw4.push_back(big);
   DeviceInfo ch=raw4[0];ch.id="winmm-in:10";ch.inputChannels=65;
   raw4.push_back(ch);}
  auto clean4=AudioEngine::sanitizeDeviceList(raw4,BackendKind::WinMM);
  auto clean4a=AudioEngine::sanitizeDeviceList(raw4,BackendKind::Asio);
  check(U("Loc danh sach K: rate san pham chuan hoa, ASIO kep 64, ten khung kep, kenh khung bo"),
   clean4.size()==2&&clean4[1].name.length()==32
   &&clean4[0].sampleRates.size()==2
   &&clean4[0].sampleRates[0]==44100&&clean4[0].sampleRates[1]==48000
   &&validDeclaredRates(clean4[0])
   &&clean4a.size()==1&&clean4a[0].sampleRates.size()==64
   &&clean4a[0].sampleRates[0]<clean4a[0].sampleRates[63]
   &&validDeclaredRates(clean4a[0]));
  // Vong L: zero-width/word-joiner/tach dong trong ten/note ve
  // sinh du mien AudioTypes L (khong an endpoint); danh sach rate
  // khung quet co tran, khong an endpoint (vong N).
  std::vector<DeviceInfo> raw5;
  {DeviceInfo d;d.backend=BackendKind::WinMM;d.id="winmm-in:11";
   d.name=juce::String::fromUTF8("Line\xe2\x80\x8b(UMC204HD)\xe2\x81\xa0");
   d.note=juce::String::fromUTF8("ghi\xe2\x80\xa8" "chu\xe2\x80\xa9");
   d.inputChannels=2;d.identity="winmm:3409:4105:Line (UMC204HD)";
   raw5.push_back(d);
   DeviceInfo big=d;big.id="winmm-in:12";
   big.sampleRates.assign(5000,48000);raw5.push_back(big);}
  auto clean5=AudioEngine::sanitizeDeviceList(raw5,BackendKind::WinMM);
  check(U("Loc danh sach L/N: zero-width ve sinh, rate khung khong an endpoint"),
   clean5.size()==2&&!hasControlChar(clean5[0].name)
   &&!hasControlChar(clean5[0].note)
   &&clean5[0].name.contains("UMC204HD")
   &&clean5[1].sampleRates.size()==1
   &&clean5[1].sampleRates[0]==48000);}
 // Vong M: ten WinMM khung kep 32/note kep 256 khong an endpoint;
 // trung khac
 // note giu note co thong tin; ASIO nhieu rate thap van giu 48k.
 {std::vector<DeviceInfo> raw6;
  DeviceInfo d;d.backend=BackendKind::WinMM;d.id="winmm-in:13";
  d.name=juce::String::repeatedString("B",5000);
  d.note=juce::String::repeatedString("n",5000);
  d.inputChannels=2;
  d.identity="winmm:3409:4105:"+juce::String::repeatedString("B",32);
  raw6.push_back(d);
  DeviceInfo e;d=e;d.backend=BackendKind::WinMM;d.id="winmm-in:14";
  d.name="Line (UMC204HD)";d.inputChannels=2;
  d.identity="winmm:3409:4105:Line (UMC204HD)";raw6.push_back(d);
  DeviceInfo dup=d;dup.note="capture mix >2 can ASIO";raw6.push_back(dup);
  DeviceInfo a;a.backend=BackendKind::Asio;a.id="asio:UMC204HD";
  a.name="UMC204HD";a.inputChannels=2;a.outputChannels=2;
  for(int i=0;i<100;++i)a.sampleRates.push_back(8000+i*100);
  a.sampleRates.push_back(48000);raw6.push_back(a);
  auto clean6=AudioEngine::sanitizeDeviceList(raw6,BackendKind::WinMM);
  auto clean6a=AudioEngine::sanitizeDeviceList(raw6,BackendKind::Asio);
  check(U("Loc danh sach M: ten/note khung kep, trung giu note, ASIO giu rate san pham"),
   clean6.size()==2&&clean6[0].name.length()==32
   &&clean6[0].note.length()==256
   &&clean6[1].note.contains("ASIO")
   &&clean6a.size()==1&&clean6a[0].sampleRates.size()==64
   &&std::find(clean6a[0].sampleRates.begin(),
               clean6a[0].sampleRates.end(),48000)
        !=clean6a[0].sampleRates.end()
   &&validDeclaredRates(clean6a[0]));}
 // Generator state giu nguyen qua open hong (restore khong reset)
 {auto gOwned=std::make_unique<AudioEngine>(); AudioEngine& g=*gOwned;g.streamRunning=true;g.setGenerator(2,1234.0,-30.0);g.setPinkEnabled(true,-30.0);
  g.setGeneratorOutputMask(1);g.setOutputTrimDb(0,-3.0);g.setLoopbackEnabled(true);
  StreamConfig bad4;bad4.input=devs[0];bad4.output=devs[3];
  bool failed=g.open(bad4).failed();
  check(U("Open hỏng giữ nguyên Generator/Pink/trim/loopback"),
   failed&&g.generatorType()==2&&g.generatorFreq()==1234.0
   &&g.pinkEnabled()&&g.pinkLevelDbfs()==-30.0&&g.generatorOutputMask()==1
   &&g.outputTrimDb(0)==-3.0&&g.loopbackEnabled());}
 // levelCappedByCrest wrapper: Pink crest 14 tran RMS -14,1.
 {auto cOwned=std::make_unique<AudioEngine>(); AudioEngine& c=*cOwned;
  c.setGenerator(0,1000.0,-48.0);
  check(U("Crest capped: Pink -48 khong kep"),!c.levelCappedByCrest());
  c.setGenerator(0,1000.0,-14.1);
  check(U("Crest capped: Pink dung tran -14,1 khong kep"),!c.levelCappedByCrest());
  c.setGenerator(0,1000.0,0.0);
  check(U("Crest capped: Pink yeu cau 0 kep RMS -14,1"),
   c.levelCappedByCrest()&&std::abs(c.generatorLevelDb()+14.1)<0.01);
  c.setGenerator(3,1000.0,0.0); // Vuong crest 0 tran -0,1
  check(U("Crest capped: Vuong yeu cau 0 kep RMS -0,1"),
   c.levelCappedByCrest()&&std::abs(c.generatorLevelDb()+0.1)<0.01);
  c.setGeneratorLevel(-48.0);
  check(U("Crest capped: ha muc -48 het kep"),!c.levelCappedByCrest());}
 // Validate stream config day du truoc khi dong thiet bi cu
 {StreamConfig good;good.input=devs[0];good.output=devs[1];
  check(U("Validate cặp WinMM đúng qua"),validateStreamConfig(good,devs).isEmpty());
  StreamConfig c=good;c.bufferFrames=500;
  check(U("Validate buffer không lũy thừa 2 bị chặn"),validateStreamConfig(c,devs).isNotEmpty());
  c=good;c.bufferFrames=32;
  check(U("Validate buffer quá nhỏ bị chặn"),validateStreamConfig(c,devs).isNotEmpty());
  c=good;c.input.sampleRates={44100};
  check(U("Validate rate thu không hỗ trợ bị chặn"),validateStreamConfig(c,{}).isNotEmpty());
  c=good;c.output.sampleRates={96000};
  check(U("Validate rate phát không hỗ trợ bị chặn"),validateStreamConfig(c,{}).isNotEmpty());
  c=good;c.input.inputChannels=0;
  check(U("Validate thu 0 kênh bị chặn"),validateStreamConfig(c,{}).isNotEmpty());
  c=good;c.output.outputChannels=0;
  check(U("Validate phát 0 kênh bị chặn"),validateStreamConfig(c,{}).isNotEmpty());
  c=good;c.output=c.input;
  check(U("Validate thu=phát cùng endpoint bị chặn"),validateStreamConfig(c,{}).isNotEmpty());
  StreamConfig asio;asio.input=devs[4];asio.output=devs[4];
  check(U("Validate ASIO cùng id qua"),validateStreamConfig(asio,devs).isEmpty());
  asio.output.id="asio:Khac";
  check(U("Validate ASIO khác id bị chặn"),validateStreamConfig(asio,{}).isNotEmpty());
  asio.input.id="asio:";asio.output.id="asio:";
  check(U("Validate ASIO id rỗng bị chặn"),validateStreamConfig(asio,{}).isNotEmpty());
  // Danh sach that: trung id = mo ho, rate trong danh sach khong khop
  auto dup=devs;dup.push_back(devs[0]);
  check(U("Validate trùng id trong danh sách bị chặn"),
        validateStreamConfig(good,dup).isNotEmpty());
  auto rated=devs;rated[0].sampleRates={44100};
  check(U("Validate rate không khớp danh sách thật bị chặn"),
        validateStreamConfig(good,rated).isNotEmpty());
  check(U("Validate cặp mơ hồ XS bị chặn"),
        validateStreamConfig(StreamConfig{devs[7],devs[8],48000,512},devs).isNotEmpty());}
 // TF hop-gate truc tiep: compute khong mau moi khong doi average
 {TFEngine e;e.prepare(48000);
  std::vector<float> mea(16384),ref(16384);uint32_t s=99;
  for(int i=0;i<16384;++i){s=s*1664525u+1013904223u;
   ref[(size_t)i]=((s>>8)&0xffff)/32768.0f-1.0f;mea[(size_t)i]=ref[(size_t)i]*0.5f;}
  e.push(mea.data(),ref.data(),8192);
  auto f1=e.compute(6,0,16);uint64_t u1=e.averageUpdateCount();
  auto f2=e.compute(6,0,16);
  // 1 update depth16 chua du trung binh hieu dung: coherence NaN
  // (khong bia 100%), va NaN!=NaN nen so sanh phai NaN-aware.
  auto sameCoh=[](const std::vector<double>& a,
                  const std::vector<double>& b){
   if(a.size()!=b.size())return false;
   for(size_t i=0;i<a.size();++i)
    if(a[i]!=b[i]&&!(std::isnan(a[i])&&std::isnan(b[i])))return false;
   return true;};
  bool cohNan=true;
  for(double c:f1.coherence)if(std::isfinite(c))cohNan=false;
  check(U("TF compute không mẫu mới giữ nguyên mag/coh"),
        f1.valid&&cohNan&&f2.magDb==f1.magDb
        &&sameCoh(f2.coherence,f1.coherence)
        &&e.averageUpdateCount()==u1);
  e.push(mea.data(),ref.data(),1024);
  auto f3=e.compute(6,0,16);
  check(U("TF thêm <hop mẫu vẫn giữ nguyên average"),
        f3.magDb==f1.magDb&&e.averageUpdateCount()==u1);
  e.push(mea.data()+1024,ref.data()+1024,TFEngine::hopSize-1024);
  e.compute(6,0,16);
  check(U("TF đủ hop mẫu mới mới cập nhật average"),
        e.averageUpdateCount()==u1+1);
  check(U("TF golden hop-gate PASS"),
        eng.tfGolden().contains("hop-gate PASS"));}
 // Mono + timestamp + Generator cuc tri qua process() that
 {auto mOwned=std::make_unique<AudioEngine>(); AudioEngine& m=*mOwned;m.setActiveEngineCounts(1,1);
  const int n=8192;std::vector<float> in(n),outL(n),outR(n);
  for(int i=0;i<n;++i)in[(size_t)i]=(float)(0.1*std::sin(i*0.13));
  // Mono: backend bao 1 kenh, inR trung con tro inL (nhan doi cu)
  m.process(in.data(),in.data(),outL.data(),outR.data(),n,0.0,1);
  auto scope=m.scopePair();bool rZero=true;
  for(float v:scope.second)if(v!=0.0f)rZero=false;
  check(U("Mono: meter R=0, polarity 0, scope R im lặng"),
        m.inputIsMono()&&m.meters().inPeakR.load()==0
        &&m.meters().inRmsR.load()==0&&m.polarityCorrelation()==0&&rZero);
  check(U("Mono: TF invalid, không Mag/Coh giả"),!m.tf(0).valid&&!m.tfUsable(0));
  TFFrame mag,phase;m.tfPair(0,mag,phase);
  check(U("Mono: TF pair invalid"),!mag.valid&&!phase.valid);
  check(U("Mono: analyzer không phân tích giả"),!m.analyzeLoopback().valid);
  m.streamRunning=true;
  check(U("Mono: Spectrum vẫn chạy khi live"),m.spectrum(6,0).valid&&m.spectrumLive(0));
  m.setChannelUseMask8(0,3);
  check(U("Mono: bỏ tick Use specChan thì Spectrum đóng băng invalid"),!m.spectrum(6,0).valid&&!m.feedbackSpectrum(0).valid);
  m.setChannelUseMask8(3,3);m.streamRunning=false;
  check(U("Mono: Stop thì Spectrum frame cũ invalid"),!m.spectrum(6,0).valid);
  check(U("Mono: LiveIR invalid"),!m.liveIr(0).valid);
  {std::vector<float> ml(4800,0.25f),mx(4800),my(4800);
   const float* mi[1]={ml.data()};
   m.processMulti(mi,1,mx.data(),my.data(),4800,(8192-4800)/48000.0);
   check(U("Mono processMulti: meter L song, R=0"),
    m.meters().inPeakL.load()>0.2f&&m.meters().inPeakR.load()==0
    &&m.meters().inRmsL.load()>0.2f);}
  // Timestamp don dieu dung nhip: khong xrun; lui/nhay/NaN: xrun
  uint64_t x0=m.timestampXruns();
  m.process(in.data(),in.data(),outL.data(),outR.data(),512,8192.0/48000,1);
  check(U("Timestamp đúng nhịp không xrun"),m.timestampXruns()==x0);
  m.process(in.data(),in.data(),outL.data(),outR.data(),512,0.0,1);
  check(U("Timestamp lùi bị đếm xrun"),m.timestampXruns()==x0+1);
  m.process(in.data(),in.data(),outL.data(),outR.data(),512,100.0,1);
  check(U("Timestamp nhảy lớn bị đếm xrun, audio vẫn xử lý"),
        m.timestampXruns()==x0+2&&m.meters().frames.load()>0);
  m.process(in.data(),in.data(),outL.data(),outR.data(),512,
            std::numeric_limits<double>::quiet_NaN(),1);
  check(U("Timestamp NaN bị đếm xrun"),m.timestampXruns()==x0+3);}
 {auto stOwned=std::make_unique<AudioEngine>(); AudioEngine& st=*stOwned;st.setActiveEngineCounts(1,1);
  st.config.input.inputChannels=2;st.syncConfigMirror(); // khai stereo + callback stereo
  const int n=8192;std::vector<float> l(n),r(n),outL(n),outR(n);
  uint32_t s=7;for(int i=0;i<n;++i){s=s*1664525u+1013904223u;
   r[(size_t)i]=((s>>8)&0xffff)/32768.0f-1.0f;l[(size_t)i]=r[(size_t)i]*0.5f;}
  st.tfSettings[0].meaCh=0;st.tfSettings[0].refCh=0; // Mea==Ref
  st.process(l.data(),r.data(),outL.data(),outR.data(),n,0.0,2);
  check(U("Stereo Mea==Ref: TF invalid, không nhận dữ liệu giả"),
        !st.inputIsMono()&&!st.tfUsable(0)&&!st.tf(0).valid);
  st.tfSettings[0].refCh=1; st.streamRunning=true;
  st.process(l.data(),r.data(),outL.data(),outR.data(),n,n/48000.0,2);
  check(U("Stereo Mea!=Ref dang chay: TF hợp lệ"),st.tfUsable(0)&&st.tf(0).valid);
  st.streamRunning=false;
  check(U("Stop: TF cu khong usable, khong ve nhu live"),
        !st.tfUsable(0)&&!st.tf(0).valid&&!st.liveIr(0).valid);
  st.streamRunning=true; st.setChannelUse(true,false,true,true);
  check(U("Bo tick Use Ref: TF khong usable"),!st.tfUsable(0));
  st.setChannelUse(true,true,false,true);
  std::vector<float> zi(n,0),zoL(n),zoR(n);
  st.setGenerator(2,1000,-20);st.setPinkEnabled(true,-20);
  for(int b=0;b<20;++b)st.process(zi.data(),zi.data(),zoL.data(),zoR.data(),512,b*512/48000.0,2);
  double pkL=0,pkR=0;for(int i=0;i<512;++i){pkL=std::max(pkL,(double)std::abs(zoL[i]));pkR=std::max(pkR,(double)std::abs(zoR[i]));}
  check(U("Bo tick Use Output L: L im, R co tieng"),pkL<1e-4&&pkR>0.01);
  st.setPinkEnabled(false,-48);st.setGenerator(0,1000,-20);
  check(U("Doi loai Generator sau tat khong tu bat"),!st.pinkEnabled()&&!st.gen.on.load());}
 {auto gOwned=std::make_unique<AudioEngine>(); AudioEngine& g=*gOwned;const double nan=std::numeric_limits<double>::quiet_NaN();
  const double inf=std::numeric_limits<double>::infinity();
  g.setGenerator(99,inf,100);
  check(U("setGenerator kẹp type/freq/level cực trị"),
        g.generatorType()==7&&g.generatorFreq()==1000&&g.generatorRequestedLevelDb()==0&&std::abs(g.generatorLevelDb()+4.8)<0.01);
  g.setGenerator(-5,nan,-100);
  check(U("setGenerator kẹp type âm/freq NaN/level thấp"),
        g.generatorType()==0&&g.generatorFreq()==1000&&g.generatorLevelDb()==-60);
  g.streamRunning=true;g.setPinkEnabled(true,nan);
  check(U("setPink NaN về -48"),g.pinkLevelDbfs()==-48&&g.generatorLevelDb()==-48);
  g.setOutputTrimDb(0,nan);g.setOutputTrimDb(1,inf);
  check(U("Trim NaN về 0, inf/24 kẹp +12, -inf kẹp -60"),
        g.outputTrimDb(0)==0&&g.outputTrimDb(1)==12
        &&clampTrimDb(24)==12&&clampTrimDb(-inf)==-60);
  // WAV qua AudioEngine + doi giua luc phat khong race/crash
  g.setGenerator(5,1000,-20);
  std::vector<float> w(4800,0.25f);w[3]=std::numeric_limits<float>::quiet_NaN();
  g.setWav(w,nan);
  std::vector<float> in(512,0),oL(512),oR(512);bool fin=true;
  for(int b=0;b<20;++b){if(b==10)g.setWav(std::vector<float>(2400,0.5f),48000);
   g.process(in.data(),in.data(),oL.data(),oR.data(),512,b*512/48000.0,1);
   for(float v:oL)fin=fin&&std::isfinite(v);}
  check(U("WAV đổi giữa lúc phát qua process hữu hạn"),fin);
  // Sweep da tu tat: process khong duoc bat lai
  g.setGenerator(4,1000,-20);g.setPinkEnabled(true,-20);
  // Mo phong dung Generator::next khi sweep xong: tat + done +
  // epoch cua luot phat hien tai (thieu epoch thi timer cu/moi
  // khong phan biet duoc, sweepFinished phai tu choi).
  g.gen.on=false;g.gen.sweepDoneEpoch=g.gen.epoch.load();
  g.gen.sweepDone=true;
  for(int b=0;b<10;++b)
   g.process(in.data(),in.data(),oL.data(),oR.data(),512,1.0+b*512/48000.0,1);
  check(U("Sweep đã tắt không bị process bật lại"),
        !g.gen.on.load()&&g.sweepFinished()&&!g.sweepFinished());
  // Bam Phat lai sau sweep xong: reset + chay lai
  g.gen.sweepDone=true;g.setPinkEnabled(true,-20);
  check(U("Phát lại sau sweep xong reset sweepDone"),
        g.gen.on.load()&&!g.gen.sweepDone.load());
  // Sweep xong +/- (API level) khong tu phat; Play moi truoc timer thi
  // sweepFinished epoch cu khong tat luot moi.
  g.gen.on=false;g.gen.sweepDone=true;g.gen.sweepDoneEpoch=g.generatorEpoch();
  g.setGeneratorLevel(-10);
  check(U("Sweep xong doi muc khong tu phat lai"),
        !g.gen.on.load()&&!g.pinkEnabled()&&g.generatorLevelDb()==-10
        &&g.pinkLevelDbfs()==-10);
  g.setPinkEnabled(true,-10); // Play lai truoc khi timer xu ly done cu
  check(U("Play moi sau sweep: timer epoch cu khong tat"),
        g.gen.on.load()&&g.pinkEnabled()&&!g.sweepFinished());
  g.gen.on=false;g.gen.sweepDone=true;g.gen.sweepDoneEpoch=g.generatorEpoch();
  check(U("Sweep xong dung epoch bao mot lan"),
        g.sweepFinished()&&!g.sweepFinished()&&!g.pinkEnabled());
  // Snapshot API: setGenerator khi tat dong bo pinkDb/gen level/editor
  g.setGenerator(0,1000,0);
  check(U("Snapshot Pink yeu cau 0, RMS that -14.1 (crest Stage5 successor 14dB), khong tu phat"),
        g.generatorRequestedLevelDb()==0
        &&std::abs(g.generatorLevelDb()+14.1)<0.01
        &&g.pinkLevelDbfs()==g.generatorLevelDb()&&!g.pinkEnabled());
  g.setGenerator(2,1000,0);
  check(U("Sine yeu cau 0 RMS that -3.11"),
        g.generatorRequestedLevelDb()==0&&std::abs(g.generatorLevelDb()+3.11)<0.01);
  { // Nap WAV crest thap khi dang phat khong tu tang RMS; Play moi go hold
   g.setGenerator(0,1000,-30);g.setPinkEnabled(true,-30);
   double before=g.generatorLevelDb();
   g.setWav(std::vector<float>(4800,0.25f),48000);g.setGenerator(5,1000,0);
   check(U("Nap WAV dang phat giu tran RMS phien, khong tu tang"),
         g.generatorRequestedLevelDb()==0&&g.generatorLevelDb()<=before+0.01);
   g.setPinkEnabled(false,0);g.setPinkEnabled(true,0);
   check(U("Play moi go hold WAV, RMS theo crest file"),
         std::abs(g.generatorLevelDb()+0.1)<0.01);
   std::vector<float> imp(1000000,0.0f);imp[0]=1.0f;
   g.setPinkEnabled(false,0);g.setWav(imp,48000);g.setGenerator(5,1000,0);
   check(U("WAV crest 60 qua engine: RMS/nhan -60.1 khong kep 24"),
         g.generatorCrestDb()>59&&std::abs(g.generatorLevelDb()+60.1)<0.05);}
  { // Hold WAV: chinh tay tang dan di theo tung buoc, cho canh bao
    // giu nguyen, Pink -24 xac nhan go hold dung -24.
   auto hOwned=std::make_unique<AudioEngine>(); AudioEngine& h=*hOwned;h.config.input.inputChannels=2;h.syncConfigMirror();h.setActiveEngineCounts(1,1);h.streamRunning=true;
   h.setGenerator(0,1000,-30);h.setPinkEnabled(true,-30);
   h.setWav(std::vector<float>(4800,0.25f),48000);h.setGenerator(5,1000,0);
   bool held=h.generatorHoldActive()&&std::abs(h.generatorLevelDb()+30)<0.01;
   h.setGeneratorLevel(-29);bool step1=std::abs(h.generatorLevelDb()+29)<0.01;
   h.setGeneratorLevel(-28);bool step2=std::abs(h.generatorLevelDb()+28)<0.01;
   h.setGenerator(5,1000,-10,true); // cho canh bao: giu RMS cu
   bool keep=std::abs(h.generatorLevelDb()+28)<0.01;
   check(U("Hold WAV tang dan theo muc tay, cho canh bao giu nguyen"),
         held&&step1&&step2&&keep);
   h.setGeneratorAndReleaseHold(0,1000,-24);h.setPinkEnabled(true,-24);
   check(U("Pink -24 xac nhan go hold WAV, RMS dung -24"),
         !h.generatorHoldActive()&&std::abs(h.generatorLevelDb()+24)<0.01);
   h.setGenerator(1,1000,0);
   check(U("White yeu cau 0 crest 4.77 RMS -4.87 engine khop callback"),
         std::abs(h.generatorCrestDb()-4.77)<0.01
         &&std::abs(h.generatorLevelDb()+4.87)<0.01);
   // WAV crest thap qua process that: RMS -0.1, khong -12.1 callback
   h.setPinkEnabled(false,0);h.setWav(std::vector<float>(4800,0.25f),48000);
   h.setGenerator(5,1000,0);h.setPinkEnabled(true,0);
   std::vector<float> zi(512,0),zoL(512),zoR(512);double e=0;long cnt=0;
   for(int b=0;b<100;++b){h.process(zi.data(),zi.data(),zoL.data(),zoR.data(),
     512,b*512/48000.0,2);
     if(b>=50)for(int i=0;i<512;++i){e+=(double)zoL[(size_t)i]*zoL[(size_t)i];++cnt;}}
   check(U("WAV crest 0 qua process RMS -0.1 khop nhan"),
         std::abs(h.generatorLevelDb()+0.1)<0.01
         &&std::abs(10*std::log10(e/juce::jmax(1L,cnt))+0.1)<0.5);
   // Electro v9: phat WAV crest cao, tat (fade chua chay callback
   // tiep = callback dung/audible treo), nap WAV crest thap yeu cau
   // 0: crest canh bao phai la dich thap de Play canh bao lai, ke
   // ca crest Trim con max cached cao.
   { std::vector<float> imp(4800,0.01f);imp[0]=1.0f;
     h.setPinkEnabled(false,0);h.setWav(imp,48000);
     h.setGenerator(5,1000,-20);h.setPinkEnabled(true,-20);
     for(int b=0;b<20;++b)h.process(zi.data(),zi.data(),zoL.data(),zoR.data(),
       512,b*512/48000.0,2);
     double cachedHi=h.generatorActiveCrestDb();
     h.setPinkEnabled(false,-20); // tat, khong process fade tiep
     h.setWav(std::vector<float>(4800,0.25f),48000);
     h.setGenerator(5,1000,0);
     h.gen.audibleAtomic.store(true); // mo phong con fade ban cu
     check(U("Play lai fade/callback dung canh bao crest dich thap, khong an cached cao"),
           cachedHi>30&&h.generatorTrimCrestDbForType(5)>30
           &&h.generatorWarningCrestDbForType(5)<0.01
           &&genNeedsWarningCrest(0,5,h.generatorWarningCrestDbForType(5),0)
           &&!genConfirmedAllows(0,5,h.generatorWarningCrestDbForType(5),0,-12.1,-1e9)); }
   // Electro v10 qua process that: phat WAV crest cao yeu cau 0
   // (RMS ~-35), tang Trim tho +12 (hieu dung ~0), nap WAV crest
   // thap: dau ra RMS process phai giu ~-35, khong nhay -11.
   { std::vector<float> imp(4800,0.01f);imp[0]=1.0f;
     h.setPinkEnabled(false,0);h.setWav(imp,48000);
     h.setGenerator(5,1000,0);h.setPinkEnabled(true,0);
     h.setOutputTrimDb(0,12);h.setOutputTrimDb(1,12);
     for(int b=0;b<20;++b)h.process(zi.data(),zi.data(),zoL.data(),zoR.data(),
       512,b*512/48000.0,2);
     double rmsHi=h.generatorLevelDb();
     h.setWav(std::vector<float>(4800,0.25f),48000);
     h.setGenerator(5,1000,0,true); // cho canh bao: giu phien cu
     e=0;cnt=0;
     for(int b=0;b<100;++b){h.process(zi.data(),zi.data(),zoL.data(),zoR.data(),
       512,b*512/48000.0,2);
       if(b>=50)for(int i=0;i<512;++i){e+=(double)zoL[(size_t)i]*zoL[(size_t)i];++cnt;}}
     double outRms=10*std::log10(e/juce::jmax(1L,cnt));
     check(U("Hold output la RMS sau Trim hieu dung"),std::abs(h.generatorHoldOutputDb()-rmsHi)<1.0&&std::abs(h.generatorEffectiveTrimDb(12))<1.0);
     check(U("Trim +12 crest cao chuyen WAV crest thap dau ra giu hold, khong nhay"),
           rmsHi<-30&&h.generatorHoldOutputDb()<1e8
           &&outRms<rmsHi+1.0&&outRms>-60);
     h.setOutputTrimDb(0,0);h.setOutputTrimDb(1,0);} }
  g.stop();
  check(U("Stop ep tat Generator, giu muc yeu cau"),
        !g.pinkEnabled()&&!g.gen.on.load()&&g.generatorRequestedLevelDb()==0);}
 { // Nguyen 28/12: -3 tat/bat lai khong roi ve -48; +/- lien tuc
   auto gOwned=std::make_unique<AudioEngine>(); AudioEngine& g=*gOwned;g.config.input.inputChannels=2;g.syncConfigMirror();g.setActiveEngineCounts(1,1);g.streamRunning=true;
   g.setGenerator(2,1000,-3);g.setPinkEnabled(true,-3);
   const int n=512;std::vector<float> in(n,0),oL(n),oR(n);
   auto rmsBlocks=[&](int blocks){double e=0;long cnt=0;
     for(int b=0;b<blocks;++b){g.process(in.data(),in.data(),oL.data(),oR.data(),n,b*n/48000.0,2);
       for(int i=0;i<n;++i){e+=(double)oL[(size_t)i]*oL[(size_t)i];++cnt;}}
     return 10*std::log10(e/juce::jmax(1L,cnt));};
   rmsBlocks(20);
   double rmsOn=rmsBlocks(50);
   check(U("Generator -3 qua process dung RMS -3"),std::abs(rmsOn+3)<1.0);
   g.setPinkEnabled(false,-48); // duong tat cu truyen -48
   // Muc YEU CAU giu -3; RMS that Sine bi tran crest -3,11
   // (peak -0,1 dBFS, nhu Sine yeu cau 0 o tren), khong ve -48.
   check(U("Tat Generator khong ghi de muc -3 thanh -48"),
         !g.pinkEnabled()&&g.generatorRequestedLevelDb()==-3
         &&std::abs(g.pinkLevelDbfs()+3.11)<0.01
         &&std::abs(g.generatorLevelDb()+3.11)<0.01);
   rmsBlocks(20); // fade tat
   g.setPinkEnabled(true,g.generatorRequestedLevelDb()); // bat lai muc da giu
   rmsBlocks(10);
   double rmsBack=rmsBlocks(50);
   check(U("Bat lai Generator -3 dung RMS, khong nho nhu -48"),
         std::abs(rmsBack+3)<1.0);
   bool cont=true;double prevRms=rmsBack;
   for(double lv=-4;lv>=-8;lv-=1){g.setPinkEnabled(true,lv);rmsBlocks(5);
     double r=rmsBlocks(25);cont=cont&&std::abs(r-lv)<1.2&&r<prevRms+0.3;prevRms=r;}
   check(U("Giam dB lien tuc khi dang phat dung muc tung buoc"),cont);}
 // Listed != cfg bi chan (kenh/ten/identity), du id trung
 {StreamConfig good;good.input=devs[0];good.output=devs[1];
  StreamConfig c=good;c.input.inputChannels=1;
  check(U("Validate khai mono, danh sách stereo bị chặn"),
        validateStreamConfig(c,devs).isNotEmpty());
  c=good;c.output.outputChannels=1;
  check(U("Validate khai phát mono, danh sách stereo bị chặn"),
        validateStreamConfig(c,devs).isNotEmpty());
  c=good;c.input.outputChannels=2;
  check(U("Validate kênh chéo khai sai bị chặn"),
        validateStreamConfig(c,devs).isNotEmpty());
  c=good;c.input.name="Line (Khac)";
  check(U("Validate tên khai khác danh sách bị chặn"),
        validateStreamConfig(c,devs).isNotEmpty());
  auto listed=devs;listed[0].identity="winmm:3409:4106:Line (UMC204HD 192k)";
  listed[1].identity="winmm:3409:4106:Speakers (UMC204HD 192k)";
  check(U("Validate identity danh sách khác cfg bị chặn"),
        validateStreamConfig(good,listed).isNotEmpty());
  c=good;c.input.identity=listed[0].identity;
  c.output.identity=listed[1].identity;
  check(U("Validate identity khớp danh sách qua"),
        validateStreamConfig(c,listed).isEmpty());}
 // Khai mono ma callback bao stereo (nhan doi): van mono that
 {auto mOwned=std::make_unique<AudioEngine>(); AudioEngine& m=*mOwned;m.setActiveEngineCounts(1,1);
  m.config.input.inputChannels=1;m.syncConfigMirror();
  const int n=8192;std::vector<float> l(n),r(n),oL(n),oR(n);
  for(int i=0;i<n;++i){l[(size_t)i]=(float)(0.2*std::sin(i*0.11));
   r[(size_t)i]=l[(size_t)i];} // R nhan doi L nhu WASAPI mono->stereo
  m.process(l.data(),r.data(),oL.data(),oR.data(),n,0.0,2);
  auto scope=m.scopePair();bool rZero=true;
  for(float v:scope.second)if(v!=0.0f)rZero=false;
  check(U("Khai mono + callback stereo: mono, R=0, TF invalid"),
        m.inputIsMono()&&m.inputChannelsActual()==1
        &&m.meters().inPeakR.load()==0&&m.polarityCorrelation()==0
        &&rZero&&!m.tfUsable(0)&&!m.tf(0).valid
        &&!m.analyzeLoopback().valid);
  m.streamRunning=true;
  check(U("Khai mono + callback stereo: Spectrum vẫn chạy khi live"),
        m.spectrum(6,0).valid);
  // Khai stereo ma callback mono: cung mono
  auto s2Owned=std::make_unique<AudioEngine>(); AudioEngine& s2=*s2Owned;s2.setActiveEngineCounts(1,1);
  s2.config.input.inputChannels=2;s2.syncConfigMirror();
  s2.process(l.data(),r.data(),oL.data(),oR.data(),n,0.0,1);
  check(U("Khai stereo + callback mono: mono, TF invalid"),
        s2.inputIsMono()&&s2.inputChannelsActual()==1&&!s2.tfUsable(0));}
 // Trim +12 qua muc: gioi han cuoi +/-0.99 sau trim, khong vo loa
 {auto gOwned=std::make_unique<AudioEngine>(); AudioEngine& g=*gOwned;g.config.input.inputChannels=2;g.syncConfigMirror();g.streamRunning=true;
  g.setGenerator(2,1000,-6);g.setPinkEnabled(true,-6);
  g.setGeneratorOutputMask(3);g.setOutputTrimDb(0,12);g.setOutputTrimDb(1,12);
  const int n=8192;std::vector<float> in(n,0),oL(n),oR(n);
  float peak=0;bool fin=true,limited=false;
  for(int b=0;b<20;++b){
   g.process(in.data(),in.data(),oL.data(),oR.data(),n,b*n/48000.0,1);
   for(int i=0;i<n;++i){fin=fin&&std::isfinite(oL[(size_t)i])
     &&std::isfinite(oR[(size_t)i]);
    peak=juce::jmax(peak,std::abs(oL[(size_t)i]));
    if(std::abs(oL[(size_t)i])>=0.989f)limited=true;}}
  check(U("Trim +12 tran crest: peak duoi tran, khong dua limiter xen"),
        fin&&peak<=0.99f&&!limited&&g.meters().outPeakL.load()<=0.99f);}
 // Sanitize: vao NaN/inf + trim cuc tri khong lam hong meter/scope/ra
 {auto gOwned=std::make_unique<AudioEngine>(); AudioEngine& g=*gOwned;g.config.input.inputChannels=2;g.syncConfigMirror();g.setActiveEngineCounts(1,1);g.streamRunning=true;
  g.setGenerator(2,1000,-20);g.setPinkEnabled(true,-20);
  g.setOutputTrimDb(0,12);g.setOutputTrimDb(1,-24);
  const int n=8192;std::vector<float> l(n),r(n),oL(n),oR(n);
  const float nanf=std::numeric_limits<float>::quiet_NaN();
  const float inff=std::numeric_limits<float>::infinity();
  for(int i=0;i<n;++i){l[(size_t)i]=(float)(0.1*std::sin(i*0.13));
   r[(size_t)i]=(float)(0.1*std::cos(i*0.13));}
  l[8100]=nanf;l[8101]=inff;r[8102]=-inff;r[8103]=nanf;
  g.process(l.data(),r.data(),oL.data(),oR.data(),n,0.0,2);
  bool fin=std::isfinite(g.meters().inPeakL.load())
   &&std::isfinite(g.meters().inPeakR.load())
   &&std::isfinite(g.meters().inRmsL.load())
   &&std::isfinite(g.meters().inRmsR.load())
   &&std::isfinite(g.polarityCorrelation());
  for(int i=0;i<n;++i)fin=fin&&std::isfinite(oL[(size_t)i])
   &&std::isfinite(oR[(size_t)i])&&std::abs(oL[(size_t)i])<=0.99f
   &&std::abs(oR[(size_t)i])<=0.99f;
  auto scope=g.scopePair();
  for(float v:scope.first)fin=fin&&std::isfinite(v);
  for(float v:scope.second)fin=fin&&std::isfinite(v);
  check(U("Sanitize NaN/inf vào: meter/scope/ra hữu hạn, kẹp 0.99"),fin);
  check(U("Sanitize helper NaN/inf về 0, quá mức kẹp 0.99"),
        sanitizeSample(nanf)==0&&sanitizeSample(inff)==0
        &&limitSample(nanf)==0&&limitSample(inff)==0
        &&limitSample(15.0f)==0.99f&&limitSample(-15.0f)==-0.99f
        &&limitSample(0.5f)==0.5f);}
 // Liet ke that 3 cong: CI co the khong co soundcard, chi doi khong crash
 // va moi thiet bi liet ke deu dung backend/kenh; so luong ghi log de doi chieu.
 auto allDevs=eng.listAllDevices(); int counts[5]={0,0,0,0,0}; bool sane=true;
 for(auto&d:allDevs){if(!isKnownBackend(d.backend))sane=false;else counts[(int)d.backend]++;
  if(d.id.isEmpty()||d.name.isEmpty()||(d.inputChannels<=0&&d.outputChannels<=0))sane=false;}
 log+=U("INFO thiết bị WinMM=")+juce::String(counts[0])+" WASAPI Shared="+juce::String(counts[1])
     +" WASAPI Exclusive="+juce::String(counts[2])+" ASIO="+juce::String(counts[3])+"\n";
 check(U("Liệt kê WinMM/WASAPI/ASIO không crash, dữ liệu hợp lệ"),sane);
 {auto gOwned=std::make_unique<AudioEngine>();AudioEngine&g=*gOwned;
  g.config.pairStart=0;g.config.sampleRate=48000;g.config.input.inputChannels=2;g.syncConfigMirror();g.actualInputChannels=2;
  g.streamRunning=true;g.channelPresentMask=0xFF;g.setChannelUseMask8(0xFF,3);
  // Timestamp don dieu nhu backend that: dung lai 0,0 o block ke
  // la block cu ket thuc dung moc mau ke tiep, bi bo qua dung
  // chuan callback cu (fix260) chu khong phai block tuoi.
  double gTs=0.0;
  auto gNext=[&](int frames){double t=gTs;
   gTs+=(double)frames/48000.0;return t;};
  check(U("Ghi Mea/Ref bat dau"),g.startSweepRecord(0));
  std::vector<float> l(4800,0.1f),r(4800,0.2f),oL(4800),oR(4800);
  const float* ins[2]={l.data(),r.data()};
  g.processMulti(ins,2,oL.data(),oR.data(),4800,gNext(4800));
  auto rec=g.stopSweepRecord();
  check(U("Ghi Mea/Ref dung count/thu tu"),rec.count==4800&&rec.mea[0]==0.1f&&rec.ref[0]==0.2f&&!rec.valid);
  g.startSweepRecord(0);g.cancelSweepRecord();
  check(U("Ghi Mea/Ref huy xoa count"),g.stopSweepRecord().count==0);
  g.config.pairStart=5;check(U("Ghi Mea/Ref pairStart khong chan kenh tuyet doi"),g.startSweepRecord(0));g.cancelSweepRecord();g.config.pairStart=0;
  g.tfSettings[0].meaCh=2;g.tfSettings[0].refCh=3;g.actualInputChannels=4;g.channelPresentMask=0xF;g.setChannelUseMask8(0x0c,3);
  check(U("Ghi Mea3/Ref4 bat dau"),g.startSweepRecord(0));
  {std::vector<float> c0(4800,0.01f),c1(4800,0.02f),c2(4800,0.3f),c3(4800,0.4f),x(4800),y(4800);
   const float* ii[4]={c0.data(),c1.data(),c2.data(),c3.data()};
   g.processMulti(ii,4,x.data(),y.data(),4800,gNext(4800));auto rr=g.stopSweepRecord();
   check(U("Ghi Mea3/Ref4 dung In3/In4"),rr.count==4800&&rr.mea[0]==0.3f&&rr.ref[0]==0.4f);}
  g.actualInputChannels=3;check(U("Ghi kenh vuot actual tu choi"),!g.startSweepRecord(0));g.actualInputChannels=4;
  g.tfSettings[0].meaCh=8;check(U("Ghi kenh >7 tu choi"),!g.startSweepRecord(0));g.tfSettings[0].meaCh=2;
  g.setChannelUseMask8(0x04,3);check(U("Ghi Ref tat Use tu choi"),!g.startSweepRecord(0));
  g.tfSettings[0].meaCh=0;g.tfSettings[0].refCh=1;g.actualInputChannels=2;g.setChannelUseMask8(3,3);
  g.tfSettings[0].meaCh=1;g.tfSettings[0].refCh=1;check(U("Ghi Mea/Ref cung kenh tu choi"),!g.startSweepRecord(0));
  g.tfSettings[0].meaCh=1;g.tfSettings[0].refCh=0;g.setChannelUseMask8(3,3);
  check(U("Ghi Mea/Ref dao kenh bat dau"),g.startSweepRecord(0));
  {std::vector<float> a(480000,0.1f),b(480000,0.2f),x(480000),y(480000);const float* ii[2]={a.data(),b.data()};
   g.processMulti(ii,2,x.data(),y.data(),480000,gNext(480000));auto rr=g.stopSweepRecord();
   check(U("Ghi Mea/Ref du 10s valid dao dung"),rr.valid&&rr.count==480000&&rr.mea[0]==0.2f&&rr.ref[0]==0.1f);}
  g.tfSettings[0].meaCh=0;g.tfSettings[0].refCh=1;g.setChannelUseMask8(1,3);
  check(U("Ghi Mea/Ref tat Use tu choi"),!g.startSweepRecord(0));g.setChannelUseMask8(3,3);
  g.startSweepRecord(0);g.stop();check(U("Ghi Mea/Ref stop xoa count"),!g.sweepRecording()&&g.stopSweepRecord().count==0);
  g.streamRunning=true;g.channelPresentMask=0xFF;g.actualInputChannels=2;g.setChannelUseMask8(3,3);
  g.startSweepRecord(0);{std::vector<float> a(600000,0.1f),b(600000,0.0001f),x(600000),y(600000);a[575999]=0.3f;a[576000]=0.4f;const float* ii[2]={a.data(),b.data()};
   g.processMulti(ii,2,x.data(),y.data(),600000,gNext(600000));auto rr=g.stopSweepRecord();
   check(U("Ghi Mea/Ref tran 12s stale khong cat diem im lang"),rr.count==576000&&!rr.valid&&rr.stale&&rr.mea.back()==0.3f);}
  g.actualInputChannels=2;g.startSweepRecord(0);{std::vector<float> a(480000,0.00001f),b(480000,0.2f),x(480000),y(480000);const float* ii[2]={a.data(),b.data()};
   g.processMulti(ii,2,x.data(),y.data(),480000,gNext(480000));check(U("Ghi Mea yeu gate"),!g.stopSweepRecord().valid);}
  g.actualInputChannels=2;g.streamRunning=true;g.channelPresentMask=0xFF;g.startSweepRecord(0);g.close();check(U("Ghi Mea/Ref close xoa count"),!g.sweepRecording()&&g.stopSweepRecord().count==0);
  g.config.pairStart=6;g.actualInputChannels=4;g.tfSettings[0].meaCh=2;g.tfSettings[0].refCh=3;
  g.setChannelUseMask8(0x0c,3);g.streamRunning=true;g.seenCallback=true;g.channelPresentMask=0xF;
  check(U("TF tuyet doi usable du pairStart thieu cap L/R"),g.tfUsable(0));
  check(U("Status thieu cap L/R khong ket luan khong do TF"),
   g.status().contains(U("thiếu cặp L/R"))&&!g.status().contains(U("không đo TF")));
  check(U("Loopback thieu cap L/R khong ket luan TF"),
   g.analyzeLoopback().summary.contains(U("loopback cặp L/R"))&&!g.analyzeLoopback().summary.contains("/TF"));}

 // ---- Vong B tranche 2: AudioEngine muc re (B-M07) ----
 { // Play-before-Run + start hai lan + Unknown, backend gia
  struct FakeBackend:IAudioBackend{int starts=0;bool lost=false;
   BackendKind kind() const override{return BackendKind::WinMM;}
   std::vector<DeviceInfo> listDevices() override{return{};}
   juce::Result open(const StreamConfig&,AudioCallback) override{return juce::Result::ok();}
   juce::Result start() override{++starts;return juce::Result::ok();}
   void stop() override{} void close() override{}
   juce::String status() const override{return "fake";}
   bool deviceLost() const override{return lost;}};
  auto eOwned=std::make_unique<AudioEngine>();AudioEngine&e=*eOwned;
  StreamConfig unknownCfg; // backend Unknown mac dinh
  check(U("Open backend Unknown bi chan, khong mo thiet bi"),
        e.open(unknownCfg).failed()&&!e.isOpen());
  e.backend=std::make_unique<FakeBackend>();
  auto* fake=static_cast<FakeBackend*>(e.backend.get());
  e.setGenerator(0,1000,-20);e.setPinkEnabled(true,-20);
  check(U("Play truoc Run khong arm phat, chi nho muc"),
        !e.pinkEnabled()&&!e.gen.on.load()&&e.generatorRequestedLevelDb()==-20);
  check(U("Run sau Play truoc khong phat ngay"),
        e.start().wasOk()&&fake->starts==1&&!e.pinkEnabled()&&!e.gen.on.load());
  e.setPinkEnabled(true,-20);
  check(U("Play khi dang chay moi phat"),e.pinkEnabled()&&e.gen.on.load());
  check(U("Start hai lan idempotent, khong pha trang thai"),
        e.start().wasOk()&&fake->starts==1&&e.streamRunning.load()&&e.pinkEnabled());
  e.stop();e.setPinkEnabled(true,-20);
  check(U("Play sau Stop chua Run van khong arm"),!e.pinkEnabled());
  check(U("Run lai sau Stop khong tu phat, starts tang dung 1"),
        e.start().wasOk()&&fake->starts==2&&!e.pinkEnabled());
  e.close();}
 { // NaN/inf da kenh ngoai pairStart + ghi Sweep stale cac duong
  auto eOwned=std::make_unique<AudioEngine>();AudioEngine&e=*eOwned;
  e.config.pairStart=0;e.config.sampleRate=48000;
  e.config.input.inputChannels=4;e.syncConfigMirror();
  e.setActiveEngineCounts(1,1);e.streamRunning=true;
  e.actualInputChannels=4;e.channelPresentMask=0xF;
  e.setChannelUseMask8(0xF,3);
  e.tfSettings[0].specChan=3;e.tfSettings[0].meaCh=2;e.tfSettings[0].refCh=3;
  e.syncTfMirror();
  const int n=16384;std::vector<float> c0(n,0.01f),c1(n,0.01f),c2(n),c3(n),oL(n),oR(n);
  const float nanf=std::numeric_limits<float>::quiet_NaN();
  const float inff=std::numeric_limits<float>::infinity();
  // Broadband (khong sine don): TFEngine de NaN o band khong du
  // Ref (khoang trong trung thuc), sine ~1k chi 2/60 band huu han
  // nen check toan Mag huu han fail du sanitize dung (CI260).
  // Nhieu trang xac dinh Mea=Ref/2: moi band du Ref, Mag ~-6,02dB
  // huu han; NaN/inf dat trong cua FFT cuoi (8192 mau cuoi) de
  // neu lot qua sanitize thi dau doc average that.
  uint32_t seed=12345;
  for(int i=0;i<n;++i){seed=seed*1664525u+1013904223u;
   c3[(size_t)i]=(((seed>>8)&0xffff)/32768.0f-1.0f)*0.2f;
   c2[(size_t)i]=c3[(size_t)i]*0.5f;}
  c2[10000]=nanf;c2[11000]=inff;c3[12000]=-inff;c3[13000]=nanf;
  const float* ins[4]={c0.data(),c1.data(),c2.data(),c3.data()};
  e.processMulti(ins,4,oL.data(),oR.data(),n,0.0);
  auto fr=e.spectrum(6,0);bool fin=fr.valid;
  for(double v:fr.bandDb)fin=fin&&std::isfinite(v);
  check(U("NaN/inf kenh specChan ngoai pairStart khong hong Spectrum"),fin);
  auto fb=e.feedbackSpectrum(0);bool finFb=fb.valid;
  for(double v:fb.bandDb)finFb=finFb&&std::isfinite(v);
  check(U("NaN/inf da kenh khong hong feedback Spectrum chong hu"),finFb);
  auto tfFr=e.tf(0);bool magFin=tfFr.valid&&!tfFr.magDb.empty();
  for(double v:tfFr.magDb)magFin=magFin&&std::isfinite(v);
  check(U("NaN/inf Mea/Ref ngoai pairStart khong hong TF Mag"),magFin);
  e.setChannelUseMask8(0x7,3); // bo Use In4 = specChan+Ref
  check(U("Bo tick Use specChan: Spectrum/feedback invalid, TF khong usable"),
        !e.spectrum(6,0).valid&&!e.feedbackSpectrum(0).valid&&!e.tfUsable(0));
  e.setChannelUseMask8(0xF,3);
  // Timestamp don dieu nhu backend that (dem mau/sampleRate):
  // dung lai 0,0 sau block TF 16384 lam block tuoi bi coi la cu
  // (recStartNext=0,341s) nen discontinuity/mat thiet bi bi bo
  // qua, ban ghi khong stale (CI260). Cursor rieng cho ca doan.
  double sweepTs=1.0;
  auto sweepNext=[&](int frames){double t=sweepTs;
   sweepTs+=(double)frames/48000.0;return t;};
  // Ghi Sweep: discontinuity giua luot huy ban ghi
  std::vector<float> a(4800,0.1f),b(4800,0.2f),x(4800),y(4800);
  const float* ii[4]={a.data(),b.data(),a.data(),b.data()};
  check(U("Ghi Sweep tranche2 bat dau"),e.startSweepRecord(0));
  e.processMulti(ii,4,x.data(),y.data(),4800,sweepNext(4800));
  e.processMulti(ii,4,x.data(),y.data(),4800,sweepNext(4800),true);
  auto r1=e.stopSweepRecord();
  check(U("Sweep discontinuity giua luot: stale, khong valid/Capture"),
        !r1.valid&&r1.stale&&r1.error.contains("discontinuity"));
  // Bo tick Use giua luot
  e.startSweepRecord(0);e.processMulti(ii,4,x.data(),y.data(),4800,sweepNext(4800));
  e.setChannelUseMask8(0x7,3);
  auto r2=e.stopSweepRecord();
  check(U("Sweep bo tick Use giua luot: stale, khong valid"),
        !r2.valid&&r2.stale);
  e.setChannelUseMask8(0xF,3);
  // Doi loai Generator giua luot
  e.setGenerator(4,1000,-20);e.startSweepRecord(0);
  e.processMulti(ii,4,x.data(),y.data(),4800,sweepNext(4800));
  e.setGenerator(0,1000,-20);
  auto r3=e.stopSweepRecord();
  check(U("Sweep doi Generator giua luot: stale, khong valid"),
        !r3.valid&&r3.stale);
  // Mau NaN trong ban ghi huy luot
  e.startSweepRecord(0);
  std::vector<float> badA=a;badA[10]=nanf;
  const float* ib[4]={a.data(),b.data(),badA.data(),b.data()};
  e.processMulti(ib,4,x.data(),y.data(),4800,sweepNext(4800));
  auto r4=e.stopSweepRecord();
  check(U("Sweep mau NaN Mea: stale, khong valid"),!r4.valid&&r4.stale);
  // RMS khong huu han o stop khong valid du du mau
  e.startSweepRecord(0);
  std::vector<float> big(480000,0.1f),bigR(480000,0.2f),bx(480000),by(480000);
  const float* ibig[4]={big.data(),bigR.data(),big.data(),bigR.data()};
  e.processMulti(ibig,4,bx.data(),by.data(),480000,sweepNext(480000));
  e.recMea[10]=nanf; // mo phong mau hong lot vao ban ghi
  auto r5=e.stopSweepRecord();
  check(U("Sweep RMS khong huu han du 10s van khong valid"),
        !r5.valid&&r5.count==480000);
  // Mat thiet bi (cache UI) giua luot
  e.startSweepRecord(0);e.processMulti(ii,4,x.data(),y.data(),4800,sweepNext(4800));
  e.deviceLostCached=true;
  e.processMulti(ii,4,x.data(),y.data(),4800,sweepNext(4800));
  auto r6=e.stopSweepRecord();
  check(U("Sweep mat thiet bi giua luot: stale, khong valid"),
        !r6.valid&&r6.stale);
  e.deviceLostCached=false;
  // View/doi so engine giua luot
  e.startSweepRecord(0);e.processMulti(ii,4,x.data(),y.data(),4800,sweepNext(4800));
  e.invalidateSweepRecord(4);
  auto r7=e.stopSweepRecord();
  check(U("Sweep doi view (invalidate) giua luot: stale, khong valid"),
        !r7.valid&&r7.stale);
  // Vong D: Trim/output-mask giua Sweep invalidate, cung gia tri khong
  e.setGeneratorOutputMask(3);e.setOutputTrimDb(0,0);e.setOutputTrimDb(1,0);
  e.startSweepRecord(0);e.processMulti(ii,4,x.data(),y.data(),4800,sweepNext(4800));
  e.setOutputTrimDb(0,0);e.setGeneratorOutputMask(3);
  check(U("Sweep Trim/mask cung gia tri khong huy"),e.sweepRecording());
  e.setOutputTrimDb(0,3.0);
  auto r8=e.stopSweepRecord();
  check(U("Sweep doi Trim giua luot: stale, khong valid"),!r8.valid&&r8.stale);
  e.setOutputTrimDb(0,0);e.startSweepRecord(0);
  e.processMulti(ii,4,x.data(),y.data(),4800,sweepNext(4800));
  e.setGeneratorOutputMask(1);
  auto r9=e.stopSweepRecord();
  check(U("Sweep doi output-mask giua luot: stale, khong valid"),!r9.valid&&r9.stale);
  e.setGeneratorOutputMask(3);e.startSweepRecord(0);
  e.processMulti(ii,4,x.data(),y.data(),4800,sweepNext(4800));
  e.setChannelUseMask8(0xF,1);
  auto r10=e.stopSweepRecord();
  check(U("Sweep doi Out Use mask giua luot: stale, khong valid"),!r10.valid&&r10.stale);
  e.setChannelUseMask8(0xF,3);
  // Callback cu timestamp cu sau restart khong ghi vao head moi
  e.startSweepRecord(0);e.processMulti(ii,4,x.data(),y.data(),4800,sweepNext(4800));
  e.cancelSweepRecord();e.startSweepRecord(0);
  std::vector<float> oldA(4800,0.9f),oldB(4800,0.9f);
  const float* iold[4]={oldA.data(),oldB.data(),oldA.data(),oldB.data()};
  e.processMulti(iold,4,x.data(),y.data(),4800,sweepTs-4800/48000.0); // block ngay truoc bi tre
  check(U("Sweep callback cu khong ghi head luot moi"),e.recCount.load()==0&&e.sweepRecording());
  e.processMulti(ii,4,x.data(),y.data(),4800,sweepNext(4800));
  auto r11=e.stopSweepRecord();
  check(U("Sweep luot moi chi chua mau moi sau callback cu"),
        r11.count==4800&&r11.mea[0]==0.1f&&r11.ref[0]==0.2f);
  // Doi freq Generator ghi thang (bo qua setter) giua luot: callback
  // doi chieu snapshot freq/level luc bat dau ghi thi stale.
  e.setGenerator(4,1000,-20);e.startSweepRecord(0);
  e.processMulti(ii,4,x.data(),y.data(),4800,sweepNext(4800));
  e.gen.freq=2000.0;
  e.processMulti(ii,4,x.data(),y.data(),4800,sweepNext(4800));
  auto r12=e.stopSweepRecord();
  check(U("Sweep doi freq Generator giua luot: stale, khong valid"),
        !r12.valid&&r12.stale);
  e.gen.freq=1000.0;
  // Freshness: du lieu cu >600ms khong fresh o lan quan sat dau
  e.specLastPushMs[0]=juce::Time::getMillisecondCounter()-1000;
  check(U("Spectrum du lieu cu >600ms khong fresh"),!e.spectrum(6,0).valid);
  // Doi kenh: chua du frame FFT moi thi khong fresh du push vua xong
  e.tfSettings[0].specChan=2;e.syncTfMirror();
  e.processMulti(ins,4,oL.data(),oR.data(),4800,sweepNext(4800));
  check(U("Spectrum doi kenh chua du frame FFT khong fresh"),!e.spectrum(6,0).valid);
  e.processMulti(ins,4,oL.data(),oR.data(),4800,sweepNext(4800));
  check(U("Spectrum doi kenh du frame FFT moi fresh"),e.spectrum(6,0).valid);
  e.tfSettings[0].specChan=3;e.syncTfMirror();}
 // Vong F: huge-finite clamp truoc FFT/meter, xruns backend qua
 // meters(), analyze async an toan vong doi.
 {const float nanf=std::numeric_limits<float>::quiet_NaN();
  const float inff=std::numeric_limits<float>::infinity();
  check(U("Clamp mau vao: huge-finite kep 4, NaN/inf 0, headroom 2 giu"),
        clampInputSample(1e30f)==kMaxInputSample
        &&clampInputSample(-1e30f)==-kMaxInputSample
        &&clampInputSample(nanf)==0&&clampInputSample(inff)==0
        &&clampInputSample(2.0f)==2.0f&&inputSampleBad(1e30f)
        &&!inputSampleBad(2.0f));
  auto gOwned=std::make_unique<AudioEngine>();AudioEngine&g=*gOwned;
  g.config.input.inputChannels=2;g.syncConfigMirror();
  g.setActiveEngineCounts(1,1);g.streamRunning=true;
  const int n=8192;std::vector<float>l(n,1e30f),r(n,-1e30f),oL(n),oR(n);
  g.process(l.data(),r.data(),oL.data(),oR.data(),n,0.0,2);
  bool bounded=g.meters().inPeakL.load()<=kMaxInputSample
   &&g.meters().inPeakR.load()<=kMaxInputSample
   &&std::isfinite(g.meters().inRmsL.load())
   &&g.meters().inRmsL.load()<=kMaxInputSample
   &&std::isfinite(g.polarityCorrelation());
  auto scope=g.scopePair();
  for(float v:scope.first)bounded=bounded&&std::abs(v)<=kMaxInputSample;
  for(float v:scope.second)bounded=bounded&&std::abs(v)<=kMaxInputSample;
  auto fr=g.spectrum(6,0);
  for(double v:fr.bandDb)bounded=bounded&&std::isfinite(v);
  auto tf=g.tf(0);
  for(double v:tf.magDb)bounded=bounded&&std::isfinite(v);
  check(U("Mau huge-finite: meter/scope/Spectrum/TF huu han, kep 4"),
        bounded&&fr.valid&&tf.valid);}
 // Sweep: Play dau sau ghi la mot phan luot, Play lai lan hai /
 // go hold giua luot thi stale, khong noi hai luot phat/muc.
 {auto gOwned=std::make_unique<AudioEngine>();AudioEngine&g=*gOwned;
  g.config.sampleRate=48000;g.config.input.inputChannels=2;
  g.syncConfigMirror();g.setActiveEngineCounts(1,1);
  g.streamRunning=true;g.actualInputChannels=2;g.channelPresentMask=3;
  g.setChannelUseMask8(3,3);g.setGenerator(4,1000.0,-48.0);
  bool started=g.startSweepRecord(0);
  g.setPinkEnabled(true,-48.0);
  bool firstPlayOk=started&&g.sweepRecording()&&g.pinkEnabled();
  // Sweep xong tu nhien (gen/pink tat) roi Play lai truoc stop:
  g.gen.on=false;g.pinkOn=false;g.setPinkEnabled(true,-48.0);
  auto rr=g.stopSweepRecord();
  check(U("Sweep Play dau giu ghi, Play lai lan hai stale"),
   firstPlayOk&&!g.sweepRecording()&&rr.stale&&!rr.valid);
  g.setPinkEnabled(false,-48.0);
  g.streamRunning=true;g.actualInputChannels=2;g.channelPresentMask=3;
  bool started2=g.startSweepRecord(0);
  g.genHoldRmsDb=-30.0;g.releaseGeneratorHold();
  auto rr2=g.stopSweepRecord();
  check(U("Sweep go hold giua luot ghi stale"),
   started2&&rr2.stale&&!rr2.valid);
  // Sweep xong tu nhien roi tat/doi Generator truoc stop: chi cham
  // im lang duoi ghi, khong huy ban ghi vua xong (ke ca callback).
  g.setGenerator(4,1000.0,-48.0);g.streamRunning=true;
  g.actualInputChannels=2;g.channelPresentMask=3;
  bool started3=g.startSweepRecord(0);
  g.setPinkEnabled(true,-48.0);
  g.gen.on=false;g.gen.sweepDone=true;
  g.gen.sweepDoneEpoch=g.genEpoch.load();
  g.setPinkEnabled(false,-48.0);
  bool offOk=started3&&g.sweepRecording();
  g.setGenerator(0,1000.0,-20.0);
  bool changeOk=g.sweepRecording();
  {std::vector<float> a(4800,0.1f),b(4800,0.2f),x(4800),y(4800);
   const float* ii[2]={a.data(),b.data()};
   g.processMulti(ii,2,x.data(),y.data(),4800,0.0);}
  bool cbOk=g.sweepRecording();
  auto rr3=g.stopSweepRecord();
  check(U("Sweep xong tu nhien tat/doi Generator khong huy ban ghi"),
   offOk&&changeOk&&cbOk&&!rr3.stale);
  // Play dau o muc khac snapshot: stale ngay, khong ghi roi huy.
  g.setGenerator(4,1000.0,-48.0);g.streamRunning=true;
  g.actualInputChannels=2;g.channelPresentMask=3;
  bool started4=g.startSweepRecord(0);
  g.setPinkEnabled(true,-20.0);
  auto rr4=g.stopSweepRecord();
  check(U("Sweep Play dau lech muc snapshot stale"),
   started4&&rr4.stale&&!rr4.valid);
  g.setPinkEnabled(false,-48.0);}
 // Vong L: count ghi Sweep hong (vuot dem) khong kep im lang
 // thanh valid/count khong khop mau giao Capture.
 {auto gOwned=std::make_unique<AudioEngine>();AudioEngine&g=*gOwned;
  g.config.sampleRate=48000;g.config.input.inputChannels=2;
  g.syncConfigMirror();g.streamRunning=true;
  g.actualInputChannels=2;g.channelPresentMask=3;
  g.setChannelUseMask8(3,3);
  bool started=g.startSweepRecord(0);
  g.recCount=999999; // mo phong count hong lot vao ban ghi
  auto rr=g.stopSweepRecord();
  check(U("Sweep count vuot dem: loi ro, khong valid/count gia"),
   started&&!rr.valid&&rr.count==0&&rr.mea.empty()&&rr.error.isNotEmpty());}
 // Meter ca block lon hon chunk 8192: peak/RMS khong bi chunk cuoi ghi de.
 {auto gOwned=std::make_unique<AudioEngine>();AudioEngine&g=*gOwned;
  g.config.input.inputChannels=2;g.syncConfigMirror();
  g.setActiveEngineCounts(1,1);g.streamRunning=true;
  std::vector<float> loud(16384,0.0f),sil(16384,0.0f),oL(16384),oR(16384);
  for(int i=0;i<8192;++i)loud[(size_t)i]=0.5f;
  const float* ins[2]={loud.data(),sil.data()};
  g.processMulti(ins,2,oL.data(),oR.data(),16384,0.0);
  check(U("Meter block 16384: peak/RMS ca block, khong chi chunk cuoi"),
   std::abs(g.meters().inPeakL.load()-0.5f)<0.001f
   &&std::abs(g.meters().inRmsL.load()-0.35355f)<0.001f
   &&g.meters().inPeakR.load()==0);
  // Polarity ca block: chunk dau tuong quan, chunk cuoi im lang.
  std::vector<float> both(16384,0.0f);
  for(int i=0;i<8192;++i)both[(size_t)i]=0.5f;
  const float* ins2[2]={both.data(),both.data()};
  g.processMulti(ins2,2,oL.data(),oR.data(),16384,16384/48000.0);
  check(U("Polarity block 16384: tuong quan ca block, khong chi chunk cuoi"),
   g.polarityCorrelation()>0.9);
  // Run ma callback khong den bao gio: running het han tu moc start.
  g.lastCallbackMs=0;g.meter.running=true;
  g.streamStartMs.store(juce::Time::getMillisecondCounter()-10000);
  check(U("Meter Run khong callback: running het han tu moc start"),
   !g.meters().running.load()&&g.polarityCorrelation()==0);}
 {struct FakeBackend:IAudioBackend{
   std::atomic<uint64_t> x{0};bool lost=false;
   BackendKind kind() const override{return BackendKind::WinMM;}
   std::vector<DeviceInfo> listDevices() override{return{};}
   juce::Result open(const StreamConfig&,AudioCallback) override{
    return juce::Result::fail("fake");}
   juce::Result start() override{return juce::Result::ok();}
   void stop() override{} void close() override{}
   juce::String status() const override{return "fake";}
   bool deviceLost() const override{return lost;}
   uint64_t xruns() const override{return x.load();}};
  auto gOwned=std::make_unique<AudioEngine>();AudioEngine&g=*gOwned;
  auto fake=std::make_unique<FakeBackend>();FakeBackend* fp=fake.get();
  fp->x=7;g.backend=std::move(fake);
  bool first=g.meters().xruns.load()==7+g.timestampXruns();
  fp->x=19;
  check(U("meter.xruns lay tu backend qua meters(), khong cho status()"),
        first&&g.meters().xruns.load()==19+g.timestampXruns()
        &&g.backendXruns()==19);
  fp->lost=true;g.meters();
  check(U("meters() cap nhat deviceLost cache cho callback/Sweep"),
        g.deviceLostCached.load());
  fp->lost=false;
  {std::vector<float> loud(512,0.5f),oL(512),oR(512);
   g.config.input.inputChannels=2;g.syncConfigMirror();
   g.streamRunning=true;g.meter.running=true;
   g.process(loud.data(),loud.data(),oL.data(),oR.data(),512,0.0,2);
   bool live=g.meters().inPeakL.load()>0.4f;
   uint64_t framesKept=g.meters().frames.load();
   g.lastCallbackMs.store(juce::Time::getMillisecondCounter()-10000);
   bool expired=g.meters().inPeakL.load()==0
     &&g.meters().frames.load()==framesKept;
   g.process(loud.data(),loud.data(),oL.data(),oR.data(),512,512/48000.0,2);
   bool live2=g.meters().inPeakL.load()>0.4f;
   fp->lost=true;g.meters();
   check(U("Meter callback dung het han + mat thiet bi xoa muc/running"),
    live&&expired&&live2&&g.meters().inPeakL.load()==0
    &&!g.meters().running.load());
   fp->lost=false;g.streamRunning=false;}
  {std::vector<float> loud(512,0.5f),oL(512),oR(512);
   g.config.input.inputChannels=2;g.syncConfigMirror();
   g.process(loud.data(),loud.data(),oL.data(),oR.data(),512,0.0,2);
   bool live=g.meters().inPeakL.load()>0.4f&&g.meters().frames.load()>0;
   uint64_t framesKept=g.meters().frames.load();
   g.stop();
   check(U("Stop xoa muc meter treo, giu bo dem frames phien"),
         live&&g.meters().inPeakL.load()==0&&g.meters().inRmsL.load()==0
         &&g.meters().outPeakL.load()==0
         &&g.meters().frames.load()==framesKept);}
  g.close();
  check(U("Close xoa cache xruns backend cu, meter chi con timestamp"),
        g.meters().xruns.load()==g.timestampXruns()
        &&!g.deviceLostCached.load());
  // Het han: running/polarity cung xoa; callback den lai thi
  // running dung lai, muc live lai.
  {std::vector<float> loud(512,0.5f),loudR(512,0.5f),oL(512),oR(512);
   g.config.input.inputChannels=2;g.syncConfigMirror();
   g.streamRunning=true;
   g.process(loud.data(),loudR.data(),oL.data(),oR.data(),512,0.0,2);
   bool live=g.meters().running.load()
     &&g.polarityCorrelation()>0.9;
   g.lastCallbackMs.store(juce::Time::getMillisecondCounter()-10000);
   bool expired=!g.meters().running.load()
     &&g.meters().inPeakL.load()==0&&g.polarityCorrelation()==0;
   g.process(loud.data(),loudR.data(),oL.data(),oR.data(),512,
             512/48000.0,2);
   check(U("Meter het han xoa running/polarity, callback lai dung lai"),
    live&&expired&&g.meters().running.load()
    &&g.meters().inPeakL.load()>0.4f);
   g.streamRunning=false;g.stop();}}
 // Vong N: format vo hinh moi ve sinh, trung gop note, rate
 // khung khong an endpoint.
 {std::vector<DeviceInfo> raw7;
  DeviceInfo d;d.backend=BackendKind::WinMM;d.id="winmm-in:15";
  d.name=juce::String::fromUTF8("Line\xcd\x8f(UMC204HD)\xe2\xa0\x80\xf0\x9d\x85\xb3");
  d.note="chung";d.inputChannels=2;
  d.identity="winmm:3409:4105:Line (UMC204HD)";
  d.sampleRates.assign(5000,48000);raw7.push_back(d);
  DeviceInfo dup=d;dup.note="capture mix >2 can ASIO";raw7.push_back(dup);
  DeviceInfo a;a.backend=BackendKind::Asio;a.id="asio:UMC204HD";
  a.name="UMC204HD";a.inputChannels=2;a.outputChannels=2;
  for(int i=0;i<5000;++i)a.sampleRates.push_back(8000+i);
  a.sampleRates.push_back(48000);raw7.push_back(a);
  auto clean7=AudioEngine::sanitizeDeviceList(raw7,BackendKind::WinMM);
  auto clean7a=AudioEngine::sanitizeDeviceList(raw7,BackendKind::Asio);
  check(U("Loc danh sach N: format moi ve sinh, trung gop note, rate khung giu endpoint"),
   clean7.size()==1&&!hasControlChar(clean7[0].name)
   &&clean7[0].name.contains("UMC204HD")
   &&clean7[0].note.contains("chung")
   &&clean7[0].note.contains("ASIO")
   &&clean7[0].sampleRates.size()==1
   &&clean7a.size()==1&&clean7a[0].sampleRates.size()==64
   &&std::find(clean7a[0].sampleRates.begin(),
               clean7a[0].sampleRates.end(),48000)
        !=clean7a[0].sampleRates.end()
   &&validDeclaredRates(clean7a[0]));}
 // Vong N: duoi ghi sau sweep xong tu nhien da du 10s, bo Use/
 // discontinuity/mau hong o duoi khong huy ban ghi vua xong.
 {auto gOwned=std::make_unique<AudioEngine>();AudioEngine&g=*gOwned;
  g.config.sampleRate=48000;g.config.input.inputChannels=2;
  g.syncConfigMirror();g.setActiveEngineCounts(1,1);
  g.streamRunning=true;g.actualInputChannels=2;g.channelPresentMask=3;
  g.setChannelUseMask8(3,3);g.setGenerator(4,1000.0,-48.0);
  bool started=g.startSweepRecord(0);
  g.setPinkEnabled(true,-48.0);
  std::vector<float> a(480000,0.1f),b(480000,0.2f),x(480000),y(480000);
  const float* ii[2]={a.data(),b.data()};
  g.processMulti(ii,2,x.data(),y.data(),480000,0.0);
  g.gen.on=false;g.gen.sweepDone=true;
  g.gen.sweepDoneEpoch=g.genEpoch.load();
  g.setChannelUseMask8(0,3); // bo Use ca Mea/Ref o duoi ghi
  bool useOk=g.sweepRecording();
  std::vector<float> a2(4800,0.1f),b2(4800,0.2f),x2(4800),y2(4800);
  const float* ii2[2]={a2.data(),b2.data()};
  g.processMulti(ii2,2,x2.data(),y2.data(),4800,10.0,true);
  bool discOk=g.sweepRecording();
  a2[0]=std::numeric_limits<float>::quiet_NaN();
  g.processMulti(ii2,2,x2.data(),y2.data(),4800,10.1);
  bool badOk=g.sweepRecording();
  auto rr=g.stopSweepRecord();
  check(U("Sweep duoi sau xong: bo Use/discontinuity/mau hong khong huy"),
   started&&useOk&&discOk&&badOk&&rr.valid&&rr.count==484800
   &&rr.mea[0]==0.1f&&rr.ref[0]==0.2f);
  g.setPinkEnabled(false,-48.0);}
 // Vong N: Stop xoa scope cu, khong hien song cu nhu live.
 {auto gOwned=std::make_unique<AudioEngine>();AudioEngine&g=*gOwned;
  g.config.input.inputChannels=2;g.syncConfigMirror();
  std::vector<float> loud(8192,0.5f),oL(8192),oR(8192);
  g.process(loud.data(),loud.data(),oL.data(),oR.data(),8192,0.0,2);
  bool live=false;for(float v:g.scopePair().first)live=live||v!=0.0f;
  g.stop();bool cleared=true;
  for(float v:g.scopePair().first)cleared=cleared&&v==0.0f;
  for(float v:g.scopePair().second)cleared=cleared&&v==0.0f;
  check(U("Stop xoa scope cu"),live&&cleared);}
 // Vong O: ten khoang trang Unicode/VS ve sinh khong an endpoint,
 // rate san pham sau tran gom 262144 van bat, trung note theo doan.
 {std::vector<DeviceInfo> raw8;
  DeviceInfo d;d.backend=BackendKind::WinMM;d.id="winmm-in:16";
  d.name=juce::String::fromUTF8("Line\xc2\xa0(UMC204HD)\xef\xb8\x8f");
  d.note="can ASIO rieng";d.inputChannels=2;
  d.identity="winmm:3409:4105:Line (UMC204HD)";
  d.sampleRates={48000};raw8.push_back(d);
  DeviceInfo dup=d;dup.note="ASIO";raw8.push_back(dup);
  DeviceInfo a;a.backend=BackendKind::Asio;a.id="asio:UMC204HD";
  a.name="UMC204HD";a.inputChannels=2;a.outputChannels=2;
  a.sampleRates.assign(262200,8000);a.sampleRates.push_back(48000);
  raw8.push_back(a);
  auto clean8=AudioEngine::sanitizeDeviceList(raw8,BackendKind::WinMM);
  auto clean8a=AudioEngine::sanitizeDeviceList(raw8,BackendKind::Asio);
  check(U("Loc danh sach O: khoang trang Unicode/VS ve sinh, rate san pham sau tran gom, note doan rieng"),
   clean8.size()==1&&!hasControlChar(clean8[0].name)
   &&clean8[0].name.contains("Line (UMC204HD)")
   &&clean8[0].note.contains("can ASIO rieng")
   &&clean8[0].note.endsWith("; ASIO")
   &&clean8a.size()==1
   &&std::find(clean8a[0].sampleRates.begin(),
               clean8a[0].sampleRates.end(),48000)
        !=clean8a[0].sampleRates.end());}
 // Vong O: scope het han/mat thiet bi tra im lang, khong song cu.
 {auto gOwned=std::make_unique<AudioEngine>();AudioEngine&g=*gOwned;
  g.config.input.inputChannels=2;g.syncConfigMirror();
  g.streamRunning=true;
  std::vector<float> loud(8192,0.5f),oL(8192),oR(8192);
  g.process(loud.data(),loud.data(),oL.data(),oR.data(),8192,0.0,2);
  bool live=false;for(float v:g.scopePair().first)live=live||v!=0.0f;
  g.lastCallbackMs.store(juce::Time::getMillisecondCounter()-10000);
  bool expired=true;
  for(float v:g.scopePair().first)expired=expired&&v==0.0f;
  for(float v:g.scopePair().second)expired=expired&&v==0.0f;
  check(U("Scope callback dung het han tra im lang"),live&&expired);
  g.streamRunning=false;g.stop();}
 // Vong P: ten format P/dau mo coi/khoang trang doi ve sinh khong
 // an endpoint, ten that sau tien to khoang trang dai van giu,
 // TF callback dung het han khong usable nhu scope/Spectrum.
 {std::vector<DeviceInfo> raw9;
  DeviceInfo d;d.backend=BackendKind::WinMM;d.id="winmm-in:16";
  d.name=juce::String::fromUTF8(
   "\xcc\x81Line  (UMC204HD)\xe1\xa0\x8b\xef\xbf\xb0");
  d.note="note  giu  doi";d.inputChannels=2;
  d.identity="winmm:3409:4105:Line (UMC204HD)";
  d.sampleRates={48000};raw9.push_back(d);
  DeviceInfo d2;d2.backend=BackendKind::WinMM;d2.id="winmm-in:17";
  d2.name=juce::String::repeatedString(" ",300)+"Line2";
  d2.inputChannels=2;d2.identity="winmm:3409:4106:Line2";
  d2.sampleRates={48000};raw9.push_back(d2);
  auto clean9=AudioEngine::sanitizeDeviceList(raw9,BackendKind::WinMM);
  check(U("Loc danh sach P: format P/dau mo coi/khoang trang doi ve sinh, tien to dai giu ten"),
   clean9.size()==2&&clean9[0].name.contains("Line (UMC204HD)")
   &&!clean9[0].name.contains("  ")
   &&clean9[0].note.contains("note  giu  doi")
   &&clean9[1].name.contains("Line2"));}
 {auto gOwned=std::make_unique<AudioEngine>();AudioEngine&g=*gOwned;
  g.config.input.inputChannels=2;g.syncConfigMirror();
  g.streamRunning=true;g.seenCallback=true;g.actualInputChannels=2;
  g.channelPresentMask=3;g.setChannelUseMask8(3,3);
  g.tfSettings[0].meaCh=0;g.tfSettings[0].refCh=1;
  g.lastCallbackMs.store(juce::Time::getMillisecondCounter());
  bool liveUsable=g.tfUsable(0);
  g.lastCallbackMs.store(juce::Time::getMillisecondCounter()-10000);
  check(U("TF callback dung het han khong usable, LiveIR invalid"),
   liveUsable&&!g.tfUsable(0)&&!g.tf(0).valid&&!g.liveIr(0).valid);
  g.streamRunning=false;g.stop();}
 // Vong Q: ten listed trim dau/cuoi ke ca ASIO + ten ASIO lay tu
 // suffix id chua toan tu vo hinh, cum dau dai hon tran cat giu
 // phan da cat khong an endpoint, note giu khoang trang dau/cuoi.
 {std::vector<DeviceInfo> raw10;
  DeviceInfo a;a.backend=BackendKind::Asio;a.id="asio:UMC204HD";
  a.name="  UMC204HD  ";a.note=" note ";
  a.inputChannels=2;a.outputChannels=2;a.sampleRates={48000};
  raw10.push_back(a);
  DeviceInfo b;b.backend=BackendKind::Asio;
  b.id=juce::String::fromUTF8("asio:\xe2\x81\xa1" "DriverX\xe2\x81\xa2");
  b.name="";b.inputChannels=2;b.outputChannels=2;
  b.sampleRates={48000};raw10.push_back(b);
  DeviceInfo c;c.backend=BackendKind::Asio;c.id="asio:Cluster";
  c.name="e"+juce::String::repeatedString(
   juce::String::fromUTF8("\xcc\x81"),300);
  c.inputChannels=2;c.outputChannels=2;c.sampleRates={48000};
  raw10.push_back(c);
  DeviceInfo d;d.backend=BackendKind::WinMM;d.id="winmm-in:18";
  d.name=" Line (UMC204HD) ";d.inputChannels=2;
  d.identity="winmm:3409:4105:Line (UMC204HD)";
  d.sampleRates={48000};raw10.push_back(d);
  auto clean10a=AudioEngine::sanitizeDeviceList(raw10,BackendKind::Asio);
  auto clean10w=AudioEngine::sanitizeDeviceList(raw10,BackendKind::WinMM);
  check(U("Loc danh sach Q: trim ten ASIO/WinMM + ten tu id, cum dai giu 256, note giu dau/cuoi"),
   clean10a.size()==3&&clean10a[0].name=="UMC204HD"
   &&clean10a[0].note==" note "
   &&clean10a[1].name=="DriverX"
   &&clean10a[2].name.length()==256
   &&clean10w.size()==1&&clean10w[0].name=="Line (UMC204HD)");}
 // Vong Q: Spectrum live + bat dau ghi Sweep cung het han khi
 // callback dung qua nguong, nhu TF/scope/meter.
 {auto gOwned=std::make_unique<AudioEngine>();AudioEngine&g=*gOwned;
  g.config.input.inputChannels=2;g.syncConfigMirror();
  g.streamRunning=true;g.seenCallback=true;g.actualInputChannels=2;
  g.channelPresentMask=3;g.setChannelUseMask8(3,3);
  g.tfSettings[0].meaCh=0;g.tfSettings[0].refCh=1;
  g.tfSettings[0].specChan=0;
  g.lastCallbackMs.store(juce::Time::getMillisecondCounter());
  bool liveSpec=g.spectrumLive(0);
  bool liveRec=g.startSweepRecord(0);g.cancelSweepRecord();
  g.lastCallbackMs.store(juce::Time::getMillisecondCounter()-10000);
  check(U("Spectrum/Sweep callback dung het han khong live/khong bat dau ghi"),
   liveSpec&&liveRec&&!g.spectrumLive(0)
   &&!g.startSweepRecord(0)&&!g.sweepRecording());
  g.streamRunning=false;g.stop();}
 // Vong R: format Cf con sot/surrogate trong ten/note ve sinh
 // qua helper AudioTypes R, ten that sau tien to vo hinh dai
 // hon 8192 van giu, rate san pham sau 4194304 van bat.
 {std::vector<DeviceInfo> raw11;
  DeviceInfo d;d.backend=BackendKind::WinMM;d.id="winmm-in:19";
  d.name=juce::String::repeatedString(
    juce::String::fromUTF8("\xd8\x80"),9000)
   +juce::String::fromUTF8("Line\xf0\x93\x80\xb0R");
  d.note=juce::String::fromUTF8("ghi\xd8\x80" "chu")
   +juce::String::charToString((juce::juce_wchar)0xD800)+"x";
  d.inputChannels=2;
  d.identity="winmm:3409:4107:Line R";
  d.sampleRates={48000};raw11.push_back(d);
  DeviceInfo a;a.backend=BackendKind::Asio;a.id="asio:RateR";
  a.name="RateR";a.inputChannels=2;a.outputChannels=2;
  a.sampleRates.assign(4194400,8000);a.sampleRates.push_back(48000);
  raw11.push_back(a);
  auto clean11w=AudioEngine::sanitizeDeviceList(raw11,BackendKind::WinMM);
  auto clean11a=AudioEngine::sanitizeDeviceList(raw11,BackendKind::Asio);
  check(U("Loc danh sach R: format Cf/surrogate ve sinh, tien to dai giu ten, rate sau tran cu"),
   clean11w.size()==1&&clean11w[0].name=="Line R"
   &&!hasControlChar(clean11w[0].note)
   &&clean11a.size()==1
   &&std::find(clean11a[0].sampleRates.begin(),
               clean11a[0].sampleRates.end(),48000)
        !=clean11a[0].sampleRates.end());}
 // Vong R: analyze loopback callback dung het han khong valid cu.
 {auto gOwned=std::make_unique<AudioEngine>();AudioEngine&g=*gOwned;
  g.config.input.inputChannels=2;g.syncConfigMirror();
  g.streamRunning=true;g.seenCallback=true;g.actualInputChannels=2;
  g.lastCallbackMs.store(juce::Time::getMillisecondCounter()-10000);
  auto r=g.analyzeLoopback();
  check(U("Analyze loopback callback dung het han khong valid cu"),
   !r.valid&&r.summary.contains(U("Callback")));
  g.streamRunning=false;g.stop();}
 // Vong S: dau to hop Hebrew/kana mo coi + ten fullwidth ve
 // sinh/chuan hoa qua cleanText, khop identity WinMM exact.
 {std::vector<DeviceInfo> raw12;
  DeviceInfo d;d.backend=BackendKind::WinMM;d.id="winmm-in:20";
  d.name=juce::String::charToString((juce::juce_wchar)0x05B0)
   +juce::String::charToString((juce::juce_wchar)0xFF2C)
   +juce::String::charToString((juce::juce_wchar)0xFF49)
   +juce::String::charToString((juce::juce_wchar)0xFF4E)
   +juce::String::charToString((juce::juce_wchar)0xFF45)
   +" "+juce::String::charToString((juce::juce_wchar)0x3099)
   +"(UMC204HD)";
  d.note=juce::String::charToString((juce::juce_wchar)0x064B)+"ghi";
  d.inputChannels=2;
  d.identity="winmm:3409:4108:Line (UMC204HD)";
  d.sampleRates={48000};raw12.push_back(d);
  auto clean12=AudioEngine::sanitizeDeviceList(raw12,BackendKind::WinMM);
  check(U("Loc danh sach S: dau Hebrew/kana mo coi + fullwidth khop identity exact"),
   clean12.size()==1&&clean12[0].name=="Line (UMC204HD)"
   &&!hasOrphanCombiningMark(clean12[0].note));}
 // Vong T: dau accent Hebrew/Arabic mo coi dau ten/sau khoang
 // trang + note ve sinh qua cleanText (isCombiningMarkChar
 // AudioTypes T), sau chu goc/ngoai mien giu, ten ASIO lay tu
 // suffix id chua dau accent mo coi sach thanh ten driver.
 {std::vector<DeviceInfo> raw13;
  DeviceInfo d;d.backend=BackendKind::WinMM;d.id="winmm-in:21";
  d.name=juce::String::charToString((juce::juce_wchar)0x0591)
   +"Line "+juce::String::charToString((juce::juce_wchar)0x0610)
   +"(UMC204HD)";
  d.note=juce::String::charToString((juce::juce_wchar)0x05AF)
   +"ghi"+juce::String::charToString((juce::juce_wchar)0x061A)
   +juce::String::charToString((juce::juce_wchar)0x0590)
   +juce::String::charToString((juce::juce_wchar)0x061B);
  d.inputChannels=2;
  d.identity="winmm:3409:4109:Line (UMC204HD)";
  d.sampleRates={48000};raw13.push_back(d);
  DeviceInfo a;a.backend=BackendKind::Asio;
  a.id="asio:"+juce::String::charToString((juce::juce_wchar)0x0591)
   +"DriverT";
  a.name="";a.inputChannels=2;a.outputChannels=2;
  a.sampleRates={48000};raw13.push_back(a);
  auto clean13w=AudioEngine::sanitizeDeviceList(raw13,BackendKind::WinMM);
  auto clean13a=AudioEngine::sanitizeDeviceList(raw13,BackendKind::Asio);
  check(U("Loc danh sach T: dau accent mo coi sach ten/note, sau chu goc/ngoai mien giu, ten ASIO tu id"),
   clean13w.size()==1&&clean13w[0].name=="Line (UMC204HD)"
   &&clean13w[0].note==" ghi"
     +juce::String::charToString((juce::juce_wchar)0x061A)
     +juce::String::charToString((juce::juce_wchar)0x0590)
     +juce::String::charToString((juce::juce_wchar)0x061B)
   &&!hasOrphanCombiningMark(clean13w[0].note)
   &&clean13a.size()==1&&clean13a[0].name=="DriverT");}
 // Vong U: dau Arabic Extended/Indic stress mo coi dau ten/sau
 // khoang trang + note ve sinh qua cleanText
 // (isCombiningMarkChar AudioTypes U), sau chu goc/ngoai mien
 // giu, ten ASIO lay tu suffix id chua dau stress mo coi sach
 // thanh ten driver.
 {std::vector<DeviceInfo> raw14;
  DeviceInfo d;d.backend=BackendKind::WinMM;d.id="winmm-in:22";
  d.name=juce::String::charToString((juce::juce_wchar)0x0898)
   +"Line "+juce::String::charToString((juce::juce_wchar)0x0951)
   +"(UMC204HD)";
  d.note=juce::String::charToString((juce::juce_wchar)0x1CD0)
   +"ghi"+juce::String::charToString((juce::juce_wchar)0xA8E0)
   +juce::String::charToString((juce::juce_wchar)0x0897)
   +juce::String::charToString((juce::juce_wchar)0x1CE1);
  d.inputChannels=2;
  d.identity="winmm:3409:4110:Line (UMC204HD)";
  d.sampleRates={48000};raw14.push_back(d);
  DeviceInfo a;a.backend=BackendKind::Asio;
  a.id="asio:"+juce::String::charToString((juce::juce_wchar)0x0898)
   +"DriverU";
  a.name="";a.inputChannels=2;a.outputChannels=2;
  a.sampleRates={48000};raw14.push_back(a);
  auto clean14w=AudioEngine::sanitizeDeviceList(raw14,BackendKind::WinMM);
  auto clean14a=AudioEngine::sanitizeDeviceList(raw14,BackendKind::Asio);
  check(U("Loc danh sach U: dau Arabic Extended/Indic stress mo coi sach ten/note, sau chu goc/ngoai mien giu, ten ASIO tu id"),
   clean14w.size()==1&&clean14w[0].name=="Line (UMC204HD)"
   &&clean14w[0].note==" ghi"
     +juce::String::charToString((juce::juce_wchar)0xA8E0)
     +juce::String::charToString((juce::juce_wchar)0x0897)
     +juce::String::charToString((juce::juce_wchar)0x1CE1)
   &&!hasOrphanCombiningMark(clean14w[0].note)
   &&clean14a.size()==1&&clean14a[0].name=="DriverU");}
 {auto doneFlag=std::make_shared<std::atomic<bool>>(false);
  auto validFlag=std::make_shared<std::atomic<bool>>(true);
  {
   auto gOwned=std::make_unique<AudioEngine>();AudioEngine&g=*gOwned;
   g.config.input.inputChannels=2;g.syncConfigMirror();
   check(U("Analyze async done rong bi chan"),
         !g.analyzeLoopbackAsync(nullptr));
   bool started=g.analyzeLoopbackAsync(
     [doneFlag,validFlag](LoopbackResult r){
       validFlag->store(r.valid);doneFlag->store(true);});
   check(U("Analyze async khoi dong"),started);
   // Huy engine ngay khi thread phan tich co the dang chay:
   // shared analyzer/khoa/generation giu thread an toan.
  }
  for(int i=0;i<200000&&!doneFlag->load();++i)std::this_thread::yield();
  check(U("Analyze async xong sau khi huy engine, khong valid gia"),
        doneFlag->load()&&!validFlag->load());}
 // CI277 duong loi audio-backend (ca trong base vong U chua co;
 // khong nới check cu, them check moi dung nhan FAIL CI277).
 {struct ThrowStartBackend:IAudioBackend{
   BackendKind kind() const override{return BackendKind::Asio;}
   std::vector<DeviceInfo> listDevices() override{return{};}
   juce::Result open(const StreamConfig&,AudioCallback) override{
    throw std::runtime_error("driver loi");}
   juce::Result start() override{
    throw std::runtime_error("thread loi");}
   void stop() override{} void close() override{}
   juce::String status() const override{return "fake-throw";}};
  auto eOwned=std::make_unique<AudioEngine>();AudioEngine&e=*eOwned;
  e.backend=std::make_unique<ThrowStartBackend>();
  e.streamRunning=false;e.meter.running=false;
  auto sr=e.start();
  check(U("Audio thread loi: khong treo, bao loi"),
   sr.failed()&&!e.streamRunning.load()&&!e.meter.running.load()
   &&e.status().contains(U("Audio thread")));
  e.close();}
 {auto eOwned=std::make_unique<AudioEngine>();AudioEngine&e=*eOwned;
  e.config.input.inputChannels=2;e.syncConfigMirror();
  e.streamRunning=true;e.meter.running=true;
  e.setPinkEnabled(true,-20);
  std::vector<float> a(512,0.1f),b(512,0.1f),oL(512,1.0f),oR(512,1.0f);
  const float* ins2[2]={a.data(),b.data()};
  e.handleBackendCallback(ins2,2,oL.data(),oR.data(),512,0.0,false);
  bool firstOk=e.streamError.load()==0;
  const float* ins1[1]={a.data()};
  oL.assign(512,1.0f);oR.assign(512,1.0f);
  e.handleBackendCallback(ins1,1,oL.data(),oR.data(),512,512/48000.0,false);
  bool silent=true;
  for(float v:oL)silent=silent&&v==0.0f;
  for(float v:oR)silent=silent&&v==0.0f;
  check(U("Audio channel doi giua chung: bao loi ro"),
   firstOk&&e.streamError.load()==2&&e.deviceLost()
   &&!e.streamRunning.load()&&!e.meter.running.load()
   &&!e.pinkEnabled()&&silent
   &&e.status().contains(U("Kênh vào đổi giữa chừng")));
  e.close();}
 {auto eOwned=std::make_unique<AudioEngine>();AudioEngine&e=*eOwned;
  e.streamRunning=true;e.meter.running=true;
  e.setPinkEnabled(true,-20);
  e.noteStreamError(1);
  check(U("ASIO callback loi: dung an toan, bao loi ro"),
   e.streamError.load()==1&&e.deviceLost()
   &&!e.streamRunning.load()&&!e.meter.running.load()
   &&!e.pinkEnabled()
   &&e.status().contains(U("Callback audio lỗi")));
  e.close();
  check(U("Audio device mat giua chung: dung an toan"),
   !e.isOpen()&&!e.streamRunning.load()&&!e.meter.running.load());}
 return all;
}
}
