#pragma once
#include <JuceHeader.h>
#include <atomic>
#include <cmath>
#include <functional>
#include <vector>
#include <set>
#include <algorithm>
namespace mn {
// Unknown = chua chon/chua xac lap backend (mac dinh an toan cua
// DeviceInfo/StreamConfig). Gia tri 0..3 giu nguyen de khong doi id
// combo Main (enum+1) va settings cu; Unknown=4 khong phai backend
// that: khong ghep cap, khong validate qua, khong mo duoc.
enum class BackendKind { WinMM, WasapiShared, WasapiExclusive, Asio, Unknown };
inline bool isKnownBackend(BackendKind k){
 return k==BackendKind::WinMM||k==BackendKind::WasapiShared
     ||k==BackendKind::WasapiExclusive||k==BackendKind::Asio;}
inline juce::String backendName(BackendKind k){
 switch(k){case BackendKind::WinMM:return "WinMM";case BackendKind::WasapiShared:return "WASAPI Shared";
 case BackendKind::WasapiExclusive:return "WASAPI Exclusive";case BackendKind::Asio:return "ASIO";
 case BackendKind::Unknown:return juce::String::fromUTF8("Chưa chọn backend");}
 return juce::String::fromUTF8("Backend không hợp lệ");}
// inputChannels/outputChannels la so kenh backend KHAI cho duong mo
// hien tai, khong nhat thiet la tong kenh vat ly: WASAPI capture mix
// >2 khai 0 (khong mo duoc kenh tuyet doi, can ASIO), WASAPI render
// mix >2 khai 2 (Out1/Out2 da chung minh, khong phai tong kenh);
// WinMM thu >2 khai kenh caps that nhung open() chan cung ly do tron
// kenh. 0 = chua xac lap/khong mo duoc, validate chan mo, khong gia
// dat. sampleRates rong = CHUA CHUNG MINH rate nao (vd WinMM mono
// khong co bang stereo, WASAPI capture mix >2): khong duoc hien nhu
// da ho tro; backend open phai chung minh format exact (QUERY/probe)
// va bao loi neu khong duoc, truoc khi start.
struct DeviceInfo{ BackendKind backend=BackendKind::Unknown; juce::String id,name; int inputChannels=0,outputChannels=0;
 std::vector<int> sampleRates; juce::String note;
 // Danh tinh phan cung: WASAPI container/parent = manh (cung chiec/clock);
 // WinMM wMid/wPid chi la model (nhieu chiec cung model) nen khong du
 // chung minh cung chiec: van phai khop ten + khong mo ho trong danh sach.
 juce::String identity; };

inline std::set<juce::String> deviceNameTokens(juce::String n){
 n=n.toLowerCase(); juce::String clean;
 for(auto c:n) clean+=juce::CharacterFunctions::isLetterOrDigit(c)?juce::String::charToString(c):" ";
 std::set<juce::String> out;
 for(auto& t:juce::StringArray::fromTokens(clean," ","")){
  static const char* genericTokens[]={"headset","input","output","line","mic","microphone","speakers","speaker","headphones","device","audio","wave","usb","hd","192k","192khz","96k","96khz","48k","48khz","44k","sound","card","interface","digital","analog","stereo","mono","pro","plus","mini","usb2","usb3"};
  bool bad=false; for(auto g:genericTokens) if(t==g) bad=true;
  if(t.length()>=2&&!bad) out.insert(t);}
 return out;
}
inline int findPairedDevice(const std::vector<DeviceInfo>&,int,bool);
// Thiet bi co the nam trong cap mo duoc hien tai: phat phai stereo
// Out1/Out2; thu ngoai ASIO chi 1..2 kenh tuyet doi (WinMM/WASAPI
// thu >2 chua chung minh anh xa, can ASIO). Ghep cap/uu tien khong
// duoc chon cap chac chan bi open() chan (phat mono, thu >2).
inline bool pairableInput(const DeviceInfo& d){
 return isKnownBackend(d.backend)&&d.inputChannels>0
  &&d.inputChannels<=64
  &&(d.backend==BackendKind::Asio||d.inputChannels<=2);}
inline bool pairableOutput(const DeviceInfo& d){
 return isKnownBackend(d.backend)&&d.outputChannels>=2
  &&d.outputChannels<=64;}
inline bool sameDeviceName(const juce::String& a,const juce::String& b){
 // Ten giong het nhau chua du: ten rong/chung chung mot token
 // (Microphone, Behringer, SoundCard) giong het o hai endpoint van
 // khong chung minh cung chiec/clock. Chi token model/cover o duoi
 // moi quyet dinh; identity manh (WASAPI container) xet rieng.
 auto ta=deviceNameTokens(a),tb=deviceNameTokens(b);
 if(ta.empty()||tb.empty()) return false;
 // Mot token hang chung (Behringer, Focusrite...) khong chung minh cung
 // model/clock. Can >=2 token khop, hoac 1 token model co chu so
 // (UMC204HD). Ten WinMM cat: XS khop + SoundCar tien to SoundCard = 2.
 // Hai model khac nhau cung hang (Scarlett 2i2 / 4i4) khong ghep du
 // trung token hang+dong: token co chu so phai trung nhau.
 auto modelTokens=[](const std::set<juce::String>& ts){std::set<juce::String> m;
  for(auto& t:ts){bool d=false;for(auto c:t)if(juce::CharacterFunctions::isDigit(c))d=true;
   if(d)m.insert(t);}return m;};
 auto ma=modelTokens(ta),mb=modelTokens(tb);
 // Mot ben co model co chu so, ben kia khong co/khac: khong du chung
 // minh cung model (Focusrite Scarlett <-> Scarlett 2i2 van mo ho).
 if(ma.empty()!=mb.empty())return false;
 if(!ma.empty()){bool common=false;
  for(auto& t:ma)if(mb.count(t))common=true;
  if(!common)return false;}
 auto hitToken=[](const juce::String& t,const std::set<juce::String>& ts){
  if(ts.count(t))return true;
  for(auto& u:ts){auto sh=t.length()<u.length()?t:u;auto lo=t.length()<u.length()?u:t;
   if(sh.length()>=4&&lo.startsWith(sh))return true;}
  return false;};
 int matches=0; bool modelToken=false;
 for(auto& t:ta) if(hitToken(t,tb)){++matches;
   bool digit=false; for(auto c:t) if(juce::CharacterFunctions::isDigit(c)) digit=true;
   if(digit&&t.length()>=4) modelToken=true;}
 // Hai token hang/dong chung chua du: moi token cua ben ngan hon phai
 // khop (XS+SoundCar khop XS+SoundCard; Behringer+UMC khong khop
 // Behringer+Xenyx). Mot token model co chu so (UMC204HD) thi du.
 size_t shorter=ta.size()<tb.size()?ta.size():tb.size();
 int cover=0;
 for(auto& t:(ta.size()<=tb.size()?ta:tb)) if(hitToken(t,ta.size()<=tb.size()?tb:ta)) ++cover;
 return modelToken||(matches>=2&&cover==(int)shorter);
}
inline bool isZeroGuidIdentity(const juce::String& id){
 auto s=id.toLowerCase().removeCharacters("{}- ");
 return s.contains("00000000000000000000000000000000");}
// Id/identity dang "<prefix>:<suffix>": suffix phai co ky tu that,
// khong chi khoang trang ("asio:", "wasapi-in: " la rong gia).
inline bool hasIdSuffix(const juce::String& s,const char* prefix){
 if(!s.startsWith(prefix)) return false;
 for(auto c:s.fromFirstOccurrenceOf(":",false,false))
  if(c>' ') return true;
 return false;}
// Identity manh phai dung backend cua chinh thiet bi: WinMM mang
// identity "wasapi:..." hay WASAPI mang "asio:..." khong thanh manh,
// suffix rong/GUID 0 cung khong manh.
inline bool strongIdentity(const DeviceInfo& d){
 if(d.backend==BackendKind::WasapiShared
    ||d.backend==BackendKind::WasapiExclusive)
  return hasIdSuffix(d.identity,"wasapi:")
      &&!isZeroGuidIdentity(d.identity);
 if(d.backend==BackendKind::Asio)
  return hasIdSuffix(d.identity,"asio:");
 return false;}
inline bool samePhysicalDevice(const DeviceInfo& a,const DeviceInfo& b){
 if(!isKnownBackend(a.backend)||!isKnownBackend(b.backend)) return false;
 if(a.backend!=b.backend) return false;
 if(a.backend==BackendKind::Asio)
  return hasIdSuffix(a.id,"asio:")&&a.id==b.id;
 if(strongIdentity(a)&&strongIdentity(b)) return a.identity==b.identity;
 // Identity phan cung khac (khong phai model WinMM, khong GUID 0,
 // suffix sau dau ":" khong rong): khac nhau la khac chiec/clock,
 // chan du ten model trung.
 auto hwId=[](const DeviceInfo&d){return d.identity.contains(":")
  &&!d.identity.startsWith("winmm:")&&!isZeroGuidIdentity(d.identity)
  &&[&]{for(auto c:d.identity.fromFirstOccurrenceOf(":",false,false)){
         if(c>' ') return true;}
        return false;}();};
 if(hwId(a)&&hwId(b)) return a.identity==b.identity;
 // WinMM khong con identity wMid/wPid (ba86420): chi khop ten chat +
 // kiem mo ho trong danh sach that (findPairedDevice/validateDevicePair).
 // Identity WASAPI GUID toan 0 = rong, khong chung minh cung chiec.
 if(strongIdentity(a)!=strongIdentity(b)) return sameDeviceName(a.name,b.name);
 return sameDeviceName(a.name,b.name);
}
inline bool validDeviceIdIdentity(const DeviceInfo& d,bool input);
// Kiem tra cap chon tay trong danh sach that: mo ho (hai ung vien cung
// khop) hoac khac identity/clock deu bi chan ngay o open(), khong chi
// o ghep tu dong. Ca hai phia phai pairable that (phat stereo, thu
// ngoai ASIO 1..2) va id dung dinh dang; ASIO cung id nhung ngoai
// danh sach/trung id trong danh sach/phat mono deu khong qua.
inline bool validateDevicePair(const std::vector<DeviceInfo>& devs,
                               const DeviceInfo& in,const DeviceInfo& out){
 if(!isKnownBackend(in.backend)||in.backend!=out.backend) return false;
 if(!pairableInput(in)||!pairableOutput(out)) return false;
 if(!validDeviceIdIdentity(in,true)||!validDeviceIdIdentity(out,false))
  return false;
 if(in.backend==BackendKind::Asio){
  if(in.id!=out.id) return false;
  int hits=0; const DeviceInfo* listed=nullptr;
  for(auto& d:devs)
   if(d.backend==BackendKind::Asio&&d.id==in.id){++hits;listed=&d;}
  return hits==1&&pairableInput(*listed)&&pairableOutput(*listed);}
 if(!samePhysicalDevice(in,out)) return false;
 int inIdx=-1,outIdx=-1;
 for(size_t i=0;i<devs.size();++i){
  if(devs[i].id==in.id&&devs[i].backend==in.backend) inIdx=(int)i;
  if(devs[i].id==out.id&&devs[i].backend==out.backend) outIdx=(int)i;}
 if(inIdx<0||outIdx<0) return false; // ngoai danh sach that: khong bo qua mo ho
 return findPairedDevice(devs,inIdx,false)==outIdx
     && findPairedDevice(devs,outIdx,true)==inIdx;
}
// Ghep thu/phat CUNG mot soundcard/clock: ASIO cung driver; WinMM/WASAPI
// cung backend + ten khop (Line (UMC204HD) <-> Speakers (UMC204HD)).
inline int findPairedDevice(const std::vector<DeviceInfo>& devs,int idx,bool wantInput){
 if(idx<0||idx>=(int)devs.size()) return -1;
 auto& src=devs[(size_t)idx];
 if(!isKnownBackend(src.backend)) return -1; // chua chon backend: khong ghep cap
 if(wantInput?!pairableOutput(src):!pairableInput(src)) return -1;
 if(src.backend==BackendKind::Asio){
  // ASIO thu/phat cung mot driver: chi ghep khi CA hai phia pairable
  // (phat mono/thu 0 kenh khong thanh cap), id dung dang va khong
  // trung id trong danh sach (trung = mo ho, khong doan ban nao).
  if(!pairableInput(src)||!pairableOutput(src)
     ||!hasIdSuffix(src.id,"asio:")) return -1;
  int hits=0;
  for(auto& d:devs)
   if(d.backend==BackendKind::Asio&&d.id==src.id) ++hits;
  return hits==1?idx:-1;}
 // Dem MOI ung vien cung chiec/clock: hon mot ung vien (hai chiec cung
 // model/ten) la mo ho, chan thay vi doan. Identity model WinMM khong
 // duoc tinh la exact.
 int found=-1;
 for(size_t i=0;i<devs.size();++i){auto&d=devs[i];
  if(d.backend!=src.backend) continue;
  if(wantInput?!pairableInput(d):!pairableOutput(d)) continue;
  if(!samePhysicalDevice(src,d)) continue;
  if(found>=0) return -1;
  found=(int)i;}
 return found;
}
// Uu tien TF/delay I-O (Electro dinh chinh 2026-12-28):
// ASIO -> WASAPI Exclusive -> WASAPI Shared -> Wave/WinMM.
// Chi sap xep/uu tien: ghep cap cung soundcard/clock giu nguyen o tren.
inline int backendPriority(BackendKind k){
 switch(k){case BackendKind::Asio:return 0;
  case BackendKind::WasapiExclusive:return 1;
  case BackendKind::WasapiShared:return 2;
  case BackendKind::WinMM:return 3;
  case BackendKind::Unknown:return 4;} return 4;}
inline void sortDevicesByBackendPriority(std::vector<DeviceInfo>& devs){
 std::stable_sort(devs.begin(),devs.end(),[](const DeviceInfo& a,const DeviceInfo& b){
  return backendPriority(a.backend)<backendPriority(b.backend);});}
// Cap mac dinh trong mot backend: uu tien cap du TF (vao>=2 Mea/Ref va
// ra>=2) truoc cap 1/1, roi cap co mot phia >=2, cuoi cung moi cap bat ky.
// Trong cung muc, giu thu tu danh sach (on dinh).
inline bool preferredPairedInBackend(const std::vector<DeviceInfo>& devs,
                                     BackendKind backend,int& inIdx,int& outIdx){
 inIdx=-1;outIdx=-1;
 for(int pass=0;pass<3;++pass)
  for(size_t i=0;i<devs.size();++i){auto& d=devs[i];
   if(d.backend!=backend||!pairableInput(d))continue;
   int pr=findPairedDevice(devs,(int)i,false); if(pr<0)continue;
   int inCh=d.inputChannels,outCh=devs[(size_t)pr].outputChannels;
   bool ok=pass==0?(inCh>=2&&outCh>=2)
          :pass==1?(inCh>=2||outCh>=2):true;
   if(ok){inIdx=(int)i;outIdx=pr;return true;}}
 return false;}
// Cap thu/phat mac dinh: cap du TF 2/2 o backend thap hon thang cap 1/1
// o backend cao hon (TF can Mea+Ref); trong cung muc kenh thi ASIO ->
// WASAPI Exclusive -> WASAPI Shared -> Wave/WinMM. Khong ghep cheo backend.
inline bool preferredPairedDevice(const std::vector<DeviceInfo>& devs,int& inIdx,int& outIdx,
                                  int firstPriority=0){
 inIdx=-1;outIdx=-1;
 for(int pass=0;pass<3;++pass)
  for(int k=0;k<=3;++k){int pri=((firstPriority%4)+4+k)%4;
   for(size_t i=0;i<devs.size();++i){auto& d=devs[i];
    if(backendPriority(d.backend)!=pri||!pairableInput(d))continue;
    int pr=findPairedDevice(devs,(int)i,false); if(pr<0)continue;
    int inCh=d.inputChannels,outCh=devs[(size_t)pr].outputChannels;
    bool ok=pass==0?(inCh>=2&&outCh>=2)
           :pass==1?(inCh>=2||outCh>=2):true;
    if(ok){inIdx=(int)i;outIdx=pr;return true;}}}
 return false;}
// Khong co cap hoan chinh nao: backend mac dinh khong duoc trong khi con
// thiet bi o backend thap hon. Uu tien backend co ca thu+phat (du chua
// ghep duoc cung clock), roi backend co bat ky thiet bi nao, theo thu tu
// ASIO -> WASAPI Exclusive -> WASAPI Shared -> Wave/WinMM.
inline bool preferredBackendFallback(const std::vector<DeviceInfo>& devs,
                                     BackendKind& backend,
                                     int firstPriority=0){
 for(int pass=0;pass<2;++pass)
  for(int k=0;k<=3;++k){int pri=((firstPriority%4)+4+k)%4;
   bool hasIn=false,hasOut=false;
   for(auto& d:devs)if(backendPriority(d.backend)==pri){
    hasIn=hasIn||pairableInput(d);hasOut=hasOut||pairableOutput(d);}
   if(pass==0?(hasIn&&hasOut):(hasIn||hasOut)){
    for(auto& d:devs)if(backendPriority(d.backend)==pri){
     backend=d.backend;return true;}}}
 return false;}
// Khoa chon tay chi co hieu luc khi cap da khoa VAN ghep duoc cung
// soundcard/clock trong danh sach that. Cap khoa mat/rut USB thi
// fallback theo uu tien NGAY SAU backend da mat (ASIO mat ->
// Exclusive->Shared->Wave; backend da mat chi xet cuoi cung khi
// khong con cap nao khac, khong nhay sang driver ASIO khac trong
// khi con cap WASAPI/Wave), bao fellBack o UI, KHONG tu mo/phat
// (Refresh chi doi lua chon).
inline bool lockedPairStillPairable(const std::vector<DeviceInfo>& devs,
                                    BackendKind backend,
                                    const juce::String& inId,
                                    const juce::String& outId){
 if(inId.isEmpty()||outId.isEmpty())return false;
 for(size_t i=0;i<devs.size();++i)
  if(devs[i].backend==backend&&devs[i].id==inId&&pairableInput(devs[i])){
   int pr=findPairedDevice(devs,(int)i,false);
   return pr>=0&&devs[(size_t)pr].id==outId;}
 return false;}
inline bool resolveIoDefaultBackend(const std::vector<DeviceInfo>& devs,
                                    bool choiceLocked,BackendKind current,
                                    const juce::String& lockedInId,
                                    const juce::String& lockedOutId,
                                    BackendKind& wanted,int& inIdx,int& outIdx,
                                    bool& fellBack){
 wanted=current;inIdx=-1;outIdx=-1;fellBack=false;
 if(choiceLocked&&lockedPairStillPairable(devs,current,lockedInId,lockedOutId))
  return false; // cap khoa con ghep duoc: giu nguyen lua chon tay
 // Chi xoay uu tien khi co cap khoa cu the da mat; chua khai id
 // (settings cu/tick backend) thi uu tien chuan ASIO truoc.
 bool lockedLost=choiceLocked
  &&(lockedInId.isNotEmpty()||lockedOutId.isNotEmpty());
 int firstPri=(lockedLost&&isKnownBackend(current))
  ?(backendPriority(current)+1)%4:0;
 if(preferredPairedDevice(devs,inIdx,outIdx,firstPri)){
  wanted=devs[(size_t)inIdx].backend;
  fellBack=choiceLocked;return true;}
 fellBack=choiceLocked;
 return preferredBackendFallback(devs,wanted,firstPri);}
// Settings cu: truong backend luon co (mac dinh/migrate dien 4) nen
// khong chung minh chon tay. Chi khoa khi co id thiet bi da khai hoac
// tick I-O (chon tay backend/thiet bi ghi tick); settings cu thieu ca
// hai thi uu tien ASIO->WASAPI->Wave + fallback quyet dinh.
inline bool settingsBackendChoiceLocked(bool hasInputId,bool hasOutputId,
                                        bool inTicked,bool outTicked){
 return hasInputId||hasOutputId||inTicked||outTicked;}
// Dinh dang id/identity theo backend (doi chieu WASAPI F fix258
// b894d338 / WinMM F dca97fb3): WinMM id winmm-in:/winmm-out:<index>,
// identity winmm:<wMid>:<wPid>:<ten> (chi model; identity rong/legacy
// o cfg cu khong chan o day vi backend doi chieu caps exact truoc khi
// dong stream cu, listed-vs-cfg cung bat lech khi co danh sach);
// WASAPI Shared/Exclusive dung CHUNG tien to id
// wasapi-in:/wasapi-out:<endpoint> (kind phan biet che do, khong co
// tien to wasapi-ex- trong danh sach that), identity
// wasapi:<container> hoac rong khi khong doc duoc ContainerId (ghep
// cap dua ten + mo ho bi chan, identity that doi chieu lai luc open).
// ASIO id asio:<driver>. Suffix id chi khoang trang la rong gia;
// identity mang tien to wasapi:/winmm:/asio: ma suffix rong cung la
// rong gia, chan thay vi coi nhu identity that.
inline bool validDeviceIdIdentity(const DeviceInfo& d,bool input){
 auto suffix=[&](const char* prefix){return hasIdSuffix(d.id,prefix);};
 for(auto p:{"wasapi:","winmm:","asio:"})
  if(d.identity.startsWith(p)&&!hasIdSuffix(d.identity,p)) return false;
 switch(d.backend){
  case BackendKind::WinMM:
   return suffix(input?"winmm-in:":"winmm-out:");
  case BackendKind::WasapiShared: case BackendKind::WasapiExclusive:
   // Identity WASAPI GUID toan 0 la rong gia, chan; identity legacy
   // dang khac de backend/listed doi chieu exact luc open.
   return suffix(input?"wasapi-in:":"wasapi-out:")
    &&!isZeroGuidIdentity(d.identity);
  case BackendKind::Asio:
   return suffix("asio:");
  case BackendKind::Unknown: return false;}
 return false;}
struct StreamConfig{ DeviceInfo input,output; int sampleRate=48000; int bufferFrames=512;
 int inputChannelCount=2; int pairStart=0; }; // da kenh In1..In8, cap Mea/Ref
// Validate TOAN BO cap thu/phat TRUOC khi dong thiet bi cu (AudioEngine
// goi ham nay truoc close()): cung backend/clock, ASIO cung id driver,
// rate nam trong danh sach ho tro neu danh sach co, kenh vao/ra dung
// chieu, buffer hop le, cap khong mo ho trong danh sach that.
// devs rong = bo qua kiem tra "co trong danh sach/mo ho" (AudioEngine
// dung cho ASIO de khong probe lai driver dang chay; van kiem cung
// id/kenh/rate/buffer). Tra chuoi loi, rong = hop le.
inline juce::String validateStreamConfig(const StreamConfig& cfg,
                                         const std::vector<DeviceInfo>& devs){
 auto U=[](const char*t){return juce::String::fromUTF8(t);};
 if(cfg.inputChannelCount<1||cfg.inputChannelCount>8) return U("Số kênh vào không hợp lệ (1..8): ")+juce::String(cfg.inputChannelCount);
 if(cfg.pairStart<0||cfg.pairStart>6||(cfg.pairStart>=cfg.inputChannelCount||(cfg.inputChannelCount>=2&&cfg.pairStart+1>=cfg.inputChannelCount))) return U("Cặp Mea/Ref không hợp lệ: pairStart=")+juce::String(cfg.pairStart);
 // Gioi han san pham hien tai (ghi ro, chua mo rong): rate chi
 // 44,1/48/96 kHz (chua 88,2/192), buffer luy thua 2 64..8192
 // (driver ASIO ep buffer khac se bao loi o backend, khong tu doi).
 if(cfg.sampleRate!=44100&&cfg.sampleRate!=48000&&cfg.sampleRate!=96000)
  return U("Tốc độ lấy mẫu không hỗ trợ: ")+juce::String(cfg.sampleRate);
 if(cfg.bufferFrames<64||cfg.bufferFrames>8192
    ||(cfg.bufferFrames&(cfg.bufferFrames-1))!=0)
  return U("Bộ đệm không hợp lệ (64..8192, lũy thừa 2): ")
        +juce::String(cfg.bufferFrames);
 if(!isKnownBackend(cfg.input.backend)||!isKnownBackend(cfg.output.backend))
  return U("Chưa chọn backend thu/phát (chưa xác lập) — Làm mới rồi chọn I-O");
 if(cfg.input.id.isEmpty()||cfg.output.id.isEmpty())
  return U("Chưa chọn đủ thiết bị thu/phát");
 if(cfg.input.inputChannels==0)
  return U("Chưa xác lập số kênh vào thật của thiết bị thu (backend không đọc được): ")
        +cfg.input.name+U(" — Làm mới hoặc chọn backend/thiết bị khác, không mở khi chưa biết kênh");
 if(cfg.input.inputChannels<0||cfg.input.inputChannels>64)
  return U("Số kênh vào khai không hợp lệ: ")+cfg.input.name;
 // Kenh cheo (outputChannels cua thiet bi thu, inputChannels cua
 // thiet bi phat) cung phai trong mien that 0..64 ke ca khi khong co
 // danh sach doi chieu: khai am/khung la cfg hong, khong mo.
 if(cfg.input.outputChannels<0||cfg.input.outputChannels>64)
  return U("Số kênh ra khai của thiết bị thu không hợp lệ: ")+cfg.input.name;
 if(cfg.output.inputChannels<0||cfg.output.inputChannels>64)
  return U("Số kênh vào khai của thiết bị phát không hợp lệ: ")+cfg.output.name;
 // Kenh yeu cau la tuyet doi In1..InN: phai <= kenh vao THAT cua
 // thiet bi, khong lay kenh khac thay im lang (pairStart Mea/Ref nam
 // trong mien yeu cau nay nen cung duoc bao phu).
 if(cfg.inputChannelCount>cfg.input.inputChannels)
  return U("Chặn: yêu cầu In1..In")+juce::String(cfg.inputChannelCount)
        +U(" (")+juce::String(cfg.inputChannelCount)
        +U(" kênh vào) nhưng thiết bị thu chỉ có ")
        +juce::String(cfg.input.inputChannels)
        +U(" kênh vào thật: ")+cfg.input.name
        +U(" — chọn lại số kênh/thiết bị, không lấy kênh khác thay");
 if(cfg.output.outputChannels==0)
  return U("Chưa xác lập số kênh ra thật của thiết bị phát (backend không đọc được): ")
        +cfg.output.name+U(" — Làm mới hoặc chọn backend/thiết bị khác, không mở khi chưa biết kênh");
 if(cfg.output.outputChannels<0||cfg.output.outputChannels>64)
  return U("Số kênh ra khai không hợp lệ: ")+cfg.output.name;
 // Duong phat hien tai la stereo tuyet doi Out1/Out2 (callback
 // outL/outR, Generator): phat mono khong co hop dong ro thi chan,
 // khong nhan doi/downmix im lang thanh stereo gia.
 if(cfg.output.outputChannels<2)
  return U("Chặn: thiết bị phát chỉ có 1 kênh ra (mono), đường phát hiện tại là stereo Out1/Out2: ")
        +cfg.output.name+U(" — chọn thiết bị phát stereo");
 if(cfg.input.backend!=cfg.output.backend)
  return U("Chặn: thu/phát khác backend/clock — chọn cùng một soundcard");
 if(!validDeviceIdIdentity(cfg.input,true)
    ||!validDeviceIdIdentity(cfg.output,false))
  return U("Chặn: id/identity thiết bị không đúng định dạng backend ")
        +backendName(cfg.input.backend)
        +U(" — Làm mới rồi chọn lại I-O: ")
        +cfg.input.name+" / "+cfg.output.name;
 // Ngoai ASIO chi chung minh In1/In2 tuyet doi pairStart=0: validate
 // chan ngay tai day (truoc khi dong stream cu) thay vi de backend
 // chan sau, va thiet bi thu khai >2 kenh (WinMM caps that) cung chan
 // vi mo 2 kenh co the tron In3-In8, can ASIO.
 if(cfg.input.backend!=BackendKind::Asio
    &&(cfg.inputChannelCount>2||cfg.pairStart!=0
       ||cfg.input.inputChannels>2))
  return U("Chặn: backend ")+backendName(cfg.input.backend)
        +U(" chỉ mở In1/In2, pairStart=0 (yêu cầu In1..In")
        +juce::String(cfg.inputChannelCount)+U(", pairStart=")
        +juce::String(cfg.pairStart)+U(", thiết bị thu khai ")
        +juce::String(cfg.input.inputChannels)
        +U(" kênh) — đa kênh/cặp khác cần ASIO, không cắt kênh/lấy cặp khác thay: ")
        +cfg.input.name;
 auto rateListed=[](const DeviceInfo& d,int rate){
  if(d.sampleRates.empty()) return true; // chua biet: backend se bao loi that
  for(int r:d.sampleRates) if(r==rate) return true;
  return false;};
 if(!rateListed(cfg.input,cfg.sampleRate))
  return U("Thiết bị thu không hỗ trợ ")+juce::String(cfg.sampleRate)
        +U(" Hz: ")+cfg.input.name;
 if(!rateListed(cfg.output,cfg.sampleRate))
  return U("Thiết bị phát không hỗ trợ ")+juce::String(cfg.sampleRate)
        +U(" Hz: ")+cfg.output.name;
 if(cfg.input.backend==BackendKind::Asio){
  if(cfg.input.id!=cfg.output.id)
   return U("Chặn: ASIO thu/phát phải cùng driver/clock");
  if(!cfg.input.id.startsWith("asio:")
     ||cfg.input.id.fromFirstOccurrenceOf(":",false,false).isEmpty())
   return U("ASIO id không hợp lệ: ")+cfg.input.id;
 }else{
  if(cfg.input.id==cfg.output.id)
   return U("Chặn: thu/phát cùng một endpoint, không phải cặp vào/ra");
  if(!samePhysicalDevice(cfg.input,cfg.output))
   return U("Chặn: thu/phát khác thiết bị, khác clock (loopback yêu cầu cùng soundcard): ")
         +cfg.input.name+" / "+cfg.output.name;
 }
 if(!devs.empty()){
  // Doi chieu danh sach THAT: id phai ton tai dung 1 lan (trung id =
  // mo ho), kenh/rate trong danh sach phai dap ung cau hinh (cfg cu
  // khai kenh/rate khong con dung thi chan truoc khi dong thiet bi cu).
  int inHits=0,outHits=0; const DeviceInfo* listedIn=nullptr;
  const DeviceInfo* listedOut=nullptr;
  for(auto& d:devs){
   if(d.backend==cfg.input.backend&&d.id==cfg.input.id){++inHits;listedIn=&d;}
   if(d.backend==cfg.output.backend&&d.id==cfg.output.id){++outHits;listedOut=&d;}}
  if(inHits!=1||outHits!=1)
   return U("Chặn: cặp thu/phát mơ hồ hoặc không còn trong danh sách thiết bị — Làm mới rồi chọn lại: ")
         +cfg.input.name+" / "+cfg.output.name;
  // Listed phai BANG cfg (ten/identity/kenh ca hai chieu), khong chi
  // "du kenh": cfg cu khai stereo ma danh sach that mono (hoac nguoc
  // lai) la mo sai su that, TF/Ref se dung kenh khong ton tai/nhan doi.
  if(listedIn->inputChannels!=cfg.input.inputChannels
     ||listedIn->outputChannels!=cfg.input.outputChannels
     ||listedOut->inputChannels!=cfg.output.inputChannels
     ||listedOut->outputChannels!=cfg.output.outputChannels
     ||listedIn->name!=cfg.input.name||listedOut->name!=cfg.output.name
     ||listedIn->identity!=cfg.input.identity
     ||listedOut->identity!=cfg.output.identity)
   return U("Chặn: cấu hình khai không khớp danh sách thiết bị thật (kênh/tên/identity thu ")
         +juce::String(cfg.input.inputChannels)+"/"+juce::String(listedIn->inputChannels)
         +U(", phát ")+juce::String(cfg.output.outputChannels)+"/"
         +juce::String(listedOut->outputChannels)
         +U(") — Làm mới rồi chọn lại I-O: ")
         +cfg.input.name+" / "+cfg.output.name;
  if(!rateListed(*listedIn,cfg.sampleRate)||!rateListed(*listedOut,cfg.sampleRate))
   return U("Chặn: tốc độ ")+juce::String(cfg.sampleRate)
         +U(" Hz không được thiết bị hỗ trợ theo danh sách thật: ")
         +cfg.input.name+" / "+cfg.output.name;
  if(cfg.input.backend!=BackendKind::Asio
     &&!validateDevicePair(devs,cfg.input,cfg.output))
   return U("Chặn: cặp thu/phát mơ hồ hoặc khác clock — chọn đúng một soundcard trong I-O Config: ")
         +cfg.input.name+" / "+cfg.output.name;
 }
 return {};
}
// Sanitize mau o MOI bien backend/engine: NaN/inf thanh 0 (khong de
// lot vao meter/FFT/convert int la UB), gioi han cuoi +/-0.99 sau trim.
inline float sanitizeSample(float v){return std::isfinite(v)?v:0.0f;}
// Tran mau vao truoc FFT/meter: float huu han cuc lon (driver loi)
// kep +/-4 (+12 dBFS headroom float that), NaN/inf thanh 0. Backend
// sanitize o bien vao (WASAPI) hoac convert bao dam huu han (WinMM
// int16); caller van kep bang ham nay truoc FFT, khong tin backend.
inline constexpr float kMaxInputSample=4.0f;
inline float clampInputSample(float v){
 return std::isfinite(v)?juce::jlimit(-kMaxInputSample,kMaxInputSample,v):0.0f;}
inline float limitSample(float v){
 return std::isfinite(v)?juce::jlimit(-0.99f,0.99f,v):0.0f;}
// MeterState chi co L/R (In1/In2 + Out1/Out2): meter In3..In8 CHUA
// LAM trong hop dong nay, UI da kenh khong duoc hien meter gia.
// Peak/RMS la bien do tuyen tinh huu han >=0 cua block gan nhat
// (vao kep +/-kMaxInputSample, ra kep +/-0.99; mono thi R=0 that,
// khong nhan doi L), frames cong don theo luot chay, xruns la tong
// backend+timestamp hien tai. Doc atomic tu thread bat ky.
struct MeterState{ std::atomic<float> inPeakL{0},inPeakR{0},inRmsL{0},inRmsR{0},outPeakL{0},outPeakR{0};
 std::atomic<uint64_t> frames{0},xruns{0}; std::atomic<bool> running{false}; };
// Callback: (inL,inR,outL,outR,frames,timestampSec,inputChannels).
// frames>0, inL/outL/outR khac null, outL!=outR ghi duoc frames mau,
// buffer vao/ra phan biet (out khong trung in: ghi ra khong duoc pha
// mau vao chua doc het). timestampSec don dieu trong mot luot chay,
// reset khi start lai, nhung KHONG phai dong ho phan cung thong nhat
// giua backend: WASAPI dem frame da giao callback, WinMM co the nhay
// frameCounter bang so frame bo uoc tinh khi gap. Caller khong suy
// do dai mat mau chi tu hieu timestamp; discontinuity la dau hieu
// mat mau that. Timestamp NaN/inf/am la block hong: backend/wrapper
// danh dau discontinuity, caller dem xrun/reset, khong noi mau.
// inputChannels = so kenh vao THAT da mo (1 = mono: inR la im lang,
// KHONG nhan doi inL; TF/Ref khong duoc dung kenh nhan doi lam du
// lieu gia).
// discontinuity=true: mat mau that (WASAPI DATA_DISCONTINUITY/TIMESTAMP_ERROR,
// render ghi thieu) -> AudioEngine reset TF/analyzer truoc khi push block.
using AudioCallback=std::function<void(const float*,const float*,float*,float*,int,double,int,bool)>;
// Da kenh: ins[0..inCount-1] la kenh vao THAT tuyet doi In1..In{inCount}
// (khong lay kenh khac thay), inCount khong vuot inputChannelCount da
// yeu cau. Backend khong mo du so kenh yeu cau phai tra loi o openMulti;
// chi khi da mo ma thiet bi bao it kenh hon thi inCount nho hon yeu cau
// va caller (AudioEngine/Main) phai bao thieu In{inCount+1}.. ro rang.
// Chi ins[0..inCount-1] la con tro khac null, phan biet, doc duoc
// frames mau. ins[inCount..] KHONG duoc doc ke ca con tro: WinMM chi
// khoi tao ptrs[0..nCh-1] (phan con lai chua khoi tao), duong mac
// dinh boc stereo cap im lang o ins[1] khi inCount<2 nhung caller
// khong duoc dua vao do. outL/outR khac null, phan biet, ghi duoc
// frames mau; frames>0.
using AudioCallbackMulti=std::function<void(const float* const*,int,float*,float*,int,double,bool)>;
class IAudioBackend{
public:
 virtual ~IAudioBackend()=default;
 virtual BackendKind kind() const=0;
 virtual std::vector<DeviceInfo> listDevices()=0;
 virtual juce::Result open(const StreamConfig&,AudioCallback)=0;
 virtual juce::Result openMulti(const StreamConfig& cfg,AudioCallbackMulti cb){
  // Mac dinh chi boc duoc callback stereo In1/In2. Yeu cau hon 2
  // kenh ma backend khong ghi de openMulti thi BAO LOI ngay luc mo,
  // khong cat im lang xuong 2 kenh, khong mo thiet bi.
  auto U=[](const char*t){return juce::String::fromUTF8(t);};
  if(!cb) return juce::Result::fail(U("openMulti: chưa có callback đa kênh"));
  if(cfg.inputChannelCount<1||cfg.inputChannelCount>8)
   return juce::Result::fail(U("openMulti: số kênh vào yêu cầu không hợp lệ (1..8): ")
                             +juce::String(cfg.inputChannelCount));
  // pairStart la cap Mea/Ref TUYET DOI trong mien kenh yeu cau: mono
  // chi pairStart=0 (chua co Ref), tu 2 kenh cap phai tron trong
  // In1..In{inputChannelCount}. Duong mac dinh chi mo In1/In2 nen cap
  // khac 0 bi chan o duoi thay vi mo In1/In2 thay im lang.
  if(cfg.pairStart<0||cfg.pairStart>6
     ||cfg.pairStart>=cfg.inputChannelCount
     ||(cfg.inputChannelCount>=2&&cfg.pairStart+1>=cfg.inputChannelCount))
   return juce::Result::fail(U("openMulti: cặp Mea/Ref không hợp lệ: pairStart=")
     +juce::String(cfg.pairStart)+U(", số kênh yêu cầu=")
     +juce::String(cfg.inputChannelCount));
  // Unknown/ngoai mien khong map sang backend nay (khong WinMM/ASIO
  // thay): cfg phai dung kind() cua chinh doi tuong backend duoc mo.
  if(!isKnownBackend(cfg.input.backend)||!isKnownBackend(cfg.output.backend)
     ||cfg.input.backend!=kind()||cfg.output.backend!=kind())
   return juce::Result::fail(U("openMulti: backend thu/phát chưa chọn hoặc không khớp backend ")
     +backendName(kind())+U(" (thu=")+backendName(cfg.input.backend)
     +U(", phát=")+backendName(cfg.output.backend)
     +U(") — chọn lại I-O, không mở thay bằng backend khác"));
  if(cfg.input.id.isEmpty()||cfg.output.id.isEmpty())
   return juce::Result::fail(U("openMulti: chưa chọn đủ thiết bị thu/phát"));
  if(cfg.input.inputChannels==0)
   return juce::Result::fail(U("openMulti: chưa xác lập số kênh vào thật của thiết bị thu: ")
                             +cfg.input.name);
  if(cfg.input.inputChannels<0||cfg.input.inputChannels>64)
   return juce::Result::fail(U("openMulti: số kênh vào khai không hợp lệ: ")
                             +cfg.input.name);
  if(cfg.inputChannelCount>cfg.input.inputChannels)
   return juce::Result::fail(U("openMulti: yêu cầu In1..In")
     +juce::String(cfg.inputChannelCount)
     +U(" nhưng thiết bị thu chỉ có ")+juce::String(cfg.input.inputChannels)
     +U(" kênh vào thật: ")+cfg.input.name);
  if(cfg.output.outputChannels==0)
   return juce::Result::fail(U("openMulti: chưa xác lập số kênh ra thật của thiết bị phát: ")
                             +cfg.output.name);
  if(cfg.output.outputChannels<2||cfg.output.outputChannels>64)
   return juce::Result::fail(U("openMulti: thiết bị phát phải có stereo Out1/Out2 thật: ")
                             +cfg.output.name);
  if(cfg.input.outputChannels<0||cfg.input.outputChannels>64
     ||cfg.output.inputChannels<0||cfg.output.inputChannels>64)
   return juce::Result::fail(U("openMulti: số kênh chéo khai không hợp lệ: ")
                             +cfg.input.name+" / "+cfg.output.name);
  if(cfg.sampleRate!=44100&&cfg.sampleRate!=48000&&cfg.sampleRate!=96000)
   return juce::Result::fail(U("openMulti: tốc độ lấy mẫu không hỗ trợ: ")
                             +juce::String(cfg.sampleRate));
  // Rate da khai trong danh sach thi phai khop, khong de open() tu
  // doi rate im lang; danh sach rong = chua chung minh, backend
  // open phai chung minh format exact nhu validateStreamConfig.
  auto rateListed=[&](const DeviceInfo& d){
   if(d.sampleRates.empty()) return true;
   for(int r:d.sampleRates) if(r==cfg.sampleRate) return true;
   return false;};
  if(!rateListed(cfg.input)||!rateListed(cfg.output))
   return juce::Result::fail(U("openMulti: tốc độ ")+juce::String(cfg.sampleRate)
     +U(" Hz không được thiết bị hỗ trợ theo danh sách đã khai: ")
     +cfg.input.name+" / "+cfg.output.name);
  if(cfg.bufferFrames<64||cfg.bufferFrames>8192
     ||(cfg.bufferFrames&(cfg.bufferFrames-1))!=0)
   return juce::Result::fail(U("openMulti: bộ đệm không hợp lệ (64..8192, lũy thừa 2): ")
                             +juce::String(cfg.bufferFrames));
  // Ngoai ASIO thiet bi thu khai >2 kenh cung chan ngay o duong mac
  // dinh (khop validateStreamConfig): mo In1/In2 tren mix >2 co the
  // tron In3-In8, khong de backend ghi de moi bat duoc.
  if(kind()!=BackendKind::Asio&&cfg.input.inputChannels>2)
   return juce::Result::fail(U("openMulti: backend ")+backendName(kind())
     +U(" chỉ mở In1/In2 nhưng thiết bị thu khai ")
     +juce::String(cfg.input.inputChannels)
     +U(" kênh — đa kênh cần ASIO, không trộn/cắt kênh thay: ")
     +cfg.input.name);
  if(cfg.inputChannelCount>2||cfg.pairStart!=0)
   return juce::Result::fail(U("Backend ")+backendName(kind())
     +U(" chưa hỗ trợ đa kênh: yêu cầu In1..In")
     +juce::String(cfg.inputChannelCount)
     +U(", pairStart=")+juce::String(cfg.pairStart)
     +U(" nhưng đường mặc định chỉ mở tối đa In1/In2, cặp 0 — không cắt kênh/lấy cặp khác thay im lặng; chọn backend hỗ trợ đa kênh hoặc giảm số kênh yêu cầu"));
  // ASIO thu/phat cung mot driver nen id PHAI giong nhau; ngoai ASIO
  // id giong nhau la cung mot endpoint, khong phai cap vao/ra.
  if(kind()==BackendKind::Asio?cfg.input.id!=cfg.output.id
                               :cfg.input.id==cfg.output.id)
   return juce::Result::fail(kind()==BackendKind::Asio
     ?U("openMulti: ASIO thu/phát phải cùng driver/clock")
     :U("openMulti: thu/phát cùng một endpoint, không phải cặp vào/ra"));
  if(!validDeviceIdIdentity(cfg.input,true)
     ||!validDeviceIdIdentity(cfg.output,false))
   return juce::Result::fail(U("openMulti: id/identity thiết bị không đúng định dạng backend ")
                             +backendName(kind())+U(" — Làm mới rồi chọn lại I-O"));
  if(!samePhysicalDevice(cfg.input,cfg.output))
   return juce::Result::fail(U("openMulti: thu/phát khác thiết bị, khác clock (loopback yêu cầu cùng soundcard): ")
                             +cfg.input.name+" / "+cfg.output.name);
  const int requested=cfg.inputChannelCount;
  const double sampleRate=(double)cfg.sampleRate;
  return open(cfg,[cb,requested,sampleRate](const float*l,const float*r,
   float*ol,float*orr,int frames,double ts,int inCh,bool disc){
   if(frames<=0) return; // block rong/am: khong goi callback gia
   // Kep inCount theo so kenh yeu cau: backend stereo bao inCh=2 khi
   // chi yeu cau 1 kenh thi inCount=1; thiet bi thieu kenh giu so
   // that nho hon. Con tro kenh da khai ma null/trung nhau (nhan doi
   // mono thanh stereo gia) thi ha inCount xuong phan lien tuc that
   // tu In1 va danh dau discontinuity, khong dem im lang la kenh that.
   // Timestamp hong va buffer ra trung buffer vao cung la block
   // hong: danh dau discontinuity (giu nguyen ts de caller dem
   // xrun), output alias di scratch o duoi de khong pha mau vao.
   bool badBlock=inCh<0||inCh>2||(inCh>=1&&!l)||(inCh>=2&&!r)
     ||(inCh>=2&&l==r)||!ol||!orr||ol==orr
     ||!std::isfinite(ts)||ts<0
     ||(ol&&(ol==l||ol==r))||(orr&&(orr==l||orr==r));
   int n=inCh>=2?2:(inCh==1?1:0);
   if(n>requested) n=requested;
   if(!l) n=0; else if(n==2&&(!r||l==r)) n=1;
   // Silence/scratch du cho mot lat toi da 8192 frame; block dai hon
   // chia lat, timestamp cong dung offset. Khong cap phat trong
   // callback, khong doc/ghi vuot mang im lang 1 mau nhu ban cu.
   static const float silence[8192]={};
   static thread_local float scratchL[8192];
   static thread_local float scratchR[8192];
   for(int off=0;off<frames;off+=8192){
    const int m=frames-off<8192?frames-off:8192;
    const float* ins[2]={l?l+off:silence,r?r+off:silence};
    float* outL=(ol&&ol!=l&&ol!=r)?ol+off:scratchL;
    float* outR=(orr&&orr!=ol&&orr!=l&&orr!=r)?orr+off:scratchR;
    cb(ins,n,outL,outR,m,ts+(double)off/sampleRate,
       off==0&&(disc||badBlock));}});}
 // Lifecycle: start() hai lan/sau deviceLost tra loi, khong xoa
 // lost/xrun; stop()/close() lap lai an toan; khong goi lifecycle tu
 // audio callback (WinMM chan tu worker, WASAPI join thread capture).
 // xruns reset o moi start() duoc chuan bi, sau close() xruns=0,
 // deviceLost=false, latencyFrames=0, status chi con loi gan nhat/
 // lich su. status/xruns/deviceLost/latencyFrames doc snapshot/
 // atomic, goi duoc tu thread bat ky (latency WinMM doc mirror
 // atomic outQueuedFrames, khong doc WAVEHDR dwFlags cheo thread).
 // latencyFrames la uoc tinh, khong phai round-trip phan cung:
 // WASAPI moi phia max(buffer that, GetStreamLatency hop le) + queue
 // ra (khong cong buffer+stream latency dem trung; stream latency
 // khong bao/<=0/>10s la chua xac lap, phia do chi tinh buffer),
 // WinMM 4 buffer thu + frame phat dang xep (can duoi, khong gom
 // dem driver/USB). Da mo chua chay van co the nonzero, 0 = chua
 // mo/chua xac lap; backend khong ghi de latency/xrun/deviceLost
 // thi 0/false la CHUA XAC LAP, khong phai da do bang 0. Validate
 // loi o open/openMulti thi stream cu giu nguyen; loi khoi tao
 // endpoint sau validate co the da dong stream cu (WASAPI), caller
 // khong hua stream cu con song khi open loi.
 virtual juce::Result start()=0; virtual void stop()=0; virtual void close()=0;
 virtual juce::String status() const=0;
 virtual int latencyFrames() const{return 0;} virtual uint64_t xruns() const{return 0;}
 virtual bool deviceLost() const{return false;}
};
}
