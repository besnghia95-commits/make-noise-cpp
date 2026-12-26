#include "MainComponent.h"
#include <numeric>
#include <cmath>
#include <functional>
static juce::String dbText(float v){return v>1e-6?juce::String(20*std::log10(v),1)+" dBFS":"-inf dBFS";}
MainComponent::MainComponent(){
 setLookAndFeel(&suiteLaf); setWantsKeyboardFocus(true);
 // Nhan nut tieng Viet dat bang fromUTF8 (khai bao trong .h gay mojibake run93).
 {auto U=[](const char*s){return juce::String::fromUTF8(s);};
  peakResetButton.setButtonText(U("Xóa Peak"));
  captureClearButton.setButtonText(U("Xóa trace đã chụp"));
  captureLastButton.setButtonText(U("Xóa trace chọn"));
  captureHideButton.setButtonText(U("Ẩn/Hiện trace"));
  tfEnableButton.setButtonText(U("TF bật/tắt"));
  giaoThoaButton.setButtonText(U("Giao Thoa / Chống hú"));
  subMapButton.setButtonText(U("SubMap tính delay"));
  polarityButton.setButtonText(U("Kiểm tra cực tính"));
  captureAllButton.setButtonText(U("Chụp tất cả TF"));
  findDelayButton.setButtonText(U("Tìm độ trễ TF"));
  captureTFButton.setButtonText(U("Chụp TF"));
  refreshButton.setButtonText(U("Làm mới thiết bị"));
  openButton.setButtonText(U("Mở thiết bị"));
  startButton.setButtonText(U("Chạy"));
  stopButton.setButtonText(U("Dừng"));
  pinkButton.setButtonText(U("Bật Pink -48 dBFS"));
  pink24Button.setButtonText(U("Loopback Pink -24 dBFS (ngắt loa!)"));
  analyzeButton.setButtonText(U("Phân tích loopback"));
  goldenButton.setButtonText(U("Golden tự kiểm"));}
 title.setText(juce::String::fromUTF8("MAKE NOISE — Giai đoạn 8: Giao Thoa + Chống hú (giữ GĐ1-7)"),juce::dontSendNotification);
 title.setFont(juce::FontOptions("Segoe UI",15.0f,juce::Font::bold)); addAndMakeVisible(title);
 for(auto* c:{(juce::Component*)&backendBox,(juce::Component*)&inputBox,(juce::Component*)&outputBox,
              (juce::Component*)&rateBox,(juce::Component*)&bufferBox,(juce::Component*)&refreshButton,
              (juce::Component*)&openButton,(juce::Component*)&startButton,(juce::Component*)&stopButton,
              (juce::Component*)&pinkButton,(juce::Component*)&pink24Button,(juce::Component*)&analyzeButton,(juce::Component*)&goldenButton,
              (juce::Component*)&status,(juce::Component*)&result,(juce::Component*)&octBox,(juce::Component*)&cursorLabel,(juce::Component*)&splLabel,(juce::Component*)&peakResetButton,(juce::Component*)&findDelayButton,(juce::Component*)&captureTFButton,(juce::Component*)&tfLabel,(juce::Component*)&engineBox,(juce::Component*)&captureAllButton,(juce::Component*)&genBox,(juce::Component*)&polarityButton,(juce::Component*)&genLabel,(juce::Component*)&autoPeqButton,(juce::Component*)&subMapButton,(juce::Component*)&subBox,(juce::Component*)&giaoThoaButton,(juce::Component*)&tfSelBox,(juce::Component*)&tfAvgBox,(juce::Component*)&tfEnableButton,(juce::Component*)&tfDelayBox,(juce::Component*)&tfDelaySlider,(juce::Component*)&tfNameEditor,(juce::Component*)&specNameEditor,(juce::Component*)&tfColorBox,(juce::Component*)&captureClearButton,(juce::Component*)&captureLastButton,(juce::Component*)&captureIdxBox,(juce::Component*)&captureHideButton,(juce::Component*)&tfDeviceBox,(juce::Component*)&specWeightBox,(juce::Component*)&tfOctBox,(juce::Component*)&specChanBox,(juce::Component*)&specAvgBox,(juce::Component*)&fftBox,(juce::Component*)&tfChanBox}) addAndMakeVisible(c);
 backendBox.addItemList({"WinMM","WASAPI Shared","WASAPI Exclusive","ASIO"},1); backendBox.setSelectedId(4);
 rateBox.addItemList({"44100 Hz","48000 Hz","96000 Hz"},1); rateBox.setSelectedId(2);
 bufferBox.addItemList({"128","256","512","1024"},1); bufferBox.setSelectedId(3);
 octBox.addItemList({"1/3 Oct","1/6 Oct","1/12 Oct"},1); octBox.setSelectedId(2);
 specWeightBox.addItemList({juce::String::fromUTF8("Phổ Z"),juce::String::fromUTF8("Phổ A"),juce::String::fromUTF8("Phổ C")},1); specWeightBox.setSelectedId(1,juce::dontSendNotification);
 specWeightBox.onChange=[this]{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);engine.tfSettings[i].specWeight=specWeightBox.getSelectedId()-1;specSmooth[i].clear();saveSettings();};
 specNameEditor.setTextToShowWhenEmpty(juce::String::fromUTF8("Tên Spectrum"),juce::Colours::grey); specNameEditor.onReturnKey=[this]{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);engine.tfSettings[i].specName=specNameEditor.getText();saveSettings();repaint();};
 cursorLabel.setText(juce::String::fromUTF8("Con trỏ: rê chuột trên RTA"),juce::dontSendNotification);
 splLabel.setText(juce::String::fromUTF8("SPL tương đối (A): -- dB (chưa có calibrator)"),juce::dontSendNotification);
 peakResetButton.onClick=[this]{engine.resetSpectrumPeak(tfSelBox.getSelectedId()-1);};
 tfLabel.setText(juce::String::fromUTF8("TF: Trễ 0.00 ms"),juce::dontSendNotification);
 engineBox.addItemList({"1 engine","2 engine","3 engine","4 engine"},1); engineBox.setSelectedId(1);
 engineBox.onChange=[this]{engineCount=engineBox.getSelectedId(); if(tfSelBox.getSelectedId()>engineCount)tfSelBox.setSelectedId(engineCount); saveSettings();};
 tfSelBox.addItemList({"TF1 xanh","TF2 cam",juce::String::fromUTF8("TF3 hồng"),juce::String::fromUTF8("TF4 trắng")},1); tfSelBox.setSelectedId(1);
 tfAvgBox.addItemList({"Avg 4","Avg 8","Avg 16","Avg 32"},1); tfAvgBox.setSelectedId(3);
 tfAvgBox.onChange=[this]{int i=tfSelBox.getSelectedId()-1; engine.tfSettings[i].avgDepth=1<<(tfAvgBox.getSelectedId()+1);
  saveSettings();};
 tfDelayBox.addItemList({juce::String::fromUTF8("Trễ -5ms"),juce::String::fromUTF8("Trễ -2ms"),juce::String::fromUTF8("Trễ -1ms"),juce::String::fromUTF8("Trễ -0.5ms"),juce::String::fromUTF8("Trễ 0ms"),juce::String::fromUTF8("Trễ +0.5ms"),juce::String::fromUTF8("Trễ +1ms"),juce::String::fromUTF8("Trễ +2ms"),juce::String::fromUTF8("Trễ +5ms"),juce::String::fromUTF8("Trễ +10ms")},1); tfDelayBox.setSelectedId(5); tfDelaySlider.setRange(-5,15,0.01); tfDelaySlider.setValue(0,juce::dontSendNotification);
 captureLastButton.onClick=[this]{int idx=captureIdxBox.getSelectedId()-1; if(idx<0||idx>=(int)capture.history.size())return; capture.eraseHistory(idx); saveSettings(); repaint();}; captureIdxBox.onChange=[this]{int idx=captureIdxBox.getSelectedId()-1; if(idx>=0)result.setText("Trace "+juce::String(idx+1)+": "+(idx<(int)capture.histMeta.size()?capture.histMeta[idx]:capture.meta[idx%4]),juce::dontSendNotification);}; captureClearButton.onClick=[this]{capture.clearAll(); saveSettings(); repaint();}; tfColorBox.addItemList({"Xanh","Cam",juce::String::fromUTF8("Hồng"),juce::String::fromUTF8("Trắng")},1); tfColorBox.setSelectedId(1,juce::dontSendNotification); tfColorBox.onChange=[this]{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1); tfColors[i]=tfColorBox.getSelectedId()-1; engine.tfSettings[i].specColor=tfColors[i]; saveSettings(); repaint();}; tfNameEditor.onReturnKey=[this]{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1); tfNames[i]=tfNameEditor.getText(); if(engine.tfSettings[i].specName.isEmpty())engine.tfSettings[i].specName=tfNames[i]+" Spectrum"; saveSettings();}; tfDelaySlider.onValueChange=[this]{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1); engine.tfSettings[i].delayMs=tfDelaySlider.getValue(); if(!tfDelaySlider.isMouseButtonDown())saveSettings();}; tfDelaySlider.onDragEnd=[this]{saveSettings();};
 tfDelayBox.onChange=[this]{int i=tfSelBox.getSelectedId()-1; double vals[]={-5,-2,-1,-0.5,0,0.5,1,2,5,10};
  engine.tfSettings[i].delayMs=vals[tfDelayBox.getSelectedId()-1]; saveSettings();};
 tfSelBox.onChange=[this]{if(tfSelBox.getSelectedId()>engineCount){tfSelBox.setSelectedId(engineCount,juce::dontSendNotification);} int i=juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1); auto&st=engine.tfSettings[i]; specWeightBox.setSelectedId(st.specWeight+1,juce::dontSendNotification); tfOctBox.setSelectedId(st.bandsPerOctave<=3?1:(st.bandsPerOctave<=6?2:3),juce::dontSendNotification); specChanBox.setSelectedId(st.specChan+1,juce::dontSendNotification); specAvgBox.setSelectedId(st.specAvg<=1?1:(st.specAvg<=4?2:3),juce::dontSendNotification); octBox.setSelectedId(st.specBands<=3?1:(st.specBands<=6?2:3),juce::dontSendNotification);
  tfAvgBox.setSelectedId(st.avgDepth<=4?1:(st.avgDepth<=8?2:(st.avgDepth<=16?3:4)),juce::dontSendNotification);
  {double dv[]={-5,-2,-1,-0.5,0,0.5,1,2,5,10};int di=5;for(int k=0;k<10;++k)if(st.delayMs<=dv[k]){di=k+1;break;}tfDelayBox.setSelectedId(di,juce::dontSendNotification); tfDelaySlider.setValue(st.delayMs,juce::dontSendNotification);}
  tfChanBox.setSelectedId(st.meaCh==0&&st.refCh==1?1:(st.meaCh==1&&st.refCh==0?2:(st.meaCh==0?3:4)),juce::dontSendNotification);
  octBox.setSelectedId(st.specBands<=3?1:(st.specBands<=6?2:3),juce::dontSendNotification);
  tfNameEditor.setText(tfNames[i],juce::dontSendNotification); specNameEditor.setText(engine.tfSettings[i].specName,juce::dontSendNotification); fftBox.setSelectedId(engine.tfSettings[i].specFft==16384?2:1,juce::dontSendNotification);
  tfColorBox.setSelectedId(tfColors[i]+1,juce::dontSendNotification);
  tfLabel.setText(juce::StringArray{"TF1 xanh","TF2 cam",juce::String::fromUTF8("TF3 hồng"),juce::String::fromUTF8("TF4 trắng")}[i]+" Mea"+juce::String(st.meaCh+1)+"/Ref"+juce::String(st.refCh+1)+juce::String::fromUTF8(" Trễ ")+juce::String(st.delayMs,1)+"ms Avg"+juce::String(st.avgDepth)+(st.enabled?juce::String::fromUTF8(" bật"):juce::String::fromUTF8(" tắt")),juce::dontSendNotification);};
 tfChanBox.addItemList({"Mea1/Ref2","Mea2/Ref1","Mea1/Ref1","Mea2/Ref2"},1); tfChanBox.setSelectedId(1);
 tfChanBox.onChange=[this]{int i=tfSelBox.getSelectedId()-1; int c=tfChanBox.getSelectedId();
  engine.tfSettings[i].meaCh=(c==2||c==4)?1:0; engine.tfSettings[i].refCh=(c==1||c==4)?1:0; saveSettings();};
 tfDeviceBox.setEnabled(false); tfDeviceBox.setTextWhenNothingSelected(juce::String::fromUTF8("Thiết bị chung"));
 tfEnableButton.onClick=[this]{int i=tfSelBox.getSelectedId()-1; engine.tfSettings[i].enabled=!engine.tfSettings[i].enabled;
  tfLabel.setText("TF"+juce::String(i+1)+(engine.tfSettings[i].enabled?juce::String::fromUTF8(" bật"):juce::String::fromUTF8(" tắt")),juce::dontSendNotification); saveSettings();};
 genBox.addItemList({"Pink","Sine 1kHz",juce::String::fromUTF8("Vuông 1kHz (cảnh báo)"),"Sweep 10s"},1); genBox.setSelectedId(1);
 genBox.onChange=[this]{engine.setGenerator(genBox.getSelectedId()-1,1000,-48);};
 genLabel.setText(juce::String::fromUTF8("Bộ phát -48 dBFS, không tự phát"),juce::dontSendNotification);
 giaoThoaButton.onClick=[this]{
  juce::String txt;
  if(lastTF.valid){double bestHz=0,bestDb=1e9;
   for(size_t i=0;i<lastTF.centerHz.size();++i)if(lastTF.centerHz[i]>=60&&lastTF.centerHz[i]<=160&&lastTF.coherence[i]>=0.5&&lastTF.magDb[i]<bestDb){bestDb=lastTF.magDb[i];bestHz=lastTF.centerHz[i];}
   txt+=juce::String::fromUTF8("Giao Thoa: lõm nhất 60-160Hz tại ")+juce::String(bestHz,0)+"Hz "+juce::String(bestDb,1)+juce::String::fromUTF8("dB, gợi ý quét delay sub quanh điểm này. ");}
  else txt+=juce::String::fromUTF8("Giao Thoa: chưa có TF. ");
  auto sp=engine.spectrum(6);
  if(sp.valid){size_t bi=0;for(size_t i=1;i<sp.bandDb.size();++i)if(sp.bandDb[i]>sp.bandDb[bi])bi=i;
   txt+=juce::String::fromUTF8("Chống hú: đỉnh RTA ")+juce::String(sp.centerHz[bi],0)+"Hz "+juce::String(sp.bandDb[bi],1)+juce::String::fromUTF8("dBFS, notch đề xuất Q8 -6dB (chỉ cảnh báo, nhập tay).");}
  result.setText(txt,juce::dontSendNotification); juce::SystemClipboard::copyTextToClipboard(txt);};
 subBox.addItemList({"2 sub","4 sub","6 sub","8 sub"},1); subBox.setSelectedId(2);
 subMapButton.onClick=[this]{int n=subBox.getSelectedId()*2; double spacing=1.0,dist=10.0;
  juce::String txt="SubMap "+juce::String(n)+juce::String::fromUTF8(" sub, cách 1m, khán giả 10m, arc delay: ");
  double center=dist;
  for(int i=0;i<n;++i){double x=(i-(n-1)/2.0)*spacing; double d=std::sqrt(dist*dist+x*x);
   double delayMs=(d-center)/343.0*1000.0;
   txt+="Sub"+juce::String(i+1)+" "+juce::String(delayMs,2)+"ms | ";}
  txt+=juce::String::fromUTF8(" (ước lượng hình học, nhập tay DSP)");
  result.setText(txt,juce::dontSendNotification); juce::SystemClipboard::copyTextToClipboard(txt);};
 autoPeqButton.onClick=[this]{
  auto& fr=capture.hasCapture?capture.current:lastTF;
  if(!fr.valid){result.setText(juce::String::fromUTF8("Auto PEQ: chưa có TF/Capture"),juce::dontSendNotification);return;}
  struct P{double hz,gain,q;}; std::vector<P> pts; double boost=0;
  for(size_t i=1;i+1<fr.centerHz.size()&&pts.size()<8;++i){
   if(fr.coherence[i]<0.5)continue; double dev=fr.magDb[i];
   bool peak=std::abs(dev)>=2.0&&std::abs(dev)>=std::abs(fr.magDb[i-1])&&std::abs(dev)>=std::abs(fr.magDb[i+1]);
   if(!peak)continue; double gain=juce::jlimit(-12.0,6.0,-dev);
   if(gain>0){if(boost+gain>3.5)gain=3.5-boost; if(gain<=0.2)continue; boost+=gain;}
   pts.push_back({fr.centerHz[i],gain,2.0}); i+=2;}
  juce::String txt="Auto PEQ ("+juce::String((int)pts.size())+juce::String::fromUTF8(" điểm, chỉ nhập tay DSP): ");
  for(auto&pt:pts)txt+=juce::String(pt.hz,0)+"Hz "+juce::String(pt.gain,1)+"dB Q"+juce::String(pt.q,1)+" | ";
  if(pts.empty())txt+=juce::String::fromUTF8("không điểm nào lệch >=2dB với Coherence>=50%");
  result.setText(txt,juce::dontSendNotification);
  juce::SystemClipboard::copyTextToClipboard(txt);};
 polarityButton.onClick=[this]{double c=engine.polarityCorrelation();
  genLabel.setText(juce::String::fromUTF8("Cực tính: tương quan Mea/Ref ")+juce::String(c,2)+(c>0.3?juce::String::fromUTF8(" — cùng cực"):(c<-0.3?juce::String::fromUTF8(" — NGƯỢC CỰC"):juce::String::fromUTF8(" — chưa rõ, phát Pink kiểm tra"))),juce::dontSendNotification);};
 captureAllButton.onClick=[this]{juce::String meta=juce::String::fromUTF8("Chụp tất cả ")+juce::Time::getCurrentTime().toString(true,true)+": ";
  for(int i=0;i<engineCount;++i){capture.perEngine[i]=lastTFs[i];
   capture.meta[i]=tfNames[i]+" "+juce::Time::getCurrentTime().toString(true,true)+" Mea"+juce::String(engine.tfSettings[i].meaCh+1)+"/Ref"+juce::String(engine.tfSettings[i].refCh+1)+" Oct1/"+juce::String(engine.tfSettings[i].bandsPerOctave)+juce::String::fromUTF8(" Trễ ")+juce::String(engine.tfSettings[i].delayMs,2)+"ms Avg"+juce::String(engine.tfSettings[i].avgDepth)+" Coh"+juce::String(capture.perEngine[i].coherence.empty()?0.0:std::accumulate(capture.perEngine[i].coherence.begin(),capture.perEngine[i].coherence.end(),0.0)/capture.perEngine[i].coherence.size(),2)+juce::String::fromUTF8(" Màu")+juce::StringArray{"Xanh","Cam",juce::String::fromUTF8("Hồng"),juce::String::fromUTF8("Trắng")}[juce::jlimit(0,3,tfColors[i])]+" TB"+(engine.meters().running.load()?inputBox.getText()+juce::String::fromUTF8(" (đang mở)"):juce::String(juce::String::fromUTF8("chưa mở"))); meta+=capture.meta[i]+" | ";}
  capture.hasCapture=false; for(int i=0;i<engineCount;++i)if(capture.perEngine[i].valid){capture.hasCapture=true;capture.addToHistory(capture.perEngine[i],capture.meta[i]);}
   meta+=juce::String::fromUTF8(" (lịch sử Capture ")+juce::String((int)capture.history.size())+juce::String::fromUTF8(" trace, giữ trace cũ)"); result.setText(meta,juce::dontSendNotification); saveSettings();};
 findDelayButton.onClick=[this]{ if(analyzing.exchange(true)) return;
  juce::Thread::launch([this]{ auto r=engine.analyzeLoopback();
   juce::MessageManager::callAsync([this,r]{analyzing=false;int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);engine.tfSettings[i].delayMs=r.delayMs;tfDelaySlider.setValue(r.delayMs,juce::dontSendNotification);saveSettings();
    tfLabel.setText(tfNames[i]+juce::String::fromUTF8(": Trễ ")+juce::String(r.delayMs,2)+juce::String::fromUTF8(" ms (Tìm độ trễ)"),juce::dontSendNotification);updateButtons();}); }); };
 captureTFButton.onClick=[this]{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);capture.current=lastTFs[i];capture.perEngine[i]=lastTFs[i];capture.hasCapture=capture.current.valid;if(capture.hasCapture){capture.meta[i]=tfNames[i]+" "+juce::Time::getCurrentTime().toString(true,true)+" Mea"+juce::String(engine.tfSettings[i].meaCh+1)+"/Ref"+juce::String(engine.tfSettings[i].refCh+1)+" Oct1/"+juce::String(engine.tfSettings[i].bandsPerOctave)+juce::String::fromUTF8(" Trễ ")+juce::String(engine.tfSettings[i].delayMs,2)+"ms Avg"+juce::String(engine.tfSettings[i].avgDepth)+" Coh"+juce::String(capture.perEngine[i].coherence.empty()?0.0:std::accumulate(capture.perEngine[i].coherence.begin(),capture.perEngine[i].coherence.end(),0.0)/capture.perEngine[i].coherence.size(),2)+juce::String::fromUTF8(" Màu")+juce::StringArray{"Xanh","Cam",juce::String::fromUTF8("Hồng"),juce::String::fromUTF8("Trắng")}[juce::jlimit(0,3,tfColors[i])]+" TB"+(engine.meters().running.load()?inputBox.getText()+juce::String::fromUTF8(" (đang mở)"):juce::String(juce::String::fromUTF8("chưa mở")));capture.addToHistory(capture.current,capture.meta[i]);result.setText(juce::String::fromUTF8("Đã chụp ")+capture.meta[i],juce::dontSendNotification);saveSettings();}};
 captureHideButton.onClick=[this]{int idx=captureIdxBox.getSelectedId()-1;if(capture.toggleVisible(idx)){result.setText("Trace "+juce::String(idx+1)+(capture.histVisible[idx]?juce::String::fromUTF8(" hiện"):juce::String::fromUTF8(" ẩn")),juce::dontSendNotification);saveSettings();repaint();}};
 status.setText(juce::String::fromUTF8("Chưa mở thiết bị. Pink không tự phát."),juce::dontSendNotification);
 result.setText(juce::String::fromUTF8("Loopback: Out L -> In1 Mea, Out R -> In2 Ref. Ngắt loa trước Pink -24 dBFS."),juce::dontSendNotification);
 result.setJustificationType(juce::Justification::centredLeft);
 refreshButton.onClick=[this]{refreshDevices();};
 backendBox.onChange=[this]{refreshDevices(); saveSettings();}; octBox.onChange=[this]{int i=juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1); int b=octBox.getSelectedId()==1?3:(octBox.getSelectedId()==2?6:12); engine.tfSettings[i].specBands=b; specSmooth[i].clear(); saveSettings();};
 tfOctBox.addItemList({"TF 1/3","TF 1/6","TF 1/12"},1); tfOctBox.setSelectedId(2,juce::dontSendNotification);
 tfOctBox.onChange=[this]{int i=juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1);engine.tfSettings[i].bandsPerOctave=tfOctBox.getSelectedId()==1?3:(tfOctBox.getSelectedId()==2?6:12);saveSettings();};
 specChanBox.addItemList({juce::String::fromUTF8("Phổ Vào 1"),juce::String::fromUTF8("Phổ Vào 2")},1); specChanBox.setSelectedId(1,juce::dontSendNotification);
 specChanBox.onChange=[this]{int i=juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1);engine.tfSettings[i].specChan=specChanBox.getSelectedId()-1;specSmooth[i].clear();saveSettings();};
 fftBox.addItemList({"FFT8192","FFT16384"},1); fftBox.setSelectedId(1,juce::dontSendNotification); fftBox.onChange=[this]{int i=juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1);engine.tfSettings[i].specFft=fftBox.getSelectedId()==2?16384:8192;specSmooth[i].clear();saveSettings();};
 specAvgBox.addItemList({juce::String::fromUTF8("Trung bình phổ 1"),juce::String::fromUTF8("Trung bình phổ 4"),juce::String::fromUTF8("Trung bình phổ 16")},1); specAvgBox.setSelectedId(2,juce::dontSendNotification);
 specAvgBox.onChange=[this]{int i=juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1);engine.tfSettings[i].specAvg=specAvgBox.getSelectedId()==1?1:(specAvgBox.getSelectedId()==2?4:16);specSmooth[i].clear();saveSettings();}; rateBox.onChange=[this]{saveSettings();}; bufferBox.onChange=[this]{saveSettings();};
 openButton.onClick=[this]{openSelected();};
 startButton.onClick=[this]{auto r=engine.start(); status.setText(r.wasOk()?engine.status():r.getErrorMessage(),juce::dontSendNotification); updateButtons();};
 stopButton.onClick=[this]{engine.stop(); status.setText(engine.status(),juce::dontSendNotification); updateButtons();};
 pinkButton.onClick=[this]{bool on=!engine.pinkEnabled(); engine.setPinkEnabled(on,-48.0); updateButtons();};
 pink24Button.onClick=[this]{
  auto opts=juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon)
   .withTitle(juce::String::fromUTF8("Cảnh báo mức phát")).withMessage(juce::String::fromUTF8("Pink -24 dBFS chỉ dùng loopback khi đã ngắt loa. Tiếp tục?"))
   .withButton(juce::String::fromUTF8("Đã ngắt loa, phát")).withButton(juce::String::fromUTF8("Hủy"));
  juce::AlertWindow::showAsync(opts,[this](int choice){if(choice==1){engine.setPinkEnabled(true,-24.0);updateButtons();}});};
 analyzeButton.onClick=[this]{ if(analyzing.exchange(true)) return; result.setText(juce::String::fromUTF8("Đang phân tích..."),juce::dontSendNotification);
  juce::Thread::launch([this]{ auto summary=engine.analyzeLoopback().summary;
   juce::MessageManager::callAsync([this,summary]{analyzing=false;result.setText(summary,juce::dontSendNotification);updateButtons();}); }); };
 goldenButton.onClick=[this]{ if(analyzing.exchange(true)) return; result.setText(juce::String::fromUTF8("Đang chạy golden..."),juce::dontSendNotification);
  juce::Thread::launch([this]{ auto summary=engine.goldenSelfTest().summary+"\n"+engine.spectrumGolden()+"\n"+engine.tfGolden();
   juce::MessageManager::callAsync([this,summary]{analyzing=false;result.setText(summary,juce::dontSendNotification);updateButtons();}); }); };
 // Khung chuan Suite: menu/tab, Data 10%, centre, Ctrl 10%, Command 10 nut.
 const char* menuNames[7]={"File","Config","Options","View","Command","Window","Help"}; for(int i=0;i<7;++i){menuButtons[i].setButtonText(menuNames[i]);addAndMakeVisible(menuButtons[i]);menuButtons[i].setColour(juce::TextButton::buttonColourId,juce::Colour(0xffa5a5a5));menuButtons[i].setColour(juce::TextButton::textColourOffId,juce::Colours::black);menuButtons[i].onClick=[this,i]{showMenu(i);};}
 addAndMakeVisible(tabButton);tabButton.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff202326));tabButton.setColour(juce::TextButton::textColourOffId,juce::Colours::white);
 tabButton.onClick=[this]{tfView=false;resized();repaint();};
 const char* cmdNames[10]={"Data Bar","Capture","Capture All","Reset Avg","Spectrum View","TF View","Clear All dB","dB +","dB -","Ctrl Bar"}; for(int i=0;i<10;++i){commandButtons[i].setButtonText(cmdNames[i]);addAndMakeVisible(commandButtons[i]);commandButtons[i].setColour(juce::TextButton::buttonColourId,juce::Colour(0xff646b70));commandButtons[i].setColour(juce::TextButton::textColourOffId,juce::Colours::white);}
 commandButtons[0].onClick=[this]{showData=!showData;resized();repaint();};
 commandButtons[1].onClick=[this]{captureTFButton.triggerClick();};
 commandButtons[2].onClick=[this]{captureAllButton.triggerClick();};
 commandButtons[3].onClick=[this]{for(auto&v:specSmooth)v.clear();spectroHistory.clear();engine.resetSpectrumPeak();result.setText(juce::String::fromUTF8("Đã đặt lại trung bình phổ/Peak"),juce::dontSendNotification);repaint();};
 commandButtons[4].onClick=[this]{tfView=false;resized();repaint();};
 commandButtons[5].onClick=[this]{tfView=true;resized();repaint();};
 commandButtons[6].onClick=[this]{for(auto&v:traceDbOffset)v=0;result.setText(juce::String::fromUTF8("Đã xóa mọi độ lệch dB trace (phiên này)"),juce::dontSendNotification);repaint();};
 commandButtons[7].onClick=[this]{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);traceDbOffset[i]+=1;result.setText(tfNames[i]+juce::String::fromUTF8(" lệch dB ")+juce::String(traceDbOffset[i],1),juce::dontSendNotification);repaint();};
 commandButtons[8].onClick=[this]{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);traceDbOffset[i]-=1;result.setText(tfNames[i]+juce::String::fromUTF8(" lệch dB ")+juce::String(traceDbOffset[i],1),juce::dontSendNotification);repaint();};
 commandButtons[9].onClick=[this]{showCtrl=!showCtrl;resized();repaint();};
 {const char* tips[10]={"Ẩn/hiện Data Bar (B)","Chụp trace TF đang chọn (Space)","Chụp mọi engine TF (Shift+Space)","Xóa trung bình phổ/Peak (V)","Màn Spectrum RTA/Spectrograph (S)","Màn Transfer Function (T)","Xóa mọi lệch dB trace (Ctrl+Y)","Dời trace chọn lên 1 dB (Ctrl+↑)","Dời trace chọn xuống 1 dB (Ctrl+↓)","Ẩn/hiện Ctrl Bar (O)"};
  for(int i=0;i<10;++i)commandButtons[i].setTooltip(juce::String::fromUTF8(tips[i]));}
 startButton.setTooltip(juce::String::fromUTF8("Chạy engine đo"));stopButton.setTooltip(juce::String::fromUTF8("Dừng engine đo"));
 pinkButton.setTooltip(juce::String::fromUTF8("Bật/tắt Pink -48 dBFS (G), không tự phát"));
 findDelayButton.setTooltip(juce::String::fromUTF8("Tìm độ trễ TF đang chọn (L)"));
 addAndMakeVisible(dataViewport);addAndMakeVisible(ctrlViewport);
 dataViewport.setViewedComponent(&dataContent,false);ctrlViewport.setViewedComponent(&ctrlContent,false);
 dataViewport.setScrollBarsShown(true,false);ctrlViewport.setScrollBarsShown(true,false);
 dataTitle.setText("Data",juce::dontSendNotification);ctrlTitle.setText("Ctrl",juce::dontSendNotification);
 for(auto*c:{(juce::Component*)&dataTitle,(juce::Component*)&captureIdxBox,(juce::Component*)&captureHideButton,(juce::Component*)&captureLastButton,(juce::Component*)&captureClearButton,(juce::Component*)&status})dataContent.addAndMakeVisible(c);
 for(auto*c:{(juce::Component*)&ctrlTitle,(juce::Component*)&backendBox,(juce::Component*)&inputBox,(juce::Component*)&outputBox,(juce::Component*)&rateBox,(juce::Component*)&bufferBox,(juce::Component*)&refreshButton,(juce::Component*)&openButton,(juce::Component*)&startButton,(juce::Component*)&stopButton,(juce::Component*)&pinkButton,(juce::Component*)&pink24Button,(juce::Component*)&analyzeButton,(juce::Component*)&goldenButton,(juce::Component*)&peakResetButton,(juce::Component*)&findDelayButton,(juce::Component*)&captureTFButton,(juce::Component*)&captureAllButton,(juce::Component*)&engineBox,(juce::Component*)&tfSelBox,(juce::Component*)&tfAvgBox,(juce::Component*)&tfEnableButton,(juce::Component*)&tfDelayBox,(juce::Component*)&tfDelaySlider,(juce::Component*)&tfNameEditor,(juce::Component*)&specNameEditor,(juce::Component*)&tfColorBox,(juce::Component*)&tfDeviceBox,(juce::Component*)&specWeightBox,(juce::Component*)&specAvgBox,(juce::Component*)&fftBox,(juce::Component*)&tfChanBox,(juce::Component*)&genBox,(juce::Component*)&genLabel,(juce::Component*)&polarityButton,(juce::Component*)&autoPeqButton,(juce::Component*)&subBox,(juce::Component*)&subMapButton,(juce::Component*)&giaoThoaButton,(juce::Component*)&tfLabel,(juce::Component*)&splLabel})ctrlContent.addAndMakeVisible(c);
 for(auto*parent:{&dataContent,&ctrlContent})for(int i=0;i<parent->getNumChildComponents();++i){auto*c=parent->getChildComponent(i);
  if(auto*b=dynamic_cast<juce::TextButton*>(c)){b->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff646b70));b->setColour(juce::TextButton::textColourOffId,juce::Colours::white);}
  if(auto*l=dynamic_cast<juce::Label*>(c)){l->setColour(juce::Label::textColourId,juce::Colours::white);l->setJustificationType(juce::Justification::centredLeft);}
  if(auto*b=dynamic_cast<juce::ComboBox*>(c)){b->setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff282d31));b->setColour(juce::ComboBox::textColourId,juce::Colours::white);}}
 title.setColour(juce::Label::textColourId,juce::Colours::white);result.setColour(juce::Label::textColourId,juce::Colours::white);
 cursorLabel.setColour(juce::Label::backgroundColourId,juce::Colour(0xffffa300));cursorLabel.setColour(juce::Label::textColourId,juce::Colour(0xff009b05));cursorLabel.setJustificationType(juce::Justification::centred);cursorLabel.setFont(juce::FontOptions("Segoe UI",16.0f,juce::Font::bold));
 // --- Chuc nang bo sung ---
 gearButton.setButtonText(juce::String::fromUTF8("\u2699")); dataMenuButton.setButtonText(juce::String::fromUTF8("\u2630"));
 gearButton.setTooltip(juce::String::fromUTF8("Graph Settings: thang dB/tần số (Alt+S)"));
 dataMenuButton.setTooltip(juce::String::fromUTF8("Menu Data Bar: sắp xếp/ẩn/hiện trace"));
 addTabButton.setTooltip(juce::String::fromUTF8("Thêm tab mới")); closeTfButton.setTooltip(juce::String::fromUTF8("Đóng/hiện khung TF"));
 peakHoldButton.setTooltip(juce::String::fromUTF8("Giữ đỉnh RTA (P)")); peakHoldButton.setClickingTogglesState(true); peakHoldButton.setToggleState(true,juce::dontSendNotification);
 const char* modeNames[3]={"Real Time","Impulse","SPL"}; for(int i=0;i<3;++i){modeButtons[i].setButtonText(modeNames[i]);addAndMakeVisible(modeButtons[i]);modeButtons[i].setClickingTogglesState(true);
  modeButtons[i].onClick=[this,i]{setMode(i);};}
 modeButtons[0].setToggleState(true,juce::dontSendNotification);
 modeButtons[1].setTooltip(juce::String::fromUTF8("Impulse Mode (I): IR suy từ TF hiện tại"));
 modeButtons[2].setTooltip(juce::String::fromUTF8("SPL Mode (Alt+H): SPL lớn A/C/Z tương đối"));
 peakHoldButton.onClick=[this]{peakHoldOn=peakHoldButton.getToggleState();if(peakHoldOn)engine.resetSpectrumPeak();repaint();};
 gearButton.onClick=[this]{showGraphSettings();};
 closeTfButton.onClick=[this]{showTfFrame=!showTfFrame;resized();repaint();};
 addTabButton.onClick=[this]{tabs[activeTab]={tabs[activeTab].name,tfView,showData,showCtrl,mode};
  TabState nt;nt.name="Tab "+juce::String((int)tabs.size()+1);tabs.push_back(nt);activeTab=(int)tabs.size()-1;
  tabBox.addItem(nt.name,(int)tabs.size());tabBox.setSelectedId((int)tabs.size(),juce::dontSendNotification);
  tfView=false;showData=true;showCtrl=true;setMode(0);resized();repaint();saveSettings();};
 tabBox.addItem("Default Tab",1);tabBox.setSelectedId(1,juce::dontSendNotification);
 tabBox.onChange=[this]{int n=tabBox.getSelectedId()-1;if(n<0||n>=(int)tabs.size()||n==activeTab)return;
  tabs[activeTab]={tabs[activeTab].name,tfView,showData,showCtrl,mode};activeTab=n;
  tfView=tabs[n].tfView;showData=tabs[n].showData;showCtrl=tabs[n].showCtrl;setMode(tabs[n].mode);resized();repaint();saveSettings();};
 searchEditor.setTextToShowWhenEmpty(juce::String::fromUTF8("Tìm trace theo tên..."),juce::Colours::grey);
 searchEditor.onTextChange=[this]{rebuildTraceList();};
 dataMenuButton.onClick=[this]{juce::PopupMenu m;auto UU=[](const char*s){return juce::String::fromUTF8(s);};
  m.addItem(1,UU("Sắp xếp A-Z"));m.addItem(2,UU("Sắp xếp mới nhất trước"));m.addSeparator();
  m.addItem(3,UU("Ẩn tất cả trace"));m.addItem(4,UU("Hiện tất cả trace"));m.addSeparator();
  m.addItem(5,UU("Sao chép trace chọn (ASCII)"));m.addItem(6,UU("Xóa trace chọn"));
  m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&dataMenuButton),[this](int id){
   if(id==1||id==2){std::vector<int> idx(capture.history.size());std::iota(idx.begin(),idx.end(),0);
    std::sort(idx.begin(),idx.end(),[&](int a,int b){return id==1?capture.histMeta[a]<capture.histMeta[b]:a>b;});
    auto h=capture.history;auto hm=capture.histMeta;auto hv=capture.histVisible;
    for(size_t i=0;i<idx.size();++i){capture.history[i]=h[idx[i]];capture.histMeta[i]=hm[idx[i]];if(i<hv.size())capture.histVisible[i]=hv[idx[i]];}
    rebuildTraceList();saveSettings();repaint();}
   else if(id==3){for(size_t i=0;i<capture.histVisible.size();++i)capture.histVisible[i]=false;saveSettings();repaint();}
   else if(id==4){for(size_t i=0;i<capture.histVisible.size();++i)capture.histVisible[i]=true;saveSettings();repaint();}
   else if(id==5){int i2=captureIdxBox.getSelectedId()-1;if(i2>=0&&i2<(int)capture.history.size()){auto&fr=capture.history[(size_t)i2];juce::String txt;for(size_t i=0;i<fr.centerHz.size();++i)txt+=juce::String(fr.centerHz[i],2)+"\t"+juce::String(fr.magDb[i],2)+"\t"+juce::String(fr.phaseDeg[i],2)+"\t"+juce::String(fr.coherence[i],3)+"\n";juce::SystemClipboard::copyTextToClipboard(txt);}}
   else if(id==6)captureLastButton.triggerClick();});};
 addAndMakeVisible(gearButton);addAndMakeVisible(closeTfButton);
 dataContent.addAndMakeVisible(dataMenuButton);dataContent.addAndMakeVisible(searchEditor);dataContent.addAndMakeVisible(searchLabel);
 ctrlContent.addAndMakeVisible(peakHoldButton);
 for(auto&b:modeButtons)ctrlContent.addAndMakeVisible(b);
 addAndMakeVisible(tabBox);addAndMakeVisible(addTabButton);
 for(auto*b:{&modeButtons[0],&modeButtons[1],&modeButtons[2],&peakHoldButton,&dataMenuButton,&gearButton,&closeTfButton,&addTabButton}){
  b->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff646b70));b->setColour(juce::TextButton::textColourOffId,juce::Colours::white);}
 searchLabel.setColour(juce::Label::textColourId,juce::Colours::white);
 std::function<void(juce::Component*)> listen=[&](juce::Component*c){c->addKeyListener(this);for(int i=0;i<c->getNumChildComponents();++i)listen(c->getChildComponent(i));};
 listen(this); addKeyListener(this);
 setSize(1000,720); grabKeyboardFocus(); // mac dinh vua 1024x768, khong cat (run93)
 refreshDevices(); loadSettings();
 if(juce::JUCEApplication::getInstance()->getCommandLineParameters().contains("lightskin")){
  lightSkin=true; applySkin(); } // CI chup them skin sang: --lightskin
 updateButtons(); startTimerHz(20);
}
MainComponent::~MainComponent(){setLookAndFeel(nullptr);saveSettings(); stopTimer(); engine.close();}
void MainComponent::setMode(int m){mode=m;for(int i=0;i<3;++i)modeButtons[i].setToggleState(i==m,juce::dontSendNotification);
 if(m==0){} else if(m==1){result.setText(juce::String::fromUTF8("Impulse: IR suy từ TF hiện tại, giới hạn: chưa phải IR đo trực tiếp từ sweep/MLS, độ phân giải theo dải TF, chưa có TF thì trống, không bịa số"),juce::dontSendNotification);}
 else result.setText(juce::String::fromUTF8("SPL Mode: A/C/Z tương đối theo dBFS, giới hạn: chưa calibrator, Cal Offset 0, chưa phải SPL tuyệt đối dB SPL"),juce::dontSendNotification);
 resized();repaint();}
