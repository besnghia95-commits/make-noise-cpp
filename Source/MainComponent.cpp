#include "MainComponent.h"
#include <numeric>
#include <cmath>
static juce::String dbText(float v){return v>1e-6?juce::String(20*std::log10(v),1)+" dBFS":"-inf dBFS";}
MainComponent::MainComponent(){
 title.setText(juce::String::fromUTF8("MAKE NOISE — Giai đoạn 8: Giao Thoa + Chống hú (giữ GĐ1-7)"),juce::dontSendNotification);
 title.setFont(juce::FontOptions(20.0f,juce::Font::bold)); addAndMakeVisible(title);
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
 captureHideButton.onClick=[this]{int idx=captureIdxBox.getSelectedId()-1;if(idx>=0&&idx<(int)capture.histVisible.size()){capture.histVisible[idx]=!capture.histVisible[idx];result.setText("Trace "+juce::String(idx+1)+(capture.histVisible[idx]?juce::String::fromUTF8(" hiện"):juce::String::fromUTF8(" ẩn")),juce::dontSendNotification);saveSettings();repaint();}};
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
 setSize(1180,860);
 refreshDevices(); loadSettings(); updateButtons(); startTimerHz(20);
}
MainComponent::~MainComponent(){saveSettings(); stopTimer(); engine.close();}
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
  status.setText(tfNames[i]+" chon thiet bi khac thiet bi thu dang mo: khac clock, TF khong hop le. Chon lai thiet bi cho "+tfNames[i]+" hoac tat TF nay.",juce::dontSendNotification);return;}
 cfg.sampleRate=rateBox.getText().getIntValue(); cfg.bufferFrames=bufferBox.getText().getIntValue();
 auto r=engine.open(cfg); status.setText(r.wasOk()?engine.status():r.getErrorMessage(),juce::dontSendNotification); updateButtons();
}
void MainComponent::updateButtons(){ if(captureIdxBox.getNumItems()!=(int)capture.history.size()){captureIdxBox.clear(juce::dontSendNotification); for(size_t i=0;i<capture.history.size();++i)captureIdxBox.addItem(juce::String((int)i+1),(int)i+1); if(!capture.history.empty())captureIdxBox.setSelectedId(1,juce::dontSendNotification);}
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
 splLabel.setText("SPL tuong doi (A): "+juce::String(lastFrame.splDbRelative,1)+" dB  RMS "+juce::String(lastFrame.rmsDbfs,1)+" dBFS (chua calibrator, Cal Offset 0)",juce::dontSendNotification);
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
 auto area=getLocalBounds().reduced(16); title.setBounds(area.removeFromTop(34));
 auto row=area.removeFromTop(36); backendBox.setBounds(row.removeFromLeft(190)); row.removeFromLeft(8);
 rateBox.setBounds(row.removeFromLeft(130)); row.removeFromLeft(8); bufferBox.setBounds(row.removeFromLeft(110));
 row.removeFromLeft(8); refreshButton.setBounds(row.removeFromLeft(170));
 area.removeFromTop(8); inputBox.setBounds(area.removeFromTop(36)); area.removeFromTop(8);
 outputBox.setBounds(area.removeFromTop(36)); area.removeFromTop(10);
 row=area.removeFromTop(40);
 for(auto*b:{&openButton,&startButton,&stopButton,&pinkButton}){b->setBounds(row.removeFromLeft(190));row.removeFromLeft(8);}
 area.removeFromTop(8); row=area.removeFromTop(40);
 pink24Button.setBounds(row.removeFromLeft(340)); row.removeFromLeft(8); analyzeButton.setBounds(row.removeFromLeft(200)); row.removeFromLeft(8); goldenButton.setBounds(row.removeFromLeft(170));
 area.removeFromTop(8); row=area.removeFromTop(36);
 octBox.setBounds(row.removeFromLeft(140)); row.removeFromLeft(8);
 peakResetButton.setBounds(row.removeFromLeft(130)); row.removeFromLeft(8);
 cursorLabel.setBounds(row.removeFromLeft(420)); splLabel.setBounds(row);
 area.removeFromTop(8); status.setBounds(area.removeFromTop(26));
 rtaArea=area.removeFromTop(84); area.removeFromTop(8);
 spectroArea=area.removeFromTop(56); area.removeFromTop(8);
 row=area.removeFromTop(36); genBox.setBounds(row.removeFromLeft(220));row.removeFromLeft(8);
 polarityButton.setBounds(row.removeFromLeft(170));row.removeFromLeft(8);autoPeqButton.setBounds(row.removeFromLeft(110));row.removeFromLeft(8);subBox.setBounds(row.removeFromLeft(90));row.removeFromLeft(8);subMapButton.setBounds(row.removeFromLeft(170));row.removeFromLeft(8);giaoThoaButton.setBounds(row.removeFromLeft(190));row.removeFromLeft(8);genLabel.setBounds(row);
 area.removeFromTop(6); scopeArea=area.removeFromTop(56); area.removeFromTop(6);
 row=area.removeFromTop(36); findDelayButton.setBounds(row.removeFromLeft(170));row.removeFromLeft(8);
 captureTFButton.setBounds(row.removeFromLeft(130));row.removeFromLeft(8);engineBox.setBounds(row.removeFromLeft(130));row.removeFromLeft(8);captureAllButton.setBounds(row.removeFromLeft(150));row.removeFromLeft(8);tfSelBox.setBounds(row.removeFromLeft(110));row.removeFromLeft(8);tfAvgBox.setBounds(row.removeFromLeft(90));row.removeFromLeft(8);tfEnableButton.setBounds(row.removeFromLeft(90));row.removeFromLeft(8);tfLabel.setBounds(row);
 area.removeFromTop(6); row=area.removeFromTop(36);
 tfDelayBox.setBounds(row.removeFromLeft(90)); tfDelaySlider.setBounds(row.removeFromLeft(110)); tfNameEditor.setBounds(row.removeFromLeft(60)); specNameEditor.setBounds(row.removeFromLeft(70)); tfColorBox.setBounds(row.removeFromLeft(70)); captureClearButton.setBounds(row.removeFromLeft(80)); captureLastButton.setBounds(row.removeFromLeft(90)); captureIdxBox.setBounds(row.removeFromLeft(50)); captureHideButton.setBounds(row.removeFromLeft(80)); specWeightBox.setBounds(row.removeFromLeft(70)); tfOctBox.setBounds(row.removeFromLeft(60)); specChanBox.setBounds(row.removeFromLeft(80)); specAvgBox.setBounds(row.removeFromLeft(70)); fftBox.setBounds(row.removeFromLeft(70)); tfChanBox.setBounds(row.removeFromLeft(90)); tfDeviceBox.setBounds(row);
 area.removeFromTop(8); tfArea=area.removeFromTop(84); area.removeFromTop(8);
 result.setBounds(area.removeFromBottom(28));
}
void MainComponent::paint(juce::Graphics& g){
 g.fillAll(juce::Colour(0xff101820)); g.setColour(juce::Colours::white);
 // RTA cot xanh + Peak vàng, thang -12..-96 dBFS, truc log 20Hz-20kHz
 g.setColour(juce::Colour(0xff0a0f14)); g.fillRect(rtaArea); g.fillRect(spectroArea); {int si=juce::jlimit(0,engineCount-1,tfSelBox.getSelectedId()-1); g.setColour(juce::Colours::orange); g.drawText(engine.tfSettings[si].specName+" FFT"+juce::String(engine.tfSettings[si].specFft),rtaArea.getX()+40,rtaArea.getY()+2,300,18,juce::Justification::centredLeft);}
 g.setColour(juce::Colours::grey); g.drawRect(rtaArea); g.drawRect(spectroArea);
 auto dbToY=[&](double db,juce::Rectangle<int> a){double f=juce::jlimit(0.0,1.0,(-12.0-db)/84.0);return a.getY()+(int)(f*a.getHeight());};
 for(double db:{-12.0,-36.0,-60.0,-96.0}){g.setColour(juce::Colour(0xff263645));g.drawHorizontalLine(dbToY(db,rtaArea),rtaArea.getX(),rtaArea.getRight());
  g.setColour(juce::Colours::grey);g.drawText(juce::String((int)db),rtaArea.getX()+2,dbToY(db,rtaArea)-8,36,14,juce::Justification::centredLeft);}
 if(!lastFrame.bandDb.empty()){
  juce::Colour sc[4]={juce::Colours::limegreen,juce::Colours::orange,juce::Colours::magenta,juce::Colours::white};
  for(int e=0;e<engineCount;++e){auto&fr=specFrames[e]; if(fr.bandDb.empty())continue;
   int n=(int)fr.bandDb.size(); float bw=(float)rtaArea.getWidth()/n;
   float colW=juce::jmax(1.0f,bw/engineCount);
   for(int i=0;i<n;++i){int x=rtaArea.getX()+(int)(i*bw+e*colW);
    int top=dbToY(fr.bandDb[i],rtaArea);
    g.setColour(sc[juce::jlimit(0,3,engine.tfSettings[e].specColor)].withAlpha(e==tfSelBox.getSelectedId()-1?1.0f:0.55f));
    g.fillRect(x,top,juce::jmax(1,(int)colW-1),rtaArea.getBottom()-top);
    if(i<(int)fr.peakDb.size()){g.setColour(juce::Colours::yellow);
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
 g.setColour(juce::Colour(0xff0a0f14)); g.fillRect(scopeArea);
 g.setColour(juce::Colours::grey); g.drawRect(scopeArea);
 auto drawScope=[&](std::vector<float> v,juce::Colour c){if(v.size()<2)return;juce::Path path;
  for(size_t i=0;i<v.size();++i){int x=scopeArea.getX()+(int)(i*scopeArea.getWidth()/v.size());
   int y=scopeArea.getCentreY()-(int)(juce::jlimit(-1.0f,1.0f,v[i])*scopeArea.getHeight()/2);
   if(i==0)path.startNewSubPath((float)x,(float)y);else path.lineTo((float)x,(float)y);}
  g.setColour(c);g.strokePath(path,juce::PathStrokeType(1.2f));};
 auto sp=engine.scopePair(); drawScope(sp.first,juce::Colours::limegreen); drawScope(sp.second,juce::Colours::cyan);
 g.setColour(juce::Colours::white); g.drawText("Oscilloscope Mea/Ref",scopeArea.getX()+6,scopeArea.getY()+4,260,16,juce::Justification::centredLeft);
 // TF Magnitude (xanh, -24..+12dB) + Phase (cyan) + Coherence (do) + Capture (vàng)
 g.setColour(juce::Colour(0xff0a0f14)); g.fillRect(tfArea);
 g.setColour(juce::Colours::grey); g.drawRect(tfArea);
 auto drawTF=[&](const mn::TFFrame& fr,juce::Colour magCol,bool phase){
  if(!fr.valid||fr.centerHz.empty()) return; juce::Path path; bool started=false;
  for(size_t i=0;i<fr.centerHz.size();++i){double f=std::log(fr.centerHz[i]/20.0)/std::log(1000.0);
   int x=tfArea.getX()+(int)(f*tfArea.getWidth());
   double v=phase?fr.phaseDeg[i]/180.0:juce::jlimit(-24.0,12.0,fr.magDb[i]);
   int y=phase?tfArea.getCentreY()-(int)(v*tfArea.getHeight()/2)
              :tfArea.getY()+(int)((12.0-v)/36.0*tfArea.getHeight());
   if(!started){path.startNewSubPath((float)x,(float)y);started=true;}else path.lineTo((float)x,(float)y);}
  g.setColour(magCol); g.strokePath(path,juce::PathStrokeType(1.6f));};
 drawTF(lastTF,juce::Colours::limegreen,false); drawTF(lastTF,juce::Colours::cyan,true);
  {juce::Colour cols[4]={juce::Colours::limegreen,juce::Colours::orange,juce::Colours::magenta,juce::Colours::white};
  for(int i=1;i<engineCount;++i)drawTF(lastTFs[i],cols[i],false);
    for(size_t h=0;h<capture.history.size();++h)if(h>=capture.histVisible.size()||capture.histVisible[h])drawTF(capture.history[h],juce::Colours::yellow.withAlpha(0.35f),false);}
 g.setColour(juce::Colours::white);
 g.drawText(juce::String::fromUTF8("TF Magnitude xanh / Phase cyan / Trace đã chụp vàng"),tfArea.getX()+6,tfArea.getY()+4,420,18,juce::Justification::centredLeft);
 auto& m=engine.meters(); int y=tfArea.getBottom()+6;
 g.setColour(juce::Colours::white);
 g.drawText("In1 RMS "+dbText(m.inRmsL.load())+" Peak "+dbText(m.inPeakL.load())+" | In2 RMS "+dbText(m.inRmsR.load())+" Peak "+dbText(m.inPeakR.load())+" | Out Peak L "+dbText(m.outPeakL.load())+" R "+dbText(m.outPeakR.load())+" | Frames "+juce::String((juce::int64)m.frames.load())+" Xrun "+juce::String((juce::int64)m.xruns.load())+(engine.pinkEnabled()?" Pink "+juce::String(engine.pinkLevelDbfs(),0)+" dBFS":juce::String::fromUTF8(" Pink tắt")),16,y,1140,20,juce::Justification::centredLeft);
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
  engine.tfSettings[i].specColor=tfColors[i];
  if(engine.tfSettings[i].specName.isEmpty())engine.tfSettings[i].specName=tfNames[i]+" Spectrum";}
 capture.readFrom(v);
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
 loadingSettings=false;
}
