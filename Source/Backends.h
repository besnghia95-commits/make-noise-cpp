#pragma once
#include <memory>
#include "AudioTypes.h"
namespace mn {
// Hop dong factory vong G (doi chieu WASAPI F 4b08503e / WinMM
// F dca97fb3 / AudioTypes F d1587dc4; ASIO phia Vibe chua co file canonical
// phia Make de doi chieu, callback inCh/discontinuity con ghi no):
// - Moi factory tra backend dung kind() tuong ung, hoac nullptr tren
//   nen tang khong ho tro (WASAPI/WinMM ngoai Windows). Caller phai
//   kiem nullptr; makeBackendForKind() o duoi con kiem kind() cua
//   object tra ve va huy object neu lech (factory/ASIO tra sai kind
//   khong thanh backend dung duoc). AudioEngine vong G dung helper
//   nay cho ca listAllDevices lan open/restore, khong switch rieng.
// - listDevices() chi khai kenh/rate da chung minh mo duoc: WASAPI
//   capture mix >2 kenh khai 0 kenh/khong rate (format stereo co the
//   tron In3-In8, can ASIO), WinMM thu >2 kenh khai kenh caps that
//   nhung open() chan vi cung ly do. Identity WASAPI ContainerId la
//   manh; WinMM wMid/wPid+ten chi la model, khong chung minh cung
//   chiec/clock, hai chiec cung model/ten la mo ho va bi chan khi mo.
// - open()/openMulti() deu validate day du truoc khi dong stream cu:
//   kind thu/phat phai dung kind() (Unknown/backend khac khong map),
//   rate 44100/48000/96000, buffer 64..8192 luy thua 2, yeu cau
//   In1..In2 pairStart=0, phat stereo Out1/Out2; hon 2 kenh/cap khac
//   0 bao loi can ASIO, khong cat kenh/lay cap khac thay im lang.
//   In1 tuyet doi: mo format theo kenh that roi lay kenh 1, khong
//   downmix L+R thanh In1 gia. Validate loi thi stream cu giu nguyen;
//   loi khoi tao endpoint sau validate co the da dong stream cu
//   (WASAPI), caller khong duoc hua stream cu con song khi open loi.
// - start() hai lan / sau deviceLost tra loi, khong xoa lost/xrun;
//   stop()/close() lap lai an toan. Lifecycle (open/openMulti/start/
//   stop/close) khong goi tu audio callback: WinMM chan open/start tu
//   worker va stop/close tu worker chi ha co/bao ket, WASAPI stop/
//   close join thread capture nen goi tu callback se tu cho chinh no.
// - status()/xruns()/deviceLost() chi thiet bi/luot hien tai: xruns
//   reset o moi start() thanh cong duoc chuan bi (khong cong don tu
//   luc open), sau close() xruns=0/deviceLost=false/latency=0, status
//   chi con ghi "loi gan nhat"/lich su leak WinMM, khong cong vao
//   xruns hien tai. Backend chua ghi de latency/xrun/deviceLost thi
//   mac dinh 0/false nghia la CHUA XAC LAP, UI khong hien nhu da do.
// - latencyFrames() la uoc tinh, khong phai round-trip phan cung:
//   WASAPI moi phia = max(buffer that, GetStreamLatency neu driver
//   bao hop le) roi cong queue ra dang cho (khong cong buffer +
//   stream latency vi phan sau thuong nam trong buffer, dem trung);
//   stream latency khong bao/<=0/>10s la chua xac lap, phia do chi
//   tinh buffer. WinMM = 4 buffer thu xep hang + frame phat dang
//   xep theo mirror atomic outQueuedFrames (can duoi, khong gom
//   dem driver/USB). Da mo chua chay van co so uoc tinh nonzero,
//   0 = chua mo/chua xac lap. status/xruns/deviceLost/latency doc
//   snapshot/atomic, goi duoc tu thread bat ky; latency WinMM
//   khong con doc WAVEHDR dwFlags cheo thread.
std::unique_ptr<IAudioBackend> makeWinMmBackend();
std::unique_ptr<IAudioBackend> makeWasapiBackend(bool exclusive);
std::unique_ptr<IAudioBackend> makeAsioBackend();
// Factory theo kind dung chung: Unknown/ngoai mien tra nullptr ngay,
// khong map sang WinMM/ASIO; object factory tra ve ma kind() lech
// kind yeu cau cung bi huy va tra nullptr.
inline std::unique_ptr<IAudioBackend> makeBackendForKind(BackendKind k){
 std::unique_ptr<IAudioBackend> backend;
 switch(k){
  case BackendKind::WinMM:backend=makeWinMmBackend();break;
  case BackendKind::WasapiShared:backend=makeWasapiBackend(false);break;
  case BackendKind::WasapiExclusive:backend=makeWasapiBackend(true);break;
  case BackendKind::Asio:backend=makeAsioBackend();break;
  case BackendKind::Unknown:return nullptr;
  default:return nullptr;}
 if(backend&&backend->kind()!=k) return nullptr;
 return backend;}
}