void MainComponent::applySkin(){
 auto panel=lightSkin?juce::Colour(0xffe8eaec):juce::Colour(0xff646b70);
 auto txt=lightSkin?juce::Colours::black:juce::Colours::white;
 for(auto*parent:{&dataContent,&ctrlContent})for(int i=0;i<parent->getNumChildComponents();++i){auto*c=parent->getChildComponent(i);
  if(auto*b=dynamic_cast<juce::TextButton*>(c)){b->setColour(juce::TextButton::buttonColourId,panel);b->setColour(juce::TextButton::textColourOffId,txt);}
  if(auto*l=dynamic_cast<juce::Label*>(c))l->setColour(juce::Label::textColourId,txt);}
 for(auto&b:commandButtons){b.setColour(juce::TextButton::buttonColourId,panel);b.setColour(juce::TextButton::textColourOffId,txt);}
 title.setColour(juce::Label::textColourId,txt);result.setColour(juce::Label::textColourId,txt);
 result.setText(lightSkin?juce::String::fromUTF8("Skin Sáng"): juce::String::fromUTF8("Skin Tối"),juce::dontSendNotification);repaint();}
void MainComponent::showGraphSettings(){
 auto* aw=new juce::AlertWindow(juce::String::fromUTF8("Graph Settings"),juce::String::fromUTF8("Thang đồ thị Spectrum/TF (áp dụng ngay khi OK)"),juce::MessageBoxIconType::NoIcon);
 aw->addTextEditor("dbTop",juce::String(dbTop,0),juce::String::fromUTF8("dB trên:"));
 aw->addTextEditor("dbBottom",juce::String(dbBottom,0),juce::String::fromUTF8("dB dưới:"));
 aw->addTextEditor("fMin",juce::String(fMin,0),juce::String::fromUTF8("Tần số thấp Hz:"));
 aw->addTextEditor("fMax",juce::String(fMax,0),juce::String::fromUTF8("Tần số cao Hz:"));
 aw->addButton("OK",1);aw->addButton(juce::String::fromUTF8("Hủy"),0);
 aw->enterModalState(true,juce::ModalCallbackFunction::create([this,aw](int r){
  if(r==1){double t=aw->getTextEditorContents("dbTop").getDoubleValue(),b=aw->getTextEditorContents("dbBottom").getDoubleValue();
   double lo=aw->getTextEditorContents("fMin").getDoubleValue(),hi=aw->getTextEditorContents("fMax").getDoubleValue();
   if(t>b&&b>=-140&&t<=30){dbTop=t;dbBottom=b;}
   if(lo>=10&&hi>lo*2&&hi<=40000){fMin=lo;fMax=hi;}
   result.setText(juce::String::fromUTF8("Graph Settings: ")+juce::String(dbBottom,0)+".."+juce::String(dbTop,0)+" dB, "+juce::String(fMin,0)+"-"+juce::String(fMax,0)+" Hz",juce::dontSendNotification);repaint();}
  delete aw;}),true);}
