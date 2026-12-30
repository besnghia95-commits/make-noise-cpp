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
  if(id<=0||text.trim().isEmpty()||usedIds.count(id)!=0)return false;
  if(&menu==&m&&pendingSep&&m.getNumItems()>0)m.addSeparator();
  if(&menu==&m)pendingSep=false;
  usedIds.insert(id);menu.addItem(id,text,enabled,ticked);return true;};
 auto sep=[&pendingSep](){pendingSep=true;};
 auto addSub=[&](juce::PopupMenu& menu,const juce::String& text,juce::PopupMenu& sub){
  if(text.trim().isEmpty()||sub.getNumItems()<=0)return;
  if(&menu==&m&&pendingSep&&m.getNumItems()>0)m.addSeparator();
  if(&menu==&m)pendingSep=false;
  menu.addSubMenu(text,sub);};
 // Số đếm âm coi như 0; tabCount không nhỏ hơn số tên tab thật đang có.
 const int specN=std::max(0,st.specEngineCount);
 const int tfN=std::max(0,st.tfEngineCount);
 const int tabN=std::max(std::max(0,st.tabCount),st.tabNames.size());
 const bool anyEngine=specN>0||tfN>0;
 // Handler Duplicate/Delete/Move truy cập tabs[activeTab] không kiểm:
 // activeTab ngoài miền thì khóa cả ba, không cho bấm vào đường crash.
 const bool tabValid=st.activeTab>=0&&st.activeTab<tabN;
 if(which==kMenuFile){ // File
  add(m,320,U("Nhập trace CSV...\tCtrl+O"));
  add(m,321,U("Xuất trace CSV...\tCtrl+E"),st.hasTrace);
  add(m,322,U("Xuất mọi trace CSV..."),st.hasTrace);sep();
  add(m,1,U("Lưu cài đặt"));add(m,2,U("Nạp lại cài đặt"));sep();
  add(m,20,U("Sao chép trace chọn (ASCII)\tCtrl+D"),st.hasTrace);
  add(m,323,U("Đổi tên trace...\tF2"),st.hasTrace);
  add(m,21,U("Xóa trace chọn...\tDelete"),st.hasTrace);sep();
  add(m,22,U("Thoát\tAlt+F4"));}
 else if(which==kMenuConfig){ // Config dung anh Suite 2026-12-27, thu tu/phim tat co dinh
  add(m,300,U("Quản lý cấu hình..."));
  add(m,17,U("Cấu hình I-O...\talt + A"));
  add(m,301,U("Cấu hình đo...\talt + G"));
  add(m,302,U("Cấu hình SPL...\tctrl + shift + E"));
  add(m,303,U("Cấu hình thanh lệnh..."));
  sep();
  add(m,304,U("Spectrum mới...\tctrl + S"),specN<4);
  add(m,305,U("Spectrum Avg mới...\tctrl + shift + S"),specN<4);
  add(m,306,U("TF mới...\tctrl + T"),tfN<4);
  add(m,307,U("TF Avg mới...\tctrl + shift + T"),tfN<4);
  sep();
  add(m,308,U("Tab mới"),tabN<9);
  add(m,309,U("Nhân bản tab"),tabValid&&tabN<9);
  add(m,310,U("Xóa tab"),tabValid&&tabN>1);
  add(m,311,U("Di chuyển tab"),tabValid&&tabN>1);
  sep();
  add(m,312,U("Hiệu chuẩn biên độ..."));}
 else if(which==kMenuOptions){ // Options
  juce::PopupMenu oct,w,fft;
  for(int i=0;i<5&&i<(int)st.octItems.size();++i)add(oct,130+i,st.octItems[(size_t)i],true,st.octId==i+1); // handler 130-134
  addSub(m,U("Octave phổ"),oct);
  for(int i=0;i<5&&i<(int)st.weightItems.size();++i)add(w,140+i,st.weightItems[(size_t)i],true,st.weightId==i+1); // handler 140-144 None/A/C/InvA/InvC
  addSub(m,U("Weighting phổ"),w);
  for(int i=0;i<4&&i<(int)st.fftItems.size();++i)add(fft,150+i,st.fftItems[(size_t)i],true,st.fftId==i+1); // handler 150-153 FFT4096/8192/16384/32768
  addSub(m,"FFT",fft);sep();
  add(m,5,U("Đặt lại trung bình\tV"),anyEngine);add(m,6,U("Xóa Peak"),specN>0);
  add(m,66,U("Peak Hold\tP"),specN>0,st.peakHoldOn);sep();
  add(m,324,U("Hiện Spectrograph"),true,st.showSpectro);
  add(m,325,U("Hiện trace đã lưu trữ"),true,st.showArchived);
  add(m,326,U("Cài đặt đồ thị...\tAlt+S"));}
 else if(which==kMenuView){ // View
  add(m,7,U("Thanh dữ liệu\tB"),true,st.showData);add(m,8,U("Thanh điều khiển\tO"),true,st.showCtrl);
  add(m,30,U("Thanh tab\tA"),true,st.showTab);add(m,31,U("Thanh lệnh\tU"),true,st.showCommand);sep();
  add(m,9,U("Xem Spectrum\tS"),true,!st.tfView);add(m,10,U("Xem TF\tT"),true,st.tfView);sep();
  add(m,32,U("Đồng hồ mức vào\tShift+E"),true,st.showMeters);
  {juce::PopupMenu pr,ps;for(int i=0;i<9;++i){add(pr,200+i,U("Preset ")+juce::String(i+1),st.presetValid[(size_t)i]);add(ps,220+i,U("Lưu Preset ")+juce::String(i+1));}
   addSub(m,U("Preset xem 1-9 (phím 1-9)"),pr);addSub(m,U("Lưu Preset xem (Shift+1-9)"),ps);}
  add(m,60,U("Skin Sáng"),true,st.lightSkin);add(m,61,U("Skin Tối"),true,!st.lightSkin);
  add(m,62,U("Cài đặt đồ thị\tAlt+S"));sep();
  add(m,63,U("Thời gian thực\tR"),true,st.mode==0);add(m,64,U("Xung (Impulse)\tI"),true,st.mode==1);add(m,65,"SPL\tAlt+H",true,st.mode==2);
  add(m,33,U("SPL trên readout\tK"),true,st.readoutSpl);sep();
  add(m,324,U("Khung Spectrograph"),true,st.showSpectro);
  {juce::PopupMenu tf;const char* n[3]={"Lin/Log/ETC","Phase","Magnitude"};
   for(int i=0;i<3;++i)add(tf,330+i,n[i],true,st.tfSlot[i]);
   addSub(m,U("Khung TF"),tf);}}
 else if(which==kMenuCommand){ // Command: disabled theo engine/trace thật
  add(m,11,U("Chụp trace (Capture)\tSpace"),tfN>0);
  add(m,12,U("Chụp mọi trace\tShift+Space"),anyEngine);
  add(m,5,U("Đặt lại trung bình\tV"),anyEngine);
  add(m,13,U("Tìm độ trễ (Delay Finder)\tL"),tfN>0);sep();
  add(m,40,U("dB + trace chọn\tCtrl+↑"),st.hasTrace);
  add(m,41,U("dB - trace chọn\tCtrl+↓"),st.hasTrace);
  add(m,42,U("Xóa lệch dB trace chọn\tY"),st.hasTrace);
  add(m,43,U("Xóa mọi lệch dB\tCtrl+Y"),st.hasTrace);sep();
  add(m,66,U("Peak Hold\tP"),specN>0,st.peakHoldOn);
  add(m,44,U("Auto PEQ\tAlt+P"),st.hasTrace);
  add(m,45,U("Giao Thoa / Chống hú\tAlt+X"),st.hasTrace);
  add(m,46,U("SubMap\tAlt+M"),st.hasTrace);
  add(m,47,U("Kiểm tra cực tính"),tfN>0);
  add(m,48,U("Tự kiểm tra đo"));}
 else if(which==kMenuWindow){ // Window
  int shownTabs=0;
  for(int i=0;i<9&&i<st.tabNames.size();++i) // handler 340-348, tên rỗng bỏ nhưng giữ id theo vị trí
   if(add(m,340+i,st.tabNames[i],true,i==st.activeTab))++shownTabs;
  if(shownTabs>0)sep();
  add(m,308,U("Tab mới"),tabN<9);
  add(m,309,U("Nhân bản tab"),tabValid&&tabN<9);
  add(m,310,U("Xóa tab"),tabValid&&tabN>1);sep();
  add(m,9,U("Xem Spectrum\tS"),true,!st.tfView);add(m,10,U("Xem TF\tT"),true,st.tfView);}
 else if(which==kMenuHelp){ // Help
  add(m,50,U("Phím tắt\tF1"));add(m,327,U("Hướng dẫn nhanh"));
  add(m,15,U("Giới thiệu Make Noise"));}
 return m;
}
void showMenu(int which, juce::Component* target, const MenuState& st,
              std::function<void(int)> onId) {
    // Callback rỗng/nút đích tắt thì không mở menu chết bấm không ăn.
    if (which < 0 || which >= kMenuCount || target == nullptr || !onId
        || !target->isEnabled()) return;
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
    auto enabledOf = [](const std::vector<Row>& rows, int id) {
        for (auto& r : rows) if (r.id == id) return r.enabled;
        return true; };
    MenuState none = st;
    none.specEngineCount = 0; none.tfEngineCount = 0; none.hasTrace = false;
    auto cmd = items(buildMenu(kMenuCommand, none));
    check("menu Command chưa engine/trace disabled",
          !enabledOf(cmd, 11) && !enabledOf(cmd, 12) && !enabledOf(cmd, 13)
          && !enabledOf(cmd, 40) && !enabledOf(cmd, 44) && !enabledOf(cmd, 47)
          && enabledOf(cmd, 48));
    MenuState full = st; full.hasTrace = true;
    auto cmdFull = items(buildMenu(kMenuCommand, full));
    check("menu Command đủ engine/trace enabled",
          enabledOf(cmdFull, 11) && enabledOf(cmdFull, 40)
          && enabledOf(cmdFull, 44));
    MenuState badTab = st; badTab.activeTab = 7;
    auto cfg = items(buildMenu(kMenuConfig, badTab));
    check("menu activeTab sai khóa nhân bản/xóa/di chuyển tab",
          !enabledOf(cfg, 309) && !enabledOf(cfg, 310)
          && !enabledOf(cfg, 311) && enabledOf(cfg, 308));
    bool vn = false;
    auto menuCfg = buildMenu(kMenuConfig, st);
    for (auto& r : items(menuCfg))
        if (r.text.contains(juce::String::fromUTF8("Quản lý cấu hình"))) vn = true;
    check("menu nhãn tiếng Việt", vn);
    return ok;
}
} // namespace mn::ui
