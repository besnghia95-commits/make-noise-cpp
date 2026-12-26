#include "GraphPaint.h"
#include "UiTheme.h"
#include "Stage9.h"
#include <chrono>
#include <algorithm>
#include <cmath>

namespace mn::ui {
static juce::String dbText(float v){return v>1e-6?juce::String(20*std::log10(v),1)+" dBFS":"-inf dBFS";}
void paintGraphs(juce::Graphics& g, const GraphPaintState& s){
 g.fillAll(s.lightSkin?juce::Colour(0xffdfe3e6):juce::Colour(0xff1c2022));
 g.setColour(juce::Colour(0xffa5a5a5));g.fillRect(s.menuArea);
 g.setColour(s.lightSkin?juce::Colour(mn::ui::lightTab):juce::Colour(mn::ui::panelTab));g.fillRect(s.tabArea);
 g.setColour(s.lightSkin?juce::Colour(mn::ui::lightDataBar):juce::Colour(mn::ui::dataBar));g.fillRect(s.dataArea);
 g.setColour(s.lightSkin?juce::Colour(mn::ui::lightCtrlBar):juce::Colour(mn::ui::panelDark));g.fillRect(s.ctrlArea);
 g.setColour(s.lightSkin?juce::Colour(mn::ui::lightPanel):juce::Colour(mn::ui::panelDark));g.fillRect(s.commandArea);
 g.setColour(juce::Colours::white);
 // RTA cot xanh + Peak vàng, thang -12..-96 dBFS, truc log 20Hz-20kHz
 g.setColour(juce::Colours::black); g.fillRect(s.rtaArea); g.fillRect(s.spectroArea); {int si=juce::jlimit(0,s.engineCount-1,s.selectedEngine); g.setColour(juce::Colours::orange); g.drawText(s.tfSettings[si].specName+" FFT"+juce::String(s.tfSettings[si].specFft),s.rtaArea.getX()+40,s.rtaArea.getY()+2,300,18,juce::Justification::centredLeft);}
 g.setColour(juce::Colours::white); if(!s.rtaArea.isEmpty())g.drawRect(s.rtaArea,2); if(!s.spectroArea.isEmpty())g.drawRect(s.spectroArea,1);
 auto dbToY=[&](double db,juce::Rectangle<int> a){double f=juce::jlimit(0.0,1.0,(s.dbTop-db)/juce::jmax(1.0,s.dbTop-s.dbBottom));return a.getY()+(int)(f*a.getHeight());};
 for(double db:{s.dbTop,(s.dbTop+s.dbBottom)/2,s.dbBottom}){g.setColour(juce::Colour(0xff263645));g.drawHorizontalLine(dbToY(db,s.rtaArea),s.rtaArea.getX(),s.rtaArea.getRight());
  g.setColour(juce::Colours::grey);g.drawText(juce::String((int)db),s.rtaArea.getX()+2,dbToY(db,s.rtaArea)-8,36,14,juce::Justification::centredLeft);}
 if(!s.lastFrame->bandDb.empty()){
  juce::Colour sc[4]={juce::Colour(0xff009b05),juce::Colours::orange,juce::Colours::magenta,juce::Colours::white};
  for(int e=0;e<s.engineCount;++e){auto&fr=s.specFrames[e]; if(fr.bandDb.empty())continue;
   int n=(int)fr.bandDb.size(); float bw=(float)s.rtaArea.getWidth()/n;
   float colW=juce::jmax(1.0f,bw/s.engineCount);
   for(int i=0;i<n;++i){int x=s.rtaArea.getX()+(int)(i*bw+e*colW);
    int top=dbToY(fr.bandDb[i],s.rtaArea);
    g.setColour(sc[juce::jlimit(0,3,s.tfSettings[e].specColor)].withAlpha(e==s.selectedEngine?1.0f:0.55f));
    g.fillRect(x,top,juce::jmax(1,(int)colW-1),s.rtaArea.getBottom()-top);
    if(s.peakHoldOn&&i<(int)fr.peakDb.size()){g.setColour(juce::Colours::yellow);
     g.fillRect(x,dbToY(fr.peakDb[i],s.rtaArea),juce::jmax(1,(int)colW-1),2);}}}
  g.setColour(juce::Colours::white);
  for(double hz:{100.0,1000.0,10000.0}){double f=std::log(hz/20.0)/std::log(1000.0);
   int x=s.rtaArea.getX()+(int)(f*s.rtaArea.getWidth());
   g.drawText(hz>=1000?juce::String((int)(hz/1000))+"k":juce::String((int)hz),x-14,s.rtaArea.getBottom()-16,28,14,juce::Justification::centred);}
 }
 // Spectrograph: hang moi o duoi, mau theo bien do
 if(!(*s.spectroHistory).empty()){
  int rows=(int)(*s.spectroHistory).size(); float rh=(float)s.spectroArea.getHeight()/120.0f;
  for(int r=0;r<rows;++r){auto& rowv=(*s.spectroHistory)[r]; if(rowv.empty()) continue;
   float bw=(float)s.spectroArea.getWidth()/(int)rowv.size();
   int y=s.spectroArea.getBottom()-(int)((rows-r)*rh);
   for(size_t i=0;i<rowv.size();++i){double f=juce::jlimit(0.0,1.0,(rowv[i]+96.0)/84.0);
    g.setColour(juce::Colour::fromHSV((float)(0.66-0.66*f),0.9f,(float)(0.15+0.85*f),1.0f));
    g.fillRect(s.spectroArea.getX()+(int)(i*bw),y,juce::jmax(1,(int)bw),juce::jmax(1,(int)rh+1));}}
 }
 // Dau chong hu tu dong (v0626-v0629): cot do dung muc that + nhan Hz
 // tren RTA, vach do tren Spectrograph, duong vang dut hom notch DU DOAN
 // (chua ap DSP, khong tu cat audio).
 if(s.feedbackMarks&&!s.feedbackMarks->empty()){
  for(auto& mk:*s.feedbackMarks){
   double f=std::log(mk.hz/20.0)/std::log(1000.0);
   if(f<0||f>1)continue;
   float alpha=(float)juce::jlimit(0.25,1.0,1.0-mk.sinceSeenSec/6.0);
   if(!s.rtaArea.isEmpty()){
    int x=s.rtaArea.getX()+(int)(f*s.rtaArea.getWidth());
    int top=dbToY(mk.levelDb,s.rtaArea);
    g.setColour(juce::Colours::red.withAlpha(alpha));
    g.fillRect(x-3,top,7,s.rtaArea.getBottom()-top);
    g.setFont(juce::FontOptions("Segoe UI",12.0f,juce::Font::bold));
    g.drawText(juce::String(mk.hz,0)+"Hz",x-26,juce::jmax(s.rtaArea.getY()+2,top-16),
               52,14,juce::Justification::centred);
    // Hom notch du doan: Hz/sqrt2 -> Hz (gain) -> Hz*sqrt2, vang dut.
    juce::Path dip;
    auto dipPt=[&](double hz,double db){
     double ff=std::log(hz/20.0)/std::log(1000.0);
     return juce::Point<float>(s.rtaArea.getX()+(float)(ff*s.rtaArea.getWidth()),
                               (float)dbToY(db,s.rtaArea));};
    dip.startNewSubPath(dipPt(mk.hz/std::sqrt(2.0),mk.levelDb));
    dip.lineTo(dipPt(mk.hz,mk.levelDb+mk.notchGainDb));
    dip.lineTo(dipPt(mk.hz*std::sqrt(2.0),mk.levelDb));
    juce::Path dashed;
    float dashLens[2]={5.0f,4.0f};
    juce::PathStrokeType(1.6f).createDashedStroke(dashed,dip,dashLens,2);
    g.setColour(juce::Colours::yellow.withAlpha(alpha));
    g.fillPath(dashed);}
   if(!s.spectroArea.isEmpty()){
    int x=s.spectroArea.getX()+(int)(f*s.spectroArea.getWidth());
    g.setColour(juce::Colours::red.withAlpha(alpha));
    g.drawVerticalLine(x,s.spectroArea.getY(),s.spectroArea.getBottom());
    g.setFont(juce::FontOptions("Segoe UI",11.0f,juce::Font::bold));
    g.drawText(juce::String(mk.hz,0)+"Hz",x-26,s.spectroArea.getY()+2,
               52,14,juce::Justification::centred);}}}
 // Oscilloscope Mea xanh / Ref cyan
 g.setColour(juce::Colours::black); g.fillRect(s.scopeArea);
 g.setColour(juce::Colours::grey); g.drawRect(s.scopeArea);
 auto drawScope=[&](std::vector<float> v,juce::Colour c){if(v.size()<2)return;juce::Path path;
  for(size_t i=0;i<v.size();++i){int x=s.scopeArea.getX()+(int)(i*s.scopeArea.getWidth()/v.size());
   int y=s.scopeArea.getCentreY()-(int)(juce::jlimit(-1.0f,1.0f,(float)(v[i]/juce::jmax(0.01,s.scopeVolt)))*s.scopeArea.getHeight()/2);
   if(i==0)path.startNewSubPath((float)x,(float)y);else path.lineTo((float)x,(float)y);}
  g.setColour(c);g.strokePath(path,juce::PathStrokeType(1.2f));};
 auto& sp=s.scope; drawScope(sp.first,juce::Colours::limegreen); drawScope(sp.second,juce::Colours::cyan);
 g.setColour(juce::Colours::white); if(!s.scopeArea.isEmpty())g.drawText("Oscilloscope Mea/Ref",s.scopeArea.getX()+6,s.scopeArea.getY()+4,260,16,juce::Justification::centredLeft);
 // TF Magnitude (xanh, -24..+12dB) + Phase (cyan) + Coherence (do) + Capture (vàng)
 g.setColour(juce::Colours::black); g.fillRect(s.tfArea);
 g.setColour(juce::Colours::grey); g.drawRect(s.tfArea);
 auto drawTF=[&](const mn::TFFrame& fr,juce::Colour magCol,bool phase){
  if(!fr.valid||fr.centerHz.empty()) return; juce::Path path; bool started=false;
  // Giai doan 9: Coherence blanking an diem duoi nguong (dut doan),
  // Phase unwrap thang tu dong theo min/max unwrap.
  auto blank=mn::coherenceBlankMask(fr,s.cohBlankThr);
  std::vector<double> unw;
  double unwLo=0,unwHi=1;
  if(phase&&s.showUnwrap){unw=mn::unwrapPhaseDeg(fr);
   if(!unw.empty()){unwLo=*std::min_element(unw.begin(),unw.end());
    unwHi=*std::max_element(unw.begin(),unw.end());
    if(unwHi-unwLo<90){unwHi+=45;unwLo-=45;}}}
  for(size_t i=0;i<fr.centerHz.size();++i){
   if(i<blank.size()&&blank[i]){started=false;continue;}
   double f=std::log(fr.centerHz[i]/20.0)/std::log(1000.0);
   int x=s.tfArea.getX()+(int)(f*s.tfArea.getWidth());
   double v=phase?fr.phaseDeg[i]/180.0:juce::jlimit(-24.0,12.0,fr.magDb[i]+s.traceDbOffset[juce::jlimit(0,3,s.selectedEngine)]);
   int y=phase?(s.showUnwrap&&i<unw.size()
        ?s.tfArea.getY()+(int)((unwHi-unw[i])/(unwHi-unwLo)*s.tfArea.getHeight())
        :s.tfArea.getCentreY()-(int)(v*s.tfArea.getHeight()/2))
              :s.tfArea.getY()+(int)((12.0-v)/36.0*s.tfArea.getHeight());
   if(!started){path.startNewSubPath((float)x,(float)y);started=true;}else path.lineTo((float)x,(float)y);}
  g.setColour(magCol); g.strokePath(path,juce::PathStrokeType(1.6f));};
 drawTF(*s.lastTF,juce::Colours::limegreen,false); drawTF(*s.lastTF,juce::Colours::cyan,true);
  {juce::Colour cols[4]={juce::Colours::limegreen,juce::Colours::orange,juce::Colours::magenta,juce::Colours::white};
  for(int i=1;i<s.engineCount;++i)drawTF(s.lastTFs[i],cols[i],false);
    for(size_t h=0;h<s.capture->history.size();++h)if(h>=s.capture->histVisible.size()||s.capture->histVisible[h])drawTF(s.capture->history[h],juce::Colours::yellow.withAlpha(0.35f),false);}
 g.setColour(juce::Colours::white);
 if(!s.tfArea.isEmpty())g.drawText(juce::String::fromUTF8("TF Magnitude xanh / Phase cyan / Trace đã chụp vàng"),s.tfArea.getX()+6,s.tfArea.getY()+4,420,18,juce::Justification::centredLeft);
 // Giai doan 9: Group Delay vang (thang -10..+20ms) + MTW magenta.
 if(s.showGroupDelay&&s.lastTF->valid&&!s.tfArea.isEmpty()){
  auto gd=mn::groupDelayMs(*s.lastTF);
  auto blank=mn::coherenceBlankMask(*s.lastTF,s.cohBlankThr);
  juce::Path path;bool started=false;
  for(size_t i=0;i<gd.size()&&i<s.lastTF->centerHz.size();++i){
   if(i<blank.size()&&blank[i]){started=false;continue;}
   double f=std::log(s.lastTF->centerHz[i]/20.0)/std::log(1000.0);
   int x=s.tfArea.getX()+(int)(f*s.tfArea.getWidth());
   double v=juce::jlimit(-10.0,20.0,gd[i]);
   int y=s.tfArea.getY()+(int)((20.0-v)/30.0*s.tfArea.getHeight());
   if(!started){path.startNewSubPath((float)x,(float)y);started=true;}
   else path.lineTo((float)x,(float)y);}
  g.setColour(juce::Colours::yellow);g.strokePath(path,juce::PathStrokeType(1.6f));
  g.drawText("Group Delay (ms, -10..+20)",s.tfArea.getX()+6,s.tfArea.getY()+22,260,16,juce::Justification::centredLeft);}
 if(s.mtwHz&&s.mtwDb&&!s.mtwHz->empty()&&!s.tfArea.isEmpty()){
  juce::Path path;bool started=false;
  for(size_t i=0;i<s.mtwHz->size()&&i<s.mtwDb->size();++i){
   double f=std::log((*s.mtwHz)[i]/20.0)/std::log(1000.0);
   int x=s.tfArea.getX()+(int)(f*s.tfArea.getWidth());
   double v=juce::jlimit(-24.0,12.0,(*s.mtwDb)[i]);
   int y=s.tfArea.getY()+(int)((12.0-v)/36.0*s.tfArea.getHeight());
   if(!started){path.startNewSubPath((float)x,(float)y);started=true;}
   else path.lineTo((float)x,(float)y);}
  g.setColour(juce::Colours::magenta);g.strokePath(path,juce::PathStrokeType(1.8f));
  g.drawText("MTW",s.tfArea.getRight()-52,s.tfArea.getY()+22,46,16,juce::Justification::centredRight);}
 if(s.cohBlankThr>0&&!s.tfArea.isEmpty()){
  g.setColour(juce::Colours::orange);
  g.drawText(juce::String::fromUTF8("Coherence blanking <")
   +juce::String(s.cohBlankThr*100,0)+"%",
   s.tfArea.getRight()-210,s.tfArea.getY()+4,204,16,juce::Justification::centredRight);}
 // Logo MAKE NOISE V song bien ve vector goc phai thanh tab (Giai doan 9).
 if(!s.tabArea.isEmpty()){
  auto geo=mn::logoGeometry();
  auto box=juce::Rectangle<float>((float)s.tabArea.getRight()-34,
      (float)s.tabArea.getY()+2,30.0f,(float)s.tabArea.getHeight()-4);
  auto pt=[&](std::pair<double,double> p){
   return juce::Point<float>(box.getX()+(float)p.first*box.getWidth(),
                             box.getY()+(float)p.second*box.getHeight());};
  juce::Path vPath,wPath;
  for(size_t i=0;i<geo.vStroke.size();++i){
   if(i==0)vPath.startNewSubPath(pt(geo.vStroke[i]));
   else vPath.lineTo(pt(geo.vStroke[i]));}
  for(size_t i=0;i<geo.wave.size();++i){
   if(i==0)wPath.startNewSubPath(pt(geo.wave[i]));
   else wPath.lineTo(pt(geo.wave[i]));}
  g.setColour(juce::Colour(0xff00b7c8));
  g.strokePath(vPath,juce::PathStrokeType(2.6f,juce::PathStrokeType::curved,
                                          juce::PathStrokeType::rounded));
  g.setColour(juce::Colour(0xffff8a00));
  g.strokePath(wPath,juce::PathStrokeType(1.8f));}
 if(s.mode!=0){auto ga=s.centreArea.reduced(5,40);ga.removeFromBottom(56);
  g.setColour(juce::Colours::black);g.fillRect(ga);g.setColour(juce::Colours::white);g.drawRect(ga,2);
  if(s.mode==1){g.drawText(juce::String::fromUTF8("Impulse Response (suy từ TF hiện tại, trục thời gian ms, 0 ở vạch vàng)"),ga.getX()+8,ga.getY()+6,ga.getWidth()-16,20,juce::Justification::centredLeft);
   if((*s.irCache).empty())g.drawText(juce::String::fromUTF8("Chưa có TF hợp lệ — chạy đo TF trước, không bịa số"),ga,juce::Justification::centred);
   else{double mx=0.001;for(double v:(*s.irCache))mx=juce::jmax(mx,std::abs(v));
    int zx=ga.getX()+(int)(64.0/512*ga.getWidth());g.setColour(juce::Colours::yellow);g.drawVerticalLine(zx,ga.getY(),ga.getBottom());
    juce::Path path;for(size_t i=0;i<(*s.irCache).size();++i){int x=ga.getX()+(int)(i*ga.getWidth()/(*s.irCache).size());
     int yy=ga.getCentreY()-(int)((*s.irCache)[i]/mx*ga.getHeight()*0.42);
     if(i==0)path.startNewSubPath((float)x,(float)yy);else path.lineTo((float)x,(float)yy);}
    g.setColour(juce::Colour(0xff009b05));g.strokePath(path,juce::PathStrokeType(1.4f));
    g.setColour(juce::Colours::white);
    for(double ms:{-1.0,0.0,2.0,5.0,9.0}){int x=ga.getX()+(int)((64+ms*48)/512*ga.getWidth());
     g.drawText(juce::String(ms,0)+"ms",x-16,ga.getBottom()-18,32,14,juce::Justification::centred);}}}
  else{auto splFor=[&](int w){double e=0;int sel2=juce::jlimit(0,3,s.selectedEngine);
     int cur=s.tfSettings[sel2].specWeight;
     for(size_t i=0;i<s.lastFrame->bandDb.size();++i){double hz=s.lastFrame->centerHz[i];
      double off=(w==1?mn::SpectrumEngine::aWeightDb(hz):(w==2?mn::SpectrumEngine::cWeightDb(hz):0))
                -(cur==1?mn::SpectrumEngine::aWeightDb(hz):(cur==2?mn::SpectrumEngine::cWeightDb(hz):0));
      e+=std::pow(10.0,(s.lastFrame->bandDb[i]+off)/10.0);}
     return e>0?10*std::log10(e):-120.0;};
   double leq=s.splLeqCount?10*std::log10(s.splLeqEnergy/s.splLeqCount):-120;
   g.setColour(juce::Colours::orange);g.setFont(juce::FontOptions("Segoe UI",54.0f,juce::Font::bold));
   g.drawText("A "+juce::String(splFor(1),1)+" dB",ga.getX()+20,ga.getY()+30,ga.getWidth()-40,70,juce::Justification::centredLeft);
   g.setFont(juce::FontOptions("Segoe UI",40.0f,juce::Font::bold));g.setColour(juce::Colours::white);
   g.drawText("C "+juce::String(splFor(2),1)+" dB    Z "+juce::String(splFor(0),1)+" dB",ga.getX()+20,ga.getY()+120,ga.getWidth()-40,56,juce::Justification::centredLeft);
   g.setFont(juce::FontOptions("Segoe UI",22.0f,juce::Font::plain));
   g.drawText("LAeq "+juce::String(leq,1)+" dB    Peak A "+juce::String(s.splPeakA,1)+" dB",ga.getX()+20,ga.getY()+200,ga.getWidth()-40,34,juce::Justification::centredLeft);
   g.drawText(juce::String::fromUTF8("SPL tương đối — chưa calibrator, Cal Offset 0"),ga.getX()+20,ga.getBottom()-40,ga.getWidth()-40,26,juce::Justification::centredLeft);}}
 if(s.lockedCursor){auto a=!s.rtaArea.isEmpty()?s.rtaArea:s.tfArea;
  if(!a.isEmpty()){double f=std::log(s.lockedHz/s.fMin)/std::log(s.fMax/s.fMin);
   int x=a.getX()+(int)(juce::jlimit(0.0,1.0,f)*a.getWidth());
   g.setColour(juce::Colours::magenta);g.drawVerticalLine(x,a.getY(),a.getBottom());
   g.drawText(juce::String(s.lockedHz,0)+" Hz",x+3,a.getY()+20,80,16,juce::Justification::centredLeft);}}
  if(s.showMeters){
 // Meter 2 dong rut gon (run98): dong 1 In1/In2, dong 2 Out/Frames/Xrun/Pink.
 int y=s.resultY-40; int mw=juce::jmax(100,s.centreArea.getWidth()-12);
 g.setColour(s.lightSkin?juce::Colour(mn::ui::lightText):juce::Colours::white);
 g.setFont(juce::FontOptions("Segoe UI",12.0f,juce::Font::plain));
 g.drawText("In1 RMS "+dbText(s.inRmsL)+"  Peak "+dbText(s.inPeakL)
   +"   |   In2 RMS "+dbText(s.inRmsR)+"  Peak "+dbText(s.inPeakR),
   s.centreArea.getX()+6,y,mw,18,juce::Justification::centredLeft);
 g.drawText("Out Peak L "+dbText(s.outPeakL)+"  R "+dbText(s.outPeakR)
   +"   |   Frames "+juce::String((juce::int64)s.frames)
   +"  Xrun "+juce::String((juce::int64)s.xruns)
   +(s.pinkOn?"  Pink "+juce::String(s.pinkDb,0)+" dBFS"
                         :juce::String::fromUTF8("  Pink tắt")),
   s.centreArea.getX()+6,y+18,mw,18,juce::Justification::centredLeft);}
}

bool graphPaintPerfSelfTest(juce::String& log) {
    using Clock = std::chrono::steady_clock;
    // Du lieu tong hop (khong phai du lieu do): 61 dai RTA, Spectrograph
    // 120 hang, TF 61 diem, 4 engine, 8 trace lich su, scope 1024 mau.
    SpectrumFrame frame; frame.valid = true;
    TFFrame tf; tf.valid = true;
    for (int i = 0; i < 61; ++i) {
        double hz = 20.0 * std::pow(1000.0, i / 60.0);
        double db = -30.0 - 25.0 * std::abs(std::sin(i * 0.35));
        frame.centerHz.push_back(hz); frame.bandDb.push_back(db); frame.peakDb.push_back(db + 4);
        tf.centerHz.push_back(hz); tf.magDb.push_back(6.0 * std::sin(i * 0.3));
        tf.phaseDeg.push_back(120.0 * std::sin(i * 0.2)); tf.coherence.push_back(0.95);
    }
    SpectrumFrame specFrames[4]; TFFrame lastTFs[4];
    AudioEngine::TFSettings tfSettings[4];
    for (int e = 0; e < 4; ++e) {
        specFrames[e] = frame; lastTFs[e] = tf;
        tfSettings[e].specName = "TF" + juce::String(e + 1) + " Spectrum";
        tfSettings[e].specColor = e; tfSettings[e].specFft = 8192;
    }
    CaptureStore capture;
    for (int h = 0; h < 8; ++h) capture.addToHistory(tf, "Trace " + juce::String(h));
    std::vector<std::vector<double>> spectro(120, frame.bandDb);
    std::vector<double> ir(512, 0.0); ir[64] = 1.0; ir[80] = -0.4;
    std::vector<float> scope(1024);
    for (int i = 0; i < 1024; ++i) scope[(size_t)i] = 0.5f * (float)std::sin(i * 0.05);

    GraphPaintState s;
    s.engineCount = 4; s.selectedEngine = 0; s.showMeters = true;
    s.menuArea = {0, 0, 1000, 22}; s.tabArea = {0, 22, 1000, 29};
    s.dataArea = {0, 51, 160, 631}; s.ctrlArea = {840, 51, 160, 631};
    s.centreArea = {160, 51, 680, 631}; s.commandArea = {0, 682, 1000, 38};
    s.rtaArea = {165, 90, 670, 380}; s.spectroArea = {165, 476, 670, 150};
    s.scopeArea = {165, 90, 670, 170}; s.tfArea = {165, 266, 670, 360};
    s.resultY = 660;
    s.lastFrame = &frame; s.specFrames = specFrames;
    s.lastTF = &tf; s.lastTFs = lastTFs; s.capture = &capture;
    s.spectroHistory = &spectro; s.irCache = &ir; s.tfSettings = tfSettings;
    s.scope = {scope, scope};
    s.splLeqEnergy = 1.0; s.splLeqCount = 10; s.splPeakA = -20;

    // Paint that vao anh offscreen: 3 man (Spectrum/TF/Impulse+SPL gop mode)
    // x 20 lan, anh 1000x720 RGB. Kiem tra anh khong trang/1 mau.
    juce::Image img(juce::Image::RGB, 1000, 720, true);
    auto paintOnce = [&](int mode, bool tfView) {
        GraphPaintState st = s; st.mode = mode;
        if (!tfView) { st.scopeArea = {}; st.tfArea = {}; }
        else { st.rtaArea = {}; st.spectroArea = {}; }
        juce::Graphics g(img);
        paintGraphs(g, st);
    };
    paintOnce(0, false); // lam nong font/cache
    auto t0 = Clock::now();
    for (int i = 0; i < 20; ++i) paintOnce(0, false);
    double paintSpecMs = std::chrono::duration<double, std::milli>(Clock::now() - t0).count() / 20.0;
    t0 = Clock::now();
    for (int i = 0; i < 20; ++i) paintOnce(0, true);
    double paintTfMs = std::chrono::duration<double, std::milli>(Clock::now() - t0).count() / 20.0;
    t0 = Clock::now();
    for (int i = 0; i < 10; ++i) { paintOnce(1, true); paintOnce(2, false); }
    double paintModeMs = std::chrono::duration<double, std::milli>(Clock::now() - t0).count() / 20.0;
    int distinct = 0; uint32_t seen[64]{}; int seenN = 0;
    {
        juce::Image::BitmapData bd(img, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < 720; y += 16)
            for (int x = 0; x < 1000; x += 16) {
                uint32_t px = bd.getPixelColour(x, y).getARGB();
                bool found = false;
                for (int k = 0; k < seenN; ++k) if (seen[k] == px) found = true;
                if (!found && seenN < 64) { seen[seenN++] = px; ++distinct; }
            }
    }
    double paintMs = juce::jmax(paintSpecMs, paintTfMs);
    log += "PERF Paint offscreen 1000x720 Spectrum (RTA+Spectrograph, du lieu tong hop): "
         + juce::String(paintSpecMs, 2) + " ms/lan, FPS paint="
         + juce::String(paintSpecMs > 0 ? 1000.0 / paintSpecMs : 0, 1) + "\n";
    log += "PERF Paint offscreen 1000x720 TF (Scope+TF+8 trace): "
         + juce::String(paintTfMs, 2) + " ms/lan, FPS paint="
         + juce::String(paintTfMs > 0 ? 1000.0 / paintTfMs : 0, 1) + "\n";
    log += "PERF Paint offscreen Impulse/SPL: " + juce::String(paintModeMs, 2) + " ms/lan\n";
    log += "PERF Paint anh offscreen mau phan biet mau (buoc 16px): " + juce::String(distinct) + "\n";
    bool ok = std::isfinite(paintMs) && paintMs > 0 && paintMs < 1000.0 && distinct > 4;
    log += juce::String(ok ? "PASS " : "FAIL ")
         + juce::String::fromUTF8("repaint paint thật vào ảnh offscreen, ảnh không trắng") + "\n";

    // Tai CPU compute lap: Spectrum+TF lien tuc 50 khung, quy ra % 1 loi
    // CPU o nhip UI 20Hz (compute hien tren UI thread).
    SpectrumEngine spec; spec.prepare(48000);
    TFEngine tfEng; tfEng.prepare(48000);
    std::vector<float> sine(48000);
    for (int i = 0; i < 48000; ++i)
        sine[(size_t)i] = 0.1f * (float)std::sin(2.0 * juce::MathConstants<double>::pi * 1000.0 * i / 48000.0);
    spec.push(sine.data(), 48000); tfEng.push(sine.data(), sine.data(), 48000);
    t0 = Clock::now();
    double sink = 0;
    for (int i = 0; i < 50; ++i) {
        auto sf = spec.compute(6, 8192);
        auto tfr = tfEng.compute(6, 0.0, 16);
        if (!sf.bandDb.empty()) sink += sf.bandDb[0];
        if (!tfr.magDb.empty()) sink += tfr.magDb[0];
    }
    double computeMs = std::chrono::duration<double, std::milli>(Clock::now() - t0).count() / 50.0;
    double cpuPctOneCore = (computeMs + paintMs) * 20.0 / 10.0; // ms/s -> %
    log += "PERF CPU tai compute lap Spectrum+TF 50 khung: " + juce::String(computeMs, 2)
         + " ms/khung; compute+paint=" + juce::String(computeMs + paintMs, 2)
         + " ms/khung, tai uoc luong o 20Hz=" + juce::String(cpuPctOneCore, 1)
         + "% mot loi CPU (sink=" + juce::String(sink, 1) + ")\n";
    bool cpuOk = std::isfinite(computeMs) && computeMs > 0 && computeMs < 1000.0;
    log += juce::String(cpuOk ? "PASS " : "FAIL ")
         + juce::String::fromUTF8("tải CPU compute lặp đo được") + "\n";

    // Display latency UOC LUONG, khong do that: cho timer 20Hz trung binh
    // 25ms + compute + paint + buffer gia dinh 512 mau/48000Hz=10.67ms.
    // Chua gom compositor Windows/man hinh/driver that; may that test cuoi.
    double latencyEst = 25.0 + computeMs + paintMs + 512.0 / 48.0;
    log += "PERF Display latency UOC LUONG (khong do man hinh that): "
         + juce::String(latencyEst, 1) + " ms = cho timer 20Hz TB 25 + compute "
         + juce::String(computeMs, 2) + " + paint " + juce::String(paintMs, 2)
         + " + buffer gia dinh 512/48000=10.67; chua gom compositor/man hinh/driver\n";
    bool latOk = std::isfinite(latencyEst) && latencyEst > 25.0 && latencyEst < 5000.0;
    log += juce::String(latOk ? "PASS " : "FAIL ")
         + juce::String::fromUTF8("display latency ước lượng có ghi giả định") + "\n";
    return ok && cpuOk && latOk;
}
} // namespace mn::ui
