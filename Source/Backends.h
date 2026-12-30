#pragma once
#include <memory>
#include "AudioTypes.h"
namespace mn {
// Hop dong factory vong T (doi chieu WASAPI S 40902457 / WinMM
// S 536112dc / AudioTypes S a3b37586;
// ASIO phia Vibe chua co file canonical phia Make de doi chieu,
// callback inCh/discontinuity + openMulti da kenh con ghi no):
// - Moi factory tra backend dung kind() tuong ung, hoac nullptr tren
//   nen tang khong ho tro (WASAPI/WinMM ngoai Windows). Caller phai
//   kiem nullptr; makeBackendForKind() o duoi con kiem kind() cua
//   object tra ve va huy object neu lech (factory/ASIO tra sai kind
//   khong thanh backend dung duoc). AudioEngine dung helper nay cho
//   ca listAllDevices lan open/restore, khong switch rieng.
// - listDevices() chi khai kenh/rate da chung minh mo duoc exact:
//   WASAPI capture mix >2 kenh khai 0 kenh/khong rate (format stereo
//   co the tron In3-In8, can ASIO). WinMM chi khai rate khi co bit
//   dwFormats 16-bit dung kenh format se mo (thu mono bit mono,
//   thu/phat stereo bit stereo) VA query WAVE_FORMAT_QUERY|DIRECT
//   thanh cong; query ALLOCATED (dang mo) giu khai theo bit caps de
//   mo lai khong tu chan, loi query khac khong khai rate do. Phat
//   mono/kenh 0/>64 va thu kenh 0/>64 khong khai rate gia, note ro.
//   WASAPI listDevices khong phat endpoint id chua khoang trang/ky
//   tu dieu khien/dai bat thuong/suffix khong co chu/so nao (id
//   that dang {0.0.x...}.{guid}; id khong mo duoc thi khong phat
//   roi de tang tren loc bo im lang); render mix >2 kenh note ro
//   chi mo stereo Out1/Out2, kenh con lai cua mix khong dung.
//   Ten thiet bi ve sinh tai nguon C0/DEL + C1 (U+0080-009F) +
//   bidi override/isolate (U+202A-202E/U+2066-2069) + BOM giua
//   chuoi + zero-width (U+200B-200F/U+2060) + tach dong/doan
//   (U+2028/U+2029) + format vo hinh (U+00AD/U+061C/U+180E/
//   U+206A-206F/U+FFF9-FFFB) + format vo hinh Main M (U+034F/
//   U+17B4/U+17B5/U+2800/U+3164/U+FFA0/U+1BCA0-1BCA3/
//   U+1D173-1D17A/U+E0001/U+E0020-E007F) + format vo hinh
//   vong N (variation selector U+FE00-FE0F/U+E0100-E01EF,
//   hangul filler U+115F/U+1160, object replacement U+FFFC,
//   noncharacter U+FDD0-FDEF + xFFFE/xFFFF moi mat phang, tag
//   chua gan U+E0080-E00FF) + format vo hinh vong O (Mongolian
//   variation selector U+180B-180D/U+180F, U+2065, specials
//   U+FFF0-FFF8) + toan tu vo hinh vong P (U+2061-2064,
//   AudioTypes S da gom ca hai mien vao helper chung) +
//   format Cf con sot vong Q (U+0600-0605/U+06DD/U+070F/
//   U+0890-0891/U+08E2/U+110BD/U+110CD/U+13430-1343F) +
//   surrogate le U+D800-DFFF/codepoint qua U+10FFFF
//   (AudioTypes S da gom ca hai mien vao helper chung, hai
//   backend S giu ve sinh/chon rieng tai nguon vo hai trung)
//   thanh
//   khoang trang;
//   khoang trang
//   Unicode (NBSP U+00A0, ogham U+1680, U+2000-200A, narrow
//   U+202F, medium U+205F, ideographic U+3000) trong ten
//   friendly/caps chuan hoa thanh khoang trang thuong, khoang
//   trang lien tiep gop mot dau cach (quet ten tho tran 8192 ky
//   tu, ten hai dau cach khong gia mao ten mot dau cach); dau
//   to hop mo coi dau ten/sau khoang trang (WinMM ca sau dau hai
//   cham phan ten identity) thanh khoang trang qua helper chung
//   isCombiningMarkChar/hasOrphanCombiningMark AudioTypes S
//   (da gom mien dau to hop Hebrew/Arabic/Indic/Tibetan/kana
//   U+05B0-05BD/U+05BF/U+05C1-05C2/U+05C4-05C7/U+064B-065F/
//   U+0670/U+06D6-06DC/U+06DF-06E4/U+06E7-06E8/U+06EA-06ED/
//   nukta Indic/U+0C56/U+0DCA/U+0F71-0F84/U+3099/U+309A),
//   cong dau accent Hebrew U+0591-05AF/Arabic U+0610-061A vong S
//   va dau Arabic Extended-B U+0898-089F/Extended-A
//   U+08CA-08E1/U+08E3-08FF + Indic stress/Vedic/Devanagari Ext
//   vong T (tru U+1CE1 Mc chua xet) hai backend xet them tai
//   nguon (AudioTypes T chua gom mien accent/stress); fullwidth
//   U+FF01-FF5E trong ten friendly/caps chuan hoa ve ASCII khi doc
//   (ten listed fullwidth khop ten ASCII trong identity exact,
//   ngoai mien U+FF5F giu nguyen), tieng Viet phan ra sau chu goc
//   giu nguyen, cat kep (WASAPI 256, WinMM caps 32)
//   dung truoc dau to hop cua chu cuoi thi lui ca cum chu+dau o
//   bien khi con noi dung that phia truoc; cum chu+dau chiem tron
//   tran 256 thi giu phan da cat, khong lui ve rong/fallback mat
//   ten that:
//   WASAPI friendly name kep 256 ky tu, WinMM capsName doc
//   bounded dung szPname[MAXPNAMELEN] 32 ky tu (helper ve sinh
//   kep 256 chi cho ten cfg/identity, phan ten winMmIdentity
//   toi da 32), dung chung list/doi chieu open/watchdog; ten
//   rong/toan khoang trang (ke ca khoang trang Unicode)/toan
//   dieu khien/filler ve fallback
//   WASAPI+duoi endpoint id da ve sinh / WinMM) de ten driver
//   khong gia mao endpoint khac va tang tren khong loai ca
//   endpoint; ten sach giu nguyen ngoai gop khoang trang lien
//   tiep va trim khoang trang dau/cuoi (gom khoang trang sinh
//   tu ve sinh format/dau mo coi dau ten, " Line" khong gia mao
//   "Line" tren UI ma cfg khac nhau; phan ten identity WinMM
//   trim theo ten caps). Identity WASAPI
//   ContainerId la manh chi khi GUID text dung dang
//   {8-4-4-4-12 hex} khac GUID 0 (chuoi cut/thieu ngoac/sai
//   gach/khong hex khong thanh identity manh gia; validate
//   backend WASAPI S va strongIdentity/validDeviceIdIdentity
//   AudioTypes S deu siet identity khong rong dung dang
//   wasapi:{8-4-4-4-12 hex} khac GUID 0, suffix khong GUID/
//   thieu ngoac/cut/legacy khong tien to/tien to backend khac
//   chan truoc khi dong stream cu (identity rong khong doc duoc
//   ContainerId van qua), hex hoa van nhan vi open doi chieu
//   lower-case; fixture wasapi:{container-A} khong con manh),
//   so GUID khong phan biet
//   hoa/thuong nhung dang luu canonical tien to thuong; WinMM
//   wMid/wPid+ten chi la model, khong chung minh cung chiec/clock,
//   hai chiec cung model/ten la mo ho va bi chan khi mo, con khac
//   wMid/wPid la khac model chac chan va bi chan cung (driver khai
//   pid khac nhau hai chieu cung mot chiec thi WinMM khong mo cap
//   do, phai di WASAPI/ASIO, khong tu noi o backend). Id/identity
//   chuan hoa AudioTypes L: WinMM winmm-in/out:<index so thuan toi
//   da 6, khong khoang trang/so 0 dan dau>, identity
//   winmm:<wMid>:<wPid>[:ten] WORD 0..65535, phan ten neu co phai
//   co chu that va toi da 32 ky tu (rong/toan khoang trang la gia);
//   identity backend WinMM S phat ra exact
//   winmm:<mid>:<pid>:<ten> voi phan ten bang ten cfg, validate
//   backend va validDeviceIdIdentity AudioTypes S deu chan
//   identity legacy khong tien to/thieu phan ten/phan ten lech
//   ten cfg truoc khi dong stream cu; WASAPI id/identity
//   khong khoang trang/ky tu dieu khien, GUID toan 0 la rong/gia;
//   identity tien to da biet sai backend hoac dang hoa
//   (WASAPI:/WinMM:/ASIO:) hoac suffix rong/chi ky tu vo hinh la
//   gia (hasIdSuffix/samePhysicalDevice AudioTypes S), khong la bang
//   chung cung chiec va khong di duong legacy hw:; identity moi backend
//   khong khoang trang dau/cuoi; identity rong/legacy khong tien
//   to da biet giu doi chieu exact luc open. Ghep cap: ten generic
//   giong het khong tu ghep, token fallback wasapi/winmm/asio la
//   generic khong dong gop ghep cap, ASIO chi ghep khi hai phia
//   pairable + id dung dang + khong trung id + rate dung duoc:
//   phia da khai ma khong co rate san pham nao dung duoc
//   (44,1/48/96k) thi khong ghep ke ca phia kia chua khai (khai
//   rac la da chung minh khong mo duoc o rate san pham); mot phia
//   chua khai chi ghep khi phia kia co rate san pham, ca hai
//   chua khai van ghep de backend open chung minh exact, hai phia
//   da khai phai co rate san pham chung;
//   danh sach rate da khai sai dang backend that ghi ra
//   (validDeclaredRates AudioTypes S: toi da 64, khong trung,
//   rate duong; ngoai ASIO chi 44,1/48/96k, ASIO duoc khai rate
//   driver ngoai mien san pham) khong ghep/validate/fallback;
//   id/identity sai dang trong danh sach khong ghep/chon mac dinh,
//   khoa cap trung id mo ho (ke ca ban khong pairable) khong giu
//   bang doan. Kenh cheo WinMM khac 0 khong pairable va bi chan o
//   validateStreamConfig/openMulti AudioTypes S (thu khong co
//   kenh ra, phat khong co kenh vao), kenh cheo ngoai 0..64
//   khong pairable; kenh cheo ASIO that va WASAPI trong 0..64
//   giu nguyen. validateDevicePair: cfg thu/phat phai bang listed
//   ve ten/identity/kenh ca hai chieu/sampleRates khai ca ASIO
//   lan ngoai ASIO, trung id bi chan ke ca ban trung khong
//   pairable, ASIO listed phai co rate san pham dung duoc, listed
//   khong pairable bi chan; validateStreamConfig cung doi chieu
//   listed exact ve ten/identity/kenh/sampleRates (cfg khai
//   thua/thieu rate so danh sach that la chan, Refresh chon lai)
//   va chan sampleRates sai dang validDeclaredRates ca hai phia.
//   preferredBackendFallback chi dem thiet bi pairable + id/
//   identity dung dang theo chieu va rate dung duoc hoac chua
//   khai; backend chi khai rate ngoai mien san pham khong thang
//   backend thap hon co thiet bi dung duoc. WASAPI Shared/Exclusive chung
//   tien to id wasapi-in:/wasapi-out:, kind phan biet che do.
// - open()/openMulti() deu validate day du truoc khi dong stream cu:
//   kind thu/phat phai dung kind() (Unknown/backend khac khong map),
//   rate 44100/48000/96000, buffer 64..8192 luy thua 2, yeu cau
//   In1..In2 pairStart=0, phat stereo Out1/Out2; hon 2 kenh/cap khac
//   0 bao loi can ASIO, khong cat kenh/lay cap khac thay im lang.
//   Kenh cheo cfg (input.outputChannels/output.inputChannels):
//   WASAPI ngoai 0..64 chan, WinMM khac 0 chan (thu WinMM khong
//   co kenh ra, phat khong co kenh vao); thiet bi thu WASAPI cfg
//   khai >2 kenh chan ngay o validate (mix >2 tron In3-In8, can
//   ASIO), khong dong stream cu roi moi fail o mix that.
//   openMulti mac dinh (AudioTypes S) cung chan thu >2 kenh ngoai
//   ASIO, sampleRates sai dang validDeclaredRates va rate da khai
//   khong khop truoc open(); ASIO cung id driver
//   qua duong mac dinh stereo, khac id/ngoai ASIO cung endpoint chan.
//   In1 tuyet doi: mo format theo kenh that roi lay kenh 1, khong
//   downmix L+R thanh In1 gia. WASAPI kenh format capture suy tu
//   mix that khong tu cfg khai: endpoint stereo luon mo stereo lay
//   kenh 1 theo stride ke ca chi yeu cau In1 (cfg khai 1 kenh khong
//   mo mono de shared engine downmix), endpoint mono mo mono, yeu
//   cau vuot mix that chan ro truoc Initialize, mix >2 chan can
//   ASIO. Id/identity sai dang/tien to backend khac/dang hoa/GUID
//   toan 0/ten identity WinMM rong/dai bat thuong >1024 (note
//   cfg; ten cfg WASAPI >256 chan vi ten that da ve sinh kep 256
//   khong the khop, ten cfg WinMM >32/identity WinMM >50/phan
//   ten identity >32 chan theo szPname that (tien to
//   winmm:<mid>:<pid>: toi da 18 + ten caps toi da 32; AudioTypes
//   P validDeviceIdIdentity da dong bo tran 32/50 nay thay tran
//   cu 256/274), endpoint id WASAPI suffix
//   >1000 hoac khong co chu/so chan vi listDevices khong phat
//   id nhu vay; ten cfg rong/toan khoang trang chan ca hai
//   backend, identity WinMM rong/toan khoang trang chan,
//   identity WASAPI chua khoang trang o bat ky vi tri nao chan
//   vi identity that wasapi:{guid} khong khoang trang hoac rong)
//   va ten/identity/note cfg chua ky tu tho chan o validate
//   truoc khi dong stream cu: hasControlChar AudioTypes S gom
//   C0/DEL/C1/zero-width/tach dong-doan/bidi/BOM + format vo
//   hinh U+00AD/U+061C/U+180E/U+206A-206F/U+FFF9-FFFB + format
//   Main M (U+034F/U+17B4/U+17B5/U+2800/U+3164/U+FFA0/
//   U+1BCA0-1BCA3/U+1D173-1D17A/U+E0001/U+E0020-E007F) + format
//   vong N (variation selector U+FE00-FE0F/U+E0100-E01EF, hangul
//   filler U+115F/U+1160, object replacement U+FFFC,
//   noncharacter U+FDD0-FDEF + xFFFE/xFFFF moi mat phang, tag
//   chua gan toi U+E00FF) + format vong O (Mongolian variation
//   selector U+180B-180D/U+180F, U+2065, specials U+FFF0-FFF8) +
//   toan tu vo hinh vong P (U+2061-2064) + format Cf con sot
//   vong Q (U+0600-0605/U+06DD/U+070F/U+0890-0891/U+08E2/
//   U+110BD/U+110CD/U+13430-1343F) + surrogate le
//   U+D800-DFFF/codepoint qua U+10FFFF (AudioTypes S gom ca
//   ba mien) qua helper chung isInvisibleOrControlChar
//   (validDeviceIdIdentity hai phia gom note va tran
//   ten/identity/suffix tren, ghep cap/validateStreamConfig/
//   openMulti ke ca ASIO cung chan, suffix chi ky tu format/
//   surrogate khong tinh ky tu that/khong thanh identity manh;
//   ten rong/toan khoang trang moi backend, identity WinMM
//   rong/toan khoang trang, identity WASAPI chua khoang trang,
//   suffix WASAPI khong chu/so ASCII cung chan o AudioTypes S);
//   khoang trang Unicode
//   (NBSP/ogham/U+2000-200A/narrow/medium/ideographic) tho trong
//   ten/id/identity cung chan o validDeviceIdIdentity AudioTypes
//   P qua isUnicodeSpaceChar/hasUnicodeSpaceChar dung chung
//   (backend bo ban sao cuc bo, note chi hien thi van cho phep
//   khoang trang Unicode, ten/phan ten identity WinMM toan
//   khoang trang Unicode la rong gia, suffix chi khoang trang
//   Unicode khong tinh ky tu that);
//   toan tu vo hinh vong P/format Cf con sot/surrogate le tho
//   trong ten/identity/id/note nay chan qua helper chung
//   AudioTypes S o ghep cap/validate/openMulti ke ca ASIO (hai
//   backend S giu chan rieng tai nguon/validEndpointId vo hai
//   trung truoc khi dong stream cu); dau to hop mo coi dau ten/sau
//   khoang trang (WinMM ca sau dau hai cham phan ten identity)
//   trong ten/id/identity/note chan qua hasOrphanCombiningMark
//   AudioTypes S (da gom mien Hebrew/Arabic/Indic/Tibetan/kana)
//   cong dau accent Hebrew U+0591-05AF/Arabic U+0610-061A vong S
//   va dau Arabic Extended/Indic stress vong T hai backend xet
//   them o validate/validEndpointId (endpoint id WASAPI/WinMM
//   ASCII chua dau to hop/accent/stress bat ky vi tri cung chan;
//   suffix chi dau to hop khong tinh ky tu that o hasIdSuffix/
//   identity legacy/phan ten WinMM); cfg ten/id/identity/note
//   con fullwidth U+FF01-FF5E chan o validate hai backend (dung
//   chung helper hasFullwidthChar AudioTypes T, hai backend T bo
//   ban sao cuc bo tranh ambiguous) truoc khi dong stream cu vi
//   khong khop ten listed da
//   chuan hoa ASCII/id/identity ASCII that (ngoai mien U+FF5F
//   giu nguyen); cfg ten moi
//   backend chua khoang trang doi va identity WinMM chua khoang
//   trang doi chan o validDeviceIdIdentity AudioTypes S (ten/
//   identity da gop mot dau cach khi doc), cfg ten moi backend
//   ke ca ASIO va identity moi backend chua khoang trang
//   dau/cuoi chan o validDeviceIdIdentity/validWinMmIdentity
//   AudioTypes S (phan ten identity WinMM xet sau
//   winmm:<mid>:<pid>:, ten WinMM chua ": " o giua van hop le;
//   note khoang trang dau/cuoi van cho phep; AudioEngine da
//   trim ten listed ke ca ASIO); tieng Viet phan ra sau chu goc giu
//   nguyen qua validate, note van cho phep khoang trang
//   doi/Unicode, khong qua validate roi moi lech doi chieu ten
//   endpoint/caps da ve sinh luc open. Cfg cu chua format vong
//   O/toan tu vo hinh vong P/format Cf con sot vong Q/
//   surrogate le/dau to hop mo coi (ke ca mien Hebrew/Arabic/
//   Indic/Tibetan/kana, dau accent Hebrew/Arabic vong S va dau
//   Arabic Extended/Indic stress vong T)/fullwidth U+FF01-FF5E
//   trong ten/id/identity/note,
//   identity WASAPI khong GUID exact/legacy, identity WinMM
//   legacy/thieu phan ten/phan ten lech ten cfg, ten/identity
//   khoang trang doi, ten moi backend ke ca ASIO/identity moi
//   backend/phan ten identity WinMM khoang trang dau/cuoi, hoac
//   khoang trang Unicode trong ten/id/identity phai Lam
//   moi/chon lai I-O. StringFromGUID2 tra chuoi rong/cut/sai
//   dang GUID/GUID 0 khong cong bo identity wasapi: suffix
//   rong/gia. Rate cfg da khai: sampleRates khong rong ma
//   khong chua rate chon thi chan o validate truoc khi dong
//   stream cu (WASAPI/WinMM, listDevices chi hua rate exact da
//   probe/query); ca hai backend con chan danh sach sai dang
//   validDeclaredRates (trung, khong duong, dai >64, ngoai ASIO
//   chua rate ngoai 44,1/48/96k). Danh sach rong = chua chung
//   minh, khong chan o lop
//   backend nay, open phai chung minh format exact va
//   validateStreamConfig doi chieu sampleRates listed exact
//   quyet dinh.
//   Cu phap MSVC: explicit template argument viet
//   std::min<...>/std::max<...> khong ngoac quanh ten ham
//   (dang (std::min)<...> la loi C2275 CI259, WASAPI S ke
//   thua sua nay); (std::max)(...)/(std::min)(...) khong
//   explicit template giu de chan macro windows.h.
//   Format phai exact: WASAPI chi mo
//   candidate probe S_OK (extensible truoc plain trong cung
//   format, plain format cao hon truoc extensible format thap
//   hon de khong ha do phan giai khi con format exact cao hon,
//   gom plain float32; khong plain int24-trong-32 vi can trai/
//   phai mo ho), Initialize tra AUDCLNT_E_UNSUPPORTED_FORMAT thi
//   thu candidate exact ke tiep bang IAudioClient moi, khong mo
//   closest/AUTOCONVERTPCM; exclusive duration khong ngan hon min
//   period thiet bi (GetDevicePeriod, min hop ly 0<min<=1s, so
//   rac giu duration yeu cau) de buffer 64/128 duoi min period
//   khong bi Initialize tu choi du format exact, buffer that doc
//   lai GetBufferSize va >10 giay theo sampleRate thi chan ro
//   nhu stream latency >10s (khong de latency/queue/scratch
//   phinh theo so driver rac), aligned buffer exclusive >10
//   giay cung chan ro truoc retry va referenceTimeForFrames tra
//   0 cho frame >10 giay, khong retry theo duration driver rac,
//   status hien yeu cau/that rieng;
//   channel mask extensible lay tu mix format khi so bit khop
//   kenh se mo va dung vi tri tuyet doi (stereo chi dung
//   FRONT_LEFT|FRONT_RIGHT, mask hai bit center/back khong thanh
//   In1/In2 hay Out1/Out2 gia; mono chi giu mot bit loa
//   SPEAKER_* 0..17 that, bit la ngoai mien loa ve FRONT_CENTER
//   chuan de probe exact quyet dinh, khong mo mono vi tri khong
//   xac dinh thanh In1 gia),
//   lech/rong giu mask chuan de probe exact quyet dinh. WinMM query
//   va open that hai chieu kem WAVE_FORMAT_DIRECT, ACM khong duoc
//   tu doi rate/kenh/bit (resample/downmix im lang), khong exact
//   thi loi ro. Validate loi thi stream cu giu nguyen; loi khoi tao
//   endpoint sau validate co the da dong stream cu (WASAPI), caller
//   khong duoc hua stream cu con song khi open loi.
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
//   Status WASAPI hien dang format da mo (extensible/thuong) tu
//   snapshot mot atomic moi phia, chi cong bo sau Initialize xong.
//   Stall thu tinh tu Start ke ca chua packet/callback dau tien
//   (WASAPI van giao packet SILENT khi im lang, WinMM moc
//   timeGetTime==0 luc wrap khong tat watchdog ca luot): >1s
//   khong packet/callback la stall that, dem xrun+gap mot lan moi
//   dot, status hien stall, packet/callback tro lai thi xoa co.
// - latencyFrames() la uoc tinh, khong phai round-trip phan cung:
//   WASAPI moi phia = max(buffer that, GetStreamLatency neu driver
//   bao hop le, doi frame lam tron len) roi cong queue ra dang cho
//   chi khi dang chay va chua mat thiet bi (khong cong buffer +
//   stream latency vi phan sau thuong nam trong buffer, dem trung;
//   queue stale sau deviceLost khong bao gio phat, cong vao la
//   latency cao gia, status cung khong cong queue stale); stream
//   latency khong bao/<=0/>10s la chua xac lap, phia do chi tinh
//   buffer; doc lai sau Start thanh cong, doc lai loi/vo ly giu so
//   da xac lap o open. WinMM = 4 buffer thu xep hang (uoc tinh da
//   mo) + frame phat dang xep theo mirror atomic outQueuedFrames,
//   moi buffer kep o framesPerBuffer de mirror hong/stale khong
//   bao latency phinh gia, chi khi dang chay va chua mat thiet
//   bi (can duoi, khong gom
//   dem driver/USB), mirror xoa ngay khi stop (ke ca stop tu
//   worker)/close/start, khong giu frame cu sau lost/stop.
//   Da mo chua chay van co so uoc tinh nonzero, 0 = chua mo/chua xac
//   lap. status/xruns/deviceLost/latency doc snapshot/atomic, goi
//   duoc tu thread bat ky; latency WinMM khong doc WAVEHDR dwFlags
//   cheo thread, snapshot WASAPI format/latency khong lech cap.
// CI277 duong loi audio-backend (hop dong chung, khong nới
// selftest): open/start loi (ke ca driver/thread nem ngoai le)
// tra Result fail ro, khong sap/treo, khong doi trang thai dang
// chay thanh nua vo (AudioEngine khoi phuc thiet bi cu + chay lai
// neu truoc do dang chay; WASAPI Exclusive loi fallback Shared
// cung endpoint, status bao ro, khong gia danh Exclusive).
// Callback loi / audio thread loi / buffer loi nghiem trong /
// thiet bi mat / rate-kenh-format doi giua chung: dung an toan
// (running=false, Generator tat o AudioEngine, dau ra im lang),
// deviceLost()=true + status() ghi ro ly do, owner dong/mo lai
// tu thread ngoai callback. Ngoai le khong thoat khoi audio
// thread/callback vao driver.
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