void MainComponent::applyPreset(int n,bool save){
 if(n<0||n>8)return;auto&p=presets[n];
 if(save){p={true,tfView,showData,showCtrl,showTab,showCommand,showMeters,lightSkin,mode,dbTop,dbBottom,fMin,fMax};
  result.setText(juce::String::fromUTF8("Đã lưu View Preset ")+juce::String(n+1),juce::dontSendNotification);saveSettings();return;}
 if(!p.valid){result.setText(juce::String::fromUTF8("View Preset ")+juce::String(n+1)+juce::String::fromUTF8(" chưa lưu (Shift+")+juce::String(n+1)+juce::String::fromUTF8(" để lưu)"),juce::dontSendNotification);return;}
 tfView=p.tfView;showData=p.showData;showCtrl=p.showCtrl;showTab=p.showTab;showCommand=p.showCommand;showMeters=p.showMeters;
 lightSkin=p.light;dbTop=p.dbTop;dbBottom=p.dbBottom;fMin=p.fMin;fMax=p.fMax;setMode(p.mode);applySkin();resized();repaint();
 result.setText(juce::String::fromUTF8("View Preset ")+juce::String(n+1),juce::dontSendNotification);}
void MainComponent::rebuildTraceList(){
 auto q=searchEditor.getText().trim().toLowerCase();filteredTraces.clear();
 captureIdxBox.clear(juce::dontSendNotification);
 for(size_t i=0;i<capture.history.size();++i){
  juce::String meta=i<capture.histMeta.size()?capture.histMeta[i]:juce::String();
  if(q.isEmpty()||meta.toLowerCase().contains(q)){filteredTraces.push_back((int)i);
   captureIdxBox.addItem(juce::String((int)i+1)+": "+meta.substring(0,40),(int)i+1);}}
 if(!filteredTraces.empty())captureIdxBox.setSelectedId(filteredTraces[0]+1,juce::dontSendNotification);
 searchLabel.setText(juce::String((int)filteredTraces.size())+"/"+juce::String((int)capture.history.size())+juce::String::fromUTF8(" trace"),juce::dontSendNotification);}
