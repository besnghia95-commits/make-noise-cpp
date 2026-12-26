#include "MenuBuilder.h"

namespace mn::ui {
juce::PopupMenu buildMenu(int which, const MenuState& st) {
 // Menu long dung chuc nang trong tung menu nhu Suite; chi muc chay that.
 juce::PopupMenu m; auto U=[](const char*s){return juce::String::fromUTF8(s);};
 auto item=[](const std::vector<juce::String>& v,int i){
  return i>=0&&i<(int)v.size()?v[(size_t)i]:juce::String();};
 if(which==0){ // File
  m.addItem(1,U("Lưu cài đặt"));m.addItem(2,U("Nạp lại cài đặt"));m.addSeparator();
  m.addItem(20,U("Sao chép trace chọn (ASCII)"));m.addItem(21,U("Xóa trace chọn"));m.addSeparator();
  m.addItem(22,U("Thoát\tAlt+F4"));}
 else if(which==1){ // Config
  juce::PopupMenu io,meas,gen;
  io.addItem(17,U("I/O Config: thiết bị vào/ra, tốc độ, bộ đệm"));io.addSeparator();io.addItem(3,U("Làm mới thiết bị"));io.addItem(4,U("Mở thiết bị"));io.addSeparator();
  for(int i=0;i<4;++i)io.addItem(100+i,item(st.backendItems,i),true,st.backendId==i+1);
  m.addSubMenu(U("I/O Config\tAlt+A"),io);
  for(int i=1;i<=4;++i)meas.addItem(110+i,juce::String(i)+" engine",true,st.engineCount==i);
  meas.addSeparator();meas.addItem(115,U("TF bật/tắt"),true,st.tfEnabled);
  meas.addItem(116,U("Thêm engine\tCtrl+S / Ctrl+T"));
  m.addSubMenu(U("Measurement Config\tAlt+G"),meas);
  for(int i=0;i<(int)st.genItems.size();++i)gen.addItem(120+i,item(st.genItems,i),true,st.genId==i+1);
  gen.addSeparator();gen.addItem(125,U("Bật/tắt Pink -48 dBFS\tG"),true,st.pinkOn);
  m.addSubMenu(U("Signal Generator\tAlt+N"),gen);}
 else if(which==2){ // Options
  juce::PopupMenu oct,w,fft;
  for(int i=0;i<(int)st.octItems.size();++i)oct.addItem(130+i,item(st.octItems,i),true,st.octId==i+1);
  m.addSubMenu(U("Spectrum Oct"),oct);
  for(int i=0;i<3;++i)w.addItem(140+i,item(st.weightItems,i),true,st.weightId==i+1);
  m.addSubMenu(U("Weighting phổ"),w);
  for(int i=0;i<2;++i)fft.addItem(150+i,item(st.fftItems,i),true,st.fftId==i+1);
  m.addSubMenu("FFT",fft);m.addSeparator();
  m.addItem(5,U("Đặt lại trung bình\tV"));m.addItem(6,U("Xóa Peak"));}
 else if(which==3){ // View
  m.addItem(7,"Data Bar\tB",true,st.showData);m.addItem(8,"Ctrl Bar\tO",true,st.showCtrl);
  m.addItem(30,"Tab Bar\tA",true,st.showTab);m.addItem(31,"Command Bar\tU",true,st.showCommand);m.addSeparator();
  m.addItem(9,"Spectrum View\tS",true,!st.tfView);m.addItem(10,"TF View\tT",true,st.tfView);m.addSeparator();
  m.addItem(32,U("Input Meters\tShift+E"),true,st.showMeters);
  {juce::PopupMenu pr,ps;for(int i=0;i<9;++i){pr.addItem(200+i,U("Preset ")+juce::String(i+1),st.presetValid[i]);ps.addItem(220+i,U("Lưu Preset ")+juce::String(i+1));}
   m.addSubMenu(U("View Preset 1-9 (phím 1-9)"),pr);m.addSubMenu(U("Lưu View Preset (Shift+1-9)"),ps);}
  m.addItem(60,U("Skin Sáng"),true,st.lightSkin);m.addItem(61,U("Skin Tối"),true,!st.lightSkin);
  m.addItem(62,U("Graph Settings\tAlt+S"));m.addSeparator();
  m.addItem(63,"Real Time\tR",true,st.mode==0);m.addItem(64,"Impulse\tI",true,st.mode==1);m.addItem(65,"SPL\tAlt+H",true,st.mode==2);
  m.addItem(33,U("SPL trên readout\tK"),true,st.readoutSpl);}
 else if(which==4){ // Command
  m.addItem(11,"Capture\tSpace");m.addItem(12,"Capture All\tShift+Space");
  m.addItem(5,U("Reset Avg\tV"));m.addItem(13,U("Tìm độ trễ (Delay Finder)\tL"));m.addSeparator();
  m.addItem(40,U("dB + trace chọn\tCtrl+↑"));m.addItem(41,U("dB - trace chọn\tCtrl+↓"));
  m.addItem(42,U("Xóa lệch dB trace chọn\tY"));m.addItem(43,U("Clear All dB\tCtrl+Y"));m.addSeparator();
  m.addItem(66,U("Peak Hold\tP"),true,st.peakHoldOn);
  m.addItem(44,"Auto PEQ\tAlt+P");m.addItem(45,U("Giao Thoa / Chống hú\tAlt+X"));m.addItem(46,"SubMap\tAlt+M");
  m.addItem(47,U("Kiểm tra cực tính"));m.addItem(48,U("Tự kiểm tra đo"));}
 else if(which==5){ // Window
  m.addItem(14,"Default Tab");m.addItem(9,"Spectrum View\tS",true,!st.tfView);m.addItem(10,"TF View\tT",true,st.tfView);}
 else{ // Help
  m.addItem(50,U("Phím tắt\tF1"));m.addItem(15,U("Giới thiệu Make Noise"));}
 return m;
}
void showMenu(int which, juce::Component* target, const MenuState& st,
              std::function<void(int)> onId) {
    auto m = buildMenu(which, st);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(target),
                    [onId](int id) { if (onId) onId(id); });
}
} // namespace mn::ui
