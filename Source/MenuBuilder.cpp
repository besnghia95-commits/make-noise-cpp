#include "MenuBuilder.h"
#include <algorithm>
#include <set>

namespace mn::ui {
juce::PopupMenu buildMenu(int which, const MenuState& st) {
 // Menu lồng đúng chức năng trong từng menu như Suite; chỉ mục chạy thật.
 juce::PopupMenu m; auto U=[](const char*s){return juce::String::fromUTF8(s);};
 if(which<0||which>=kMenuCount)return m; // which sai: menu rỗng, không mở Help
 // Mọi mục đi qua add(): id<=0, id trùng trong lần dựng này, hoặc tên
 // rỗng/toàn khoảng trắng đều bị bỏ, không sinh mục giả chọn được.
 // Separator hoãn: chỉ chèn khi có mục thật phía sau, không separator
 // đầu/cuối/đôi khi mục bị bỏ vì tên rỗng hay id trùng.
 std::set<int> usedIds; bool pendingSep=false;
 auto add=[&](juce::PopupMenu& menu,int id,const juce::String& text,
                     bool enabled=true,bool ticked=false){
  // Nhãn là phần trước '\t' (phần sau là phím tắt JUCE vẽ cột phải):
  // text chỉ có phím tắt như "\tCtrl+O" là mục nhãn rỗng, phải bỏ.
  if(id<=0||usedIds.count(id)!=0
     ||text.upToFirstOccurrenceOf("\t",false,false).trim().isEmpty())
   return false;
  if(&menu==&m&&pendingSep&&m.getNumItems()>0)m.addSeparator();
  if(&menu==&m)pendingSep=false;
  usedIds.insert(id);menu.addItem(id,text,enabled,ticked);return true;};
 auto sep=[&pendingSep](){pendingSep=true;};
 auto addSub=[&](juce::PopupMenu& menu,const juce::String& text,
                 juce::PopupMenu& sub,bool enabled=true){
  // Submenu rỗng mà vẫn enabled là mục giả; rỗng + disabled thì hiện
  // rõ chức năng đang không có mục chọn (Oct/Weighting/FFT combo
  // trống) thay vì biến mất im lặng khỏi menu.
  if(text.trim().isEmpty()||(enabled&&sub.getNumItems()<=0))return;
  if(&menu==&m&&pendingSep&&m.getNumItems()>0)m.addSeparator();
  if(&menu==&m)pendingSep=false;
  menu.addSubMenu(text,sub,enabled&&sub.getNumItems()>0);};
 // Số đếm âm coi như 0; tabCount không nhỏ hơn số tên tab thật đang có.
 // Kẹp số đếm về miền handler thật (tối đa 4 engine/loại; tab menu
 // chỉ hiện 9 + dòng tràn): số đếm hỏng cực lớn không tràn int khi
 // tính tab tràn/activeTab+1, không mở gate thêm engine oan.
 const int specN=std::min(4,std::max(0,st.specEngineCount));
 const int tfN=std::min(4,std::max(0,st.tfEngineCount));
 const int tabN=std::min(9999,std::max(std::max(0,st.tabCount),
                                        st.tabNames.size()));
 // Handler Duplicate/Delete/Move truy cập tabs[activeTab] không kiểm:
 // activeTab ngoài miền thì khóa cả ba, không cho bấm vào đường crash.
 const bool tabValid=st.activeTab>=0&&st.activeTab<tabN;
 const bool specRun=specN>0&&st.specRunning;
 const bool tfRun=tfN>0&&st.tfRunning;
 // Engine đang chọn (vòng L): handler Capture đơn chụp engine chọn
 // của view, Delay/Polarity dùng engine chọn; chọn ngoài số đã khai
 // thì bấm chỉ báo chưa khai dù engine khác đang chạy. selEngineIdx
 // <0 là Main chưa nạp: giữ gate cũ theo engine bất kỳ đang chạy.
 // selEngineIdx=-1 là Main chưa nạp; âm khác -1 là trạng thái hỏng,
 // không được coi như chưa nạp rồi mở gate theo engine bất kỳ.
 const bool selValid=st.selEngineIdx>=-1&&st.selEngineIdx<=3;
 const bool selInSpec=selValid
   &&(st.selEngineIdx<0||st.selEngineIdx<specN);
 const bool selInView=selValid
   &&(st.selEngineIdx<0||st.selEngineIdx<(st.tfView?tfN:specN));
 const bool selInTf=selValid
   &&(st.selEngineIdx<0||st.selEngineIdx<tfN);
 // Thẻ engine chọn đã dừng mà thẻ khác còn chạy: Capture đơn chụp
 // frame cũ của engine chọn, Delay handler từ chối thẳng thẻ chọn
 // chưa chạy. selEngineRunning mặc định true giữ gate cũ tới khi
 // Main nạp thẻ chọn; Capture All/Polarity (scope chung) không khóa.
 // Vòng N: Main đã nạp selEngineRunning=false là thông tin thẻ chọn
 // dừng thật, khóa cả khi selEngineIdx còn -1 chưa nạp (handler vẫn
 // chụp/tìm delay trên engine chọn bị kẹp, frame cũ/từ chối thẳng);
 // mặc định true nên Main chưa nạp gì giữ nguyên gate vòng M.
 const bool selRunning=st.selEngineRunning;
 // Vòng O: Capture đơn Spectrum View chụp Spectrum engine chọn
 // (handler captureSpectrumEngine cùng chỉ số), không chụp TF card
 // cùng chỉ số: gate theo thẻ Spectrum chọn (selSpecRunning, Main
 // nạp), TF View/Delay vẫn theo thẻ TF chọn. Mặc định true giữ
 // gate vòng N tới khi Main nạp.
 const bool selSpecRunning=st.selSpecRunning;
 const bool selTrace=st.hasTrace&&st.hasSelectedTrace;
 // dB +/- handler chỉ lệch capture chọn khi loại trace khớp view,
 // còn lại lệch TF sống đang chọn: trace chọn lệch loại + chưa khai
 // TF (hoặc chọn ngoài TF đã khai) thì bấm chỉ lệch offset TF chưa
 // khai. selectedTraceMatchesView mặc định true giữ gate cũ.
 const bool selTraceView=selTrace&&st.selectedTraceMatchesView;
 const bool tfTrace=st.hasTrace&&st.hasTfTrace;
 const int tfSlotsOn=(st.tfSlot[0]?1:0)+(st.tfSlot[1]?1:0)+(st.tfSlot[2]?1:0);
 // Nhãn động (Oct/Weighting/FFT từ combo Main, tên tab người dùng đặt):
 // '\t' bị JUCE hiểu phím tắt giả, xuống dòng/ký tự điều khiển phá nhãn
 // hoặc hiện ô vuông, nhãn cực dài đẩy menu khỏi màn hình — vệ sinh
 // mọi ký tự điều khiển C0/DEL + C1/bidi/BOM thành khoảng trắng,
 // cắt 44 + "…" (khớp miền vệ sinh AudioTypes/WASAPI/WinMM vòng J:
 // tên tab/nhãn combo chứa bidi override đảo thứ tự chữ trên menu,
 // BOM/C1 hiện ô vuông).
 // Dấu tổ hợp chính (tiếng Việt 0300-036F + miền phụ): đứng đầu
 // nhãn không có chữ gốc để bám, nhãn toàn dấu tổ hợp hiện như
 // rỗng/dấu chấm vòng mà chọn được.
 auto isCombining=[](juce::juce_wchar c){
  return (c>=0x0300&&c<=0x036F)||(c>=0x0483&&c<=0x0489)
   ||(c>=0x1AB0&&c<=0x1AFF)||(c>=0x1DC0&&c<=0x1DFF)
   ||(c>=0x20D0&&c<=0x20FF)||(c>=0xFE20&&c<=0xFE2F);};
 // Cắt nhãn dài không tách chữ gốc khỏi dấu tổ hợp của nó (cắt
 // đúng trước dấu thanh tiếng Việt làm đổi chữ): lùi điểm cắt qua
 // cả cụm chữ+dấu, nhãn ngắn hơn trần một chút thay vì sai chữ.
 auto cutLabel=[&](const juce::String& n,int limit){
  if(n.length()<=limit)return n;
  int cut=limit;
  while(cut>0&&cut<n.length()&&isCombining(n[cut]))--cut;
  // Cụm chữ+dấu dài hơn cả trần (chữ gốc + hàng chục dấu tổ hợp):
  // lùi hết về 0 thì nhãn chỉ còn "…" như rỗng. Giữ điểm cắt ở
  // trần trong trường hợp đó: chữ gốc và phần dấu đầu vẫn hiện,
  // chỉ mất phần dấu thừa sau trần.
  if(cut<=0)cut=limit;
  while(cut>0&&n[cut-1]==' ')--cut;
  return n.substring(0,cut)+U("…");};
 auto cleanLabel=[&](const juce::String& raw){
  // Cắt 8192 ký tự đầu trước trim: trim()/length() trên nhãn hàng MB
  // vẫn quét/sao chép toàn chuỗi lúc mở menu. Khoảng trắng đầu trong
  // trần quét vẫn giữ chữ thật phía sau; quá trần thì nhãn coi như
  // rỗng (tab dùng nhãn dự phòng, nhãn động bị bỏ như nhãn rỗng).
  // Không cắt trần 1024 trước vệ sinh nữa (vòng P): tiền tố format
  // vô hình dài hơn 1024 ký tự trong trần quét làm chữ thật phía
  // sau bị cắt mất, nhãn thành rỗng/dự phòng oan như tiền tố dài
  // AudioEngine P. Nhãn thường ngắn nên vòng replaceCharacter chỉ
  // quét dài khi nhãn thật sự khổng lồ, vẫn kẹp trong 8192.
  juce::String n=raw.substring(0,8192).trim();
  for(int c=1;c<32;++c)n=n.replaceCharacter((juce::juce_wchar)c,' ');
  n=n.replaceCharacter((juce::juce_wchar)127,' ');
  for(int c=0x80;c<=0x9F;++c)n=n.replaceCharacter((juce::juce_wchar)c,' ');
  for(int c=0x202A;c<=0x202E;++c)n=n.replaceCharacter((juce::juce_wchar)c,' ');
  for(int c=0x2066;c<=0x2069;++c)n=n.replaceCharacter((juce::juce_wchar)c,' ');
  // Thêm zero-width/word-joiner + tách dòng/đoạn U+2028/U+2029:
  // nhãn chứa chúng hiện ô vuông hoặc gãy dòng trong PopupMenu.
  for(int c=0x200B;c<=0x200F;++c)n=n.replaceCharacter((juce::juce_wchar)c,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x2060,' ');
  // Toán tử vô hình U+2061-U+2064 (function application/invisible
  // times/separator/plus): lỗ còn sót giữa word joiner U+2060 và
  // U+2065 vòng O, nhãn chỉ gồm chúng hiện rỗng mà chọn được.
  // AudioTypes/Capture/Main chưa gom miền này, ghi nợ đồng bộ.
  for(int c=0x2061;c<=0x2064;++c)
   n=n.replaceCharacter((juce::juce_wchar)c,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x2028,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x2029,' ');
  // Format vô hình còn sót khớp AudioTypes M/Main L: soft hyphen,
  // Arabic letter mark, Mongolian vowel separator, format cũ
  // U+206A-U+206F, interlinear annotation U+FFF9-U+FFFB — nhãn chỉ
  // gồm chúng hiện như rỗng mà vẫn chọn được, lẫn chữ thì giả mạo
  // tên khác trên menu.
  n=n.replaceCharacter((juce::juce_wchar)0x00AD,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x061C,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x180E,' ');
  for(int c=0x206A;c<=0x206F;++c)n=n.replaceCharacter((juce::juce_wchar)c,' ');
  for(int c=0xFFF9;c<=0xFFFB;++c)n=n.replaceCharacter((juce::juce_wchar)c,' ');
  // Format vô hình miền Main M/AudioTypes N còn sót: combining
  // grapheme joiner U+034F, Khmer inherent U+17B4/U+17B5, braille
  // blank U+2800, Hangul filler U+3164/U+FFA0, shorthand format
  // U+1BCA0-U+1BCA3, musical format U+1D173-U+1D17A, language/tag
  // U+E0001/U+E0020-U+E007F. Nhãn chỉ gồm chúng hiện như rỗng mà
  // vẫn chọn được. Miền tag 96 ký tự chỉ replace khi thật có mặt
  // (containsChar quét không cấp phát) tránh 96 lượt sao chép nhãn
  // mỗi lần mở menu.
  n=n.replaceCharacter((juce::juce_wchar)0x034F,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x17B4,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x17B5,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x2800,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x3164,' ');
  n=n.replaceCharacter((juce::juce_wchar)0xFFA0,' ');
  for(int c=0x1BCA0;c<=0x1BCA3;++c)
   n=n.replaceCharacter((juce::juce_wchar)c,' ');
  for(int c=0x1D173;c<=0x1D17A;++c)
   n=n.replaceCharacter((juce::juce_wchar)c,' ');
  n=n.replaceCharacter((juce::juce_wchar)0xE0001,' ');
  for(int c=0xE0020;c<=0xE007F;++c)
   if(n.containsChar((juce::juce_wchar)c))
    n=n.replaceCharacter((juce::juce_wchar)c,' ');
  // Format miền vòng N/O còn sót (đồng bộ WASAPI/WinMM/AudioTypes/
  // Capture O): Hangul filler U+115F/U+1160, object replacement
  // U+FFFC, noncharacter U+FDD0-U+FDEF + xFFFE/xFFFF mọi mặt
  // phẳng, tag chưa gán U+E0080-U+E00FF; thêm Mongolian VS
  // U+180B-U+180D/U+180F, U+2065 chưa gán, specials U+FFF0-U+FFF8.
  // Nhãn chỉ gồm chúng hiện rỗng/ô vuông mà chọn được.
  n=n.replaceCharacter((juce::juce_wchar)0x115F,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x1160,' ');
  n=n.replaceCharacter((juce::juce_wchar)0xFFFC,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x180F,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x2065,' ');
  for(int c=0x180B;c<=0x180D;++c)
   n=n.replaceCharacter((juce::juce_wchar)c,' ');
  for(int c=0xFDD0;c<=0xFDEF;++c)
   if(n.containsChar((juce::juce_wchar)c))
    n=n.replaceCharacter((juce::juce_wchar)c,' ');
  for(int c=0xFFF0;c<=0xFFF8;++c)
   if(n.containsChar((juce::juce_wchar)c))
    n=n.replaceCharacter((juce::juce_wchar)c,' ');
  for(int plane=0;plane<=16;++plane)
   for(int tail=0xFFFE;tail<=0xFFFF;++tail){
    const juce::juce_wchar c=(juce::juce_wchar)(plane*0x10000+tail);
    if(n.containsChar(c))n=n.replaceCharacter(c,' ');}
  for(int c=0xE0080;c<=0xE00FF;++c)
   if(n.containsChar((juce::juce_wchar)c))
    n=n.replaceCharacter((juce::juce_wchar)c,' ');
  // Variation selector U+FE00-U+FE0F/U+E0100-U+E01EF: đứng một mình
  // không hiện glyph, nhãn toàn VS hiện rỗng mà chọn được, lẫn chữ
  // thì hai nhãn trông giống hệt nhau mà là hai mục khác nhau.
  // AudioTypes/Capture/Main chưa gom miền này, ghi nợ đồng bộ.
  for(int c=0xFE00;c<=0xFE0F;++c)
   if(n.containsChar((juce::juce_wchar)c))
    n=n.replaceCharacter((juce::juce_wchar)c,' ');
  for(int c=0xE0100;c<=0xE01EF;++c)
   if(n.containsChar((juce::juce_wchar)c))
    n=n.replaceCharacter((juce::juce_wchar)c,' ');
  // Khoảng trắng Unicode (NBSP/ogham/en-em/thin/narrow/medium/
  // ideographic): nhãn toàn khoảng trắng này trim ASCII không bỏ,
  // hiện rỗng mà chọn được; chuẩn hoá về khoảng trắng thường.
  n=n.replaceCharacter((juce::juce_wchar)0x00A0,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x1680,' ');
  for(int c=0x2000;c<=0x200A;++c)n=n.replaceCharacter((juce::juce_wchar)c,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x202F,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x205F,' ');
  n=n.replaceCharacter((juce::juce_wchar)0x3000,' ');
  n=n.replaceCharacter((juce::juce_wchar)0xFEFF,' ').trim();
  // Gộp khoảng trắng trong nhãn (kể cả khoảng trắng sinh từ vệ
  // sinh format/khoảng trắng Unicode) thành một dấu cách: hai
  // nhãn chỉ khác số khoảng trắng trông giống hệt nhau trên menu
  // mà là hai mục khác nhau, hậu tố duy nhất không bắt được.
  while(n.contains("  "))n=n.replace("  "," ");
  // Bỏ dấu tổ hợp mồ côi đứng đầu hoặc sau khoảng trắng (không chữ
  // gốc để bám, hiện dấu chấm vòng; khoảng trắng ở đây gồm cả
  // khoảng trắng sinh từ vệ sinh format/khoảng trắng Unicode ở
  // trên). Tiếng Việt phân rã sau chữ gốc giữ nguyên. Nhãn toàn
  // dấu tổ hợp thành rỗng, bỏ/dùng nhãn dự phòng như nhãn rỗng.
  {
   juce::String cleaned; bool atStartOrSpace=true;
   const int len=n.length();
   for(int i=0;i<len;++i){
    const juce::juce_wchar c=n[i];
    if(isCombining(c)&&atStartOrSpace)continue;
    cleaned+=n.substring(i,i+1);
    atStartOrSpace=(c==' ');}
   n=cleaned.trim();}
  return cutLabel(n,44);};
 auto dynItems=[&](juce::PopupMenu& sub,const std::vector<juce::String>& src,
                   int baseId,int maxN,int selId){
  // Vệ sinh một lần, giữ tập nhãn gốc: hậu tố duy nhất sinh ra không
  // được đụng nhãn gốc của mục khác (vd ["A","A","A (2)"] mục hai
  // thành "A (2)" giả mạo mục ba), cùng chuẩn nhãn tab Window.
  juce::String cleaned[5]; bool fallback[5]{};
  std::set<juce::String> originals, emitted;
  for(int i=0;i<maxN&&i<5&&i<(int)src.size();++i){
   // Nhãn chỉ có phím tắt ("\tCtrl+O") bỏ như add(), không vệ sinh
   // thành nhãn "Ctrl+O" giả.
   if(src[(size_t)i].upToFirstOccurrenceOf("\t",false,false)
        .trim().isEmpty()){
    // Mục đang chọn mất nhãn: hiện nhãn dự phòng theo vị trí có
    // tick thay vì mất dấu đang chọn (như tab thiếu tên Window).
    // Nhãn dự phòng là nhãn sinh ra, không vào tập nhãn gốc: mục
    // thật tên đúng "Mục N" giữ nguyên nhãn, dự phòng nhận hậu tố
    // duy nhất thay vì giả mạo mục thật rồi đẩy mục thật sang hậu
    // tố (cùng chuẩn nhãn dự phòng tab Window).
    if(selId==i+1){cleaned[i]=U("Mục ")+juce::String(i+1);
     fallback[i]=true;}
    continue;}
   cleaned[i]=cleanLabel(src[(size_t)i]);
   if(cleaned[i].isEmpty()&&selId==i+1){
    cleaned[i]=U("Mục ")+juce::String(i+1);fallback[i]=true;}
   else if(!cleaned[i].isEmpty())originals.insert(cleaned[i]);}
  for(int i=0;i<maxN&&i<5&&i<(int)src.size();++i){
   juce::String n=cleaned[i];
   if(n.isEmpty())continue; // nhãn rỗng/toàn điều khiển: bỏ, id giữ nguyên
   const bool derived=fallback[i]||emitted.count(n)!=0;
   int attempt=0;
   while(emitted.count(n)!=0
         ||(derived&&originals.count(n)!=0
            &&(fallback[i]||cleaned[i]!=n))){
    // Hậu tố duy nhất không đẩy nhãn đã cắt 44 dài thêm vô hạn:
    // rút gốc về 40 + "…" trước khi gắn hậu tố vị trí. Lượt sau
    // đổi hậu tố (2.2, 2.3...): nhãn dài bị rút gốc mà hậu tố
    // đầu đụng nhãn gốc có sẵn thì gắn lại cùng hậu tố sẽ lặp
    // vô hạn treo mở menu.
    ++attempt;
    juce::String base=cutLabel(cleaned[i],40);
    n=base+U(" (")+juce::String(i+1)
      +(attempt>1?U(".")+juce::String(attempt):juce::String())
      +U(")");}
   emitted.insert(n);
   add(sub,baseId+i,n,true,selId==i+1);}};
 if(which==kMenuFile){ // File
  add(m,320,U("Nhập trace (.trf/.srf/CSV/.txt)...\tCtrl+O")); // handler nhận đủ 4 đuôi
  add(m,321,U("Xuất trace CSV...\tCtrl+E"),selTrace);
  // Handler exportTraces(true) chỉ cần history không rỗng: gate theo
  // hasTrace, không theo TF (TF khai chưa capture là nút giả; trace
  // Spectrum còn đó mà TF đã xóa thì khóa oan).
  add(m,322,U("Xuất mọi trace CSV..."),st.hasTrace);sep();
  add(m,1,U("Lưu cài đặt"));add(m,2,U("Nạp lại cài đặt"));sep();
  add(m,20,U("Sao chép trace chọn (ASCII)\tCtrl+D"),selTrace);
  add(m,323,U("Đổi tên trace...\tF2"),selTrace);
  add(m,21,U("Xóa trace chọn...\tDelete"),selTrace);sep();
  add(m,22,U("Thoát\tAlt+F4"));}
 else if(which==kMenuConfig){ // Config dung anh Suite 2026-12-27, thu tu/phim tat co dinh
  add(m,300,U("Quản lý cấu hình..."));
  add(m,17,U("Cấu hình I-O...\tAlt+A"));
  add(m,301,U("Cấu hình đo...\tAlt+G"));
  add(m,302,U("Cấu hình SPL...\tCtrl+Shift+E"));
  add(m,303,U("Cấu hình thanh lệnh..."));
  sep();
  add(m,304,U("Spectrum mới...\tCtrl+S"),specN<4);
  add(m,305,U("Spectrum Avg mới..."),specN<4); // không ghi Ctrl+Shift+S: phím đó lưu phiên .szs ở Main
  add(m,306,U("TF mới...\tCtrl+T"),tfN<4);
  add(m,307,U("TF Avg mới...\tCtrl+Shift+T"),tfN<4);
  sep();
  add(m,308,U("Tab mới"),tabValid&&tabN<9); // handler Tab mới cũng truy cập tabs[activeTab] không kiểm
  add(m,309,U("Nhân bản tab"),tabValid&&tabN<9);
  add(m,310,U("Xóa tab"),tabValid&&tabN>1);
  add(m,311,U("Di chuyển tab"),tabValid&&tabN>1);
  sep();
  add(m,312,U("Hiệu chuẩn biên độ..."));}
 else if(which==kMenuOptions){ // Options
  juce::PopupMenu oct,w,fft;
  dynItems(oct,st.octItems,130,5,st.octId); // handler 130-134
  addSub(m,U("Octave phổ"),oct,oct.getNumItems()>0);
  dynItems(w,st.weightItems,140,5,st.weightId); // handler 140-144 None/A/C/InvA/InvC
  addSub(m,U("Weighting phổ"),w,w.getNumItems()>0);
  dynItems(fft,st.fftItems,150,4,st.fftId); // handler 150-153 FFT4096/8192/16384/32768
  addSub(m,"FFT",fft,fft.getNumItems()>0);sep();
  // Xóa Peak handler reset peak của engine ĐANG CHỌN: chọn ngoài số
  // Spectrum đã khai thì reset ô chưa khai, không thấy thay đổi.
  // Đặt lại trung bình phổ xóa mọi specSmooth nên giữ gate specN>0.
  add(m,5,U("Đặt lại trung bình phổ\tV"),specN>0);
  add(m,6,U("Xóa Peak"),specN>0&&selInSpec);
  add(m,66,U("Peak Hold\tP"),specN>0,st.peakHoldOn);sep();
  add(m,324,U("Hiện Spectrograph"),true,st.showSpectro);
  add(m,325,U("Hiện trace đã lưu trữ"),true,st.showArchived);
  add(m,326,U("Cài đặt đồ thị...\tAlt+S"));}
 else if(which==kMenuView){ // View
  add(m,7,U("Thanh dữ liệu\tB"),true,st.showData);add(m,8,U("Thanh điều khiển\tO"),true,st.showCtrl);
  add(m,30,U("Thanh tab\tA"),true,st.showTab);add(m,31,U("Thanh lệnh\tU"),true,st.showCommand);sep();
  add(m,9,U("Xem Spectrum\tS"),true,!st.tfView);add(m,10,U("Xem TF\tT"),true,st.tfView);sep();
  add(m,32,U("Đồng hồ mức vào\tShift+E"),true,st.showMeters);
  {juce::PopupMenu pr,ps;for(int i=0;i<9;++i){
    const bool pv=st.presetValid[(size_t)i];
    add(pr,200+i,U("Preset ")+juce::String(i+1)+(pv?U(""):U(" (chưa lưu)")),pv);
    add(ps,220+i,U(pv?"Lưu đè Preset ":"Lưu Preset ")+juce::String(i+1));}
   bool anyPreset=false;for(int i=0;i<9;++i)anyPreset=anyPreset||st.presetValid[(size_t)i];
   // Chưa lưu Preset nào: mục Gọi disabled rõ, không mở submenu
   // toàn mục xám bấm không ăn; Lưu Preset luôn mở.
   addSub(m,U("Gọi Preset xem 1-9\t1-9"),pr,anyPreset);
   addSub(m,U("Lưu Preset xem\tShift+1-9"),ps);}
  add(m,60,U("Skin Sáng"),true,st.lightSkin);add(m,61,U("Skin Tối"),true,!st.lightSkin);
  add(m,62,U("Cài đặt đồ thị...\tAlt+S"));sep();
  add(m,63,U("Thời gian thực\tR"),true,st.mode==0);add(m,64,U("Xung (Impulse)\tI"),true,st.mode==1);add(m,65,"SPL\tAlt+H",true,st.mode==2);
  add(m,33,U("SPL trên readout\tK"),true,st.readoutSpl);sep();
  add(m,324,U("Hiện Spectrograph"),true,st.showSpectro);
  {juce::PopupMenu tf;const char* n[3]={"Lin/Log/ETC","Phase","Magnitude"};
   for(int i=0;i<3;++i)add(tf,330+i,n[i],!(st.tfSlot[i]&&tfSlotsOn<=1),st.tfSlot[i]);
   addSub(m,U("Khung TF"),tf);}}
 else if(which==kMenuCommand){ // Command: disabled theo engine/trace thật
  // Handler captureCurrentView chụp theo view đang xem: Capture đơn
  // chụp engine chọn của view đó, Capture All chụp mọi engine của
  // view đó — gate theo engine đang chạy CỦA VIEW, không phải view kia
  // (trước xem Spectrum mà chỉ TF chạy vẫn mở Capture bấm không ăn,
  // xem Spectrum chạy thật mà TF chưa chạy thì khóa oan).
  add(m,11,U("Chụp trace (Capture)\tSpace"),
      (st.tfView?tfRun:specRun)&&selInView
      &&(st.tfView?selRunning:selSpecRunning));
  add(m,12,U("Chụp mọi trace\tShift+Space"),st.tfView?tfRun:specRun);
  add(m,5,U("Đặt lại trung bình phổ\tV"),specN>0);
  add(m,13,U("Tìm độ trễ (Delay Finder)\tL"),
      tfRun&&selInTf&&selRunning);sep();
  // Handler offsetStep: trace chọn khớp view thì lệch capture đó, còn
  // lại lệch TF sống đang chọn — cần một trong hai đường thật: trace
  // chọn khớp loại view, hoặc TF đang chọn đã khai. Riêng 42 chỉ xóa
  // lệch TF đang chọn nên cần chọn trong TF đã khai; 43 xóa mọi
  // offset + capture chọn nên giữ gate TF bất kỳ/trace chọn.
  add(m,40,U("dB + trace/TF đang chọn\tCtrl+↑"),
      selTraceView||(tfN>0&&selInTf));
  add(m,41,U("dB - trace/TF đang chọn\tCtrl+↓"),
      selTraceView||(tfN>0&&selInTf));
  add(m,42,U("Xóa lệch dB TF đang chọn\tY"),tfN>0&&selInTf);
  add(m,43,U("Xóa mọi lệch dB\tCtrl+Y"),tfN>0||selTrace);sep();
  add(m,66,U("Peak Hold\tP"),specN>0,st.peakHoldOn);
  add(m,44,U("Auto PEQ\tAlt+P"),tfTrace);
  // Giao Thoa handler mở hộp kể cả chưa có Capture TF (chống hú live
  // theo marks + TF sống), SubMap là mô hình nhập tay không cần trace:
  // gate tfTrace khóa oan cả hai. Riêng Auto PEQ handler từ chối khi
  // chưa có Capture TF nên giữ gate.
  add(m,45,U("Giao Thoa / Chống hú\tAlt+X"));
  add(m,46,U("SubMap\tAlt+M"));
  add(m,47,U("Kiểm tra cực tính"),tfRun&&selInTf);
  add(m,48,U("Tự kiểm tra đo"));}
 else if(which==kMenuWindow){ // Window
  int shownTabs=0;
  // Tên tab vệ sinh bằng cleanLabel chung (phím tắt giả/điều khiển/dài).
  // Số tab theo tabN (tabCount thật), không chỉ số tên đã nạp: thiếu
  // tên vẫn hiện nhãn dự phòng để tới được tab, không mất mục.
  std::set<juce::String> originals, emitted;
  // Vệ sinh mỗi tên tab đúng một lần rồi dùng lại cho cả tập tên thật
  // lẫn vòng hiện mục (trước đây tên khổng lồ bị vệ sinh hai lần).
  juce::String cleaned[9];
  for(int i=0;i<9&&i<tabN&&i<st.tabNames.size();++i){
   cleaned[i]=cleanLabel(st.tabNames[i]);
   if(!cleaned[i].isEmpty())originals.insert(cleaned[i]);}
  for(int i=0;i<9&&i<tabN;++i){ // handler 340-348, id theo vị trí
   // Tên rỗng vẫn phải chọn được tab: nhãn dự phòng "Tab N" thay vì bỏ
   // mục (bỏ là mất đường tới tab đó); tên trùng thêm hậu tố vị trí.
   // Nhãn sinh ra (dự phòng/hậu tố) không được đụng tên thật của tab
   // khác hay nhãn đã hiện — đụng thì thêm hậu tố nữa tới khi duy nhất.
   juce::String name=cleaned[i];
   bool derived=name.isEmpty();
   if(derived)name=U("Tab ")+juce::String(i+1);
   else if(emitted.count(name)!=0)derived=true;
   const juce::String baseName=name; int attempt=0;
   while(emitted.count(name)!=0
         ||(derived&&originals.count(name)!=0
            &&cleaned[i]!=name)){
    // Đổi hậu tố theo lượt như nhãn động: tên dài rút gốc 40 mà
    // hậu tố đầu đụng tên gốc có sẵn thì lặp cùng hậu tố vô hạn.
    ++attempt;
    juce::String base=baseName;
    base=cutLabel(base,40);
    name=base+U(" (")+juce::String(i+1)
      +(attempt>1?U(".")+juce::String(attempt):juce::String())
      +U(")");}
   emitted.insert(name);
   if(add(m,340+i,name,true,i==st.activeTab))++shownTabs;}
  // Tab thứ 10+ không có id handler (340-348): hiện dòng disabled báo
  // rõ còn tab ngoài menu thay vì giấu im lặng; chọn ở thanh tab.
  if(tabN>9)add(m,349,U("… còn ")+juce::String(tabN-9)
                     +U(" tab nữa")
                     +(!tabValid
                        ?U(" (tab đang chọn không hợp lệ, chọn ở thanh tab)")
                        :st.activeTab>=9
                          ?U(" (đang ở tab ")+juce::String(st.activeTab+1)
                            +U(", chọn ở thanh tab)")
                          :U(" (chọn ở thanh tab)")),false);
  else if(tabN==0)
   add(m,349,U("Chưa có tab"),false);
  else if(!tabValid)
   // activeTab ngoài miền mà tab <=9: trước đây không mục nào tick,
   // thao tác tab khóa im lặng không rõ lý do.
   add(m,349,U("Tab đang chọn không hợp lệ (chọn tab ở trên)"),false);
  // Dòng 349 chưa có tab cũng là dòng tab: separator ngăn với nhóm
  // thao tác tab phía dưới như khi có tab thật.
  if(shownTabs>0||tabN==0)sep();
  add(m,308,U("Tab mới"),tabValid&&tabN<9); // handler Tab mới cũng truy cập tabs[activeTab] không kiểm
  add(m,309,U("Nhân bản tab"),tabValid&&tabN<9);
  add(m,310,U("Xóa tab"),tabValid&&tabN>1);
  add(m,311,U("Di chuyển tab"),tabValid&&tabN>1);sep();
  add(m,9,U("Xem Spectrum\tS"),true,!st.tfView);add(m,10,U("Xem TF\tT"),true,st.tfView);}
 else if(which==kMenuHelp){ // Help
  // F1 mở menu Help này, không mở thẳng danh sách phím tắt: không
  // ghi phím tắt giả ở cột phải của mục Phím tắt.
  add(m,50,U("Phím tắt"));add(m,327,U("Hướng dẫn nhanh"));
  add(m,15,U("Giới thiệu Make Noise"));}
 return m;
}
void showMenu(int which, juce::Component* target, const MenuState& st,
              std::function<void(int)> onId) {
    // Callback rỗng/nút đích tắt thì không mở menu chết bấm không ăn.
    if (which < 0 || which >= kMenuCount || target == nullptr || !onId
        || !target->isEnabled() || !target->isShowing()) return;
    auto m = buildMenu(which, st);
    if (m.getNumItems() <= 0) return;
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(target),
                    [onId](int id) { if (id > 0) onId(id); });
}
bool menuBuilderSelfTest(juce::String& log) {
    bool ok = true;
    auto check = [&](const char* name, bool cond) {
        log += juce::String(cond ? "PASS " : "FAIL ")
             + juce::String::fromUTF8(name) + "\n";
        ok = ok && cond; };
    MenuState st;
    st.octItems = {"1/1","1/3","1/6","1/12","1/24"};
    st.weightItems = {"None","A","C","InvA","InvC","EXTRA"};
    st.fftItems = {"4096","8192","16384","32768","EXTRA"};
    st.octId = 3; st.weightId = 5; st.fftId = 4;
    st.tabNames.add("Tab 1"); st.tabNames.add("Tab 2");
    st.tabCount = 2; st.activeTab = 1;
    struct Row { int id; bool enabled; bool ticked; juce::String text;
                 const juce::PopupMenu* sub; };
    auto items = [](const juce::PopupMenu& menu) {
        std::vector<Row> rows;
        juce::PopupMenu::MenuItemIterator it(menu);
        while (it.next()) {
            const auto& item = it.getItem();
            rows.push_back({item.itemID, item.isEnabled, item.isTicked,
                            item.text, item.subMenu.get()});
        }
        return rows; };
    check("menu which -1/7 rỗng",
          buildMenu(-1, st).getNumItems() == 0
          && buildMenu(kMenuCount, st).getNumItems() == 0);
    bool dup = false, blank = false;
    for (int w = 0; w < kMenuCount; ++w) {
        std::set<int> seen;
        auto menuW = buildMenu(w, st);
        for (auto& r : items(menuW)) {
            if (r.id > 0 && !seen.insert(r.id).second) dup = true;
            if (r.id > 0 && r.text.trim().isEmpty()) blank = true;
            if (r.sub != nullptr)
                for (auto& s : items(*r.sub))
                    if (s.id > 0 && !seen.insert(s.id).second) dup = true;
        }
    }
    check("menu id không trùng 7 menu", !dup);
    check("menu nhãn không rỗng", !blank);
    int tickOct = 0, tickW = 0, tickF = 0, maxId = 0;
    auto menuOpt = buildMenu(kMenuOptions, st);
    for (auto& r : items(menuOpt)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            maxId = std::max(maxId, s.id);
            if (!s.ticked) continue;
            if (s.id >= 130 && s.id <= 134) ++tickOct;
            if (s.id >= 140 && s.id <= 144) ++tickW;
            if (s.id >= 150 && s.id <= 153) ++tickF;
        }
    check("menu tick Oct/Weighting/FFT đúng một",
          tickOct == 1 && tickW == 1 && tickF == 1);
    check("menu EXTRA chặn miền id<=153", maxId <= 153);
    MenuState bad = st; bad.octId = 9; bad.weightId = 0; bad.fftId = -1;
    int badTicks = 0;
    auto menuBad = buildMenu(kMenuOptions, bad);
    for (auto& r : items(menuBad)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) if (s.ticked) ++badTicks;
    check("menu tick id ngoài miền không tick", badTicks == 0);
    // Tri-state: 1 enabled, 0 disabled, -1 không có mục — mục bị bỏ
    // mất không được tính là enabled hay disabled cho qua check.
    auto enabledOf = [](const std::vector<Row>& rows, int id) {
        for (auto& r : rows) if (r.id == id) return r.enabled ? 1 : 0;
        return -1; };
    MenuState none = st;
    none.specEngineCount = 0; none.tfEngineCount = 0; none.hasTrace = false;
    auto cmd = items(buildMenu(kMenuCommand, none));
    check("menu Command chưa engine/trace disabled",
          enabledOf(cmd, 11) == 0 && enabledOf(cmd, 12) == 0 && enabledOf(cmd, 13) == 0
          && enabledOf(cmd, 40) == 0 && enabledOf(cmd, 44) == 0 && enabledOf(cmd, 47) == 0
          && enabledOf(cmd, 45) == 1 && enabledOf(cmd, 46) == 1
          && enabledOf(cmd, 48) == 1);
    MenuState full = st; full.hasTrace = true;
    auto cmdFull = items(buildMenu(kMenuCommand, full));
    check("menu Command đủ engine/trace enabled",
          enabledOf(cmdFull, 11) == 1 && enabledOf(cmdFull, 40) == 1
          && enabledOf(cmdFull, 44) == 1);
    MenuState badTab = st; badTab.activeTab = 7;
    auto cfg = items(buildMenu(kMenuConfig, badTab));
    check("menu activeTab sai khóa tab mới/nhân bản/xóa/di chuyển",
          enabledOf(cfg, 308) == 0 && enabledOf(cfg, 309) == 0
          && enabledOf(cfg, 310) == 0 && enabledOf(cfg, 311) == 0);
    bool vn = false;
    auto menuCfg = buildMenu(kMenuConfig, st);
    for (auto& r : items(menuCfg))
        if (r.text.contains(juce::String::fromUTF8("Quản lý cấu hình"))) vn = true;
    check("menu nhãn tiếng Việt", vn);
    MenuState stopped = full; stopped.tfRunning = false;
    stopped.specRunning = false;
    auto cmdStop = items(buildMenu(kMenuCommand, stopped));
    check("menu engine khai chưa chạy khóa Capture/Delay/Polarity",
          enabledOf(cmdStop, 11) == 0 && enabledOf(cmdStop, 12) == 0
          && enabledOf(cmdStop, 13) == 0 && enabledOf(cmdStop, 47) == 0
          && enabledOf(cmdStop, 5) == 1 && enabledOf(cmdStop, 66) == 1);
    MenuState specOnly = full; specOnly.hasTfTrace = false;
    specOnly.hasSelectedTrace = false;
    auto cmdSpec = items(buildMenu(kMenuCommand, specOnly));
    auto fileSpec = items(buildMenu(kMenuFile, specOnly));
    check("menu trace Spectrum khóa Auto PEQ, Giao Thoa/SubMap vẫn mở",
          enabledOf(cmdSpec, 44) == 0 && enabledOf(cmdSpec, 45) == 1
          && enabledOf(cmdSpec, 46) == 1 && enabledOf(cmdSpec, 40) == 1);
    check("menu chưa chọn trace khóa File trace chọn, giữ Xuất mọi",
          enabledOf(fileSpec, 321) == 0 && enabledOf(fileSpec, 20) == 0
          && enabledOf(fileSpec, 323) == 0 && enabledOf(fileSpec, 21) == 0
          && enabledOf(fileSpec, 322) == 1);
    MenuState oneSlot = st;
    oneSlot.tfSlot[0] = true; oneSlot.tfSlot[1] = false;
    oneSlot.tfSlot[2] = false;
    bool slotLocked = false, slotFree = false;
    auto menuView = buildMenu(kMenuView, oneSlot);
    for (auto& r : items(menuView)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 330) slotLocked = !s.enabled && s.ticked;
            if (s.id == 331) slotFree = s.enabled && !s.ticked;
        }
    check("menu khung TF cuối khóa tắt, khung tắt mở được",
          slotLocked && slotFree);
    MenuState tabs = st; tabs.tabNames = juce::StringArray();
    tabs.tabNames.add(""); tabs.tabNames.add("Đo");
    tabs.tabNames.add(juce::String::fromUTF8("Đo"));
    tabs.tabCount = 3; tabs.activeTab = 2;
    auto win = items(buildMenu(kMenuWindow, tabs));
    bool tabBlank = false, tabDup = false;
    for (auto& r : win) {
        if (r.id == 340) tabBlank = r.enabled
            && r.text.contains("Tab 1");
        if (r.id == 342) tabDup = r.ticked
            && r.text.contains("(3)");
    }
    check("menu tab tên rỗng/trùng vẫn chọn được, tick đúng",
          tabBlank && tabDup);
    bool shortcut = true;
    for (int w = 0; w < kMenuCount; ++w) {
        auto menuW = buildMenu(w, full);
        for (auto& r : items(menuW))
            if (r.text.contains("alt +") || r.text.contains("ctrl +"))
                shortcut = false;
    }
    check("menu phím tắt chuẩn Alt/Ctrl+Shift", shortcut);
    MenuState capped = st; capped.specEngineCount = 4;
    capped.tfEngineCount = 4; capped.tabCount = 9;
    auto cfgCap = items(buildMenu(kMenuConfig, capped));
    check("menu đủ 4 engine/9 tab khóa thêm mới",
          enabledOf(cfgCap, 304) == 0 && enabledOf(cfgCap, 306) == 0
          && enabledOf(cfgCap, 308) == 0);
    MenuState traceOnly = full; traceOnly.tfEngineCount = 0;
    traceOnly.hasTfTrace = false; // chỉ trace Spectrum đang chọn, không TF
    auto cmdTrace = items(buildMenu(kMenuCommand, traceOnly));
    auto fileTrace = items(buildMenu(kMenuFile, traceOnly));
    check("menu trace chọn không TF: dB/Xuất mọi ăn, xóa lệch TF khóa",
          enabledOf(cmdTrace, 40) == 1 && enabledOf(cmdTrace, 41) == 1
          && enabledOf(cmdTrace, 42) == 0 && enabledOf(cmdTrace, 43) == 1
          && enabledOf(fileTrace, 322) == 1);
    MenuState tfNoTrace = st; tfNoTrace.hasTrace = false;
    auto fileNoTrace = items(buildMenu(kMenuFile, tfNoTrace));
    check("menu TF khai chưa capture khóa Xuất mọi trace",
          enabledOf(fileNoTrace, 322) == 0);
    MenuState oddTabs = st; oddTabs.tabNames = juce::StringArray();
    oddTabs.tabNames.add(""); oddTabs.tabNames.add("Tab 1");
    oddTabs.tabNames.add(juce::String::fromUTF8("Đo"));
    oddTabs.tabNames.add(juce::String::fromUTF8("Đo"));
    oddTabs.tabNames.add(juce::String::fromUTF8("Đo (4)"));
    oddTabs.tabNames.add("A\tF9");
    juce::String longName;
    for (int i = 0; i < 80; ++i) longName += "x";
    oddTabs.tabNames.add(longName);
    oddTabs.tabCount = 7; oddTabs.activeTab = 0;
    auto winOdd = items(buildMenu(kMenuWindow, oddTabs));
    std::set<juce::String> labels; bool unique = true, noTabChar = true;
    bool longCut = false;
    for (auto& r : winOdd) if (r.id >= 340 && r.id <= 348) {
        if (!labels.insert(r.text).second) unique = false;
        if (r.text.contains("\t")) noTabChar = false;
        if (r.id == 346) longCut = r.text.length() <= 45;
    }
    check("menu tab dự phòng/trùng duy nhất, không phím tắt giả, cắt dài",
          unique && noTabChar && longCut && labels.size() == 7);
    MenuState specView = full; specView.tfView = false;
    specView.tfRunning = false; // xem Spectrum chạy, TF chưa chạy
    auto cmdSpecView = items(buildMenu(kMenuCommand, specView));
    MenuState tfViewOnly = full; tfViewOnly.tfView = true;
    tfViewOnly.specRunning = false; // xem TF chạy, Spectrum chưa chạy
    auto cmdTfView = items(buildMenu(kMenuCommand, tfViewOnly));
    MenuState wrongView = full; wrongView.tfView = false;
    wrongView.specRunning = false; // xem Spectrum chưa chạy, TF chạy
    auto cmdWrong = items(buildMenu(kMenuCommand, wrongView));
    check("menu Capture/Capture All gate theo engine của view đang xem",
          enabledOf(cmdSpecView, 11) == 1 && enabledOf(cmdSpecView, 12) == 1
          && enabledOf(cmdTfView, 11) == 1 && enabledOf(cmdTfView, 12) == 1
          && enabledOf(cmdWrong, 11) == 0 && enabledOf(cmdWrong, 12) == 0);
    MenuState tfOnly = st; tfOnly.specEngineCount = 0;
    auto cmdTfOnly = items(buildMenu(kMenuCommand, tfOnly));
    auto optTfOnly = items(buildMenu(kMenuOptions, tfOnly));
    check("menu chỉ TF khóa Đặt lại trung bình phổ/Xóa Peak/Peak Hold",
          enabledOf(cmdTfOnly, 5) == 0 && enabledOf(cmdTfOnly, 66) == 0
          && enabledOf(optTfOnly, 5) == 0 && enabledOf(optTfOnly, 6) == 0);
    MenuState dynDup = st;
    dynDup.octItems = {"1/3\tF9", juce::String::fromUTF8("1/3")};
    bool dynClean = true; std::set<juce::String> dynLabels;
    auto menuDyn = buildMenu(kMenuOptions, dynDup);
    for (auto& r : items(menuDyn)) if (r.sub != nullptr)
        for (auto& s2 : items(*r.sub)) if (s2.id >= 130 && s2.id <= 131) {
            if (s2.text.contains("\t")) dynClean = false;
            if (!dynLabels.insert(s2.text).second) dynClean = false;
        }
    check("menu nhãn Oct động vệ sinh phím tắt giả, duy nhất",
          dynClean && dynLabels.size() == 2);
    MenuState blankOct = st; blankOct.octItems = {"\tCtrl+O", "1/3"};
    bool blankDropped = true;
    auto menuBlank = buildMenu(kMenuOptions, blankOct);
    for (auto& r : items(menuBlank)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub))
            if (s.id == 130) blankDropped = false;
    check("menu mục chỉ phím tắt nhãn rỗng bị bỏ", blankDropped);
    bool importLabel = false, noFalseShortcut = true;
    auto menuFile = buildMenu(kMenuFile, st);
    for (auto& r : items(menuFile))
        if (r.id == 320) importLabel = r.text.contains(".trf")
            && r.text.contains(".srf");
    auto menuCfg2 = buildMenu(kMenuConfig, st);
    for (auto& r : items(menuCfg2))
        if (r.text.contains("Ctrl+Shift+S")) noFalseShortcut = false;
    check("menu nhãn nhập .trf/.srf/CSV, không phím tắt giả Spectrum Avg",
          importLabel && noFalseShortcut);
    MenuState presetSt = st; presetSt.presetValid[0] = true;
    bool presetLabels = false;
    auto menuPreset = buildMenu(kMenuView, presetSt);
    for (auto& r : items(menuPreset)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 201) presetLabels = !s.enabled
                && s.text.contains(juce::String::fromUTF8("chưa lưu"));
            if (s.id == 220) presetLabels = presetLabels
                && s.text.contains(juce::String::fromUTF8("Lưu đè"));
        }
    check("menu Preset chưa lưu/lưu đè ghi rõ", presetLabels);
    MenuState manyTabs = st; manyTabs.tabNames = juce::StringArray();
    manyTabs.tabNames.add(juce::String("A\x01""B"));
    manyTabs.tabCount = 11; manyTabs.activeTab = 10;
    auto winMany = items(buildMenu(kMenuWindow, manyTabs));
    bool synthTabs = true, overflowItem = false, ctrlClean = true;
    int tabItems = 0;
    for (auto& r : winMany) {
        if (r.id >= 340 && r.id <= 348) ++tabItems;
        if (r.id == 341 && !r.text.contains("Tab 2")) synthTabs = false;
        if (r.id == 349) overflowItem = !r.enabled
            && r.text.contains("2");
        if (r.text.contains(juce::String("\x01"))) ctrlClean = false;
    }
    check("menu tab thiếu tên vẫn hiện, tab 10+ báo rõ, sạch điều khiển",
          synthTabs && tabItems == 9 && overflowItem && ctrlClean);
    MenuState ctrlDyn = st;
    ctrlDyn.octItems = {juce::String("\x02\x7f"), "1/3"};
    bool ctrlDropped = true;
    auto menuCtrl = buildMenu(kMenuOptions, ctrlDyn);
    for (auto& r : items(menuCtrl)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub))
            if (s.id == 130) ctrlDropped = false;
    check("menu nhãn động toàn ký tự điều khiển bị bỏ", ctrlDropped);
    MenuState badChars = st;
    badChars.octItems = {juce::String::fromUTF8("\xC2\x85\xE2\x80\xAE\xEF\xBB\xBF"),
                         juce::String::fromUTF8("1/3\xE2\x80\xAE" "x")};
    bool badDropped = true, badClean = false;
    auto menuBadChars = buildMenu(kMenuOptions, badChars);
    for (auto& r : items(menuBadChars)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) badDropped = false;
            if (s.id == 131) badClean = s.text.contains("1/3 x")
                && !s.text.contains(juce::String::fromUTF8("\xE2\x80\xAE"));
        }
    check("menu nhãn C1/bidi/BOM toàn xấu bị bỏ, lẫn chữ được vệ sinh",
          badDropped && badClean);
    MenuState noDyn = st; noDyn.octItems.clear();
    noDyn.weightItems = {"\tCtrl+O"}; noDyn.fftItems.clear();
    int disabledSubs = 0;
    auto menuNoDyn = buildMenu(kMenuOptions, noDyn);
    for (auto& r : items(menuNoDyn))
        if (r.sub != nullptr && !r.enabled) ++disabledSubs;
    check("menu Oct/Weighting/FFT rỗng hiện submenu disabled",
          disabledSubs == 3);
    MenuState activeFar = st; activeFar.tabCount = 11;
    activeFar.activeTab = 10;
    bool overflowActive = false;
    auto winFar = items(buildMenu(kMenuWindow, activeFar));
    for (auto& r : winFar)
        if (r.id == 349) overflowActive = !r.enabled
            && r.text.contains(juce::String::fromUTF8("đang ở tab 11"));
    check("menu tab tràn báo tab đang active ngoài menu", overflowActive);
    MenuState longDup = st;
    juce::String longOct;
    for (int i = 0; i < 80; ++i) longOct += "y";
    longDup.octItems = {longOct, longOct};
    bool longDupCapped = true; int longDupN = 0;
    auto menuLongDup = buildMenu(kMenuOptions, longDup);
    for (auto& r : items(menuLongDup)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) if (s.id >= 130 && s.id <= 131) {
            ++longDupN;
            if (s.text.length() > 46) longDupCapped = false;
        }
    check("menu nhãn động trùng dài hậu tố không vượt trần",
          longDupCapped && longDupN == 2);
    MenuState huge = st;
    juce::String hugeName;
    for (int i = 0; i < 20000; ++i) hugeName += "z";
    huge.tabNames = juce::StringArray();
    huge.tabNames.add(hugeName);
    juce::String spacesName;
    for (int i = 0; i < 5000; ++i) spacesName += " ";
    spacesName += juce::String::fromUTF8("Đo thật");
    huge.tabNames.add(spacesName);
    huge.tabCount = 2; huge.activeTab = 1;
    bool hugeCapped = false, spacesKept = false;
    auto winHuge = items(buildMenu(kMenuWindow, huge));
    for (auto& r : winHuge) {
        if (r.id == 340) hugeCapped = r.text.length() <= 45;
        if (r.id == 341) spacesKept = r.ticked
            && r.text.contains(juce::String::fromUTF8("Đo thật"));
    }
    check("menu tên tab khổng lồ cắt trần, khoảng trắng đầu giữ chữ",
          hugeCapped && spacesKept);
    MenuState zw = st;
    zw.octItems = {juce::String::fromUTF8("\xE2\x80\x8B\xE2\x80\xA8"),
                   juce::String::fromUTF8("1/3\xE2\x80\xA9x")};
    bool zwDropped = true, zwClean = false;
    auto menuZw = buildMenu(kMenuOptions, zw);
    for (auto& r : items(menuZw)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) zwDropped = false;
            if (s.id == 131) zwClean = s.text.contains("1/3 x");
        }
    check("menu nhãn zero-width/tách dòng toàn xấu bỏ, lẫn chữ vệ sinh",
          zwDropped && zwClean);
    auto winMove = items(buildMenu(kMenuWindow, st));
    MenuState oneTab = st; oneTab.tabNames = juce::StringArray();
    oneTab.tabNames.add("Tab 1"); oneTab.tabCount = 1; oneTab.activeTab = 0;
    auto winOne = items(buildMenu(kMenuWindow, oneTab));
    check("menu Window có Di chuyển tab gate như Config",
          enabledOf(winMove, 311) == 1 && enabledOf(winOne, 311) == 0
          && enabledOf(winOne, 310) == 0);
    MenuState noTab = st; noTab.tabNames = juce::StringArray();
    noTab.tabCount = 0; noTab.activeTab = 0;
    auto winNoTab = items(buildMenu(kMenuWindow, noTab));
    MenuState badActive = st; badActive.tabCount = 2;
    badActive.activeTab = 7;
    auto winBadActive = items(buildMenu(kMenuWindow, badActive));
    bool noTabLine = false, badActiveLine = false;
    for (auto& r : winNoTab)
        if (r.id == 349) noTabLine = !r.enabled
            && r.text.contains(juce::String::fromUTF8("Chưa có tab"));
    for (auto& r : winBadActive)
        if (r.id == 349) badActiveLine = !r.enabled
            && r.text.contains(juce::String::fromUTF8("không hợp lệ"));
    check("menu chưa có tab/active sai báo rõ disabled",
          noTabLine && badActiveLine
          && enabledOf(winBadActive, 308) == 0);
    MenuState farBad = st; farBad.tabCount = 11; farBad.activeTab = 99;
    bool farBadLine = false;
    auto winFarBad = items(buildMenu(kMenuWindow, farBad));
    for (auto& r : winFarBad)
        if (r.id == 349) farBadLine = !r.enabled
            && r.text.contains(juce::String::fromUTF8("không hợp lệ"))
            && !r.text.contains(juce::String::fromUTF8("đang ở tab"));
    check("menu tab tràn active sai không nhận đang ở tab",
          farBadLine);
    MenuState noPreset = st;
    bool recallDisabled = false, saveEnabled = false;
    auto menuNoPreset = buildMenu(kMenuView, noPreset);
    for (auto& r : items(menuNoPreset)) if (r.sub != nullptr) {
        if (r.text.contains(juce::String::fromUTF8("Gọi Preset")))
            recallDisabled = !r.enabled;
        if (r.text.contains(juce::String::fromUTF8("Lưu Preset")))
            saveEnabled = r.enabled;
    }
    MenuState onePreset = st; onePreset.presetValid[2] = true;
    bool recallEnabled = false;
    auto menuOnePreset = buildMenu(kMenuView, onePreset);
    for (auto& r : items(menuOnePreset)) if (r.sub != nullptr)
        if (r.text.contains(juce::String::fromUTF8("Gọi Preset")))
            recallEnabled = r.enabled;
    check("menu Gọi Preset disabled khi chưa lưu, mở khi có Preset",
          recallDisabled && saveEnabled && recallEnabled);
    MenuState hugeCounts = st;
    hugeCounts.specEngineCount = 2147483647;
    hugeCounts.tfEngineCount = 2147483647;
    hugeCounts.tabCount = 2147483647;
    hugeCounts.activeTab = 2147483647;
    auto cfgHuge = items(buildMenu(kMenuConfig, hugeCounts));
    auto winHugeCounts = items(buildMenu(kMenuWindow, hugeCounts));
    bool hugeOverflow = false;
    for (auto& r : winHugeCounts)
        if (r.id == 349) hugeOverflow = !r.enabled
            && r.text.contains(juce::String::fromUTF8("không hợp lệ"));
    check("menu số đếm cực lớn kẹp miền, không tràn/không mở gate",
          enabledOf(cfgHuge, 304) == 0 && enabledOf(cfgHuge, 306) == 0
          && enabledOf(cfgHuge, 308) == 0 && hugeOverflow);
    MenuState selOut = full; selOut.tfView = true;
    selOut.tfEngineCount = 1; selOut.selEngineIdx = 3;
    auto cmdSelOut = items(buildMenu(kMenuCommand, selOut));
    MenuState selIn = selOut; selIn.selEngineIdx = 0;
    auto cmdSelIn = items(buildMenu(kMenuCommand, selIn));
    MenuState selSpecOut = full; selSpecOut.tfView = false;
    selSpecOut.specEngineCount = 1; selSpecOut.selEngineIdx = 2;
    auto cmdSelSpecOut = items(buildMenu(kMenuCommand, selSpecOut));
    check("menu Capture đơn/Delay/Polarity theo engine chọn, All giữ",
          enabledOf(cmdSelOut, 11) == 0 && enabledOf(cmdSelOut, 12) == 1
          && enabledOf(cmdSelOut, 13) == 0
          && enabledOf(cmdSelOut, 47) == 0
          && enabledOf(cmdSelIn, 11) == 1 && enabledOf(cmdSelIn, 13) == 1
          && enabledOf(cmdSelSpecOut, 11) == 0
          && enabledOf(cmdSelSpecOut, 12) == 1
          && enabledOf(cmdFull, 11) == 1);
    MenuState farSpaces = st;
    juce::String farName;
    for (int i = 0; i < 9000; ++i) farName += " ";
    farName += juce::String::fromUTF8("Đo thật");
    farSpaces.tabNames = juce::StringArray();
    farSpaces.tabNames.add(farName);
    farSpaces.tabCount = 1; farSpaces.activeTab = 0;
    bool farFallback = false;
    auto winFarSpaces = items(buildMenu(kMenuWindow, farSpaces));
    for (auto& r : winFarSpaces)
        if (r.id == 340) farFallback = r.enabled
            && r.text.contains("Tab 1");
    check("menu nhãn khoảng trắng quá trần quét dùng nhãn dự phòng",
          farFallback);
    bool winSep = false;
    for (size_t i = 0; i + 2 < winNoTab.size(); ++i)
        if (winNoTab[i].id == 349 && winNoTab[i + 1].id == 0
            && winNoTab[i + 2].id == 308) winSep = true;
    check("menu Window chưa có tab vẫn có separator ngăn nhóm",
          winSep);
    bool helpNoF1 = false;
    auto menuHelp = buildMenu(kMenuHelp, st);
    for (auto& r : items(menuHelp))
        if (r.id == 50) helpNoF1 = !r.text.contains("\t");
    check("menu Help mục Phím tắt không ghi phím tắt F1 giả",
          helpNoF1);
    MenuState fmt = st;
    fmt.octItems = {juce::String::fromUTF8(
                        "\xC2\xAD\xD8\x9C\xE1\xA0\x8E\xE2\x81\xAA\xEF\xBF\xB9"),
                    juce::String::fromUTF8("1/3\xC2\xADx")};
    bool fmtDropped = true, fmtClean = false;
    auto menuFmt = buildMenu(kMenuOptions, fmt);
    for (auto& r : items(menuFmt)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) fmtDropped = false;
            if (s.id == 131) fmtClean = s.text.contains("1/3 x");
        }
    check("menu nhãn format vô hình toàn xấu bỏ, lẫn chữ vệ sinh",
          fmtDropped && fmtClean);
    MenuState selStopped = selIn; selStopped.selEngineRunning = false;
    auto cmdSelStopped = items(buildMenu(kMenuCommand, selStopped));
    check("menu thẻ chọn dừng khóa Capture đơn/Delay, All/Polarity giữ",
          enabledOf(cmdSelStopped, 11) == 0
          && enabledOf(cmdSelStopped, 12) == 1
          && enabledOf(cmdSelStopped, 13) == 0
          && enabledOf(cmdSelStopped, 47) == 1);
    MenuState selPeakOut = full; selPeakOut.specEngineCount = 1;
    selPeakOut.tfEngineCount = 1; selPeakOut.selEngineIdx = 2;
    auto optSelOut = items(buildMenu(kMenuOptions, selPeakOut));
    auto cmdSelPeakOut = items(buildMenu(kMenuCommand, selPeakOut));
    check("menu Xóa Peak/Xóa lệch TF theo engine chọn đã khai",
          enabledOf(optSelOut, 6) == 0 && enabledOf(optSelOut, 5) == 1
          && enabledOf(optSelOut, 66) == 1
          && enabledOf(cmdSelPeakOut, 42) == 0
          && enabledOf(cmdSelPeakOut, 40) == 1);
    MenuState mismatch = full; mismatch.tfEngineCount = 0;
    mismatch.selectedTraceMatchesView = false;
    auto cmdMismatch = items(buildMenu(kMenuCommand, mismatch));
    MenuState mismatchTf = mismatch; mismatchTf.tfEngineCount = 1;
    mismatchTf.selEngineIdx = 0;
    auto cmdMismatchTf = items(buildMenu(kMenuCommand, mismatchTf));
    check("menu dB trace lệch loại view cần TF đang chọn đã khai",
          enabledOf(cmdMismatch, 40) == 0
          && enabledOf(cmdMismatch, 41) == 0
          && enabledOf(cmdMismatch, 42) == 0
          && enabledOf(cmdMismatch, 43) == 1
          && enabledOf(cmdMismatchTf, 40) == 1
          && enabledOf(cmdMismatchTf, 42) == 1);
    MenuState selBad = full; selBad.tfView = true;
    selBad.selEngineIdx = -2;
    auto cmdSelBad = items(buildMenu(kMenuCommand, selBad));
    auto optSelBad = items(buildMenu(kMenuOptions, selBad));
    check("menu selEngineIdx âm hỏng khóa gate engine chọn, All giữ",
          enabledOf(cmdSelBad, 11) == 0 && enabledOf(cmdSelBad, 12) == 1
          && enabledOf(cmdSelBad, 13) == 0
          && enabledOf(cmdSelBad, 47) == 0
          && enabledOf(optSelBad, 6) == 0);
    MenuState fmtN = st; fmtN.octId = 5; // mục xấu không đang chọn: bỏ hẳn
    fmtN.octItems = {juce::String::fromUTF8(
                         "\xCD\x8F\xE1\x9E\xB4\xE2\xA0\x80\xE3\x85\xA4"
                         "\xEF\xBE\xA0\xF0\x9B\xB2\xA0\xF0\x9D\x85\xB3"
                         "\xF3\xA0\x80\x81\xF3\xA0\x81\xA0"),
                     juce::String::fromUTF8("1/3\xE2\xA0\x80x"),
                     juce::String::fromUTF8("\xEF\xB8\x8F\xF3\xA0\x84\x80"),
                     juce::String::fromUTF8("1/6\xEF\xB8\x8Fx")};
    bool fmtNDropped = true, fmtNClean = false, vsDropped = true,
         vsClean = false;
    auto menuFmtN = buildMenu(kMenuOptions, fmtN);
    for (auto& r : items(menuFmtN)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) fmtNDropped = false;
            if (s.id == 131) fmtNClean = s.text.contains("1/3 x");
            if (s.id == 132) vsDropped = false;
            if (s.id == 133) vsClean = s.text.contains("1/6 x");
        }
    check("menu nhãn format Main M/VS toàn xấu bỏ, lẫn chữ vệ sinh",
          fmtNDropped && fmtNClean && vsDropped && vsClean);
    MenuState selStopNoIdx = full; selStopNoIdx.tfView = true;
    selStopNoIdx.selEngineRunning = false; // selEngineIdx còn -1
    auto cmdSelStopNoIdx = items(buildMenu(kMenuCommand, selStopNoIdx));
    check("menu thẻ chọn dừng khóa Capture/Delay cả khi chưa nạp idx",
          enabledOf(cmdSelStopNoIdx, 11) == 0
          && enabledOf(cmdSelStopNoIdx, 12) == 1
          && enabledOf(cmdSelStopNoIdx, 13) == 0
          && enabledOf(cmdSelStopNoIdx, 47) == 1);
    MenuState dynOrig = st;
    dynOrig.octItems = {"A", "A", "A (2)"};
    std::set<juce::String> dynOrigLabels; bool dynOrigOk = true;
    auto menuDynOrig = buildMenu(kMenuOptions, dynOrig);
    for (auto& r : items(menuDynOrig)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) if (s.id >= 130 && s.id <= 132) {
            if (!dynOrigLabels.insert(s.text).second) dynOrigOk = false;
            if (s.id == 131 && s.text == juce::String("A (2)"))
                dynOrigOk = false; // hậu tố sinh ra giả mạo nhãn gốc mục ba
            if (s.id == 132 && s.text != juce::String("A (2)"))
                dynOrigOk = false;
        }
    check("menu nhãn động hậu tố duy nhất không đụng nhãn gốc",
          dynOrigOk && dynOrigLabels.size() == 3);
    MenuState uniSpace = st;
    uniSpace.octItems = {juce::String::fromUTF8(
                             "\xC2\xA0\xE2\x80\x83\xE3\x80\x80"),
                         juce::String::fromUTF8("1/3\xC2\xA0x")};
    bool uniDropped = true, uniClean = false;
    auto menuUni = buildMenu(kMenuOptions, uniSpace);
    for (auto& r : items(menuUni)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) uniDropped = false;
            if (s.id == 131) uniClean = s.text.contains("1/3 x");
        }
    check("menu nhãn khoảng trắng Unicode toàn xấu bỏ, lẫn chữ vệ sinh",
          uniDropped && uniClean);
    // Nhãn dài trùng + nhãn gốc đúng dạng hậu tố đầu: hậu tố phải
    // đổi theo lượt, không lặp vô hạn treo mở menu (động + Window).
    juce::String longBase, suffixed;
    for (int i = 0; i < 80; ++i) longBase += "y";
    for (int i = 0; i < 39; ++i) suffixed += "y";
    suffixed += juce::String::fromUTF8("… (2)");
    MenuState longCollide = st;
    longCollide.octItems = {longBase, longBase, suffixed};
    std::set<juce::String> collideLabels; bool collideOk = true;
    auto menuCollide = buildMenu(kMenuOptions, longCollide);
    for (auto& r : items(menuCollide)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) if (s.id >= 130 && s.id <= 132) {
            if (!collideLabels.insert(s.text).second) collideOk = false;
            if (s.id == 132 && s.text != suffixed) collideOk = false;
            if (s.text.length() > 48) collideOk = false;
        }
    MenuState tabCollide = st; tabCollide.tabNames = juce::StringArray();
    tabCollide.tabNames.add(longBase); tabCollide.tabNames.add(longBase);
    tabCollide.tabNames.add(suffixed);
    tabCollide.tabCount = 3; tabCollide.activeTab = 2;
    std::set<juce::String> tabLabels; bool tabCollideOk = true;
    auto winCollide = items(buildMenu(kMenuWindow, tabCollide));
    for (auto& r : winCollide) if (r.id >= 340 && r.id <= 342) {
        if (!tabLabels.insert(r.text).second) tabCollideOk = false;
        if (r.id == 342 && (r.text != suffixed || !r.ticked))
            tabCollideOk = false;
    }
    check("menu hậu tố nhãn dài đụng nhãn gốc đổi lượt, không treo",
          collideOk && collideLabels.size() == 3
          && tabCollideOk && tabLabels.size() == 3);
    MenuState fmtO = st;
    fmtO.octItems = {juce::String::fromUTF8(
                         "\xE1\x85\x9F\xE1\x85\xA0\xEF\xBF\xBC"
                         "\xEF\xB7\x90\xEF\xBF\xBE\xF0\x9F\xBF\xBE"
                         "\xF3\xA0\x82\x80\xE1\xA0\x8B\xEF\xBF\xB0"),
                     juce::String::fromUTF8("1/3\xE1\x85\x9Fx")};
    bool fmtODropped = true, fmtOClean = false;
    auto menuFmtO = buildMenu(kMenuOptions, fmtO);
    for (auto& r : items(menuFmtO)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) fmtODropped = false;
            if (s.id == 131) fmtOClean = s.text.contains("1/3 x");
        }
    check("menu nhãn format vòng O toàn xấu bỏ, lẫn chữ vệ sinh",
          fmtODropped && fmtOClean);
    juce::String combLong;
    for (int i = 0; i < 43; ++i) combLong += "y";
    combLong += juce::String::fromUTF8("e\xCC\x81zzzz");
    MenuState comb = st;
    comb.octItems = {juce::String::fromUTF8("\xCC\x81\xCC\x80"),
                     juce::String::fromUTF8("1/3  \xC2\xA0 x"),
                     combLong};
    bool combDropped = true, spaceCollapsed = false, cutOk = false;
    auto menuComb = buildMenu(kMenuOptions, comb);
    for (auto& r : items(menuComb)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) combDropped = false;
            if (s.id == 131)
                spaceCollapsed = s.text == juce::String("1/3 x");
            if (s.id == 132)
                cutOk = s.text.length() <= 45
                    && !s.text.contains(juce::String::fromUTF8("e…"));
        }
    check("menu nhãn toàn dấu tổ hợp bỏ, gộp khoảng trắng, cắt "
          "không tách chữ khỏi dấu",
          combDropped && spaceCollapsed && cutOk);
    MenuState specCard = full; specCard.tfView = false;
    specCard.selEngineIdx = 0; specCard.selEngineRunning = false;
    specCard.selSpecRunning = true;
    auto cmdSpecCard = items(buildMenu(kMenuCommand, specCard));
    MenuState specStopped = specCard;
    specStopped.selEngineRunning = true;
    specStopped.selSpecRunning = false;
    auto cmdSpecStopped = items(buildMenu(kMenuCommand, specStopped));
    check("menu Capture Spectrum theo thẻ Spectrum chọn, Delay "
          "theo thẻ TF chọn",
          enabledOf(cmdSpecCard, 11) == 1
          && enabledOf(cmdSpecCard, 13) == 0
          && enabledOf(cmdSpecStopped, 11) == 0
          && enabledOf(cmdSpecStopped, 13) == 1);
    MenuState dynBlankSel = st;
    dynBlankSel.octItems = {"", "1/3"}; dynBlankSel.octId = 1;
    dynBlankSel.weightItems = {"\tCtrl+O", "A"};
    dynBlankSel.weightId = 1;
    bool octFallback = false, weightFallback = false;
    auto menuDynBlank = buildMenu(kMenuOptions, dynBlankSel);
    for (auto& r : items(menuDynBlank)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130)
                octFallback = s.ticked
                    && s.text.contains(juce::String::fromUTF8("Mục 1"));
            if (s.id == 140)
                weightFallback = s.ticked
                    && s.text.contains(juce::String::fromUTF8("Mục 1"));
        }
    check("menu nhãn động đang chọn rỗng/chỉ phím tắt hiện nhãn "
          "dự phòng có tick",
          octFallback && weightFallback);
    MenuState fmtP = st; fmtP.octId = 5; // mục xấu không đang chọn
    fmtP.octItems = {juce::String::fromUTF8(
                         "\xE2\x81\xA1\xE2\x81\xA2\xE2\x81\xA3\xE2\x81\xA4"),
                     juce::String::fromUTF8("1/3\xE2\x81\xA2x")};
    bool fmtPDropped = true, fmtPClean = false;
    auto menuFmtP = buildMenu(kMenuOptions, fmtP);
    for (auto& r : items(menuFmtP)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130) fmtPDropped = false;
            if (s.id == 131) fmtPClean = s.text.contains("1/3 x");
        }
    check("menu nhãn toán tử vô hình U+2061-2064 toàn xấu bỏ, "
          "lẫn chữ vệ sinh",
          fmtPDropped && fmtPClean);
    juce::String clusterLong = "e";
    for (int i = 0; i < 60; ++i)
        clusterLong += juce::String::fromUTF8("\xCC\x81");
    clusterLong += "zzzz";
    MenuState orphan = st;
    orphan.octItems = {juce::String::fromUTF8("1/3 \xCC\x81x"),
                       juce::String::fromUTF8("e\xCC\x81"),
                       clusterLong};
    bool orphanClean = false, decomposedKept = false,
         clusterCut = false;
    auto menuOrphan = buildMenu(kMenuOptions, orphan);
    for (auto& r : items(menuOrphan)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 130)
                orphanClean = s.text == juce::String("1/3 x");
            if (s.id == 131)
                decomposedKept = s.text.contains(
                    juce::String::fromUTF8("e\xCC\x81"));
            if (s.id == 132)
                clusterCut = s.text.length() <= 45
                    && s.text.contains("e")
                    && s.text != juce::String::fromUTF8("…");
        }
    check("menu dấu tổ hợp mồ côi sau khoảng trắng bỏ, phân rã "
          "giữ, cụm dài hơn trần không còn mỗi dấu ba chấm",
          orphanClean && decomposedKept && clusterCut);
    MenuState prefixFmt = st;
    juce::String prefixName;
    for (int i = 0; i < 2000; ++i)
        prefixName += juce::String::fromUTF8("\xE2\x80\x8B");
    prefixName += juce::String::fromUTF8("Đo thật");
    prefixFmt.tabNames = juce::StringArray();
    prefixFmt.tabNames.add(prefixName);
    prefixFmt.tabCount = 1; prefixFmt.activeTab = 0;
    bool prefixKept = false;
    auto winPrefix = items(buildMenu(kMenuWindow, prefixFmt));
    for (auto& r : winPrefix)
        if (r.id == 340) prefixKept = r.ticked
            && r.text.contains(juce::String::fromUTF8("Đo thật"));
    check("menu tiền tố format dài hơn 1024 giữ chữ thật phía sau",
          prefixKept);
    MenuState fallbackCollide = st;
    fallbackCollide.weightItems = {
        "", juce::String::fromUTF8("Mục 1")};
    fallbackCollide.weightId = 1;
    bool realKept = false, fallbackSuffixed = false;
    auto menuCollideFb = buildMenu(kMenuOptions, fallbackCollide);
    for (auto& r : items(menuCollideFb)) if (r.sub != nullptr)
        for (auto& s : items(*r.sub)) {
            if (s.id == 141)
                realKept = s.text
                    == juce::String::fromUTF8("Mục 1");
            if (s.id == 140)
                fallbackSuffixed = s.ticked
                    && s.text != juce::String::fromUTF8("Mục 1")
                    && s.text.contains(
                           juce::String::fromUTF8("Mục 1 (1)"));
        }
    check("menu nhãn dự phòng động không giả mạo nhãn thật Mục N",
          realKept && fallbackSuffixed);
    return ok;
}
} // namespace mn::ui