void MainComponent::mouseDown(const juce::MouseEvent&e){
 if(e.mods.isCtrlDown()&&(rtaArea.contains(e.getPosition())||tfArea.contains(e.getPosition()))){
  auto a=rtaArea.contains(e.getPosition())?rtaArea:tfArea;
  double frac=(double)(e.x-a.getX())/juce::jmax(1,a.getWidth());
  lockedHz=fMin*std::pow(fMax/fMin,juce::jlimit(0.0,1.0,frac));lockedCursor=true;
  cursorLabel.setText(juce::String::fromUTF8("Locked Cursor: ")+juce::String(lockedHz,0)+" Hz (Ctrl+X xóa)",juce::dontSendNotification);repaint();}}
void MainComponent::showMenu(int which){
 // Menu long dung chuc nang trong tung menu nhu Suite; chi muc chay that.
 juce::PopupMenu m; auto U=[](const char*s){return juce::String::fromUTF8(s);};
 int sel=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);
 if(which==0){ // File
  m.addItem(1,U("Lưu cài đặt"));m.addItem(2,U("Nạp lại cài đặt"));m.addSeparator();
  m.addItem(20,U("Sao chép trace chọn (ASCII)"));m.addItem(21,U("Xóa trace chọn"));m.addSeparator();
  m.addItem(22,U("Thoát\tAlt+F4"));}
 else if(which==1){ // Config
  juce::PopupMenu io,meas,gen;
  io.addItem(3,U("Làm mới thiết bị"));io.addItem(4,U("Mở thiết bị"));io.addSeparator();
  for(int i=0;i<4;++i)io.addItem(100+i,backendBox.getItemText(i),true,backendBox.getSelectedId()==i+1);
  m.addSubMenu(U("I/O Config\tAlt+A"),io);
  for(int i=1;i<=4;++i)meas.addItem(110+i,juce::String(i)+" engine",true,engineCount==i);
  meas.addSeparator();meas.addItem(115,U("TF bật/tắt"),true,engine.tfSettings[sel].enabled);
  meas.addItem(116,U("Thêm engine\tCtrl+S / Ctrl+T"));
  m.addSubMenu(U("Measurement Config\tAlt+G"),meas);
  for(int i=0;i<4;++i)gen.addItem(120+i,genBox.getItemText(i),true,genBox.getSelectedId()==i+1);
  gen.addSeparator();gen.addItem(125,U("Bật/tắt Pink -48 dBFS\tG"),true,engine.pinkEnabled());
  m.addSubMenu(U("Signal Generator\tAlt+N"),gen);}
 else if(which==2){ // Options
  juce::PopupMenu oct,w,fft;
  for(int i=0;i<3;++i)oct.addItem(130+i,octBox.getItemText(i),true,octBox.getSelectedId()==i+1);
  m.addSubMenu(U("Spectrum Oct"),oct);
  for(int i=0;i<3;++i)w.addItem(140+i,specWeightBox.getItemText(i),true,specWeightBox.getSelectedId()==i+1);
  m.addSubMenu(U("Weighting phổ"),w);
  for(int i=0;i<2;++i)fft.addItem(150+i,fftBox.getItemText(i),true,fftBox.getSelectedId()==i+1);
  m.addSubMenu("FFT",fft);m.addSeparator();
  m.addItem(5,U("Đặt lại trung bình\tV"));m.addItem(6,U("Xóa Peak"));}
 else if(which==3){ // View
  m.addItem(7,"Data Bar\tB",true,showData);m.addItem(8,"Ctrl Bar\tO",true,showCtrl);
  m.addItem(30,"Tab Bar\tA",true,showTab);m.addItem(31,"Command Bar\tU",true,showCommand);m.addSeparator();
  m.addItem(9,"Spectrum View\tS",true,!tfView);m.addItem(10,"TF View\tT",true,tfView);m.addSeparator();
  m.addItem(32,U("Input Meters\tShift+E"),true,showMeters);
  {juce::PopupMenu pr,ps;for(int i=0;i<9;++i){pr.addItem(200+i,U("Preset ")+juce::String(i+1),presets[i].valid);ps.addItem(220+i,U("Lưu Preset ")+juce::String(i+1));}
   m.addSubMenu(U("View Preset 1-9 (phím 1-9)"),pr);m.addSubMenu(U("Lưu View Preset (Shift+1-9)"),ps);}
  m.addItem(60,U("Skin Sáng"),true,lightSkin);m.addItem(61,U("Skin Tối"),true,!lightSkin);
  m.addItem(62,U("Graph Settings\tAlt+S"));m.addSeparator();
  m.addItem(63,"Real Time\tR",true,mode==0);m.addItem(64,"Impulse\tI",true,mode==1);m.addItem(65,"SPL\tAlt+H",true,mode==2);
  m.addItem(33,U("SPL trên readout\tK"),true,readoutSpl);}
 else if(which==4){ // Command
  m.addItem(11,"Capture\tSpace");m.addItem(12,"Capture All\tShift+Space");
  m.addItem(5,U("Reset Avg\tV"));m.addItem(13,U("Tìm độ trễ (Delay Finder)\tL"));m.addSeparator();
  m.addItem(40,U("dB + trace chọn\tCtrl+↑"));m.addItem(41,U("dB - trace chọn\tCtrl+↓"));
  m.addItem(42,U("Xóa lệch dB trace chọn\tY"));m.addItem(43,U("Clear All dB\tCtrl+Y"));m.addSeparator();
  m.addItem(66,U("Peak Hold\tP"),true,peakHoldOn);
  m.addItem(44,"Auto PEQ");m.addItem(45,U("Giao Thoa / Chống hú"));m.addItem(46,"SubMap");
  m.addItem(47,U("Kiểm tra cực tính"));m.addItem(48,U("Golden tự kiểm"));}
 else if(which==5){ // Window
  m.addItem(14,"Default Tab");m.addItem(9,"Spectrum View\tS",true,!tfView);m.addItem(10,"TF View\tT",true,tfView);}
 else{ // Help
  m.addItem(50,U("Phím tắt\tF1"));m.addItem(15,U("Giới thiệu Make Noise"));}
 m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&menuButtons[which]),[this](int id){
  if(id>=100&&id<104){backendBox.setSelectedId(id-99);return;}
  if(id>=111&&id<=114){engineBox.setSelectedId(id-110);return;}
  if(id>=120&&id<124){genBox.setSelectedId(id-119);return;}
  if(id>=130&&id<133){octBox.setSelectedId(id-129);return;}
  if(id>=140&&id<143){specWeightBox.setSelectedId(id-139);return;}
  if(id>=150&&id<152){fftBox.setSelectedId(id-149);return;}
  if(id>=200&&id<209){applyPreset(id-200,false);return;}
  if(id>=220&&id<229){applyPreset(id-220,true);return;}
  switch(id){
   case 1:saveSettings();break;case 2:loadSettings();break;
   case 3:refreshDevices();break;case 4:openSelected();break;
   case 5:commandButtons[3].triggerClick();break;case 6:peakResetButton.triggerClick();break;
   case 7:commandButtons[0].triggerClick();break;case 8:commandButtons[9].triggerClick();break;
   case 9:commandButtons[4].triggerClick();break;case 10:commandButtons[5].triggerClick();break;
   case 11:captureTFButton.triggerClick();break;case 12:captureAllButton.triggerClick();break;
   case 13:findDelayButton.triggerClick();break;case 14:{tfView=false;resized();repaint();}break;
   case 15:result.setText(juce::String::fromUTF8("Make Noise: Data trái, đồ thị giữa, Ctrl phải, Command Bar dưới. Không nút giả."),juce::dontSendNotification);break;
   case 20:{int idx=captureIdxBox.getSelectedId()-1;
     if(idx>=0&&idx<(int)capture.history.size()){auto&fr=capture.history[(size_t)idx];juce::String txt;
      for(size_t i=0;i<fr.centerHz.size();++i)txt+=juce::String(fr.centerHz[i],2)+"\t"+juce::String(fr.magDb[i],2)+"\t"+juce::String(fr.phaseDeg[i],2)+"\t"+juce::String(fr.coherence[i],3)+"\n";
      juce::SystemClipboard::copyTextToClipboard(txt);
      result.setText(juce::String::fromUTF8("Đã sao chép trace ASCII vào clipboard"),juce::dontSendNotification);}}break;
   case 21:captureLastButton.triggerClick();break;
   case 22:juce::JUCEApplication::getInstance()->quit();break;
   case 30:showTab=!showTab;resized();repaint();break;
   case 31:showCommand=!showCommand;resized();repaint();break;
   case 32:showMeters=!showMeters;repaint();break;
   case 33:readoutSpl=!readoutSpl;break;
   case 40:commandButtons[7].triggerClick();break;case 41:commandButtons[8].triggerClick();break;
   case 42:{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);traceDbOffset[i]=0;repaint();}break;
   case 43:commandButtons[6].triggerClick();break;
   case 44:autoPeqButton.triggerClick();break;case 45:giaoThoaButton.triggerClick();break;
   case 46:subMapButton.triggerClick();break;case 47:polarityButton.triggerClick();break;
   case 48:goldenButton.triggerClick();break;
   case 50:result.setText(juce::String::fromUTF8("Phím: B Data, O Ctrl, A Tab, U Command, S Spectrum, T TF, Space Capture, Shift+Space Capture All, V Reset Avg, L Tìm độ trễ, G Pink, Ctrl+S/Ctrl+T thêm engine, Ctrl+↑/↓ dB trace, Y/Ctrl+Y xóa lệch dB, E SPL, Shift+E Meters, K readout SPL, I Impulse, Alt+H SPL, P Peak Hold, 1-9 Preset, Shift+1-9 lưu Preset, Ctrl+Shift+X Skin, Alt+S Graph Settings, =/- zoom dB, Ctrl+=/- zoom tần số, mũi tên cuộn, Ctrl+click Locked Cursor, Ctrl+P khóa đỉnh, Ctrl+X xóa khóa, F1 trợ giúp"),juce::dontSendNotification);break;
   case 115:tfEnableButton.triggerClick();break;
   case 116:if(engineCount<4)engineBox.setSelectedId(engineCount+1);break;
   case 125:pinkButton.triggerClick();break;
   case 60:lightSkin=true;applySkin();saveSettings();break;case 61:lightSkin=false;applySkin();saveSettings();break;
   case 62:showGraphSettings();break;
   case 63:setMode(0);break;case 64:setMode(1);break;case 65:setMode(2);break;
   case 66:peakHoldButton.triggerClick();break;
   default:break;}});
}
bool MainComponent::keyPressed(const juce::KeyPress&k,juce::Component*origin){
 // Phim tat chuan Suite cho chuc nang da co; khong cuop phim khi dang go chu.
 if(dynamic_cast<juce::TextEditor*>(origin)!=nullptr) return false;
 auto mods=k.getModifiers(); int code=k.getKeyCode();
 auto plain=[&]{return !mods.isCtrlDown()&&!mods.isAltDown()&&!mods.isCommandDown();};
 if(code==juce::KeyPress::F1Key){showMenu(6);return true;}
 if(mods.isCtrlDown()&&(code=='S'||code=='T')){
   if(engineCount<4)engineBox.setSelectedId(engineCount+1);
   if(code=='T')commandButtons[5].triggerClick(); return true;}
 if(mods.isCtrlDown()&&code==juce::KeyPress::upKey){commandButtons[7].triggerClick();return true;}
 if(mods.isCtrlDown()&&code==juce::KeyPress::downKey){commandButtons[8].triggerClick();return true;}
 if(mods.isCtrlDown()&&code=='Y'){commandButtons[6].triggerClick();return true;}
 if(mods.isAltDown()&&code=='A'){showCtrl=true;resized();backendBox.grabKeyboardFocus();return true;}
 if(mods.isAltDown()&&code=='G'){showCtrl=true;resized();tfSelBox.grabKeyboardFocus();return true;}
 if(mods.isAltDown()&&code=='N'){showCtrl=true;resized();genBox.grabKeyboardFocus();return true;}
 if(mods.isCtrlDown()&&mods.isShiftDown()&&code=='X'){lightSkin=!lightSkin;applySkin();saveSettings();return true;}
 if(mods.isCtrlDown()&&code=='X'){lockedCursor=false;repaint();return true;}
 if(mods.isCtrlDown()&&code=='P'){if(!lastFrame.centerHz.empty()){size_t bi=0;for(size_t i=1;i<lastFrame.bandDb.size();++i)if(lastFrame.bandDb[i]>lastFrame.bandDb[bi])bi=i;lockedHz=lastFrame.centerHz[bi];lockedCursor=true;repaint();}return true;}
 if(mods.isAltDown()&&code=='H'){setMode(2);return true;}
 if(mods.isAltDown()&&(code=='S'||code=='T'||code=='I')){showGraphSettings();return true;}
 if(mods.isCtrlDown()&&(code=='='||code=='+')){double c=std::sqrt(fMin*fMax);fMin=juce::jmax(10.0,c/ std::sqrt(fMax/fMin)*0.7);fMax=juce::jmin(40000.0,c*std::sqrt(fMax/fMin)*0.7);repaint();return true;}
 if(mods.isCtrlDown()&&code=='-'){double c=std::sqrt(fMin*fMax);double r=std::sqrt(fMax/fMin)/0.7;fMin=juce::jmax(10.0,c/r);fMax=juce::jmin(40000.0,c*r);repaint();return true;}
 if(!plain())return false;
 {juce::juce_wchar ch=k.getTextCharacter();
  if(ch>='1'&&ch<='9'){applyPreset(ch-'1',mods.isShiftDown());return true;}
  if(mods.isShiftDown()&&juce::String("!@#$%^&*(").containsChar(ch)){applyPreset(juce::String("!@#$%^&*(").indexOfChar(ch),true);return true;}}
 if(code=='='||code=='+'){double span=(dbTop-dbBottom)*0.8,c=(dbTop+dbBottom)/2;dbTop=c+span/2;dbBottom=c-span/2;repaint();return true;}
 if(code=='-'){double span=juce::jmin(140.0,(dbTop-dbBottom)/0.8),c=(dbTop+dbBottom)/2;dbTop=c+span/2;dbBottom=c-span/2;repaint();return true;}
 if(code==juce::KeyPress::leftKey||code==juce::KeyPress::rightKey){
   double f=code==juce::KeyPress::leftKey?0.85:1.18;
   if(fMin*f>=10&&fMax*f<=40000){fMin*=f;fMax*=f;}repaint();return true;}
 if(code==juce::KeyPress::upKey||code==juce::KeyPress::downKey){
   double d=code==juce::KeyPress::upKey?3:-3;dbTop+=d;dbBottom+=d;repaint();return true;}
 if(code==juce::KeyPress::spaceKey){
   if(dynamic_cast<juce::ComboBox*>(origin)!=nullptr)return false;
   if(mods.isShiftDown())captureAllButton.triggerClick();else captureTFButton.triggerClick();return true;}
 switch(code){
  case 'B':commandButtons[0].triggerClick();return true;
  case 'O':commandButtons[9].triggerClick();return true;
  case 'A':showTab=!showTab;resized();repaint();return true;
  case 'U':showCommand=!showCommand;resized();repaint();return true;
  case 'S':commandButtons[4].triggerClick();return true;
  case 'R':setMode(0);commandButtons[4].triggerClick();return true;
  case 'I':setMode(1);return true;
  case 'P':peakHoldButton.triggerClick();return true;
  case 'T':commandButtons[5].triggerClick();return true;
  case 'V':commandButtons[3].triggerClick();return true;
  case 'L':findDelayButton.triggerClick();return true;
  case 'G':pinkButton.triggerClick();return true;
  case 'Y':{int i=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);traceDbOffset[i]=0;repaint();}return true;
  case 'E':if(mods.isShiftDown()){showMeters=!showMeters;repaint();}
           else{showCtrl=true;resized();splLabel.grabKeyboardFocus();}return true;
  case 'K':readoutSpl=!readoutSpl;return true;
  default:return false;}
}
void MainComponent::refreshDevices(){
 devices=engine.listAllDevices(); inputBox.clear(); outputBox.clear();
 auto wanted=(mn::BackendKind)(backendBox.getSelectedId()-1); int inId=1,outId=1;
 for(size_t i=0;i<devices.size();++i){auto&d=devices[i]; if(d.backend!=wanted) continue;
  if(d.inputChannels>0) inputBox.addItem(d.name+" ("+juce::String(d.inputChannels)+juce::String::fromUTF8(" vào)"),(int)i+1);
  if(d.outputChannels>0) outputBox.addItem(d.name+" ("+juce::String(d.outputChannels)+" ra)",(int)i+1);
  if(d.backend==mn::BackendKind::Asio){inputBox.setSelectedId((int)i+1);outputBox.setSelectedId((int)i+1);} }
 tfDeviceBox.clear(juce::dontSendNotification); tfDeviceBox.addItem(juce::String::fromUTF8("Thiết bị chung"),1); tfDeviceBox.setSelectedId(1,juce::dontSendNotification);
 if(inputBox.getSelectedId()==0&&inputBox.getNumItems()) inputBox.setSelectedItemIndex(0);
 if(outputBox.getSelectedId()==0&&outputBox.getNumItems()) outputBox.setSelectedItemIndex(0);
 status.setText(juce::String::fromUTF8("Tìm thấy ")+juce::String((int)devices.size())+juce::String::fromUTF8(" endpoint/driver. Đường: ")+mn::backendName(wanted),juce::dontSendNotification);
}
void MainComponent::openSelected(){
 int inIdx=inputBox.getSelectedId()-1,outIdx=outputBox.getSelectedId()-1;
 if(inIdx<0||outIdx<0||inIdx>=(int)devices.size()||outIdx>=(int)devices.size()){
  status.setText(juce::String::fromUTF8("Chưa chọn đủ thiết bị thu/phát"),juce::dontSendNotification);return;}
 mn::StreamConfig cfg; cfg.input=devices[(size_t)inIdx]; cfg.output=devices[(size_t)outIdx];
 for(int i=0;i<engineCount;++i)if(engine.tfSettings[i].enabled&&engine.tfSettings[i].deviceId.isNotEmpty()&&engine.tfSettings[i].deviceId!=cfg.input.id){
  status.setText(tfNames[i]+juce::String::fromUTF8(" chọn thiết bị khác thiết bị thu đang mở: khác đồng hồ lấy mẫu, TF không hợp lệ. Chọn lại thiết bị chung cho ")+tfNames[i]+juce::String::fromUTF8(" hoặc tắt TF này."),juce::dontSendNotification);return;}
 cfg.sampleRate=rateBox.getText().getIntValue(); cfg.bufferFrames=bufferBox.getText().getIntValue();
 auto r=engine.open(cfg); status.setText(r.wasOk()?engine.status():r.getErrorMessage(),juce::dontSendNotification); updateButtons();
}
void MainComponent::updateButtons(){ static size_t lastHist=(size_t)-1; if(lastHist!=capture.history.size()){lastHist=capture.history.size();rebuildTraceList();}
 pinkButton.setButtonText(engine.pinkEnabled()?juce::String::fromUTF8("Tắt Pink"):juce::String::fromUTF8("Bật Pink -48 dBFS"));
 bool running=engine.meters().running.load();
 for(auto*c:{(juce::Component*)&backendBox,(juce::Component*)&inputBox,(juce::Component*)&outputBox,(juce::Component*)&rateBox,(juce::Component*)&bufferBox,(juce::Component*)&refreshButton,(juce::Component*)&openButton})c->setEnabled(!running);
 startButton.setEnabled(!running); stopButton.setEnabled(running);
 pinkButton.setEnabled(running); pink24Button.setEnabled(running); analyzeButton.setEnabled(running&&!analyzing.load()); goldenButton.setEnabled(!analyzing.load());
}
void MainComponent::timerCallback(){updateButtons();
 static int tickEngine=0; int sel=juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1);
 // Engine dang chon tinh moi tick (muot), engine con lai luan phien 1/tick giam tai UI thread.
 specFrames[sel]=engine.spectrum(engine.tfSettings[sel].specBands,sel);
 {auto&fr=specFrames[sel];int av=juce::jlimit(1,32,engine.tfSettings[sel].specAvg);
  if(specSmooth[sel].size()!=fr.bandDb.size())specSmooth[sel]=fr.bandDb;
  else for(size_t i=0;i<fr.bandDb.size();++i){specSmooth[sel][i]+=(fr.bandDb[i]-specSmooth[sel][i])/av;fr.bandDb[i]=specSmooth[sel][i];}}
 if(engine.tfSettings[sel].enabled) lastTFs[sel]=engine.tf(sel);
 int other=tickEngine++%4;
 if(other<engineCount&&other!=sel){specFrames[other]=engine.spectrum(engine.tfSettings[other].specBands,other);
  {auto&fr=specFrames[other];int av=juce::jlimit(1,32,engine.tfSettings[other].specAvg);
   if(specSmooth[other].size()!=fr.bandDb.size())specSmooth[other]=fr.bandDb;
   else for(size_t i=0;i<fr.bandDb.size();++i){specSmooth[other][i]+=(fr.bandDb[i]-specSmooth[other][i])/av;fr.bandDb[i]=specSmooth[other][i];}}
  if(engine.tfSettings[other].enabled) lastTFs[other]=engine.tf(other);}
 lastFrame=specFrames[sel];
 lastTF=lastTFs[juce::jlimit(0,3,tfSelBox.getSelectedId()-1)];
 if(lastFrame.valid){spectroHistory.push_back(lastFrame.bandDb);
  if(spectroHistory.size()>120) spectroHistory.erase(spectroHistory.begin());}
 splLabel.setText(juce::String::fromUTF8("SPL tương đối (A): ")+juce::String(lastFrame.splDbRelative,1)+" dB  RMS "+juce::String(lastFrame.rmsDbfs,1)+juce::String::fromUTF8(" dBFS (chưa calibrator, Cal Offset 0)"),juce::dontSendNotification);
 if(readoutSpl)cursorLabel.setText(splLabel.getText(),juce::dontSendNotification);
 if(lastFrame.valid&&lastFrame.splDbRelative>-119){splLeqEnergy+=std::pow(10.0,lastFrame.splDbRelative/10.0);++splLeqCount;
  splPeakA=juce::jmax(splPeakA,lastFrame.splDbRelative);}
 if(mode==1&&lastTF.valid&&!lastTF.centerHz.empty()){
  const int N=512;irCache.assign(N,0.0);
  for(int n=0;n<N;++n){double s=0;
   for(size_t i=0;i<lastTF.centerHz.size();++i){double mag=std::pow(10.0,lastTF.magDb[i]/20.0);
    double ph=lastTF.phaseDeg[i]*juce::MathConstants<double>::pi/180.0;
    double w=2*juce::MathConstants<double>::pi*lastTF.centerHz[i]*(n-64)/48000.0;
    s+=mag*std::cos(ph+w)*lastTF.coherence[i];}
   irCache[n]=s/(double)lastTF.centerHz.size();}}
 repaint();}
