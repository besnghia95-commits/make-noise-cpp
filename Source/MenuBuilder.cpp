#include "MenuBuilder.h"
#include <algorithm>
#include <set>

namespace mn::ui {
juce::PopupMenu buildMenu(int which, const MenuState& st) {
 // Menu lồng đúng chức năng trong từng menu như Suite; chỉ mục chạy thật.
 juce::PopupMenu m; auto U=[](const char*s){return juce::String::fromUTF8(s);};
 if(which<0||which>6)return m; // which sai: menu rỗng, không mở Help
 // Mọi mục đi qua add(): id<=0, id trùng trong lần dựng này, hoặc tên
 // rỗng/toàn khoảng trắng đều bị bỏ, không sinh mục giả chọn được.
 std::set<int> usedIds;
 auto add=[&usedIds](juce::PopupMenu& menu,int id,const juce::String& text,
                     bool enabled=true,bool ticked=false){
  if(id<=0||text.trim().isEmpty()||usedIds.count(id)!=0)return false;
  usedIds.insert(id);menu.addItem(id,text,enabled,ticked);return true;};
 auto addSub=[](juce::PopupMenu& menu,const juce::String& text,juce::PopupMenu& sub){
  if(!text.trim().isEmpty()&&sub.getNumItems()>0)menu.addSubMenu(text,sub);};
 // Số đếm âm coi như 0; tabCount không nhỏ hơn số tên tab thật đang có.
 const int specN=std::max(0,st.specEngineCount);
 const int tfN=std::max(0,st.tfEngineCount);
 const int tabN=std::max(std::max(0,st.tabCount),st.tabNames.size());
 if(which==0){ // File
  add(m,320,U("Import Trace CSV...\tCtrl+O"));
  add(m,321,U("Export Trace CSV...\tCtrl+E"),st.hasTrace);
  add(m,322,U("Export All Traces CSV..."),st.hasTrace);m.addSeparator();
  add(m,1,U("Lưu cài đặt"));add(m,2,U("Nạp lại cài đặt"));m.addSeparator();
  add(m,20,U("Sao chép trace chọn (ASCII)\tCtrl+D"),st.hasTrace);
  add(m,323,U("Đổi tên trace...\tF2"),st.hasTrace);
  add(m,21,U("Xóa trace chọn...\tDelete"),st.hasTrace);m.addSeparator();
  add(m,22,U("Thoát\tAlt+F4"));}
 else if(which==1){ // Config dung anh Suite 2026-12-27, thu tu/phim tat co dinh
  add(m,300,"Manage Configurations...",true);
  add(m,17,"I-O Config...\talt + A");
  add(m,301,"Measurement Config...\talt + G");
  add(m,302,"SPL Config...\tctrl + shift + E");
  add(m,303,"Command Bar Config...");
  m.addSeparator();
  add(m,304,"New Spectrum...\tctrl + S",specN<4);
  add(m,305,"New Spectrum Avg...\tctrl + shift + S",specN<4);
  add(m,306,"New TF...\tctrl + T",tfN<4);
  add(m,307,"New TF Avg...\tctrl + shift + T",tfN<4);
  m.addSeparator();
  add(m,308,"New Tab",tabN<9);
  add(m,309,"Duplicate Tab",tabN<9);
  add(m,310,"Delete Tab",tabN>1);
  add(m,311,"Move Tab",tabN>1);
  m.addSeparator();
  add(m,312,"Amplitude Calibration...");}
 else if(which==2){ // Options
  juce::PopupMenu oct,w,fft;
  for(int i=0;i<5&&i<(int)st.octItems.size();++i)add(oct,130+i,st.octItems[(size_t)i],true,st.octId==i+1); // handler 130-134
  addSub(m,U("Spectrum Oct"),oct);
  for(int i=0;i<5&&i<(int)st.weightItems.size();++i)add(w,140+i,st.weightItems[(size_t)i],true,st.weightId==i+1); // handler 140-144 None/A/C/InvA/InvC
  addSub(m,U("Weighting phổ"),w);
  for(int i=0;i<4&&i<(int)st.fftItems.size();++i)add(fft,150+i,st.fftItems[(size_t)i],true,st.fftId==i+1); // handler 150-153 FFT4096/8192/16384/32768
  addSub(m,"FFT",fft);m.addSeparator();
  add(m,5,U("Đặt lại trung bình\tV"));add(m,6,U("Xóa Peak"));
  add(m,66,U("Peak Hold\tP"),true,st.peakHoldOn);m.addSeparator();
  add(m,324,U("Hiện Spectrograph"),true,st.showSpectro);
  add(m,325,U("Hiện trace đã Archive"),true,st.showArchived);
  add(m,326,U("Graph Settings...\tAlt+S"));}
 else if(which==3){ // View
  add(m,7,"Data Bar\tB",true,st.showData);add(m,8,"Ctrl Bar\tO",true,st.showCtrl);
  add(m,30,"Tab Bar\tA",true,st.showTab);add(m,31,"Command Bar\tU",true,st.showCommand);m.addSeparator();
  add(m,9,"Spectrum View\tS",true,!st.tfView);add(m,10,"TF View\tT",true,st.tfView);m.addSeparator();
  add(m,32,U("Input Meters\tShift+E"),true,st.showMeters);
  {juce::PopupMenu pr,ps;for(int i=0;i<9;++i){add(pr,200+i,U("Preset ")+juce::String(i+1),st.presetValid[i]);add(ps,220+i,U("Lưu Preset ")+juce::String(i+1));}
   addSub(m,U("View Preset 1-9 (phím 1-9)"),pr);addSub(m,U("Lưu View Preset (Shift+1-9)"),ps);}
  add(m,60,U("Skin Sáng"),true,st.lightSkin);add(m,61,U("Skin Tối"),true,!st.lightSkin);
  add(m,62,U("Graph Settings\tAlt+S"));m.addSeparator();
  add(m,63,"Real Time\tR",true,st.mode==0);add(m,64,"Impulse\tI",true,st.mode==1);add(m,65,"SPL\tAlt+H",true,st.mode==2);
  add(m,33,U("SPL trên readout\tK"),true,st.readoutSpl);m.addSeparator();
  add(m,324,U("Khung Spectrograph"),true,st.showSpectro);
  {juce::PopupMenu tf;const char* n[3]={"Lin/Log/ETC","Phase","Magnitude"};
   for(int i=0;i<3;++i)add(tf,330+i,n[i],true,st.tfSlot[i]);
   addSub(m,U("Khung TF"),tf);}}
 else if(which==4){ // Command
  add(m,11,"Capture\tSpace");add(m,12,"Capture All\tShift+Space");
  add(m,5,U("Reset Avg\tV"));add(m,13,U("Tìm độ trễ (Delay Finder)\tL"));m.addSeparator();
  add(m,40,U("dB + trace chọn\tCtrl+↑"));add(m,41,U("dB - trace chọn\tCtrl+↓"));
  add(m,42,U("Xóa lệch dB trace chọn\tY"));add(m,43,U("Clear All dB\tCtrl+Y"));m.addSeparator();
  add(m,66,U("Peak Hold\tP"),true,st.peakHoldOn);
  add(m,44,"Auto PEQ\tAlt+P");add(m,45,U("Giao Thoa / Chống hú\tAlt+X"));add(m,46,"SubMap\tAlt+M");
  add(m,47,U("Kiểm tra cực tính"));add(m,48,U("Tự kiểm tra đo"));}
 else if(which==5){ // Window
  int shownTabs=0;
  for(int i=0;i<9&&i<st.tabNames.size();++i) // handler 340-348, tên rỗng bỏ nhưng giữ id theo vị trí
   if(add(m,340+i,st.tabNames[i],true,i==st.activeTab))++shownTabs;
  if(shownTabs>0)m.addSeparator();
  add(m,308,"New Tab",tabN<9);
  add(m,309,"Duplicate Tab",tabN<9);
  add(m,310,"Delete Tab",tabN>1);m.addSeparator();
  add(m,9,"Spectrum View\tS",true,!st.tfView);add(m,10,"TF View\tT",true,st.tfView);}
 else if(which==6){ // Help
  add(m,50,U("Phím tắt\tF1"));add(m,327,U("Hướng dẫn nhanh"));
  add(m,15,U("Giới thiệu Make Noise"));}
 return m;
}
void showMenu(int which, juce::Component* target, const MenuState& st,
              std::function<void(int)> onId) {
    if (which < 0 || which > 6 || target == nullptr) return;
    auto m = buildMenu(which, st);
    if (m.getNumItems() <= 0) return;
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(target),
                    [onId](int id) { if (onId && id > 0) onId(id); });
}
} // namespace mn::ui
