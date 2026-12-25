#include "MainComponent.h"
#include <cmath>
static juce::String dbText(float v){return v>1e-6?juce::String(20*std::log10(v),1)+" dBFS":"-inf dBFS";}
MainComponent::MainComponent(){
 title.setText("MAKE NOISE — Giai đoạn 1: Thiết bị + Meter + Pink + Loopback",juce::dontSendNotification);
 title.setFont(juce::FontOptions(20.0f,juce::Font::bold)); addAndMakeVisible(title);
 for(auto* c:{(juce::Component*)&backendBox,(juce::Component*)&inputBox,(juce::Component*)&outputBox,
              (juce::Component*)&rateBox,(juce::Component*)&bufferBox,(juce::Component*)&refreshButton,
              (juce::Component*)&openButton,(juce::Component*)&startButton,(juce::Component*)&stopButton,
              (juce::Component*)&pinkButton,(juce::Component*)&pink24Button,(juce::Component*)&analyzeButton,(juce::Component*)&goldenButton,
              (juce::Component*)&status,(juce::Component*)&result}) addAndMakeVisible(c);
 backendBox.addItemList({"WinMM","WASAPI Shared","WASAPI Exclusive","ASIO"},1); backendBox.setSelectedId(4);
 rateBox.addItemList({"44100 Hz","48000 Hz","96000 Hz"},1); rateBox.setSelectedId(2);
 bufferBox.addItemList({"128","256","512","1024"},1); bufferBox.setSelectedId(3);
 status.setText("Chưa mở thiết bị. Pink không tự phát.",juce::dontSendNotification);
 result.setText("Loopback: Out L -> In1 Mea, Out R -> In2 Ref. Ngắt loa trước Pink -24 dBFS.",juce::dontSendNotification);
 result.setJustificationType(juce::Justification::centredLeft);
 refreshButton.onClick=[this]{refreshDevices();};
 backendBox.onChange=[this]{refreshDevices();};
 openButton.onClick=[this]{openSelected();};
 startButton.onClick=[this]{auto r=engine.start(); status.setText(r.wasOk()?engine.status():r.getErrorMessage(),juce::dontSendNotification); updateButtons();};
 stopButton.onClick=[this]{engine.stop(); status.setText(engine.status(),juce::dontSendNotification); updateButtons();};
 pinkButton.onClick=[this]{bool on=!engine.pinkEnabled(); engine.setPinkEnabled(on,-48.0); updateButtons();};
 pink24Button.onClick=[this]{
  auto opts=juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon)
   .withTitle("Cảnh báo mức phát").withMessage("Pink -24 dBFS chỉ dùng loopback khi đã ngắt loa. Tiếp tục?")
   .withButton("Đã ngắt loa, phát").withButton("Hủy");
  juce::AlertWindow::showAsync(opts,[this](int choice){if(choice==1){engine.setPinkEnabled(true,-24.0);updateButtons();}});};
 analyzeButton.onClick=[this]{ if(analyzing.exchange(true)) return; result.setText("Đang phân tích...",juce::dontSendNotification);
  juce::Thread::launch([this]{ auto summary=engine.analyzeLoopback().summary;
   juce::MessageManager::callAsync([this,summary]{analyzing=false;result.setText(summary,juce::dontSendNotification);updateButtons();}); }); };
 goldenButton.onClick=[this]{ if(analyzing.exchange(true)) return; result.setText("Đang chạy golden...",juce::dontSendNotification);
  juce::Thread::launch([this]{ auto summary=engine.goldenSelfTest().summary;
   juce::MessageManager::callAsync([this,summary]{analyzing=false;result.setText(summary,juce::dontSendNotification);updateButtons();}); }); };
 setSize(980,620); setResizeLimits(760,520,1920,1040); // JUCE DIP, scale theo DPI Windows 100/125/150%
 refreshDevices(); updateButtons(); startTimerHz(20);
}
MainComponent::~MainComponent(){stopTimer(); engine.close();}
void MainComponent::refreshDevices(){
 devices=engine.listAllDevices(); inputBox.clear(); outputBox.clear();
 auto wanted=(mn::BackendKind)(backendBox.getSelectedId()-1); int inId=1,outId=1;
 for(size_t i=0;i<devices.size();++i){auto&d=devices[i]; if(d.backend!=wanted) continue;
  if(d.inputChannels>0) inputBox.addItem(d.name+" ("+juce::String(d.inputChannels)+" vào)",(int)i+1);
  if(d.outputChannels>0) outputBox.addItem(d.name+" ("+juce::String(d.outputChannels)+" ra)",(int)i+1);
  if(d.backend==mn::BackendKind::Asio){inputBox.setSelectedId((int)i+1);outputBox.setSelectedId((int)i+1);} }
 if(inputBox.getSelectedId()==0&&inputBox.getNumItems()) inputBox.setSelectedItemIndex(0);
 if(outputBox.getSelectedId()==0&&outputBox.getNumItems()) outputBox.setSelectedItemIndex(0);
 status.setText("Tìm thấy "+juce::String((int)devices.size())+" endpoint/driver. Đường: "+mn::backendName(wanted),juce::dontSendNotification);
}
void MainComponent::openSelected(){
 int inIdx=inputBox.getSelectedId()-1,outIdx=outputBox.getSelectedId()-1;
 if(inIdx<0||outIdx<0||inIdx>=(int)devices.size()||outIdx>=(int)devices.size()){
  status.setText("Chưa chọn đủ thiết bị thu/phát",juce::dontSendNotification);return;}
 mn::StreamConfig cfg; cfg.input=devices[(size_t)inIdx]; cfg.output=devices[(size_t)outIdx];
 cfg.sampleRate=rateBox.getText().getIntValue(); cfg.bufferFrames=bufferBox.getText().getIntValue();
 auto r=engine.open(cfg); status.setText(r.wasOk()?engine.status():r.getErrorMessage(),juce::dontSendNotification); updateButtons();
}
void MainComponent::updateButtons(){
 pinkButton.setButtonText(engine.pinkEnabled()?"Tắt Pink":"Bật Pink -48 dBFS");
 bool running=engine.meters().running.load();
 for(auto*c:{(juce::Component*)&backendBox,(juce::Component*)&inputBox,(juce::Component*)&outputBox,(juce::Component*)&rateBox,(juce::Component*)&bufferBox,(juce::Component*)&refreshButton,(juce::Component*)&openButton})c->setEnabled(!running);
 startButton.setEnabled(!running); stopButton.setEnabled(running);
 pinkButton.setEnabled(running); pink24Button.setEnabled(running); analyzeButton.setEnabled(running&&!analyzing.load()); goldenButton.setEnabled(!analyzing.load());
}
void MainComponent::timerCallback(){updateButtons(); repaint();}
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
 area.removeFromTop(12); status.setBounds(area.removeFromTop(30)); result.setBounds(area.removeFromBottom(64));
}
void MainComponent::paint(juce::Graphics& g){
 g.fillAll(juce::Colour(0xff101820)); g.setColour(juce::Colours::white);
 auto& m=engine.meters(); int y=330;
 auto drawMeter=[&](const juce::String& label,float rms,float peak){
  g.drawText(label+" RMS "+dbText(rms)+"  Peak "+dbText(peak),16,y,520,22,juce::Justification::centredLeft);
  float frac=juce::jlimit(0.0f,1.0f,(20*std::log10(juce::jmax(rms,1e-6f))+60)/60);
  g.setColour(juce::Colour(0xff263645)); g.fillRect(16,y+24,700,14);
  g.setColour(frac>0.92f?juce::Colours::red:juce::Colours::limegreen); g.fillRect(16,y+24,(int)(700*frac),14);
  g.setColour(juce::Colours::white); y+=52;};
 drawMeter("In1 Mea",m.inRmsL.load(),m.inPeakL.load());
 drawMeter("In2 Ref",m.inRmsR.load(),m.inPeakR.load());
 g.drawText("Out Peak L "+dbText(m.outPeakL.load())+"  R "+dbText(m.outPeakR.load())
  +"  Frames "+juce::String((juce::int64)m.frames.load())+"  Xrun "+juce::String((juce::int64)m.xruns.load())
  +(engine.pinkEnabled()?"  Pink "+juce::String(engine.pinkLevelDbfs(),0)+" dBFS":"  Pink tắt"),
  16,y+4,900,24,juce::Justification::centredLeft);
}