void MainComponent::mouseMove(const juce::MouseEvent& e){
 if(!rtaArea.contains(e.getPosition())||lastFrame.centerHz.empty()) return;
 double frac=(double)(e.x-rtaArea.getX())/juce::jmax(1,rtaArea.getWidth());
 double hz=20.0*std::pow(1000.0,frac); // 20Hz..20kHz log
 int best=0; for(size_t i=1;i<lastFrame.centerHz.size();++i)
  if(std::abs(std::log(lastFrame.centerHz[i]/hz))<std::abs(std::log(lastFrame.centerHz[best]/hz))) best=(int)i;
 cursorLabel.setText(engine.tfSettings[juce::jlimit(0,3,tfSelBox.getSelectedId()-1)].specName+juce::String::fromUTF8(" con trỏ: ")+juce::String(lastFrame.centerHz[best],0)+" Hz  "+juce::String(lastFrame.bandDb[best],1)+" dBFS  Peak "+juce::String(lastFrame.peakDb[best],1)+" dBFS",juce::dontSendNotification);
}
void MainComponent::resized(){
 auto area=getLocalBounds();
 menuArea=area.removeFromTop(22);tabArea=showTab?area.removeFromTop(29):juce::Rectangle<int>();commandArea=showCommand?area.removeFromBottom(38):juce::Rectangle<int>();
 int barW=juce::jlimit(140,220,getWidth()/10); if(getWidth()<900)barW=juce::jmin(barW,150);int dataW=showData?barW:0,ctrlW=showCtrl?barW:0;
 dataArea=area.removeFromLeft(dataW);ctrlArea=area.removeFromRight(ctrlW);centreArea=area;
 auto menu=menuArea;for(auto&b:menuButtons)b.setBounds(menu.removeFromLeft(juce::jmin(96,menuArea.getWidth()/7)));
 auto tab=tabArea;tabButton.setBounds(tab.removeFromLeft(juce::jmin(100,tab.getWidth()/4)));tabBox.setBounds(tab.removeFromLeft(juce::jmin(130,tab.getWidth()/3)).reduced(2,3));addTabButton.setBounds(tab.removeFromLeft(34).reduced(2,3));title.setBounds(tab.reduced(8,2));
 auto cmd=commandArea.reduced(4,4);int bw=cmd.getWidth()/10;
 for(int i=0;i<10;++i)commandButtons[i].setBounds(cmd.removeFromLeft(i==9?cmd.getWidth():bw).reduced(3,0));
 dataViewport.setBounds(dataArea);ctrlViewport.setBounds(ctrlArea);
 dataViewport.setVisible(showData);ctrlViewport.setVisible(showCtrl);
 auto stack=[](juce::Component&content,int width,std::initializer_list<std::pair<juce::Component*,int>> items){
  int y=4;for(auto [c,h]:items){c->setBounds(4,y,juce::jmax(40,width-18),h);y+=h+5;}content.setSize(width,y+4);};
 stack(dataContent,dataW,{{&dataTitle,26},{&dataMenuButton,34},{&searchEditor,34},{&searchLabel,22},{&captureIdxBox,34},{&captureHideButton,40},{&captureLastButton,40},{&captureClearButton,44},{&status,150}});
 stack(ctrlContent,ctrlW,{{&ctrlTitle,26},{&modeButtons[0],34},{&modeButtons[1],34},{&modeButtons[2],34},{&peakHoldButton,36},{&backendBox,34},{&inputBox,44},{&outputBox,44},{&rateBox,34},{&bufferBox,34},{&refreshButton,40},{&openButton,36},{&startButton,36},{&stopButton,36},{&pinkButton,44},{&pink24Button,54},{&analyzeButton,44},{&goldenButton,40},{&peakResetButton,36},{&genBox,34},{&genLabel,54},{&polarityButton,44},{&autoPeqButton,36},{&subBox,34},{&subMapButton,44},{&giaoThoaButton,48},{&findDelayButton,40},{&captureTFButton,36},{&captureAllButton,40},{&engineBox,34},{&tfSelBox,34},{&tfAvgBox,34},{&tfEnableButton,36},{&tfDelayBox,34},{&tfDelaySlider,34},{&tfNameEditor,34},{&specNameEditor,34},{&tfColorBox,34},{&tfDeviceBox,34},{&specWeightBox,34},{&specAvgBox,40},{&fftBox,34},{&tfChanBox,34},{&tfLabel,70},{&splLabel,70}});
 tabButton.setVisible(showTab);title.setVisible(showTab);tabBox.setVisible(showTab);addTabButton.setVisible(showTab);
 for(auto&b:commandButtons)b.setVisible(showCommand);
 dataTitle.setText(tfView?"Transfer Function":"Spectrum",juce::dontSendNotification);
 ctrlTitle.setText(tfView?"Transfer Function":"Spectrum",juce::dontSendNotification);
 auto centre=centreArea.reduced(5,4);readoutArea=centre.removeFromTop(32);cursorLabel.setBounds(readoutArea);
 result.setBounds(centre.removeFromBottom(30));centre.removeFromBottom(26);
 if(!tfView){int h=centre.getHeight();rtaArea=centre.removeFromTop(h*68/100);centre.removeFromTop(6);spectroArea=centre;scopeArea={};tfArea={};}
 else{int h=centre.getHeight();if(showTfFrame){scopeArea=centre.removeFromTop(h*28/100);centre.removeFromTop(6);tfArea=centre;}else{scopeArea=centre;tfArea={};}rtaArea={};spectroArea={};}
 // O chon goc khung nhu Suite: kenh phai-tren, Oct phai-duoi trong khung.
 octBox.setVisible(!tfView);specChanBox.setVisible(!tfView);tfOctBox.setVisible(tfView);
 if(!tfView&&!rtaArea.isEmpty()){specChanBox.setBounds(rtaArea.getRight()-118,rtaArea.getY()+4,112,26);
  octBox.setBounds(rtaArea.getRight()-118,rtaArea.getBottom()-30,112,26);}
 if(tfView&&!tfArea.isEmpty())tfOctBox.setBounds(tfArea.getRight()-118,tfArea.getBottom()-30,112,26);
 gearButton.setBounds(centreArea.getRight()-36,centreArea.getBottom()-36,32,32);
 closeTfButton.setVisible(tfView);
 if(tfView&&!tfArea.isEmpty())closeTfButton.setBounds(tfArea.getX()+4,tfArea.getY()+4,28,24);
 closeTfButton.setButtonText(showTfFrame?"X":"+TF");
}
void MainComponent::paint(juce::Graphics& g){
 g.fillAll(lightSkin?juce::Colour(0xffdfe3e6):juce::Colour(0xff1c2022));
 g.setColour(juce::Colour(0xffa5a5a5));g.fillRect(menuArea);
 g.setColour(juce::Colour(0xff202326));g.fillRect(tabArea);
 g.setColour(juce::Colour(0xff0a0a0a));g.fillRect(dataArea);
 g.setColour(juce::Colour(0xff1c2022));g.fillRect(ctrlArea);g.fillRect(commandArea);
 g.setColour(juce::Colours::white);
 // RTA cot xanh + Peak vàng, thang -12..-96 dBFS, truc log 20Hz-20kHz
 g.setColour(juce::Colours::black); g.fillRect(rtaArea); g.fillRect(spectroArea); {int si=juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1); g.setColour(juce::Colours::orange); g.drawText(engine.tfSettings[si].specName+" FFT"+juce::String(engine.tfSettings[si].specFft),rtaArea.getX()+40,rtaArea.getY()+2,300,18,juce::Justification::centredLeft);}
 g.setColour(juce::Colours::white); if(!rtaArea.isEmpty())g.drawRect(rtaArea,2); if(!spectroArea.isEmpty())g.drawRect(spectroArea,1);
 auto dbToY=[&](double db,juce::Rectangle<int> a){double f=juce::jlimit(0.0,1.0,(dbTop-db)/juce::jmax(1.0,dbTop-dbBottom));return a.getY()+(int)(f*a.getHeight());};
 for(double db:{dbTop,(dbTop+dbBottom)/2,dbBottom}){g.setColour(juce::Colour(0xff263645));g.drawHorizontalLine(dbToY(db,rtaArea),rtaArea.getX(),rtaArea.getRight());
  g.setColour(juce::Colours::grey);g.drawText(juce::String((int)db),rtaArea.getX()+2,dbToY(db,rtaArea)-8,36,14,juce::Justification::centredLeft);}
 if(!lastFrame.bandDb.empty()){
  juce::Colour sc[4]={juce::Colour(0xff009b05),juce::Colours::orange,juce::Colours::magenta,juce::Colours::white};
  for(int e=0;e<engineCount;++e){auto&fr=specFrames[e]; if(fr.bandDb.empty())continue;
   int n=(int)fr.bandDb.size(); float bw=(float)rtaArea.getWidth()/n;
   float colW=juce::jmax(1.0f,bw/engineCount);
   for(int i=0;i<n;++i){int x=rtaArea.getX()+(int)(i*bw+e*colW);
    int top=dbToY(fr.bandDb[i],rtaArea);
    g.setColour(sc[juce::jlimit(0,3,engine.tfSettings[e].specColor)].withAlpha(e==tfSelBox.getSelectedId()-1?1.0f:0.55f));
    g.fillRect(x,top,juce::jmax(1,(int)colW-1),rtaArea.getBottom()-top);
    if(peakHoldOn&&i<(int)fr.peakDb.size()){g.setColour(juce::Colours::yellow);
     g.fillRect(x,dbToY(fr.peakDb[i],rtaArea),juce::jmax(1,(int)colW-1),2);}}}
  g.setColour(juce::Colours::white);
  for(double hz:{100.0,1000.0,10000.0}){double f=std::log(hz/20.0)/std::log(1000.0);
   int x=rtaArea.getX()+(int)(f*rtaArea.getWidth());
   g.drawText(hz>=1000?juce::String((int)(hz/1000))+"k":juce::String((int)hz),x-14,rtaArea.getBottom()-16,28,14,juce::Justification::centred);}
 }
 // Spectrograph: hang moi o duoi, mau theo bien do
 if(!spectroHistory.empty()){
  int rows=(int)spectroHistory.size(); float rh=(float)spectroArea.getHeight()/120.0f;
  for(int r=0;r<rows;++r){auto& rowv=spectroHistory[r]; if(rowv.empty()) continue;
   float bw=(float)spectroArea.getWidth()/(int)rowv.size();
   int y=spectroArea.getBottom()-(int)((rows-r)*rh);
   for(size_t i=0;i<rowv.size();++i){double f=juce::jlimit(0.0,1.0,(rowv[i]+96.0)/84.0);
    g.setColour(juce::Colour::fromHSV((float)(0.66-0.66*f),0.9f,(float)(0.15+0.85*f),1.0f));
    g.fillRect(spectroArea.getX()+(int)(i*bw),y,juce::jmax(1,(int)bw),juce::jmax(1,(int)rh+1));}}
 }
 // Oscilloscope Mea xanh / Ref cyan
 g.setColour(juce::Colours::black); g.fillRect(scopeArea);
 g.setColour(juce::Colours::grey); g.drawRect(scopeArea);
 auto drawScope=[&](std::vector<float> v,juce::Colour c){if(v.size()<2)return;juce::Path path;
  for(size_t i=0;i<v.size();++i){int x=scopeArea.getX()+(int)(i*scopeArea.getWidth()/v.size());
   int y=scopeArea.getCentreY()-(int)(juce::jlimit(-1.0f,1.0f,v[i])*scopeArea.getHeight()/2);
   if(i==0)path.startNewSubPath((float)x,(float)y);else path.lineTo((float)x,(float)y);}
  g.setColour(c);g.strokePath(path,juce::PathStrokeType(1.2f));};
 auto sp=engine.scopePair(); drawScope(sp.first,juce::Colours::limegreen); drawScope(sp.second,juce::Colours::cyan);
 g.setColour(juce::Colours::white); if(!scopeArea.isEmpty())g.drawText("Oscilloscope Mea/Ref",scopeArea.getX()+6,scopeArea.getY()+4,260,16,juce::Justification::centredLeft);
 // TF Magnitude (xanh, -24..+12dB) + Phase (cyan) + Coherence (do) + Capture (vàng)
 g.setColour(juce::Colours::black); g.fillRect(tfArea);
 g.setColour(juce::Colours::grey); g.drawRect(tfArea);
 auto drawTF=[&](const mn::TFFrame& fr,juce::Colour magCol,bool phase){
  if(!fr.valid||fr.centerHz.empty()) return; juce::Path path; bool started=false;
  for(size_t i=0;i<fr.centerHz.size();++i){double f=std::log(fr.centerHz[i]/20.0)/std::log(1000.0);
   int x=tfArea.getX()+(int)(f*tfArea.getWidth());
   double v=phase?fr.phaseDeg[i]/180.0:juce::jlimit(-24.0,12.0,fr.magDb[i]+traceDbOffset[juce::jlimit(0,3,tfSelBox.getSelectedId()-1)]);
   int y=phase?tfArea.getCentreY()-(int)(v*tfArea.getHeight()/2)
              :tfArea.getY()+(int)((12.0-v)/36.0*tfArea.getHeight());
   if(!started){path.startNewSubPath((float)x,(float)y);started=true;}else path.lineTo((float)x,(float)y);}
  g.setColour(magCol); g.strokePath(path,juce::PathStrokeType(1.6f));};
 drawTF(lastTF,juce::Colours::limegreen,false); drawTF(lastTF,juce::Colours::cyan,true);
  {juce::Colour cols[4]={juce::Colours::limegreen,juce::Colours::orange,juce::Colours::magenta,juce::Colours::white};
  for(int i=1;i<engineCount;++i)drawTF(lastTFs[i],cols[i],false);
    for(size_t h=0;h<capture.history.size();++h)if(h>=capture.histVisible.size()||capture.histVisible[h])drawTF(capture.history[h],juce::Colours::yellow.withAlpha(0.35f),false);}
 g.setColour(juce::Colours::white);
 if(!tfArea.isEmpty())g.drawText(juce::String::fromUTF8("TF Magnitude xanh / Phase cyan / Trace đã chụp vàng"),tfArea.getX()+6,tfArea.getY()+4,420,18,juce::Justification::centredLeft);
 if(mode!=0){auto ga=centreArea.reduced(5,40);ga.removeFromBottom(56);
  g.setColour(juce::Colours::black);g.fillRect(ga);g.setColour(juce::Colours::white);g.drawRect(ga,2);
  if(mode==1){g.drawText(juce::String::fromUTF8("Impulse Response (suy từ TF hiện tại, trục thời gian ms, 0 ở vạch vàng)"),ga.getX()+8,ga.getY()+6,ga.getWidth()-16,20,juce::Justification::centredLeft);
   if(irCache.empty())g.drawText(juce::String::fromUTF8("Chưa có TF hợp lệ — chạy đo TF trước, không bịa số"),ga,juce::Justification::centred);
   else{double mx=0.001;for(double v:irCache)mx=juce::jmax(mx,std::abs(v));
    int zx=ga.getX()+(int)(64.0/512*ga.getWidth());g.setColour(juce::Colours::yellow);g.drawVerticalLine(zx,ga.getY(),ga.getBottom());
    juce::Path path;for(size_t i=0;i<irCache.size();++i){int x=ga.getX()+(int)(i*ga.getWidth()/irCache.size());
     int yy=ga.getCentreY()-(int)(irCache[i]/mx*ga.getHeight()*0.42);
     if(i==0)path.startNewSubPath((float)x,(float)yy);else path.lineTo((float)x,(float)yy);}
    g.setColour(juce::Colour(0xff009b05));g.strokePath(path,juce::PathStrokeType(1.4f));
    g.setColour(juce::Colours::white);
    for(double ms:{-1.0,0.0,2.0,5.0,9.0}){int x=ga.getX()+(int)((64+ms*48)/512*ga.getWidth());
     g.drawText(juce::String(ms,0)+"ms",x-16,ga.getBottom()-18,32,14,juce::Justification::centred);}}}
  else{auto splFor=[&](int w){double e=0;int sel2=juce::jlimit(0,3,tfSelBox.getSelectedId()-1);
     int cur=engine.tfSettings[sel2].specWeight;
     for(size_t i=0;i<lastFrame.bandDb.size();++i){double hz=lastFrame.centerHz[i];
      double off=(w==1?mn::SpectrumEngine::aWeightDb(hz):(w==2?mn::SpectrumEngine::cWeightDb(hz):0))
                -(cur==1?mn::SpectrumEngine::aWeightDb(hz):(cur==2?mn::SpectrumEngine::cWeightDb(hz):0));
      e+=std::pow(10.0,(lastFrame.bandDb[i]+off)/10.0);}
     return e>0?10*std::log10(e):-120.0;};
   double leq=splLeqCount?10*std::log10(splLeqEnergy/splLeqCount):-120;
   g.setColour(juce::Colours::orange);g.setFont(juce::FontOptions("Segoe UI",54.0f,juce::Font::bold));
   g.drawText("A "+juce::String(splFor(1),1)+" dB",ga.getX()+20,ga.getY()+30,ga.getWidth()-40,70,juce::Justification::centredLeft);
   g.setFont(juce::FontOptions("Segoe UI",40.0f,juce::Font::bold));g.setColour(juce::Colours::white);
   g.drawText("C "+juce::String(splFor(2),1)+" dB    Z "+juce::String(splFor(0),1)+" dB",ga.getX()+20,ga.getY()+120,ga.getWidth()-40,56,juce::Justification::centredLeft);
   g.setFont(juce::FontOptions("Segoe UI",22.0f,juce::Font::plain));
   g.drawText("LAeq "+juce::String(leq,1)+" dB    Peak A "+juce::String(splPeakA,1)+" dB",ga.getX()+20,ga.getY()+200,ga.getWidth()-40,34,juce::Justification::centredLeft);
   g.drawText(juce::String::fromUTF8("SPL tương đối — chưa calibrator, Cal Offset 0"),ga.getX()+20,ga.getBottom()-40,ga.getWidth()-40,26,juce::Justification::centredLeft);}}
 if(lockedCursor){auto a=!rtaArea.isEmpty()?rtaArea:tfArea;
  if(!a.isEmpty()){double f=std::log(lockedHz/fMin)/std::log(fMax/fMin);
   int x=a.getX()+(int)(juce::jlimit(0.0,1.0,f)*a.getWidth());
   g.setColour(juce::Colours::magenta);g.drawVerticalLine(x,a.getY(),a.getBottom());
   g.drawText(juce::String(lockedHz,0)+" Hz",x+3,a.getY()+20,80,16,juce::Justification::centredLeft);}}
 auto& m=engine.meters(); int y=result.getY()-22; if(showMeters){
 g.setColour(juce::Colours::white);
 g.drawText("In1 RMS "+dbText(m.inRmsL.load())+" Peak "+dbText(m.inPeakL.load())+" | In2 RMS "+dbText(m.inRmsR.load())+" Peak "+dbText(m.inPeakR.load())+" | Out Peak L "+dbText(m.outPeakL.load())+" R "+dbText(m.outPeakR.load())+" | Frames "+juce::String((juce::int64)m.frames.load())+" Xrun "+juce::String((juce::int64)m.xruns.load())+(engine.pinkEnabled()?" Pink "+juce::String(engine.pinkLevelDbfs(),0)+" dBFS":juce::String::fromUTF8(" Pink tắt")),centreArea.getX()+6,y,juce::jmax(100,centreArea.getWidth()-12),20,juce::Justification::centredLeft);}
}

void MainComponent::saveSettings(){ if(loadingSettings)return;
 auto* obj=new juce::DynamicObject();
 obj->setProperty("schemaVersion",mn::SettingsStore::schemaVersion);
 obj->setProperty("oct",octBox.getSelectedId()); obj->setProperty("engines",engineCount);
 obj->setProperty("backend",backendBox.getSelectedId());
 obj->setProperty("rate",rateBox.getSelectedId()); obj->setProperty("buffer",bufferBox.getSelectedId());
 for(int i=0;i<4;++i){obj->setProperty("tfDelay"+juce::String(i),engine.tfSettings[i].delayMs);
  obj->setProperty("tfAvg"+juce::String(i),engine.tfSettings[i].avgDepth);
  obj->setProperty("tfOct"+juce::String(i),engine.tfSettings[i].bandsPerOctave);
  obj->setProperty("tfOn"+juce::String(i),engine.tfSettings[i].enabled);
  obj->setProperty("tfMeaCh"+juce::String(i),engine.tfSettings[i].meaCh);
  obj->setProperty("tfRefCh"+juce::String(i),engine.tfSettings[i].refCh);
  obj->setProperty("specBands"+juce::String(i),engine.tfSettings[i].specBands);
  obj->setProperty("tfDeviceId"+juce::String(i),engine.tfSettings[i].deviceId);
  obj->setProperty("specWeight"+juce::String(i),engine.tfSettings[i].specWeight);
  obj->setProperty("specChan"+juce::String(i),engine.tfSettings[i].specChan);
  obj->setProperty("specAvg"+juce::String(i),engine.tfSettings[i].specAvg);
  obj->setProperty("specFft"+juce::String(i),engine.tfSettings[i].specFft);
  obj->setProperty("tfName"+juce::String(i),tfNames[i]);
  obj->setProperty("tfColor"+juce::String(i),tfColors[i]);
  obj->setProperty("specName"+juce::String(i),engine.tfSettings[i].specName);
  obj->setProperty("specColor"+juce::String(i),engine.tfSettings[i].specColor);}
 obj->setProperty("sessionSavedAt",juce::Time::getCurrentTime().toISO8601(true));
 int ii=inputBox.getSelectedId()-1,oo=outputBox.getSelectedId()-1;
 obj->setProperty("inputDeviceId",ii>=0&&ii<(int)devices.size()?devices[(size_t)ii].id:juce::String());
 obj->setProperty("outputDeviceId",oo>=0&&oo<(int)devices.size()?devices[(size_t)oo].id:juce::String());

 // UI/preset/tab (run93)
 if(activeTab>=0&&activeTab<(int)tabs.size())
  tabs[(size_t)activeTab]={tabs[(size_t)activeTab].name,tfView,showData,showCtrl,mode};
 obj->setProperty("uiMode",mode);
 obj->setProperty("uiTfView",tfView);
 obj->setProperty("uiShowData",showData);
 obj->setProperty("uiShowCtrl",showCtrl);
 obj->setProperty("uiShowTab",showTab);
 obj->setProperty("uiShowCommand",showCommand);
 obj->setProperty("uiShowMeters",showMeters);
 obj->setProperty("uiLightSkin",lightSkin);
 obj->setProperty("uiDbTop",dbTop);
 obj->setProperty("uiDbBottom",dbBottom);
 obj->setProperty("uiFMin",fMin);
 obj->setProperty("uiFMax",fMax);
 obj->setProperty("uiTabCount",juce::jlimit(1,9,(int)tabs.size()));
 obj->setProperty("uiActiveTab",juce::jlimit(0,8,activeTab));
 for(int i=0;i<9;++i){juce::String s(i);
  TabState ts=i<(int)tabs.size()?tabs[(size_t)i]:TabState{"Tab "+juce::String(i+1)};
  obj->setProperty("tabName"+s,ts.name);
  obj->setProperty("tabTfView"+s,ts.tfView);
  obj->setProperty("tabShowData"+s,ts.showData);
  obj->setProperty("tabShowCtrl"+s,ts.showCtrl);
  obj->setProperty("tabMode"+s,ts.mode);
  auto&pr=presets[i];
  obj->setProperty("presetValid"+s,pr.valid);
  obj->setProperty("presetTfView"+s,pr.tfView);
  obj->setProperty("presetShowData"+s,pr.showData);
  obj->setProperty("presetShowCtrl"+s,pr.showCtrl);
  obj->setProperty("presetShowTab"+s,pr.showTab);
  obj->setProperty("presetShowCommand"+s,pr.showCommand);
  obj->setProperty("presetShowMeters"+s,pr.showMeters);
  obj->setProperty("presetLight"+s,pr.light);
  obj->setProperty("presetMode"+s,pr.mode);
  obj->setProperty("presetDbTop"+s,pr.dbTop);
  obj->setProperty("presetDbBottom"+s,pr.dbBottom);
  obj->setProperty("presetFMin"+s,pr.fMin);
  obj->setProperty("presetFMax"+s,pr.fMax);}
 capture.writeTo(*obj);
 if(settingsStore.save(juce::var(obj),settingsCorrupt)) settingsCorrupt=false;
}
void MainComponent::loadSettings(){ loadingSettings=true;
 auto selectById=[this](juce::ComboBox&box,const juce::String&id){
  for(size_t i=0;i<devices.size();++i)if(devices[i].id==id){box.setSelectedId((int)i+1,juce::dontSendNotification);return;}};
 auto doc=settingsStore.load();
 if(!doc.exists){loadingSettings=false;return;}
 if(doc.corrupt){settingsCorrupt=true;loadingSettings=false;
  result.setText(juce::String::fromUTF8("Cài đặt hỏng cả settings.json và settings.bak.json (")+doc.error+juce::String::fromUTF8("): dùng mặc định; lần lưu sau sẽ sao lưu file hỏng thành .corrupt.json trước khi ghi."),juce::dontSendNotification);return;}
 auto v=doc.root;
 loadNotice=doc.usedBackup?juce::String::fromUTF8("settings.json hỏng: đã nạp bản dự phòng settings.bak.json. "):"";
 result.setText(loadNotice+juce::String::fromUTF8("Phiên: ")+juce::String((int)v.getProperty("sessionTraces",0))+juce::String::fromUTF8(" trace, lưu ")+v.getProperty("sessionSavedAt","").toString(),juce::dontSendNotification);
 for(int i=0;i<4;++i){engine.tfSettings[i].delayMs=(double)v.getProperty("tfDelay"+juce::String(i),0.0);
  engine.tfSettings[i].avgDepth=(int)v.getProperty("tfAvg"+juce::String(i),16);
  engine.tfSettings[i].bandsPerOctave=(int)v.getProperty("tfOct"+juce::String(i),6);
  engine.tfSettings[i].enabled=(bool)v.getProperty("tfOn"+juce::String(i),true);
  engine.tfSettings[i].meaCh=(int)v.getProperty("tfMeaCh"+juce::String(i),0);
  engine.tfSettings[i].refCh=(int)v.getProperty("tfRefCh"+juce::String(i),1);
  engine.tfSettings[i].specBands=(int)v.getProperty("specBands"+juce::String(i),6);
  engine.tfSettings[i].deviceId=v.getProperty("tfDeviceId"+juce::String(i),"").toString();
  engine.tfSettings[i].specWeight=(int)v.getProperty("specWeight"+juce::String(i),0);
  engine.tfSettings[i].specChan=(int)v.getProperty("specChan"+juce::String(i),0);
  engine.tfSettings[i].specAvg=(int)v.getProperty("specAvg"+juce::String(i),4);
  engine.tfSettings[i].specFft=(int)v.getProperty("specFft"+juce::String(i),8192);
  engine.tfSettings[i].specName=v.getProperty("specName"+juce::String(i),"").toString();
  tfNames[i]=v.getProperty("tfName"+juce::String(i),tfNames[i]).toString();
  tfColors[i]=(int)v.getProperty("tfColor"+juce::String(i),0);
  engine.tfSettings[i].specColor=(int)v.getProperty("specColor"+juce::String(i),tfColors[i]);
  if(engine.tfSettings[i].specName.isEmpty())engine.tfSettings[i].specName=tfNames[i]+" Spectrum";}
 capture.readFrom(v);

 // UI/preset/tab (run93): khoi phuc trang thai giao dien da luu.
 mode=(int)v.getProperty("uiMode",0);
 tfView=(bool)v.getProperty("uiTfView",false);
 showData=(bool)v.getProperty("uiShowData",true);
 showCtrl=(bool)v.getProperty("uiShowCtrl",true);
 showTab=(bool)v.getProperty("uiShowTab",true);
 showCommand=(bool)v.getProperty("uiShowCommand",true);
 showMeters=(bool)v.getProperty("uiShowMeters",true);
 lightSkin=(bool)v.getProperty("uiLightSkin",false);
 dbTop=(double)v.getProperty("uiDbTop",-12.0);
 dbBottom=(double)v.getProperty("uiDbBottom",-96.0);
 fMin=(double)v.getProperty("uiFMin",20.0);
 fMax=(double)v.getProperty("uiFMax",20000.0);
 {int tc=juce::jlimit(1,9,(int)v.getProperty("uiTabCount",1));
  tabs.clear();
  for(int i=0;i<tc;++i){juce::String s(i);TabState ts;
   ts.name=v.getProperty("tabName"+s,"Tab "+juce::String(i+1)).toString();
   ts.tfView=(bool)v.getProperty("tabTfView"+s,false);
   ts.showData=(bool)v.getProperty("tabShowData"+s,true);
   ts.showCtrl=(bool)v.getProperty("tabShowCtrl"+s,true);
   ts.mode=(int)v.getProperty("tabMode"+s,0);
   tabs.push_back(ts);}
  activeTab=juce::jlimit(0,tc-1,(int)v.getProperty("uiActiveTab",0));
  tabBox.clear(juce::dontSendNotification);
  for(int i=0;i<tc;++i)tabBox.addItem(tabs[(size_t)i].name,i+1);
  tabBox.setSelectedId(activeTab+1,juce::dontSendNotification);}
 for(int i=0;i<9;++i){juce::String s(i);auto&pr=presets[i];
  pr.valid=(bool)v.getProperty("presetValid"+s,false);
  pr.tfView=(bool)v.getProperty("presetTfView"+s,false);
  pr.showData=(bool)v.getProperty("presetShowData"+s,true);
  pr.showCtrl=(bool)v.getProperty("presetShowCtrl"+s,true);
  pr.showTab=(bool)v.getProperty("presetShowTab"+s,true);
  pr.showCommand=(bool)v.getProperty("presetShowCommand"+s,true);
  pr.showMeters=(bool)v.getProperty("presetShowMeters"+s,true);
  pr.light=(bool)v.getProperty("presetLight"+s,false);
  pr.mode=(int)v.getProperty("presetMode"+s,0);
  pr.dbTop=(double)v.getProperty("presetDbTop"+s,-12.0);
  pr.dbBottom=(double)v.getProperty("presetDbBottom"+s,-96.0);
  pr.fMin=(double)v.getProperty("presetFMin"+s,20.0);
  pr.fMax=(double)v.getProperty("presetFMax"+s,20000.0);}
 if(doc.migrated)loadNotice+=juce::String::fromUTF8("Settings cũ đã chuyển đổi: điền mặc định UI/preset/tab, giữ dữ liệu cũ. ");
 applySkin(); setMode(mode); resized();
 engineCount=(int)v.getProperty("engines",1);
 engineBox.setSelectedId(engineCount,juce::dontSendNotification);
 octBox.setSelectedId((int)v.getProperty("oct",2),juce::dontSendNotification);
 tfDelaySlider.setValue(engine.tfSettings[juce::jlimit(0,3,tfSelBox.getSelectedId()-1)].delayMs,juce::dontSendNotification);
 backendBox.setSelectedId((int)v.getProperty("backend",4),juce::dontSendNotification);
 rateBox.setSelectedId((int)v.getProperty("rate",2),juce::dontSendNotification);
 bufferBox.setSelectedId((int)v.getProperty("buffer",3),juce::dontSendNotification);
 refreshDevices();
 selectById(inputBox,v.getProperty("inputDeviceId","").toString());
 selectById(outputBox,v.getProperty("outputDeviceId","").toString());
 tfSelBox.setSelectedId(1,juce::dontSendNotification); if(tfSelBox.onChange)tfSelBox.onChange();
 result.setText(loadNotice+juce::String::fromUTF8("Phiên: ")+juce::String((int)v.getProperty("sessionTraces",0))+juce::String::fromUTF8(" trace, lưu ")+v.getProperty("sessionSavedAt","").toString(),juce::dontSendNotification);
 loadingSettings=false;
}
