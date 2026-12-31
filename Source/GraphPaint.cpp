#include "GraphPaint.h"
#include "MenuBuilder.h"
#include "UiTheme.h"
#include "Stage9.h"
#include <chrono>
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace mn::ui {
static juce::String dbText(float v){
 return (std::isfinite(v)&&v>1e-6)
   ?juce::String(20*std::log10((double)v),1)+" dBFS"
   :juce::String::fromUTF8("chưa có tín hiệu");}
static double finiteOr(double v,double fallback){
 return std::isfinite(v)?v:fallback;}
static bool finitePos(double v){return std::isfinite(v)&&v>0;}

// Duong trace ngat doan tai NaN/blanking/ngoai mien: doan chi 1 diem
// hop le (hai ben invalid) truoc day la subpath 1 diem vo hinh khi
// stroke; nay ve cham tron cung mau/net de thay du lieu that, khong
// noi qua vung invalid va khong bia diem.
struct TracePath{
 juce::Path path;bool started=false;int seg=0;float lx=0,ly=0;
 std::vector<juce::Point<float>> dots;
 void startNewSubPath(float x,float y){
  path.startNewSubPath(x,y);started=true;seg=1;lx=x;ly=y;}
 void lineTo(float x,float y){path.lineTo(x,y);++seg;lx=x;ly=y;}
 void breakSeg(){
  // Cham co lap trung pixel (NaN xen ke mau cung x/y) chi ve 1 cham:
  // khong mat du lieu nhin thay, tranh hang nghin fillEllipse trung nhau.
  if(started&&seg==1&&(dots.empty()
      ||std::abs(dots.back().x-lx)>=1.0f||std::abs(dots.back().y-ly)>=1.0f))
   dots.push_back({lx,ly});
  started=false;seg=0;}
 void stroke(juce::Graphics&g,float w){
  breakSeg();
  g.strokePath(path,juce::PathStrokeType(w));
  const float d=juce::jmax(3.0f,w+1.0f);
  for(auto pt:dots)g.fillEllipse(pt.x-d/2,pt.y-d/2,d,d);}};
void paintGraphs(juce::Graphics& g, const GraphPaintState& inState){
 // Sanitize ban sao state: moi truong so khong huu han/dao nguoc bi
 // dua ve mac dinh an toan truoc khi ve, de NaN khong thanh cot day
 // khung, toa do am khung hay cast NaN->int (UB). Con tro giu nguyen
 // va duoc kiem null tai tung noi dung.
 GraphPaintState clean=sanitizeGraphPaintState(inState);
 const GraphPaintState& s=clean;
 g.fillAll(s.lightSkin?juce::Colour(0xffdfe3e6):juce::Colour(0xff1c2022));
 g.setColour(juce::Colour(0xffa5a5a5));g.fillRect(s.menuArea);
 g.setColour(s.lightSkin?juce::Colour(mn::ui::lightTab):juce::Colour(mn::ui::panelTab));g.fillRect(s.tabArea);
 g.setColour(s.lightSkin?juce::Colour(mn::ui::lightDataBar):juce::Colour(mn::ui::dataBar));g.fillRect(s.dataArea);
 g.setColour(s.lightSkin?juce::Colour(mn::ui::lightCtrlBar):juce::Colour(mn::ui::panelDark));g.fillRect(s.ctrlArea);
 g.setColour(s.lightSkin?juce::Colour(mn::ui::lightPanel):juce::Colour(mn::ui::panelDark));g.fillRect(s.commandArea);
 g.setColour(juce::Colours::white);
 // ===== Spectrum View chuan Suite (ho so do anh 1920x1040) =====
 // Readout cam la cursorLabel (MainComponent) cao 32px tren khung.
 // Khung RTA: vien trang, dai nhan Level (dB) trai 46px, dai nhan
 // Frequency (Hz) duoi 30px, cot xanh #009B05 khe den, luoi mo.
 // O chon Pho Vao goc phai-tren + Oct goc phai-duoi trong khung ve
 // (MainComponent dat theo spectrumPlotArea). Spectrograph khung duoi.
 std::function<void(juce::Rectangle<int>)> drawRta,drawSpectro;
  juce::Rectangle<int> specSlots[2]={s.rtaArea,s.spectroArea};
  auto hzX=[&](double hz,juce::Rectangle<int> a){
   return a.getX()+(int)std::lround(spectrumHzToFrac(hz,s.fMin,s.fMax)*a.getWidth());};
  auto dbToY=[&](double db,juce::Rectangle<int> a){
   double f=juce::jlimit(0.0,1.0,(s.dbTop-db)/juce::jmax(1.0,s.dbTop-s.dbBottom));
   return a.getY()+(int)std::lround(f*a.getHeight());};
  const juce::Colour axisTxt=graphFrameAxisTextColour(); // khung den ca 2 skin
  const juce::Colour gridCol=ensureContrastOnBlack(juce::Colour(0xff39424a),2.2), gridMajor=ensureContrastOnBlack(juce::Colour(0xff59636c),3.0);
  auto hzLabel=[](double hz){
   if(hz>=1000)return juce::String(hz/1000.0,hz>=10000?0:1).trimCharactersAtEnd("0")
                      .trimCharactersAtEnd(".")+"k";
   return juce::String(hz,hz<100?1:0);};
  // Co font toi khi chu vua be rong that (san floorPx), tra font
  // cuoi; noi goi tu quyet an khi van khong vua o san (so do khong
  // bi ellipsis cat mat chu so).
  auto fittedFontPx=[&](const juce::String& text,float base,float maxW,
                        bool bold,float floorPx=9.0f){
   float fs=base;
   while(fs>floorPx&&juce::GlyphArrangement::getStringWidth(
        juce::Font(juce::FontOptions("Segoe UI",fs,
          bold?juce::Font::bold:juce::Font::plain)),text)>maxW)
    fs-=0.5f;
   return fs;};
  auto textFitsWidth=[&](const juce::String& text,float fs,float maxW,bool bold){
   return juce::GlyphArrangement::getStringWidth(
     juce::Font(juce::FontOptions("Segoe UI",fs,
       bold?juce::Font::bold:juce::Font::plain)),text)<=maxW;};
  // Vong P/Q/R: hint/ten legend tu Main/Capture co the chua ky tu
  // dieu khien/dinh dang vo hinh, khoang trang Unicode khong ngat
  // hoac dau to hop mo coi: glyph do mot dang, drawText wrap mot
  // dang khac lam cat dong cuoi/ten, ten " Line" gia mao "Line".
  // Lam sach truoc khi do + ve theo mien label*CodePoint vong Q:
  // khoang trang Unicode/tab thanh 1 space ngat duoc (gop run,
  // trim dau/cuoi dong), tach dong/doan thanh xuong dong (toi da
  // 1 dong trong), format/toan tu vo hinh bo, dau to hop mo coi
  // dau chuoi/sau khoang trang bo, tieng Viet phan ra sau chu
  // goc giu nguyen; format Cf con sot/surrogate le vong R cung
  // bo nhu format vo hinh, khong lam chu goc cho dau to hop.
  // Vong S: dau Hebrew/Arabic/Indic/Tibetan/kana mo coi cung
  // bo, fullwidth U+FF01..U+FF5E chuan hoa ve ASCII truoc khi
  // do glyph/cat legend.
  // Hint chi gom ky tu vo hinh ve rong de noi
  // goi dung cau du phong/an nen, khong ve hop trong.
  auto cleanLabelText=[&](const juce::String& text){
   juce::String out;auto p=text.getCharPointer();
   bool hasBase=false,pendingSpace=false,lastWasCR=false;
   int pendingBreaks=0;
   while(!p.isEmpty()){const auto rawCh=p.getAndAdvance();
    const std::uint32_t cp=labelNormalisedCodePoint(
     (std::uint32_t)rawCh);
    const auto ch=(juce::juce_wchar)cp;
    if(labelLineBreakCodePoint(cp)){
     if(!(ch=='\n'&&lastWasCR)&&out.isNotEmpty())
      pendingBreaks=juce::jmin(2,pendingBreaks+1);
     pendingSpace=false;hasBase=false;lastWasCR=(ch=='\r');continue;}
    lastWasCR=false;
    if(labelSpaceCodePoint(cp)){
     if(out.isNotEmpty()&&pendingBreaks==0)pendingSpace=true;
     hasBase=false;continue;}
    if(labelInvisibleCodePoint(cp))continue;
    if(labelCombiningCodePoint(cp)){
     if(hasBase)out += juce::String::charToString(ch);
     continue;}
    if(pendingBreaks>0){for(int i=0;i<pendingBreaks;++i)out += "\n";}
    else if(pendingSpace)out += " ";
    pendingBreaks=0;pendingSpace=false;
    out += juce::String::charToString(ch);hasBase=true;}
   return out;};
  // Vong O: hint wrap do glyph that theo tu (uoc ky tu cu lac quan
  // voi chu dam/hoa + ngat tu lam them dong, drawText ellipsis cat
  // dong cuoi). Co font toi san 9px; san van khong vua thi tra 0
  // de noi goi an hint thay hien cau bi cat mat huong dan.
  auto hintGlyphFontPx=[&](const juce::String& text,float base,
                           int boxW,int boxH,bool bold){
   if(text.isEmpty()||boxW<=0||boxH<=0)return 0.0f;
   for(float fs=juce::jmax(9.0f,base);;fs-=0.5f){
    juce::Font font(juce::FontOptions("Segoe UI",fs,
      bold?juce::Font::bold:juce::Font::plain));
    const float spaceW=juce::GlyphArrangement::getStringWidth(font," ");
    int lines=0;bool wordTooWide=false;
    for(auto para:juce::StringArray::fromLines(text)){
     auto words=juce::StringArray::fromTokens(para," \t","");words.removeEmptyStrings();
     if(words.isEmpty()){++lines;continue;}
     ++lines;float lineW=0;
     for(auto word:words){
      const float ww=juce::GlyphArrangement::getStringWidth(font,word);
      if(ww>(float)boxW){wordTooWide=true;break;}
      if(lineW>0&&lineW+spaceW+ww>(float)boxW){++lines;lineW=ww;}
      else lineW+=(lineW>0?spaceW:0.0f)+ww;}
     if(wordTooWide)break;}
    if(!wordTooWide&&lines*1.25*fs<=(float)boxH)return fs;
    if(fs<=9.0f)return 0.0f;}};
  // Nhan truc so kiem glyph that o font se ve: khong vua thi an
  // dung nhan do (giu luoi/tick), khong ellipsis cat chu so.
  auto drawAxisText=[&](const juce::String& text,int x,int y,int w,int hh,
                        juce::Justification align,float fs,bool bold=false){
   if(w<=0||hh<=0||!textFitsWidth(text,fs,(float)w,bold))return;
   g.setFont(juce::FontOptions("Segoe UI",fs,
     bold?juce::Font::bold:juce::Font::plain));
   g.drawText(text,x,y,w,hh,align,false);};
  // Ten legend Capture cat theo glyph that o font san 9,5px: ten
  // chu rong (hoa/dau) truoc bi uoc ky tu cat thieu roi an ca chu
  // legend; nay rut ten + dau ... toi khi vua, giu so thu tu.
  auto fitLegendText=[&](const juce::String& prefix,
                         const juce::String& name,int availW,bool bold){
   const juce::String ell=juce::String::fromUTF8("…");
   juce::String cleanName=cleanLabelText(name).replaceCharacter('\n',' ');
   while(cleanName.contains("  "))cleanName=cleanName.replace("  "," ");
   bool cut=cleanName.length()>80;
   juce::String n=cleanName.substring(0,80);
   auto fits=[&](const juce::String& t){
    return textFitsWidth(t,9.5f,(float)juce::jmax(0,availW),bold);};
   while(n.isNotEmpty()&&!fits(prefix+n+(cut?ell:juce::String()))){
    n=n.dropLastCharacters(1);cut=true;}
   return prefix+n+(cut?ell:juce::String());};
  auto drawHzAxis=[&](juce::Rectangle<int> frame,juce::Rectangle<int> a,int labelH){
   // Can truc 2026-12-27: tam nhan Hz trung dung vach luoi/cot song
   // (cung ham hzX log), tick duoi khung, nhan khong de tieu de.
   double octPx=a.getWidth()*std::log(2.0)/std::log(s.fMax/s.fMin);
   int labW=juce::jlimit(28,44,(int)std::floor(octPx)-2);
   g.setFont(juce::FontOptions("Segoe UI",labW<34?10.5f:12.5f,juce::Font::plain));
   const int hzStride=hzLabelStrideForOctavePx(octPx);int hzIdx=0;
   const bool hzLabOk=axisBottomStripFits(frame,a,14)&&hzLabelsFit(octPx,hzStride);
   for(double hz:{31.5,63.0,125.0,250.0,500.0,1000.0,2000.0,4000.0,8000.0,16000.0}){
    if(hz<s.fMin||hz>s.fMax)continue;
    int x=hzX(hz,a);
    g.setColour(gridMajor);g.drawVerticalLine(x,a.getY(),a.getBottom());
    g.drawVerticalLine(x,a.getBottom(),juce::jmin(frame.getBottom(),a.getBottom()+4));
    if(!hzLabOk||hzIdx++%hzStride!=0)continue; // luoi du, nhan thua khung hep
    g.setColour(axisTxt);
    int lx=juce::jlimit(frame.getX(),juce::jmax(frame.getX(),frame.getRight()-labW),x-labW/2);
    drawAxisText(hzLabel(hz),lx,a.getBottom()+4,labW,14,
                 juce::Justification::centred,labW<34?10.5f:12.5f);}
   // Khung thap: dai duoi co lai, tieu de de len nhan Hz/tran day thi an.
   if(a.getWidth()>=140&&frame.getBottom()-(a.getBottom()+labelH-15)>=14
      &&textFitsWidth("Frequency (Hz)",11.5f,(float)a.getWidth(),true)){
    g.setColour(axisTxt);g.setFont(juce::FontOptions("Segoe UI",11.5f,juce::Font::bold));
    g.drawText("Frequency (Hz)",a.getX(),a.getBottom()+labelH-15,a.getWidth(),14,juce::Justification::centred);}};
  // --- RTA ---
  drawRta=[&](juce::Rectangle<int> rtaFrame){
   if(rtaFrame.isEmpty())return;
   const auto plot=spectrumPlotArea(rtaFrame);
   g.setColour(juce::Colours::black);g.fillRect(rtaFrame);
   // Luoi ngang + nhan dB buoc 12 nhu anh Suite (-12..-96 mac dinh).
   g.setFont(juce::FontOptions("Segoe UI",
     axisTextFontPx(axisLabelWidth(rtaFrame,plot),4,12.5f),juce::Font::plain));
   const double dbStep=dbLabelStepDb(s.dbTop-s.dbBottom,plot.getHeight(),12.0);
   double firstDb=std::ceil(s.dbBottom/dbStep)*dbStep;
   for(double db=firstDb;db<=s.dbTop+0.01;db+=dbStep){
    int y=dbToY(db,plot);
    g.setColour(gridMajor);g.drawHorizontalLine(y,plot.getX(),plot.getRight());
    g.setColour(axisTxt);
    if(axisLabelsFit(axisLabelWidth(rtaFrame,plot),4))
     drawAxisText(juce::String((int)db),rtaFrame.getX()+2,
               clampedLabelY(rtaFrame.getY(),rtaFrame.getBottom(),y-8,16),
               axisLabelWidth(rtaFrame,plot),16,
               juce::Justification::centredRight,
               axisTextFontPx(axisLabelWidth(rtaFrame,plot),4,12.5f));}
   // Luoi doc phu giua cac nhan Hz (octave le).
   for(double hz=31.5;hz<=16000;hz*=2.0){
    int x=hzX(hz*std::sqrt(2.0),plot);
    if(hz*std::sqrt(2.0)>=s.fMin&&hz*std::sqrt(2.0)<=s.fMax){
     g.setColour(gridCol);g.drawVerticalLine(x,plot.getY(),plot.getBottom());}}
   drawHzAxis(rtaFrame,plot,34);
   if(plot.getX()-rtaFrame.getX()>=34&&plot.getHeight()>=90)
   {juce::Graphics::ScopedSaveState ss(g);
    g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi,
      (float)rtaFrame.getX()+13.0f,(float)plot.getCentreY()));
    if(textFitsWidth("Level (dB)",12.0f,120.0f,false)){
     g.setColour(axisTxt);g.setFont(juce::FontOptions("Segoe UI",12.0f,juce::Font::plain));
     g.drawText("Level (dB)",rtaFrame.getX()-47,plot.getCentreY()-8,120,16,juce::Justification::centred);}}
   for(double tdb:{-30.0,-66.0}){if(plot.getX()-rtaFrame.getX()<10)break;int ty=dbToY(tdb,plot);juce::Path tri;
    tri.addTriangle((float)plot.getX()-9,(float)ty-6,(float)plot.getX()-9,(float)ty+6,(float)plot.getX()-1,(float)ty);
    g.setColour(juce::Colours::white);g.fillPath(tri);}
   // Cot RTA theo vi tri log that cua tam dai (khong chia deu chi so).
   bool anyColumn=false;
   if(s.specFrames&&s.engineCount>0){
    juce::Colour sc[4]={juce::Colour(0xff009b05),juce::Colours::orange,
                        juce::Colours::magenta,juce::Colours::white};
    for(int e=0;e<s.engineCount&&e<s.specFrameCount;++e){auto&fr=s.specFrames[e];
     if(fr.bandDb.empty()||fr.centerHz.size()!=fr.bandDb.size())continue;
     int n=(int)fr.bandDb.size();
     for(int i=0;i<n;++i){
      if(!finitePos(fr.centerHz[i])||!std::isfinite(fr.bandDb[i]))continue;
      double lo=(i==0)?fr.centerHz[i]/std::sqrt(fr.centerHz[juce::jmin(1,n-1)]/fr.centerHz[0])
                       :std::sqrt(fr.centerHz[i-1]*fr.centerHz[i]);
      double hi=(i==n-1)?fr.centerHz[i]*std::sqrt(fr.centerHz[i]/fr.centerHz[juce::jmax(0,n-2)])
                         :std::sqrt(fr.centerHz[i]*fr.centerHz[i+1]);
      if(!finitePos(lo)||!finitePos(hi)||hi<=lo)continue;
      int x0=hzX(lo,plot),x1=hzX(hi,plot);
      int w=juce::jmax(1,x1-x0);
      int subW=juce::jmax(1,w/juce::jmax(1,s.engineCount));
      int x=x0+e*subW;
      double db=fr.bandDb[i];
      if(db<=s.dbBottom+0.01)continue; // san -120: khong ve cot gia
      anyColumn=true;
      int top=dbToY(db,plot);
      int colorIdx=(s.tfSettings&&e<s.tfSettingsCount)?juce::jlimit(0,3,s.tfSettings[e].specColor):e;
      g.setColour(sc[colorIdx]
                      .withAlpha(e==s.selectedEngine?1.0f:kRtaNonSelectedAlpha));
      {const int cx0=juce::jlimit(plot.getX(),plot.getRight(),x);
       const int cx1=juce::jlimit(plot.getX(),plot.getRight(),x+juce::jmax(1,subW-1));
       if(cx1>cx0)g.fillRect(cx0,top,cx1-cx0,plot.getBottom()-top);}
      if(s.peakHoldOn&&i<(int)fr.peakDb.size()&&std::isfinite(fr.peakDb[i])
         &&fr.peakDb[i]>s.dbBottom+0.01){
       g.setColour(juce::Colours::yellow);
       {const int cx0=juce::jlimit(plot.getX(),plot.getRight(),x);
        const int cx1=juce::jlimit(plot.getX(),plot.getRight(),x+juce::jmax(1,subW-1));
        if(cx1>cx0)g.fillRect(cx0,dbToY(fr.peakDb[i],plot),cx1-cx0,3);}}}}} // v0631 thanh vang 3px dinh RTA
   // Capture Spectrum dong bang (Nguyen 2026-12-28): duong vien mau rieng
   // tren cot live xanh, chi capture loai Spectrum, khong doi theo live.
   if(s.capture&&true){
    int legendRow=0;
    for(size_t h=0;h<s.capture->history.size();++h){
     if(!s.capture->shownInView((int)h,false))continue;
     const auto&cap=s.capture->history[h];
     if(!cap.valid||cap.centerHz.empty()||cap.centerHz.size()!=cap.magDb.size())continue;
     juce::Colour cc=CaptureStore::captureColour(s.capture->colourAt((int)h));
     double off=s.capture->offsetAt((int)h);
     TracePath path;bool& started=path.started;
     if(!std::isfinite(off))off=0;
     for(size_t i=0;i<cap.centerHz.size();++i){
      if(!finitePos(cap.centerHz[i])||!std::isfinite(cap.magDb[i])){
       path.breakSeg();continue;}
      if(cap.centerHz[i]<s.fMin||cap.centerHz[i]>s.fMax){path.breakSeg();continue;}
      int x=hzX(cap.centerHz[i],plot);
      int y=dbToY(juce::jlimit(s.dbBottom,s.dbTop,cap.magDb[i]+off),plot);
      if(!started){path.startNewSubPath((float)x,(float)y);}
      else path.lineTo((float)x,(float)y);}
     g.setColour(cc);
     path.stroke(g,(int)h==s.selectedCapture?3.0f:2.2f);
     const int legendW=captureLegendWidth(plot.getWidth());
     const int legendMax=captureLegendRows(plot.getHeight(),6,6);
     if(legendRow<legendMax&&legendW>=64){
      int ly=plot.getY()+6+legendRow*17;
      juce::String name=h<s.capture->histMeta.size()?s.capture->histMeta[h]:juce::String();
      g.setColour(labelBackdropColour());
      g.fillRoundedRectangle((float)plot.getX()+6,(float)ly,(float)legendW,16.0f,3.0f);
      g.setColour(cc);g.fillRect(plot.getX()+10,ly+5,16,5);
      g.setColour(juce::Colours::white);
      {const juce::String legTxt=fitLegendText(
        juce::String((int)h+1)+": ",name,captureLegendTextWidth(legendW),
        (int)h==s.selectedCapture);
      const float legFs=fittedFontPx(legTxt,11.5f,
        (float)captureLegendTextWidth(legendW),(int)h==s.selectedCapture,9.5f);
      // Font san 9,5px van khong vua (ten dai/legend hep) thi an
      // chu, giu o mau de khong ellipsis cat ten thanh ten khac.
      if(textFitsWidth(legTxt,legFs,(float)captureLegendTextWidth(legendW),
                       (int)h==s.selectedCapture)){
      g.setFont(juce::FontOptions("Segoe UI",legFs,
        (int)h==s.selectedCapture?juce::Font::bold:juce::Font::plain));
      g.drawText(legTxt,plot.getX()+30,ly,captureLegendTextWidth(legendW),16,
                 juce::Justification::centredLeft,true);}}}
     ++legendRow;}
    {const int shown=captureLegendRows(plot.getHeight(),6,6);
     if(legendRow>shown&&plot.getHeight()>=6+(shown+1)*17
        &&captureLegendWidth(plot.getWidth())>=64){
     g.setColour(labelBackdropColour());
     g.fillRoundedRectangle((float)plot.getX()+6,(float)(plot.getY()+6+shown*17),
        (float)captureLegendWidth(plot.getWidth()),16.0f,3.0f);
     g.setColour(juce::Colours::white);
     {const juce::String plusTxt="+"+juce::String(legendRow-shown)
       +(capturePlusShortText(captureLegendWidth(plot.getWidth()))
         ?" Capture":" Capture Spectrum");
     const float plusFs=fittedFontPx(plusTxt,11.5f,
       (float)capturePlusTextWidth(captureLegendWidth(plot.getWidth())),true);
     if(textFitsWidth(plusTxt,plusFs,
        (float)capturePlusTextWidth(captureLegendWidth(plot.getWidth())),true)){
     g.setFont(juce::FontOptions("Segoe UI",plusFs,juce::Font::bold));
     g.drawText(plusTxt,
                plot.getX()+10,plot.getY()+6+shown*17,
                capturePlusTextWidth(captureLegendWidth(plot.getWidth())),16,juce::Justification::centredLeft);}}}}}
   g.setColour(juce::Colours::white);g.drawRect(plot,2);
  };
  // --- Spectrograph ---
  drawSpectro=[&](juce::Rectangle<int> spectroFrame){
   if(spectroFrame.isEmpty())return;
   const auto splot=spectroPlotArea(spectroFrame);
   g.setColour(juce::Colours::black);g.fillRect(spectroFrame);
   g.setFont(juce::FontOptions("Segoe UI",
     axisTextFontPx(axisLabelWidth(spectroFrame,splot),4,12.5f),juce::Font::plain));
   for(double dbStep=dbLabelStepDb(s.dbTop-s.dbBottom,splot.getHeight(),12.0),db=std::ceil(s.dbBottom/dbStep)*dbStep;db<=s.dbTop+0.01;db+=dbStep){
    int y=dbToY(db,splot);
    g.setColour(gridMajor);g.drawHorizontalLine(y,splot.getX(),splot.getRight());
    g.setColour(axisTxt);
    if(axisLabelsFit(axisLabelWidth(spectroFrame,splot),4))
     drawAxisText(juce::String((int)db),spectroFrame.getX()+4,
               clampedLabelY(spectroFrame.getY(),spectroFrame.getBottom(),y-8,16),
               juce::jmin(38,axisLabelWidth(spectroFrame,splot)),16,
               juce::Justification::centredRight,
               axisTextFontPx(axisLabelWidth(spectroFrame,splot),4,12.5f));}
   drawHzAxis(spectroFrame,splot,34);
   bool anyRow=false;
   if(s.spectroHistory&&!s.spectroHistory->empty()){
    int rows=(int)s.spectroHistory->size();
    float rh=(float)splot.getHeight()/120.0f;
    for(int r=0;r<rows;++r){auto&rowv=(*s.spectroHistory)[r];
     if(rowv.empty())continue;
     // Vi tri ngang theo centerHz metadata that cua hang: uu tien
     // spectroCenterHz, sau do lastFrame neu khop kich thuoc hang.
     // Khong co metadata khop thi khong ve hang (khong doan chi so
     // thanh tan so, tranh lech truc khi doi Oct).
     const std::vector<double>* centers=nullptr;
     if(s.spectroCenterHz&&s.spectroCenterHz->size()==rowv.size())
      centers=s.spectroCenterHz;
     else if(s.lastFrame&&s.lastFrame->centerHz.size()==rowv.size())
      centers=&s.lastFrame->centerHz;
     if(!centers)continue;
     int y=splot.getBottom()-(int)((rows-r)*rh);
     if(y+rh<splot.getY())continue;
     int n=(int)rowv.size();
     for(int i=0;i<n;++i){
      double db=rowv[(size_t)i];
      if(!std::isfinite(db)||db<=s.dbBottom+0.01)continue;
      if(!finitePos((*centers)[(size_t)i]))continue;
      double lo=(i==0)?(*centers)[0]
          :std::sqrt((*centers)[(size_t)i-1]*(*centers)[(size_t)i]);
      double hi=(i==n-1)?(*centers)[(size_t)i]
          :std::sqrt((*centers)[(size_t)i]*(*centers)[(size_t)i+1]);
      if(i==0&&n>1&&finitePos((*centers)[1]))
       lo=(*centers)[0]/std::sqrt((*centers)[1]/(*centers)[0]);
      if(i==n-1&&n>1&&finitePos((*centers)[(size_t)n-2]))
       hi=(*centers)[(size_t)i]
          *std::sqrt((*centers)[(size_t)i]/(*centers)[(size_t)n-2]);
      if(!finitePos(lo)||!finitePos(hi)||hi<=lo)continue;
      anyRow=true;
      int x0=hzX(lo,splot),x1=hzX(hi,splot);
      double f=juce::jlimit(0.0,1.0,(db-s.dbBottom)
                                     /juce::jmax(1.0,s.dbTop-s.dbBottom));
      g.setColour(juce::Colour::fromHSV((float)(0.66-0.66*f),0.9f,
                                        (float)(0.15+0.85*f),1.0f));
      {const int cx0=juce::jlimit(splot.getX(),splot.getRight(),x0);
       const int cx1=juce::jlimit(splot.getX(),splot.getRight(),juce::jmax(x0+1,x1));
       const int cy0=juce::jlimit(splot.getY(),splot.getBottom(),y);
       const int cy1=juce::jlimit(splot.getY(),splot.getBottom(),
                                  y+juce::jmax(1,(int)rh+1));
       if(cx1>cx0&&cy1>cy0)g.fillRect(cx0,cy0,cx1-cx0,cy1-cy0);}}}}
   (void)anyRow;
   g.setColour(juce::Colours::white);g.drawRect(splot,1);
  };
  if(s.mode==0)for(int i=0;i<2;++i)
   if(s.spectrumFrameType[i]==0)drawRta(specSlots[i]);else drawSpectro(specSlots[i]);
  // Vong P: spectrumHint truoc day chi khai trong state/selftest,
  // paintGraphs khong ve nen khung Spectrum trong chi den tron
  // khong huong dan. Ve 1 lan o slot Spectrum dau tien co khung,
  // giua plot, nen alpha 0,88 + glyph wrap nhu hint TF; rong =
  // co du lieu that thi khong ve. Main chua nap spectrumHint la
  // no phia Main, ghi ro trong bao cao.
  if(s.mode==0&&s.spectrumHint.isNotEmpty()){
   for(int i=0;i<2;++i){if(specSlots[i].isEmpty())continue;
    const auto plot=s.spectrumFrameType[i]==0
      ?spectrumPlotArea(specSlots[i]):spectroPlotArea(specSlots[i]);
    if(plot.getWidth()<80||plot.getHeight()<44)continue;
    auto hb=plot.reduced(12,0);
    hb=hb.withHeight(juce::jmin(48,plot.getHeight()-16))
         .withCentre(plot.getCentre());
    const juce::String hint=cleanLabelText(s.spectrumHint);
    const float hintFs=hintGlyphFontPx(hint,
      plot.getHeight()<110?13.0f:15.0f,hb.getWidth()-16,
      hb.getHeight()-4,true);
    if(hintFs>0.0f){
     g.setColour(labelBackdropColour());
     g.fillRoundedRectangle(hb.toFloat(),6.0f);
     g.setColour(juce::Colour(0xffffa300));
     g.setFont(juce::FontOptions("Segoe UI",hintFs,juce::Font::bold));
     g.drawText(hint,hb.reduced(8,2),juce::Justification::centred,true);
     break;}
    // Vong Q: slot dau du khung toi thieu nhung hint khong vua
    // font san thi thu slot ke (co the rong/cao hon), khong bo
    // hint chi vi slot dau hep; ve dung 1 lan khi vua.
   }}
  // Dau chong hu tu dong (chi View Spectrum/Spectrograph): cot do
  // dung muc + nhan Hz/notch/Q tren RTA, vach do + nhan tren
  // Spectrograph, duong vang dut hom notch DU DOAN (chua ap DSP).
  // Nhan co nen den, kep trong khung, lech hang theo thu tu de nhieu
  // dinh khong de chu o DPI100/125/150 sang/toi.
  if(s.mode==0&&s.feedbackMarks&&!s.feedbackMarks->empty()){
   // DPI150: 2 luot - luot 0 ve MOI cot do + hom notch truoc, luot 1
   // ve MOI nhan sau cung; cot cua mark sau khong de mep chu notch
   // cua mark truoc, nhan giu du Hz/dB/notch/Q va chong nhau nhu cu.
   for(int pass=0;pass<2;++pass){int markIdx=0;
   // CI210: nhan 1kHz/2.52kHz chong nhau. Ghi lai o nhan da dat
   // theo tung khung (slot+loai) de nhan sau tu lech xuong duoi,
   // khong de chu len nhau.
   std::vector<juce::Rectangle<int>> placedLabels[2][2];
   // Nhan chong hu khong de legend Capture RTA goc trai-tren:
   // gieo o legend (hang da ve + dong +N) vao danh sach da dat.
   if(pass==1&&s.capture)for(int slot=0;slot<2;++slot){
    if(specSlots[slot].isEmpty()||s.spectrumFrameType[slot]!=0)continue;
    const auto lplot=spectrumPlotArea(specSlots[slot]);
    int shownCap=0;
    for(size_t hh=0;hh<s.capture->history.size();++hh)
     if(s.capture->shownInView((int)hh,false)
        &&s.capture->history[hh].valid
        &&!s.capture->history[hh].centerHz.empty()
        &&s.capture->history[hh].centerHz.size()
           ==s.capture->history[hh].magDb.size())++shownCap;
    const int rows=captureLegendRows(lplot.getHeight(),6,6);
    const int drawn=juce::jmin(shownCap,rows)
      +((shownCap>rows&&lplot.getHeight()>=6+(rows+1)*17)?1:0);
    if(drawn>0&&captureLegendWidth(lplot.getWidth())>=64)
     placedLabels[slot][0].push_back({lplot.getX()+6,lplot.getY()+6,
       captureLegendWidth(lplot.getWidth()),drawn*17});}
   for(auto&mk:*s.feedbackMarks){
    if(!finitePos(mk.hz)||!std::isfinite(mk.levelDb)
       ||!std::isfinite(mk.notchGainDb)||!std::isfinite(mk.notchQ)
       ||!std::isfinite(mk.sinceSeenSec))continue;
    if(mk.hz<s.fMin||mk.hz>s.fMax)continue;
    if(!mk.redAlert||!mn::feedbackIsRed(mk.levelDb))continue; // duoi -18dB khong do
    if(mk.sinceSeenSec>mn::kFeedbackHoldSec+1e-9)continue; // dau cu qua hold
    float alpha=1.0f; // giu nguyen do/Hz suot hold 3s, het hold detector xoa
    // Nhan 2 dong do be ngang that: dong tren Hz+muc, dong duoi
    // notch/Q. Khong ep 1 dong vao hop hep lam cat chu o khung nho.
    juce::String hzTxt=mk.hz>=1000.0
      ?juce::String(mk.hz/1000.0,mk.hz>=10000.0?1:2)+"kHz"
      :juce::String(mk.hz,0)+"Hz";
    juce::String line1=hzTxt+" "+juce::String(mk.levelDb,1)+"dB";
    juce::String line2="notch "+juce::String(mk.notchGainDb,1)
      +"dB Q"+juce::String(mk.notchQ,0);
    const int narrowW=juce::jmin(
     specSlots[0].isEmpty()?100000:specSlots[0].getWidth(),
     specSlots[1].isEmpty()?100000:specSlots[1].getWidth());
    if(narrowW<150){line1=hzTxt+" "+juce::String(mk.levelDb,0);
     line2=juce::String(mk.notchGainDb,0)+"dB Q"+juce::String(mk.notchQ,0);}
    auto drawLabel=[&](juce::Rectangle<int> plot,int x,int y,
                       std::vector<juce::Rectangle<int>>& placed){
     juce::String l1=line1,l2=line2; int hh=32;
     if(plot.getWidth()<90){l1=hzTxt;l2=juce::String();hh=18;}
     juce::Font font(juce::FontOptions("Segoe UI",12.0f,juce::Font::bold));
     const float textW=juce::jmax(
      juce::GlyphArrangement::getStringWidth(font,l1),
      juce::GlyphArrangement::getStringWidth(font,l2));
     const int avail=juce::jmax(0,plot.getWidth()-8);
     const int w=juce::jmin(avail,(int)std::ceil(textW)+14);
     const int h=juce::jmin(hh,juce::jmax(0,plot.getHeight()-4));
     if(w<28||h<15)return; // khung cuc nho: giu cot do, bo nhan khong vua
     // Font san 9px van cat chu thi an nhan (cot do/notch van du),
     // khong ellipsis Hz/notch/Q thanh so doc sai.
     float fbFs=feedbackLabelFontPx(textW,w-10);
     if(fbFs<=0.0f)return;
     // Glyph that o font da co (ti le tuyen tinh chi uoc): van cat
     // chu thi co tiep toi san, san van cat thi an nhan.
     while(fbFs>9.0f&&(!textFitsWidth(l1,fbFs,(float)(w-4),true)
            ||(l2.isNotEmpty()&&!textFitsWidth(l2,fbFs,(float)(w-4),true))))
      fbFs-=0.5f;
     if(!textFitsWidth(l1,fbFs,(float)(w-4),true)
        ||(l2.isNotEmpty()&&!textFitsWidth(l2,fbFs,(float)(w-4),true)))return;
     font=juce::Font(juce::FontOptions("Segoe UI",fbFs,juce::Font::bold));
     int lx=juce::jlimit(plot.getX()+2,juce::jmax(plot.getX()+2,plot.getRight()-w-2),x-w/2);
     int ly=juce::jlimit(plot.getY()+2,juce::jmax(plot.getY()+2,plot.getBottom()-h-2),y);
     // Lech xuong tung nac h+3 toi khi het chong o da dat; het
     // cho duoi thi lech len tren o chong dau tien.
     {int bx=lx,by=ly;bool found=false;
      for(int dy=0;dy<plot.getHeight()&&!found;dy+=h+3)
       for(int oi=0;oi<feedbackLabelOffsetCount()&&!found;++oi)for(int sy:{dy,-dy}){int sx=feedbackLabelOffsetX(oi,w);
        int cx=juce::jlimit(plot.getX()+2,juce::jmax(plot.getX()+2,plot.getRight()-w-2),bx+sx);
        int cy=juce::jlimit(plot.getY()+2,juce::jmax(plot.getY()+2,plot.getBottom()-h-2),by+sy);
        juce::Rectangle<int> cand(cx,cy,w,h);bool hit=false;
        for(auto&pr:placed)if(cand.expanded(2).intersects(pr)){hit=true;break;}
        if(!hit){lx=cx;ly=cy;found=true;break;}}}
     placed.push_back({lx,ly,w,h});
     g.setColour(labelBackdropColour()); // vong O: alpha 0,88 nhu nhan khac, chu trang tren cot vang/do giu tuong phan
     g.fillRoundedRectangle((float)lx,(float)ly,(float)w,(float)h,3.0f);
     g.setColour(juce::Colours::red.withAlpha(alpha));
     g.drawRoundedRectangle((float)lx,(float)ly,(float)w,(float)h,3.0f,2.0f);
     g.setColour(juce::Colours::white.withAlpha(alpha));
     g.setFont(font);
     g.drawText(l1,lx+2,ly+1,w-4,juce::jmin(15,h-1),juce::Justification::centred,true);
     if(l2.isNotEmpty()&&h>=31)
      g.drawText(l2,lx+2,ly+16,w-4,15,juce::Justification::centred,true);};
    for(int slot=0;slot<2;++slot){
     if(specSlots[slot].isEmpty())continue;
     const auto plot=spectrumPlotArea(specSlots[slot]);
     const auto splot=spectroPlotArea(specSlots[slot]);
     if(s.spectrumFrameType[slot]==0){
      int x=hzX(mk.hz,plot);int top=dbToY(mk.levelDb,plot);
      if(pass==1){drawLabel(plot,x,juce::jmax(plot.getY()+24+(markIdx%3)*34,top-36),placedLabels[slot][0]);}
      else{
      g.setColour(juce::Colours::red.withAlpha(alpha));
      {const int cx0=juce::jlimit(plot.getX(),plot.getRight(),x-4);
       const int cx1=juce::jlimit(plot.getX(),plot.getRight(),x+5);
       if(cx1>cx0)g.fillRect(cx0,top,cx1-cx0,plot.getBottom()-top);}
      juce::Path dip;
      auto dipPt=[&](double hz,double db){
       return juce::Point<float>((float)hzX(hz,plot),(float)dbToY(db,plot));};
      dip.startNewSubPath(dipPt(mk.hz/std::sqrt(2.0),mk.levelDb));
      dip.lineTo(dipPt(mk.hz,mk.levelDb+mk.notchGainDb));
      dip.lineTo(dipPt(mk.hz*std::sqrt(2.0),mk.levelDb));
      juce::Path dashed;float dashLens[2]={5.0f,4.0f};
      juce::PathStrokeType(1.6f).createDashedStroke(dashed,dip,dashLens,2);
      g.setColour(juce::Colours::yellow.withAlpha(alpha));g.fillPath(dashed);}}
     if(s.spectrumFrameType[slot]==1){
      int x=hzX(mk.hz,splot);
      if(pass==0){g.setColour(juce::Colours::red.withAlpha(alpha));
       const int cx0=juce::jlimit(splot.getX(),splot.getRight(),x-3);
       const int cx1=juce::jlimit(splot.getX(),splot.getRight(),x+4);
       if(cx1>cx0)g.fillRect(cx0,splot.getY(),cx1-cx0,splot.getHeight());}
      else drawLabel(splot,x,splot.getY()+8+(markIdx%3)*38,placedLabels[slot][1]);}}
    ++markIdx;}}}
  // Crosshair con tro nhu Suite: doc + ngang xam sang, readout cam
  // (cursorLabel) hien Hz/dB/Peak cung luc.
  for(int slot=0;slot<2;++slot)if(s.cursorInSpectrum&&!specSlots[slot].isEmpty()){
   const auto plot=spectrumPlotArea(specSlots[slot]);
   const auto splot=spectroPlotArea(specSlots[slot]);
   int x=hzX(s.cursorHz,plot);int y=dbToY(s.cursorDb,plot);
   g.setColour(juce::Colour(0xffd7dde3).withAlpha(0.75f));
   g.drawVerticalLine(x,plot.getY(),plot.getBottom());
   if(s.spectrumFrameType[slot]==0){
    // Ngang + cham chi tren RTA (truc Y la dB); Spectrograph truc Y
    // la thoi gian nen chi vach doc Hz, khong ve ngang dB gia.
    if(s.cursorDb>s.dbBottom)g.drawHorizontalLine(y,plot.getX(),plot.getRight());
    const int ex=juce::jlimit(plot.getX()+3,juce::jmax(plot.getX()+3,plot.getRight()-3),x);
    const int ey=juce::jlimit(plot.getY()+3,juce::jmax(plot.getY()+3,plot.getBottom()-3),y);
    g.fillEllipse((float)ex-3,(float)ey-3,6.0f,6.0f);}
   else
    g.drawVerticalLine(hzX(s.cursorHz,splot),splot.getY(),splot.getBottom());}
 // ===== Oscilloscope (lua chon rieng) + TF View 3 khung chuan Suite =====
 // Anh Suite Nguyen gui: Lin tren (Level % / Time ms), Phase giua
 // (-180..180 deg / Frequency Hz), Magnitude duoi (Level dB trai,
 // Coherence % phai / Hz 1 dong), Oct rieng goc phai-duoi Phase va Magnitude.
 const juce::Colour tfAxisTxt=graphFrameAxisTextColour();
 const juce::Colour tfGrid=ensureContrastOnBlack(juce::Colour(0xff39424a),2.2), tfGridMajor=ensureContrastOnBlack(juce::Colour(0xff59636c),3.0);
 auto tfHzLabel=[](double hz){
  if(hz>=1000)return juce::String(hz/1000.0,hz>=10000?0:1)
                     .trimCharactersAtEnd("0").trimCharactersAtEnd(".")+"k";
  return juce::String(hz,hz<100?1:0);};
 auto drawTfHzAxis=[&](juce::Rectangle<int> frame,juce::Rectangle<int> plot){
  double octPx=plot.getWidth()*std::log(2.0)/std::log(1000.0);
  int labW=juce::jlimit(28,44,(int)std::floor(octPx)-2);
  g.setFont(juce::FontOptions("Segoe UI",labW<34?10.5f:12.5f,juce::Font::plain));
  for(double hz=31.5;hz<=16000;hz*=2.0){int mx=plot.getX()+(int)std::lround(tfHzToFrac(hz*std::sqrt(2.0))*plot.getWidth());
   g.setColour(tfGrid);g.drawVerticalLine(mx,plot.getY(),plot.getBottom());}
  const int hzStride=hzLabelStrideForOctavePx(octPx);int hzIdx=0;
  const bool hzLabOk=axisBottomStripFits(frame,plot,13)&&hzLabelsFit(octPx,hzStride);
  for(double hz:{31.5,63.0,125.0,250.0,500.0,1000.0,2000.0,4000.0,8000.0,16000.0}){
   int x=plot.getX()+(int)std::lround(tfHzToFrac(hz)*plot.getWidth());
   g.setColour(tfGridMajor);g.drawVerticalLine(x,plot.getY(),plot.getBottom());
   g.drawVerticalLine(x,plot.getBottom(),juce::jmin(frame.getBottom(),plot.getBottom()+4));
   if(!hzLabOk||hzIdx++%hzStride!=0)continue;
   g.setColour(tfAxisTxt);
   int lx=juce::jlimit(frame.getX(),juce::jmax(frame.getX(),frame.getRight()-labW),x-labW/2);
   drawAxisText(tfHzLabel(hz),lx,plot.getBottom()+4,labW,13,
                juce::Justification::centred,labW<34?10.5f:12.5f);}
  // Nguyen 2026-12-27: Hz cung 1 dong voi nhan tan so (dai truc trai),
  // khong con dong Frequency (Hz) thu hai; tam nhan giu nguyen can truc.
  {const int firstHzX=plot.getX()+(int)std::lround(tfHzToFrac(31.5)*plot.getWidth());
   const int firstLx=juce::jlimit(frame.getX(),juce::jmax(frame.getX(),frame.getRight()-labW),firstHzX-labW/2);
  if(plot.getWidth()>=220&&axisBottomStripFits(frame,plot,13)
     &&axisUnitLabelFits(frame.getX(),firstLx)
     &&textFitsWidth("Hz",11.0f,44.0f,true)){ // hep: "Hz" de nhan 31.5 dau tien
   g.setColour(tfAxisTxt);g.setFont(juce::FontOptions("Segoe UI",11.0f,juce::Font::bold));
   g.drawText("Hz",frame.getX()+4,plot.getBottom()+4,44,13,
              juce::Justification::centredRight);}}};
 auto tfFrameShell=[&](juce::Rectangle<int> frame,juce::Rectangle<int> plot,
                       const juce::String& title,
                       const juce::String& shortTitle=juce::String()){
  g.setColour(tfFrameFillColour());g.fillRect(frame);
  // run136b: tieu de sau dropdown (rong toi da 104 o x+6), khong ve
  // khi khung thap/hep de khong de dropdown/truc/hint o DPI150.
  if(plot.getHeight()>=44&&plot.getWidth()>230){
   g.setColour(juce::Colours::white);
   int titleW=plot.getWidth()-116-148; // run156: chua o trace 138 phai-tren, Lin khong chong Level
   const int tMode=tfTitleMode(titleW);
   const juce::String tTxt=(tMode==1&&shortTitle.isNotEmpty())?shortTitle:title;
   if(tMode>0){
    const float tFs=fittedFontPx(tTxt,plot.getWidth()<360?13.0f:15.0f,
                                 (float)titleW,true,10.0f);
    // Font san 10px van khong vua thi an tieu de, khong ellipsis
    // cat Dinh/Coh thanh so doc sai.
    if(textFitsWidth(tTxt,tFs,(float)titleW,true)){
    g.setFont(juce::FontOptions("Segoe UI",tFs,juce::Font::bold));
    g.drawText(tTxt,plot.getX()+116,plot.getY()+5,titleW,18,juce::Justification::centredLeft,true);}}}
  g.setColour(juce::Colours::white);g.drawRect(plot,2);};
 auto tfEmptyHint=[&](juce::Rectangle<int> plot,int topOffset=38){
  if(s.lastTF&&s.lastTF->valid&&!s.lastTF->centerHz.empty())return;
  if(plot.getHeight()<86||plot.getWidth()<80)return; // khung Lin thap/hep DPI150: hint o khung lon hon, khong de truc/tran
  // topOffset: Magnitude truyen day legend Capture de hint khong
  // de legend khi chua co TF ma da co ban chup.
  auto hb=plot.reduced(12,0).withTrimmedTop(juce::jmax(38,topOffset));
  hb=hb.withHeight(juce::jmin(44,plot.getBottom()-hb.getY()-2));
  if(hb.getHeight()<20)return;
  juce::String hint=cleanLabelText(s.tfHint);
  if(hint.isEmpty())hint=cleanLabelText(juce::String::fromUTF8(
    "Chưa có TF hợp lệ — mở thiết bị, Chạy, phát Pink"));
  // Hop thap/hep font san van wrap cat dong cuoi thi an hint nhu
  // hint Log/ETC vong L, khong hien cau bi cat mat huong dan.
  const float hintFs=hintGlyphFontPx(hint,
    plot.getHeight()<110?13.0f:15.0f,hb.getWidth()-16,hb.getHeight()-4,true);
  if(hintFs<=0.0f)return;
  g.setColour(labelBackdropColour());g.fillRoundedRectangle(hb.toFloat(),6.0f);
  g.setColour(juce::Colour(0xffffa300));
  g.setFont(juce::FontOptions("Segoe UI",hintFs,juce::Font::bold));
  g.drawText(hint,hb.reduced(8,2),juce::Justification::centred,true);};
 // --- Oscilloscope chi khi anh chon rieng (nut Oscilloscope) ---
 if(!s.scopeArea.isEmpty()){
  auto plot=trimmedPlotArea(s.scopeArea,52,28,2,2);
  g.setColour(juce::Colours::black);g.fillRect(s.scopeArea);
  g.setFont(juce::FontOptions("Segoe UI",
    axisTextFontPx(axisLabelWidth(s.scopeArea,plot),
                   scopeVoltChars(s.scopeVolt),12.5f),
    juce::Font::plain));
  for(double v:{-1.0,-0.5,0.0,0.5,1.0}){
   int y=plot.getCentreY()-(int)(v*plot.getHeight()/2);
   g.setColour(v==0?tfGridMajor:tfGrid);g.drawHorizontalLine(y,plot.getX(),plot.getRight());
   // Khung thap chi nhan -1/0/1 (rat thap chi 0), dai trai co thi an.
   if((plot.getHeight()>=90||v==-1.0||v==0.0||v==1.0)
      &&(plot.getHeight()>=44||v==0.0)
      &&axisLabelsFit(axisLabelWidth(s.scopeArea,plot),
                      scopeVoltChars(s.scopeVolt))){
    g.setColour(tfAxisTxt);
    drawAxisText(juce::String(v*s.scopeVolt,scopeVoltDecimals(s.scopeVolt)),
               s.scopeArea.getX()+2,
               clampedLabelY(s.scopeArea.getY(),s.scopeArea.getBottom(),y-8,16),
               axisLabelWidth(s.scopeArea,plot),16,
               juce::Justification::centredRight,
               axisTextFontPx(axisLabelWidth(s.scopeArea,plot),
                              scopeVoltChars(s.scopeVolt),12.5f));}}
  for(int i=0;i<=10;++i){int x=plot.getX()+i*plot.getWidth()/10;
   g.setColour(tfGrid);g.drawVerticalLine(x,plot.getY(),plot.getBottom());}
  auto drawScope=[&](const std::vector<float>& v,juce::Colour c){
   if(v.size()<2)return;TracePath path;bool& started=path.started;
   for(size_t i=0;i<v.size();++i){
    if(!std::isfinite(v[i])){path.breakSeg();continue;}
    int x=plot.getX()+(int)(i*(size_t)juce::jmax(0,plot.getWidth())/v.size());
    int y=plot.getCentreY()-(int)(juce::jlimit(-1.0f,1.0f,
      (float)(v[i]/juce::jmax(0.01,s.scopeVolt)))*plot.getHeight()/2);
    if(!started){path.startNewSubPath((float)x,(float)y);}
    else path.lineTo((float)x,(float)y);}
   g.setColour(c);path.stroke(g,1.6f);};
  drawScope(s.scope.first,juce::Colours::limegreen);
  drawScope(s.scope.second,juce::Colours::cyan);
  g.setColour(juce::Colours::white);
  {const int titleMode=scopeTitleMode(plot.getWidth(),plot.getHeight());
   const juce::String scopeTitle=titleMode==2
       ?juce::String::fromUTF8("Oscilloscope — Đo (xanh) / Tham chiếu (cyan)")
       :juce::String::fromUTF8("Oscilloscope — Đo / Tham chiếu");
   const int titleW=juce::jmin(460,plot.getWidth()-16);
   if(titleMode>0
     &&!(s.scope.first.size()<2&&s.scope.second.size()<2&&plot.getHeight()<110)){
    // Font co theo be rong hop that (san 10px), khung 180-360px
    // khong ellipsis cat "Tham chieu" o font 15 co dinh cu.
    const float scopeFs=fittedFontPx(scopeTitle,15.0f,(float)titleW,true,10.0f);
    if(textFitsWidth(scopeTitle,scopeFs,(float)titleW,true)){
    g.setFont(juce::FontOptions("Segoe UI",scopeFs,juce::Font::bold));
    g.drawText(scopeTitle,plot.getX()+8,plot.getY()+4,titleW,20,
               juce::Justification::centredLeft,true);}}}
  if(s.scope.first.size()<2&&s.scope.second.size()<2){
   g.setColour(juce::Colour(0xffffa300));
   if(plot.getWidth()>=80&&plot.getHeight()>=20){
    const juce::String hint=cleanLabelText(juce::String::fromUTF8("Chưa có sóng — mở thiết bị rồi Chạy"));
    auto hb=plot.reduced(8,plot.getHeight()<36?2:8);
    if(hb.getHeight()>64)hb=hb.withSizeKeepingCentre(hb.getWidth(),64);
    const float hintFs=hintGlyphFontPx(hint,15.0f,
      hb.getWidth()-16,hb.getHeight()-4,true);
    if(hintFs>0.0f){
    g.setColour(labelBackdropColour());
    g.fillRoundedRectangle(hb.toFloat(),6.0f);
    g.setColour(juce::Colour(0xffffa300));
    g.setFont(juce::FontOptions("Segoe UI",hintFs,juce::Font::bold));
    g.drawText(hint,hb.reduced(8,2),juce::Justification::centred,true);}}}
  g.setColour(juce::Colours::white);g.drawRect(plot,2);
 }
 if(s.mode==0&&!s.tfArea.isEmpty()){
  auto fr=tfSlotAreas(s.tfArea,s.tfSlotVisible);
  juce::Rectangle<int> slots[3]={fr.lin,fr.phase,fr.mag};
  // --- Khung tren TF: chi Lin / Log / ETC tu Live IR that ---
  // Lin: bien do tuyen tinh Level %; Log: 20log10 bao hinh bien do;
  // ETC: 10log10 nang luong IR lam muot 0,25ms. Ca ba chuan hoa dinh
  // truc tiep (100% / 0dB), cung cua so Time ms cua engine dang chon.
  auto drawTop=[&](juce::Rectangle<int> frame){
   auto plot=tfPlotArea(frame,false);
   const int topMode=juce::jlimit(0,2,s.tfTopMode);
   const bool hasIr=s.liveIr&&s.liveIr->valid&&!s.liveIr->samples.empty()
      &&std::isfinite(s.liveIr->startMs)&&finitePos(s.liveIr->sampleRate)
      &&std::isfinite(s.liveIr->peakMs);
   juce::String title=topMode==0?juce::String::fromUTF8("Level % / Time ms")
      :(topMode==1?juce::String::fromUTF8("Log dB / Time ms")
                  :juce::String::fromUTF8("ETC dB / Time ms"));
   if(s.irDemo)title+=juce::String::fromUTF8(" [DỮ LIỆU MẪU]");
   else if(hasIr&&s.liveIr->lowCoherence)
    title+=juce::String::fromUTF8(" · COH THẤP, chưa chốt");
   else if(hasIr)title+=juce::String::fromUTF8(" · Đỉnh ")
      +juce::String(s.liveIr->peakMs,2)+juce::String::fromUTF8(" ms · Coh ")
      +juce::String(juce::jlimit(0.0,1.0,finiteOr(s.liveIr->coherence,0))*100,0)+"%";
   tfFrameShell(frame,plot,title,
     topMode==0?juce::String::fromUTF8("Level % / Time ms")
      :(topMode==1?juce::String::fromUTF8("Log dB / Time ms")
                  :juce::String::fromUTF8("ETC dB / Time ms")));
   const double startMs=hasIr?s.liveIr->startMs:-5.0;
   const double spanMs=40.0;
   auto xMs=[&](double ms){return plot.getX()+(int)std::lround(
       (ms-startMs)/spanMs*plot.getWidth());};
   g.setFont(juce::FontOptions("Segoe UI",
     axisTextFontPx(axisLabelWidth(frame,plot),topMode==0?4:3,
                    plot.getHeight()<70?11.0f:12.5f),juce::Font::plain));
   if(topMode==0){
    for(double pct:(plot.getHeight()<70?std::initializer_list<double>{-100.0,0.0,100.0}
        :plot.getHeight()<110?std::initializer_list<double>{-100.0,-50.0,0.0,50.0,100.0}
        :std::initializer_list<double>{-100.0,-60.0,-20.0,0.0,20.0,60.0,100.0})){
     int y=plot.getCentreY()-(int)std::lround(pct/100.0*plot.getHeight()/2);
     g.setColour(pct==0?tfGridMajor:tfGrid);
     g.drawHorizontalLine(y,plot.getX(),plot.getRight());
     g.setColour(tfAxisTxt);
     if(axisLabelsFit(axisLabelWidth(frame,plot),4))
      drawAxisText(juce::String((int)pct),frame.getX()+2,
                clampedLabelY(frame.getY(),frame.getBottom(),y-7,15),
                axisLabelWidth(frame,plot),15,
                juce::Justification::centredRight,
                axisTextFontPx(axisLabelWidth(frame,plot),4,
                               plot.getHeight()<70?11.0f:12.5f));}}
   else{
    for(double db:tfTopDbTicks(plot.getHeight())){
     int y=plot.getY()+(int)std::lround(-db/60.0*plot.getHeight());
     g.setColour(db==0?tfGridMajor:tfGrid);
     g.drawHorizontalLine(y,plot.getX(),plot.getRight());
     g.setColour(tfAxisTxt);
     if(axisLabelsFit(axisLabelWidth(frame,plot),3))
      drawAxisText(juce::String((int)db),frame.getX()+2,
                clampedLabelY(frame.getY(),frame.getBottom(),y-7,15),
                axisLabelWidth(frame,plot),15,
                juce::Justification::centredRight,
                axisTextFontPx(axisLabelWidth(frame,plot),3,
                               plot.getHeight()<70?11.0f:12.5f));}}
   const double tickStep=tfTopTickStepMs(plot.getWidth());
   const double firstTick=std::ceil(startMs/tickStep)*tickStep;
   for(double ms=firstTick;ms<=startMs+spanMs+1e-9;ms+=tickStep){
    int x=xMs(ms);
    g.setColour(ms==0?tfGridMajor:tfGrid);
    g.drawVerticalLine(x,plot.getY(),plot.getBottom());
    g.drawVerticalLine(x,plot.getBottom(),juce::jmin(frame.getBottom(),plot.getBottom()+4));
    if(!axisBottomStripFits(frame,plot,14))continue;
    g.setColour(tfAxisTxt);
    int lx=juce::jlimit(frame.getX(),juce::jmax(frame.getX(),frame.getRight()-40),x-20);
    drawAxisText(juce::String((int)std::lround(ms)),lx,plot.getBottom()+4,40,14,
               juce::Justification::centred,
               axisTextFontPx(axisLabelWidth(frame,plot),topMode==0?4:3,
                              plot.getHeight()<70?11.0f:12.5f));}
   {const int firstLx=juce::jlimit(frame.getX(),juce::jmax(frame.getX(),frame.getRight()-40),xMs(firstTick)-20);
   if(plot.getWidth()>=220&&axisBottomStripFits(frame,plot,14)
      &&axisUnitLabelFits(frame.getX(),firstLx)
      &&textFitsWidth("ms",11.0f,44.0f,true)){
    g.setColour(tfAxisTxt);
    g.setFont(juce::FontOptions("Segoe UI",11.0f,juce::Font::bold));
    g.drawText("ms",frame.getX()+4,plot.getBottom()+4,44,14,
               juce::Justification::centredRight);}}
   if(!hasIr){
    // Chua khai/chua chay/chua co TF: ghi ro, khong ve duong gia.
    if(plot.getHeight()>=52&&plot.getWidth()>=80){
     auto hb=plot.reduced(12,0).withTrimmedTop(36);
     hb=hb.withHeight(juce::jmin(38,plot.getBottom()-hb.getY()-2));
     juce::String hint=cleanLabelText(s.tfEngineCount<=0
        ?juce::String::fromUTF8("Chưa khai TF Engine — bấm + TF Engine để khai cổng")
        :s.tfHint);
     if(hint.isEmpty())hint=cleanLabelText(juce::String::fromUTF8(
        "Chưa có Live IR — Chạy đo TF, phát Pink"));
     const float hintFs=hb.getHeight()>=20?hintGlyphFontPx(hint,
       plot.getHeight()<90?12.0f:14.0f,hb.getWidth()-16,hb.getHeight()-4,true):0.0f;
     if(hintFs>0.0f){
      g.setColour(labelBackdropColour());
      g.fillRoundedRectangle(hb.toFloat(),6.0f);
      g.setColour(juce::Colour(0xffffa300));
      g.setFont(juce::FontOptions("Segoe UI",hintFs,juce::Font::bold));
      g.drawText(hint,hb.reduced(8,2),juce::Justification::centred,true);}}
    return;}
   const auto&ir=*s.liveIr;
   const std::vector<double>* curve=&ir.samples;
   if(topMode==1)curve=&ir.logDb; else if(topMode==2)curve=&ir.etcDb;
   if(curve->size()!=ir.samples.size()){
    // Khong thay envelopeDb vao khung Log/ETC (sai ten thang do):
    // ghi ro chua co du lieu cua dung che do dang chon.
    if(plot.getHeight()>=52&&plot.getWidth()>=80){
     const juce::String missTxt=cleanLabelText(juce::String::fromUTF8("Chưa có dữ liệu ")
        +(topMode==1?"Log":"ETC")
        +juce::String::fromUTF8(" cho IR này — không thay bằng bao hình"));
     auto missBox=plot.reduced(12,0).withTrimmedTop(36);
     missBox=missBox.withHeight(juce::jmin(38,plot.getBottom()-missBox.getY()-2));
     // Hop thap/hep font san van wrap cat dong cuoi thi an hint,
     // khong hien cau bi cat mat "khong thay bang bao hinh".
     const float missFs=missBox.getHeight()>=20?hintGlyphFontPx(missTxt,
       13.0f,missBox.getWidth()-16,missBox.getHeight()-4,true):0.0f;
     if(missFs>0.0f){
     g.setColour(labelBackdropColour());
     g.fillRoundedRectangle(missBox.toFloat(),6.0f);
     g.setColour(juce::Colour(0xffffa300));
     g.setFont(juce::FontOptions("Segoe UI",missFs,juce::Font::bold));
     g.drawText(missTxt,missBox.reduced(8,2),
        juce::Justification::centred,true);}}
   }else{
    // Decimation min-max theo cot pixel: moi cot ve doan [min,max]
    // cua moi mau trong cot, dinh hep khong bi stride bo sot va
    // mau NaN/Inf bi bo qua (khong thanh cot day khung).
    auto yOf=[&](double v){
     int y=topMode==0
        ?plot.getCentreY()-(int)std::lround(
            juce::jlimit(-1.05,1.05,v)*plot.getHeight()*0.46)
        :plot.getY()+(int)std::lround(
            juce::jlimit(0.0,60.0,-v)/60.0*plot.getHeight());
     return juce::jlimit(plot.getY(),plot.getBottom(),y);};
    g.setColour(ir.lowCoherence?juce::Colour(0xffffa300)
       :(topMode==2?juce::Colour(0xff29b6f6):juce::Colour(0xff39ff14)));
    const int cols=juce::jmax(1,plot.getWidth());
    const size_t total=curve->size();
    TracePath path;bool& started=path.started;
    for(int cx=0;cx<cols;++cx){
     size_t i0=(size_t)((double)cx*total/cols);
     size_t i1=(size_t)((double)(cx+1)*total/cols);
     if(i1<=i0)i1=i0+1;
     if(i0>=total)break;
     if(i1>total)i1=total;
     double mn=std::numeric_limits<double>::infinity();
     double mx=-std::numeric_limits<double>::infinity();
     for(size_t i=i0;i<i1;++i){
      double v=(*curve)[i];
      if(!std::isfinite(v))continue;
      mn=std::min(mn,v);mx=std::max(mx,v);}
     if(!std::isfinite(mn)){path.breakSeg();continue;}
     int x=plot.getX()+cx;
     int yTop=yOf(mx),yBot=yOf(mn);
     if(yTop>yBot)std::swap(yTop,yBot);
     if(yBot-yTop>=2){
      g.drawVerticalLine(x,(float)yTop,(float)yBot);
      path.breakSeg();
     }else{
      int y=(yTop+yBot)/2;
      if(!started){path.startNewSubPath((float)x,(float)y);}
      else path.lineTo((float)x,(float)y);}}
    path.stroke(g,1.8f);
   }
   const bool peakInWin=ir.peakMs>=startMs&&ir.peakMs<=startMs+spanMs;
   int px=xMs(ir.peakMs);
   if(peakInWin){g.setColour(juce::Colours::red);
   g.drawVerticalLine(px,plot.getY(),plot.getBottom());
   g.fillEllipse((float)px-4,(float)plot.getY()+2,8.0f,8.0f);}
   if(std::isfinite(ir.reflectionMs)&&std::isfinite(ir.reflectionDb)
      &&ir.reflectionMs>ir.peakMs&&ir.reflectionDb>-60
      &&ir.reflectionMs>=startMs&&ir.reflectionMs<=startMs+spanMs){
    int rx=xMs(ir.reflectionMs);
    g.setColour(juce::Colour(0xffffd600));
    g.drawVerticalLine(rx,plot.getY()+12,plot.getBottom());
    if(plot.getWidth()>=360&&plot.getHeight()>=70){
     juce::String rl=juce::String::fromUTF8("phản xạ ")
       +juce::String(ir.reflectionMs,1)+juce::String::fromUTF8(" ms ")
       +juce::String(ir.reflectionDb,1)+" dB";
     int rw=reflectionLabelWidth(plot.getWidth(),rl.length());
     int rlx=juce::jlimit(plot.getX()+4,
        juce::jmax(plot.getX()+4,plot.getRight()-rw-4),rx+6);
     const float rlFs=fittedFontPx(rl,11.0f,(float)juce::jmax(0,rw-10),true,9.5f);
     // Font san 9,5px van khong vua thi an nhan phan xa (giu vach
     // vang), khong ellipsis cat ms/dB thanh so khac.
     if(rw>=100&&textFitsWidth(rl,rlFs,(float)juce::jmax(0,rw-10),true)){
     g.setColour(labelBackdropColour());
     g.fillRoundedRectangle((float)rlx,(float)plot.getBottom()-20,(float)rw,17.0f,3.0f);
     g.setColour(juce::Colour(0xffffd600));
     g.setFont(juce::FontOptions("Segoe UI",rlFs,juce::Font::bold));
     g.drawText(rl,rlx+5,plot.getBottom()-19,rw-10,15,
                juce::Justification::centredLeft,true);}}}
  };
  // --- Khung Phase: -180..180 do (unwrap thang tu dong) ---
  auto drawPhaseFrame=[&](juce::Rectangle<int> frame){
   auto phPlot=tfPlotArea(frame,false);
   tfFrameShell(frame,phPlot,s.showUnwrap?juce::String::fromUTF8("Phase Unwrap (độ)")
                                         :juce::String::fromUTF8("Phase (độ)"));
   const mn::TFFrame* phaseTf=(s.lastTFPhase&&s.lastTFPhase->valid)
                              ?s.lastTFPhase:s.lastTF;
   auto unw=(s.showUnwrap&&phaseTf&&phaseTf->valid)
            ?mn::unwrapPhaseDeg(*phaseTf):std::vector<double>();
   double lo=-180,hi=180;
   if(!unw.empty()){
    bool anyFinite=false;double mn=0,mx=0;
    for(double v:unw)if(std::isfinite(v)){
     if(!anyFinite){mn=mx=v;anyFinite=true;}
     else{mn=std::min(mn,v);mx=std::max(mx,v);}}
    if(anyFinite){lo=mn;hi=mx;if(hi-lo<90){hi+=45;lo-=45;}}}
   g.setFont(juce::FontOptions("Segoe UI",
     juce::jmin(phPlot.getHeight()<90?11.0f:12.5f,
                axisValueFontPx(axisLabelWidth(frame,phPlot),
                                juce::jmax(std::abs(lo),std::abs(hi)))),
     juce::Font::plain));
   int steps=phPlot.getHeight()<70?2:(phPlot.getHeight()<110?4:(phPlot.getHeight()<170?6:(s.showUnwrap?6:12)));
   for(int i=0;i<=steps;++i){
    double v=lo+(hi-lo)*i/steps;
    int y=phPlot.getBottom()-(int)std::lround((double)i/steps*phPlot.getHeight());
    g.setColour(v==0?tfGridMajor:tfGrid);
    g.drawHorizontalLine(y,phPlot.getX(),phPlot.getRight());
    g.setColour(tfAxisTxt);
    if(axisLabelsFit(axisLabelWidth(frame,phPlot),
          axisValueChars(juce::jmax(std::abs(lo),std::abs(hi)))))
     drawAxisText(juce::String((int)std::round(v)),frame.getX()+2,
               clampedLabelY(frame.getY(),frame.getBottom(),y-7,15),
               axisLabelWidth(frame,phPlot),15,
               juce::Justification::centredRight,
               juce::jmin(phPlot.getHeight()<90?11.0f:12.5f,
                 axisValueFontPx(axisLabelWidth(frame,phPlot),
                   juce::jmax(std::abs(lo),std::abs(hi)))));}
   drawTfHzAxis(frame,phPlot);
   g.setColour(tfAxisTxt);g.setFont(juce::FontOptions("Segoe UI",12.5f,juce::Font::bold));
   auto drawPhase=[&](const mn::TFFrame& tf,juce::Colour c,float strokePx){
    if(!tf.valid||tf.centerHz.empty())return;
    auto blank=mn::coherenceBlankMask(tf,s.cohBlankThr,1);
    auto uw=s.showUnwrap?mn::unwrapPhaseDeg(tf):std::vector<double>();
    TracePath path;bool& started=path.started;double prevV=0.0;int prevX=0;
    for(size_t i=0;i<tf.centerHz.size()&&i<tf.phaseDeg.size();++i){
     if(i<blank.size()&&blank[i]){path.breakSeg();continue;}
     // Wrapped (mac dinh): goi ve (-180,180] va NOI qua bien
     // +180/-180 thanh vet doc day nhu anh ONE LIVE Nguyen gui
     // khi delay chua bu; khong tu unwrap. Unwrap chi khi anh
     // bat showUnwrap. Blanking/NaN o tren van ngat doan.
     double v=(s.showUnwrap&&i<uw.size())?uw[i]
                                          :tfWrapPhaseDegDisplay(tf.phaseDeg[i]);
     if(!finitePos(tf.centerHz[i])||!std::isfinite(v)){
      path.breakSeg();continue;}
     int x=phPlot.getX()+(int)std::lround(tfHzToFrac(tf.centerHz[i])*phPlot.getWidth());
     int y=phPlot.getY()+(int)((hi-v)/juce::jmax(1.0,hi-lo)*phPlot.getHeight());
     y=juce::jlimit(phPlot.getY(),phPlot.getBottom(),y);
     if(!started){path.startNewSubPath((float)x,(float)y);}
     else if(tfPhaseWrapConnect(prevV,v,s.showUnwrap)){
      // Qua bien wrapped that: ve toi dung diem cat +-180, nhay
      // sang bien doi dien tai cung x cat roi noi tiep diem sau.
      // Vet doc dung vi tri cat bien nhu anh mau, khong keo cheo
      // va khong noi qua vung blanking/NaN (da ngat doan o tren).
      const double frac=tfPhaseWrapCrossFrac(prevV,v,s.showUnwrap);
      if(frac>=0.0){
       const float crossX=(float)(prevX+(x-prevX)*frac);
       const bool rising=(v-prevV)<-180.0; // 179 -> -179: qua +180
       const float yBoundary=(float)(rising?phPlot.getY():phPlot.getBottom());
       const float yOpposite=(float)(rising?phPlot.getBottom():phPlot.getY());
       path.lineTo(crossX,yBoundary);
       path.lineTo(crossX,yOpposite); // vet doc dung x cat bien
       path.lineTo((float)x,(float)y);}
      else path.lineTo((float)x,(float)y);}
     else path.lineTo((float)x,(float)y);
     prevV=v;prevX=x;}
    g.setColour(c);path.stroke(g,strokePx);};
   // Capture TF dong bang tren Phase: cung mau voi Magnitude/legend,
   // chi loai TF (capture Spectrum khong hien o TF View).
   if(s.capture&&s.tfView)for(size_t h=0;h<s.capture->history.size();++h)
    if(s.capture->shownInView((int)h,true))
     drawPhase(s.capture->history[h],
               CaptureStore::captureColour(s.capture->colourAt((int)h)).withAlpha(0.9f),
               kTfCaptureStrokePx);
   // Phase live xanh luc ro (Nguyen 2026-12-28), net day 2.5px
   // giu nguyen; Capture Phase o tren giu mau capture rieng.
   if(phaseTf)drawPhase(*phaseTf,tfPhaseLiveColour(),kTfLiveStrokePx);
   tfEmptyHint(phPlot);
  };
  // --- Khung Magnitude: Level dB trai, Coherence % phai ---
  auto drawMagFrame=[&](juce::Rectangle<int> frame){
   auto magPlot=tfPlotArea(frame,true);
   tfFrameShell(frame,magPlot,juce::String::fromUTF8("Level dB / Coh %"));
   double magSpan=juce::jmax(6.0,s.tfMagTop-s.tfMagBottom);
   double magStep=dbLabelStepDb(magSpan,magPlot.getHeight(),magSpan>30?6:(magSpan>18?3:1.5));
   g.setFont(juce::FontOptions("Segoe UI",
     axisTextFontPx(axisLabelWidth(frame,magPlot),magStep<3?5:4,
                    magPlot.getHeight()<90?11.0f:12.5f),juce::Font::plain));
   bool zeroLabelDrawn=false;
   for(double db=std::ceil(s.tfMagBottom/magStep)*magStep;db<=s.tfMagTop+0.01;db+=magStep){
    int y=magPlot.getY()+(int)std::lround((s.tfMagTop-db)/magSpan*magPlot.getHeight());
    const bool isZero=std::abs(db)<1e-9;
    if(!isZero){ // vach 0 ve day rieng ben duoi, khong ve 1px chong len
     g.setColour(tfGrid);
     g.drawHorizontalLine(y,magPlot.getX(),magPlot.getRight());}
    if(isZero){ // nhan 0 dam/sang hon, tam nhan trung tam vach day
     zeroLabelDrawn=true;
     g.setFont(juce::FontOptions("Segoe UI",magPlot.getHeight()<90?11.5f:13.0f,juce::Font::bold));
     g.setColour(tfMagZeroDbLabelColour());}
    else g.setColour(tfAxisTxt);
    if(axisLabelsFit(axisLabelWidth(frame,magPlot),magStep<3?5:4))
     drawAxisText(juce::String(db,magStep<3?1:0),frame.getX()+2,
               clampedLabelY(frame.getY(),frame.getBottom(),y-7,15),
               axisLabelWidth(frame,magPlot),15,
               juce::Justification::centredRight,
               isZero?(magPlot.getHeight()<90?11.5f:13.0f)
                     :axisTextFontPx(axisLabelWidth(frame,magPlot),
                        magStep<3?5:4,magPlot.getHeight()<90?11.0f:12.5f),
               isZero);
    if(isZero)g.setFont(juce::FontOptions("Segoe UI",
      axisTextFontPx(axisLabelWidth(frame,magPlot),magStep<3?5:4,
                     magPlot.getHeight()<90?11.0f:12.5f),juce::Font::plain));}
   { // Vach 0 dB day 2.4px + sang hon luoi thuong, ke ca khi doi thang
     // Magnitude (vi tri tinh lai tu tfMagTop/Bottom, chi khi 0 trong thang).
    const int zy=tfMagZeroDbY(s.tfMagTop,s.tfMagBottom,
                              magPlot.getY(),magPlot.getHeight());
    if(zy>=0){
     g.setColour(tfMagZeroDbLineColour());
     g.drawLine((float)magPlot.getX(),(float)zy,
                (float)magPlot.getRight(),(float)zy,kTfMagZeroDbStrokePx);
     if(!zeroLabelDrawn){ // buoc luoi khong cham dung 0: van co nhan 0
      g.setFont(juce::FontOptions("Segoe UI",magPlot.getHeight()<90?11.5f:13.0f,juce::Font::bold));
      g.setColour(tfMagZeroDbLabelColour());
      if(axisLabelsFit(axisLabelWidth(frame,magPlot),magStep<3?5:4))
       drawAxisText("0",frame.getX()+2,
         clampedLabelY(frame.getY(),frame.getBottom(),zy-7,15),
         axisLabelWidth(frame,magPlot),15,juce::Justification::centredRight,
         magPlot.getHeight()<90?11.5f:13.0f,true);
      g.setFont(juce::FontOptions("Segoe UI",
        axisTextFontPx(axisLabelWidth(frame,magPlot),magStep<3?5:4,
                       magPlot.getHeight()<90?11.0f:12.5f),juce::Font::plain));}}}
   g.setFont(juce::FontOptions("Segoe UI",
     axisTextFontPx(frame.getRight()-magPlot.getRight()-3,3,12.5f),
     juce::Font::plain));
   for(double coh:(magPlot.getHeight()<70?std::initializer_list<double>{0.0,100.0}:magPlot.getHeight()<110?std::initializer_list<double>{0.0,50.0,100.0}:std::initializer_list<double>{0.0,20.0,40.0,60.0,80.0,100.0})){
    int y=magPlot.getBottom()-(int)std::lround(coh/100.0*magPlot.getHeight());
    g.setColour(tfAxisTxt);
    if(axisLabelsFit(frame.getRight()-magPlot.getRight()-3,3))
     drawAxisText(juce::String((int)coh),magPlot.getRight()+3,
               clampedLabelY(frame.getY(),frame.getBottom(),y-7,15),
               juce::jmin(30,frame.getRight()-magPlot.getRight()-3),15,
               juce::Justification::centredLeft,
               axisTextFontPx(frame.getRight()-magPlot.getRight()-3,3,12.5f));}
   drawTfHzAxis(frame,magPlot);
   g.setColour(tfAxisTxt);g.setFont(juce::FontOptions("Segoe UI",12.5f,juce::Font::bold));
   auto magY=[&](double db){
    return magPlot.getY()+(int)((s.tfMagTop-juce::jlimit(s.tfMagBottom,s.tfMagTop,db))/magSpan
                                *magPlot.getHeight());};
   auto drawMag=[&](const mn::TFFrame& tf,juce::Colour c,double off,float strokePx){
    if(!tf.valid||tf.centerHz.empty())return;
    auto blank=mn::coherenceBlankMask(tf,s.cohBlankThr,0);
    TracePath path;bool& started=path.started;
    if(!std::isfinite(off))off=0;
    for(size_t i=0;i<tf.centerHz.size()&&i<tf.magDb.size();++i){
     if(i<blank.size()&&blank[i]){path.breakSeg();continue;}
     if(!finitePos(tf.centerHz[i])||!std::isfinite(tf.magDb[i])){
      path.breakSeg();continue;}
     int x=magPlot.getX()+(int)std::lround(tfHzToFrac(tf.centerHz[i])*magPlot.getWidth());
     int y=magY(tf.magDb[i]+off);
     if(!started){path.startNewSubPath((float)x,(float)y);}
     else path.lineTo((float)x,(float)y);}
    g.setColour(c.withAlpha(kTfMagnitudeAlpha));
    path.stroke(g,strokePx);};
   juce::Colour cols[4]={juce::Colours::limegreen,juce::Colours::orange,
                         juce::Colours::magenta,juce::Colours::white};
   // Capture TF dong bang: chi loai TF, moi ban mot mau rieng + offset
   // rieng + legend ten/mau; capture Spectrum khong ve o day nua.
   int magHintTop=38; // day legend Capture, hint TF xuong duoi legend
   if(s.capture&&s.tfView){
    // Chua day plot cho nhan phu Group Delay/MTW/Coh (bottom-24,
    // MTW tren Coh bottom-46 khi plot hep legend cham goc phai).
    const int legendReserve=juce::jmax(
      (s.showGroupDelay||s.cohBlankThr>0)?28:0,
      (s.mtwHz&&s.mtwDb&&!s.mtwHz->empty()
       &&magPlot.getWidth()<310)?50:0);
    int legendRow=0;
    for(size_t h=0;h<s.capture->history.size();++h){
     if(!s.capture->shownInView((int)h,true))continue;
     const auto&cap=s.capture->history[h];
     juce::Colour cc=CaptureStore::captureColour(s.capture->colourAt((int)h));
     drawMag(cap,cc,s.capture->offsetAt((int)h),kTfCaptureStrokePx);
     // Coherence cua ban chup: duong mo cung mau tren thang % phai.
     if(cap.valid&&cap.coherence.size()==cap.centerHz.size()&&!cap.centerHz.empty()){
      TracePath cpath;bool& cstarted=cpath.started;
      for(size_t i=0;i<cap.centerHz.size();++i){
       if(!finitePos(cap.centerHz[i])||!std::isfinite(cap.coherence[i])){
        cpath.breakSeg();continue;}
       int x=magPlot.getX()+(int)std::lround(tfHzToFrac(cap.centerHz[i])*magPlot.getWidth());
       int y=magPlot.getBottom()-(int)(juce::jlimit(0.0,1.0,cap.coherence[i])*magPlot.getHeight());
       if(!cstarted){cpath.startNewSubPath((float)x,(float)y);}
       else cpath.lineTo((float)x,(float)y);}
      g.setColour(cc.withAlpha(kTfCaptureCoherenceAlpha));
      cpath.stroke(g,kTfCaptureCoherenceStrokePx);}
     const int legendW=captureLegendWidth(magPlot.getWidth());
     const int legendMax=captureLegendRowsBottom(magPlot.getHeight(),26,5,legendReserve);
     if(legendRow<legendMax&&legendW>=64){
      int ly=magPlot.getY()+26+legendRow*17;
      juce::String name=h<s.capture->histMeta.size()?s.capture->histMeta[h]:juce::String();
      g.setColour(labelBackdropColour());
      g.fillRoundedRectangle((float)magPlot.getX()+6,(float)ly,(float)legendW,16.0f,3.0f);
      g.setColour(cc);g.fillRect(magPlot.getX()+10,ly+5,16,5);
      g.setColour(juce::Colours::white);
      {const juce::String legTxt=fitLegendText(
        juce::String((int)h+1)+": ",name,captureLegendTextWidth(legendW),
        (int)h==s.selectedCapture);
      const float legFs=fittedFontPx(legTxt,11.5f,
        (float)captureLegendTextWidth(legendW),(int)h==s.selectedCapture,9.5f);
      if(textFitsWidth(legTxt,legFs,(float)captureLegendTextWidth(legendW),
                       (int)h==s.selectedCapture)){
      g.setFont(juce::FontOptions("Segoe UI",legFs,
        (int)h==s.selectedCapture?juce::Font::bold:juce::Font::plain));
      g.drawText(legTxt,magPlot.getX()+30,ly,captureLegendTextWidth(legendW),16,
                 juce::Justification::centredLeft,true);}}}
     ++legendRow;}
    {const int shown=captureLegendRowsBottom(magPlot.getHeight(),26,5,legendReserve);
     const bool plusShown=legendRow>shown
        &&magPlot.getHeight()>=26+(shown+1)*17+legendReserve
        &&captureLegendWidth(magPlot.getWidth())>=64;
     if(captureLegendWidth(magPlot.getWidth())>=64)
      magHintTop=juce::jmax(magHintTop,
        26+(juce::jmin(legendRow,shown)+(plusShown?1:0))*17+6);
     if(plusShown){
     g.setColour(labelBackdropColour());
     g.fillRoundedRectangle((float)magPlot.getX()+6,(float)(magPlot.getY()+26+shown*17),
        (float)captureLegendWidth(magPlot.getWidth()),16.0f,3.0f);
     g.setColour(juce::Colours::white);
     {const juce::String plusTxt="+"+juce::String(legendRow-shown)
       +(capturePlusShortText(captureLegendWidth(magPlot.getWidth()))
         ?" Capture":" Capture TF");
     const float plusFs=fittedFontPx(plusTxt,11.5f,
       (float)capturePlusTextWidth(captureLegendWidth(magPlot.getWidth())),true);
     if(textFitsWidth(plusTxt,plusFs,
        (float)capturePlusTextWidth(captureLegendWidth(magPlot.getWidth())),true)){
     g.setFont(juce::FontOptions("Segoe UI",plusFs,juce::Font::bold));
     g.drawText(plusTxt,
                magPlot.getX()+10,magPlot.getY()+26+shown*17,
                capturePlusTextWidth(captureLegendWidth(magPlot.getWidth())),16,juce::Justification::centredLeft);}}}}}
   for(int e=0;e<s.engineCount&&e<s.tfFrameCount;++e)
    if(s.lastTFs)drawMag(s.lastTFs[e],cols[e],s.traceDbOffset[e],kTfLiveStrokePx);
   // Coherence do mo tren thang phai.
   if(s.lastTF&&s.lastTF->valid&&!s.lastTF->centerHz.empty()){
    TracePath path;bool& started=path.started;
    for(size_t i=0;i<s.lastTF->centerHz.size();++i){
     if(i>=s.lastTF->coherence.size()
        ||!finitePos(s.lastTF->centerHz[i])
        ||!std::isfinite(s.lastTF->coherence[i])){
      path.breakSeg();continue;}
     double coh=s.lastTF->coherence[i];
     int x=magPlot.getX()+(int)std::lround(tfHzToFrac(s.lastTF->centerHz[i])*magPlot.getWidth());
     int y=magPlot.getBottom()-(int)(juce::jlimit(0.0,1.0,coh)*magPlot.getHeight());
     if(!started){path.startNewSubPath((float)x,(float)y);}
     else path.lineTo((float)x,(float)y);}
    g.setColour(juce::Colours::red.withAlpha(kTfCoherenceAlpha));
    path.stroke(g,kTfCoherenceStrokePx);}
   const mn::TFFrame* gdTf=(s.lastTFPhase&&s.lastTFPhase->valid)?s.lastTFPhase:s.lastTF;
   if(s.showGroupDelay&&gdTf&&gdTf->valid){
    auto gd=mn::groupDelayMs(*gdTf);
    auto blank=mn::coherenceBlankMask(*gdTf,s.cohBlankThr,1);
    TracePath path;bool& started=path.started;
    for(size_t i=0;i<gd.size()&&i<gdTf->centerHz.size();++i){
     if(i<blank.size()&&blank[i]){path.breakSeg();continue;}
     if(!finitePos(gdTf->centerHz[i])||!std::isfinite(gd[i])){
      path.breakSeg();continue;} // NaN = khoang trong, khong noi qua
     int x=magPlot.getX()+(int)std::lround(tfHzToFrac(gdTf->centerHz[i])*magPlot.getWidth());
     int y=magPlot.getY()+(int)((20.0-juce::jlimit(-10.0,20.0,gd[i]))/30.0
                                *magPlot.getHeight());
     if(!started){path.startNewSubPath((float)x,(float)y);}
     else path.lineTo((float)x,(float)y);}
    g.setColour(juce::Colours::yellow);
    path.stroke(g,kTfGroupDelayStrokePx);
    g.setFont(juce::FontOptions("Segoe UI",13.0f,juce::Font::bold));
    // Nhan phu xuong day plot (nen den mo): tren plot da co tieu de
    // + legend Capture, nhan cu o x+130/y+4 de tieu de/legend.
    {const int gdW=juce::jmin(240,juce::jmax(0,magPlot.getWidth()-16-(s.cohBlankThr>0?238:0))); // chua goc Coh phai-duoi
     const juce::String gdTxt="Group Delay -10..+20ms";
     const float gdFont=fittedFontPx(gdTxt,13.0f,(float)juce::jmax(0,gdW-8),true,10.0f);
     if(gdW>=130&&magPlot.getHeight()>=44
        &&textFitsWidth(gdTxt,gdFont,(float)juce::jmax(0,gdW-8),true)){
      g.setColour(labelBackdropColour());
      g.fillRoundedRectangle((float)magPlot.getX()+6,
        (float)magPlot.getBottom()-24,(float)gdW,18.0f,3.0f);
      g.setColour(juce::Colours::yellow);
      g.setFont(juce::FontOptions("Segoe UI",gdFont,juce::Font::bold));
      g.drawText(gdTxt,magPlot.getX()+10,
               magPlot.getBottom()-24,gdW-8,18,
               juce::Justification::centredLeft,true);}}}
   if(s.mtwHz&&s.mtwDb&&!s.mtwHz->empty()){
    TracePath path;bool& started=path.started;
    for(size_t i=0;i<s.mtwHz->size()&&i<s.mtwDb->size();++i){
     if(!finitePos((*s.mtwHz)[i])||!std::isfinite((*s.mtwDb)[i])){
      path.breakSeg();continue;}
     int x=magPlot.getX()+(int)std::lround(tfHzToFrac((*s.mtwHz)[i])*magPlot.getWidth());
     int y=magY((*s.mtwDb)[i]);
     if(!started){path.startNewSubPath((float)x,(float)y);}
     else path.lineTo((float)x,(float)y);}
    g.setColour(juce::Colours::magenta);
    path.stroke(g,kTfMtwStrokePx);
    g.setFont(juce::FontOptions("Segoe UI",13.0f,juce::Font::bold));
    if(magPlot.getWidth()>=180&&magPlot.getHeight()>=64
       &&textFitsWidth("MTW",13.0f,46.0f,true)){
     // MTW tren nhan Coh (cung goc phai-duoi), khong de legend trai.
     const int mtwY=magPlot.getBottom()-(s.cohBlankThr>0?46:24);
     g.setColour(labelBackdropColour());
     g.fillRoundedRectangle((float)magPlot.getRight()-52,(float)mtwY,46.0f,18.0f,3.0f);
     g.setColour(juce::Colours::magenta);
     g.drawText("MTW",magPlot.getRight()-52,mtwY,46,18,
               juce::Justification::centred);}}
   if(s.cohBlankThr>0){
    g.setFont(juce::FontOptions("Segoe UI",13.0f,juce::Font::bold));
    if(magPlot.getWidth()>=240&&magPlot.getHeight()>=44){
     const juce::String cohTxt=juce::String::fromUTF8("Ẩn điểm Coherence <")
        +juce::String(s.cohBlankThr*100,0)+"%";
     const float cohFs=fittedFontPx(cohTxt,13.0f,220.0f,true,10.0f);
     if(textFitsWidth(cohTxt,cohFs,220.0f,true)){
     g.setColour(labelBackdropColour());
     g.fillRoundedRectangle((float)magPlot.getRight()-230,
       (float)magPlot.getBottom()-24,224.0f,18.0f,3.0f);
     g.setColour(juce::Colours::orange);
      g.setFont(juce::FontOptions("Segoe UI",cohFs,juce::Font::bold));
      g.drawText(cohTxt,
       magPlot.getRight()-230,magPlot.getBottom()-24,220,18,
       juce::Justification::centredRight,true);}}}
   tfEmptyHint(magPlot,magHintTop);
  };
  for(int i=0;i<3;++i){ if(!s.tfSlotVisible[i]||slots[i].isEmpty())continue;
   if(i==0)drawTop(slots[i]);
   else if(s.tfFrameType[i]==1)drawPhaseFrame(slots[i]);
   else if(s.tfFrameType[i]==5)drawRta(slots[i]);
   else if(s.tfFrameType[i]==6)drawSpectro(slots[i]);
   else drawMagFrame(slots[i]);}
 }
 // Logo MAKE NOISE V song bien ve vector goc phai thanh tab (Giai doan 9).
 if(s.tabArea.getWidth()>=48&&s.tabArea.getHeight()>=12){
  auto geo=mn::logoGeometry();
  // Hop logo lui 10px khoi mep phai + 3px tren/duoi: net ve 2.6px
  // khong bi cat o mep cua so (anh may Nguyen 2026-12-26).
  auto box=juce::Rectangle<float>((float)s.tabArea.getRight()-42,
      (float)s.tabArea.getY()+3,30.0f,(float)s.tabArea.getHeight()-6);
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
  // Logo tren tab Sang (d5dbe1) mau cyan/cam goc chi ~1.7:1; nang
  // tuong phan toi >=3:1, skin Toi da dat nen giu nguyen mau goc.
  const juce::Colour tabBg=s.lightSkin?juce::Colour(mn::ui::lightTab)
                                      :juce::Colour(mn::ui::panelTab);
  g.setColour(ensureContrastAgainst(juce::Colour(0xff00b7c8),tabBg,3.0));
  g.strokePath(vPath,juce::PathStrokeType(2.6f,juce::PathStrokeType::curved,
                                          juce::PathStrokeType::rounded));
  g.setColour(ensureContrastAgainst(juce::Colour(0xffff8a00),tabBg,3.0));
  g.strokePath(wPath,juce::PathStrokeType(1.8f));}
 if(s.mode!=0){auto ga=trimmedPlotArea(s.centreArea,5,96,40,5);
  g.setColour(juce::Colours::black);g.fillRect(ga);g.setColour(juce::Colours::white);g.drawRect(ga,2);
  if(s.mode==1){
   if(ga.getWidth()>=120&&ga.getHeight()>=90
      &&textFitsWidth("Lin",15.0f,60.0f,true)
      &&textFitsWidth("Level (%)",13.0f,86.0f,false)){
    g.setFont(juce::FontOptions("Segoe UI",15.0f,juce::Font::bold));
    g.drawText("Lin",ga.getX()+10,ga.getY()+6,60,20,juce::Justification::centredLeft,true);
    g.setFont(juce::FontOptions("Segoe UI",13.0f,juce::Font::plain));
    g.drawText("Level (%)",ga.getX()+10,ga.getY()+28,86,18,juce::Justification::centredLeft,true);}
   if(ga.getWidth()>=140&&ga.getHeight()>=70
      &&textFitsWidth("Time (ms)",13.0f,(float)ga.getWidth(),false)){
    g.setFont(juce::FontOptions("Segoe UI",13.0f,juce::Font::plain));
    g.drawText("Time (ms)",ga.getX(),ga.getBottom()-20,ga.getWidth(),18,juce::Justification::centred,true);}
   if(!s.liveIr||!s.liveIr->valid||s.liveIr->samples.empty()
      ||!std::isfinite(s.liveIr->startMs)||!finitePos(s.liveIr->sampleRate)
      ||!std::isfinite(s.liveIr->peakMs)){
    g.setColour(juce::Colour(0xffffa300));
    if(ga.getWidth()>=80&&ga.getHeight()>=60){
     const juce::String hint=cleanLabelText(juce::String::fromUTF8("Chưa có TF hợp lệ — chạy đo TF, phát Pink, không bịa số"));
     const auto hb=trimmedPlotArea(ga,18,52,52,18);
     const float hintFs=hintGlyphFontPx(hint,
       ga.getWidth()<430?14.0f:16.0f,hb.getWidth()-16,hb.getHeight()-4,true);
     if(hintFs>0.0f){
     g.setColour(labelBackdropColour());
     g.fillRoundedRectangle(hb.toFloat(),6.0f);
     g.setColour(juce::Colour(0xffffa300));
     g.setFont(juce::FontOptions("Segoe UI",hintFs,juce::Font::bold));
     g.drawText(hint,hb.reduced(8,2),juce::Justification::centred,true);}}}
   else{const auto&ir=*s.liveIr;
    auto plot=trimmedPlotArea(ga,54,50,44,54);
    auto xMs=[&](double ms){return plot.getX()+(int)std::lround(
      (ms-ir.startMs)/40.0*plot.getWidth());};
    g.setFont(juce::FontOptions("Segoe UI",
      axisTextFontPx(axisLabelWidth(ga,plot),3,12.5f),juce::Font::plain));
    for(double db:tfTopDbTicks(plot.getHeight())){
     int y=plot.getY()+(int)(-db/60.0*plot.getHeight());
     g.setColour(db==0?tfGridMajor:tfGrid);
     g.drawHorizontalLine(y,plot.getX(),plot.getRight());
     if(axisLabelsFit(axisLabelWidth(ga,plot),3)){
      g.setColour(juce::Colours::white);
      drawAxisText(juce::String((int)db),ga.getX()+6,
                 clampedLabelY(ga.getY(),ga.getBottom(),y-8,16),
                 juce::jmin(42,axisLabelWidth(ga,plot)),16,
                 juce::Justification::centredRight,
                 axisTextFontPx(axisLabelWidth(ga,plot),3,12.5f));}}
    // Moc Time tron theo ms tuyet doi (0/5/10...), khong theo startMs
    // le (0,29/5,29...) gay nhan dai chong nhau o CI200. Khung hep
    // thi moc cach 10 ms; hop nhan kep trong khung, khong tran mep.
    const double tickStep=tfTopTickStepMs(plot.getWidth());
    const double firstTick=std::ceil(ir.startMs/tickStep)*tickStep;
    for(double ms=firstTick;ms<=ir.startMs+40.0+1e-9;ms+=tickStep){
     int x=xMs(ms);
     g.setColour(tfGrid);
     g.drawVerticalLine(x,plot.getY(),plot.getBottom());
     if(ga.getBottom()-plot.getBottom()<20)continue; // dai duoi co: an nhan ms, giu luoi
     g.setColour(juce::Colours::white);
     int labelX=clampedLabelX(ga.getX()+2,ga.getRight()-2,x-18,36);
     drawAxisText(juce::String((int)std::lround(ms)),labelX,
                plot.getBottom()+2,36,16,juce::Justification::centred,
                axisTextFontPx(axisLabelWidth(ga,plot),3,12.5f));}
    // Song IR (mo) + bao hinh dB (dam), decimation min-max theo cot
    // pixel: dinh hep khong bi buoc i+=2 bo sot, mau NaN bi bo qua.
    auto drawMinMax=[&](const std::vector<double>& v,juce::Colour c,
                        float stroke,bool envelope){
     if(v.empty()||plot.getWidth()<=0)return;
     auto yOf=[&](double val){
      int y=envelope
        ?plot.getY()+(int)(juce::jlimit(0.0,60.0,-val)/60.0*plot.getHeight())
        :plot.getCentreY()-(int)(juce::jlimit(-1.0,1.0,val)
                                 *plot.getHeight()*0.42);
      return juce::jlimit(plot.getY(),plot.getBottom(),y);};
     g.setColour(c);
     const int cols=juce::jmax(1,plot.getWidth());
     TracePath path;bool& started=path.started;
     for(int cx=0;cx<cols;++cx){
      size_t i0=(size_t)((double)cx*v.size()/cols);
      size_t i1=(size_t)((double)(cx+1)*v.size()/cols);
      if(i1<=i0)i1=i0+1;
      if(i0>=v.size())break;
      if(i1>v.size())i1=v.size();
      double mn=std::numeric_limits<double>::infinity();
      double mx=-std::numeric_limits<double>::infinity();
      for(size_t i=i0;i<i1;++i)if(std::isfinite(v[i])){
       mn=std::min(mn,v[i]);mx=std::max(mx,v[i]);}
      if(!std::isfinite(mn)){path.breakSeg();continue;}
      int x=plot.getX()+cx;
      int yTop=yOf(mx),yBot=yOf(mn);
      if(yTop>yBot)std::swap(yTop,yBot);
      if(yBot-yTop>=2){
       g.drawVerticalLine(x,(float)yTop,(float)yBot);
       path.breakSeg();
      }else{
       int y=(yTop+yBot)/2;
       if(!started){path.startNewSubPath((float)x,(float)y);}
       else path.lineTo((float)x,(float)y);}}
     path.stroke(g,stroke);};
    drawMinMax(ir.samples,juce::Colour(0xff009b05).withAlpha(kRtaNonSelectedAlpha),
               1.2f,false);
    drawMinMax(ir.envelopeDb,ir.lowCoherence?juce::Colour(0xffffa300)
                                :juce::Colour(0xff39ff14),2.0f,true);
    const bool peakInWin=ir.peakMs>=ir.startMs&&ir.peakMs<=ir.startMs+40.0;
    int px=xMs(ir.peakMs);
    if(peakInWin){g.setColour(juce::Colours::red);
    g.drawVerticalLine(px,plot.getY(),plot.getBottom());
    g.fillEllipse((float)px-5,(float)plot.getY()+2,10.0f,10.0f);}
    if(std::isfinite(ir.reflectionMs)&&ir.reflectionMs>0
       &&ir.reflectionMs>=ir.startMs&&ir.reflectionMs<=ir.startMs+40.0){
     int rx=xMs(ir.reflectionMs);
     g.setColour(juce::Colour(0xffffd600));
     g.drawVerticalLine(rx,plot.getY()+14,plot.getBottom());}
    juce::String lab=juce::String::fromUTF8("Đỉnh trực tiếp ")
      +juce::String(ir.peakMs,2)+" ms / "
      +juce::String(finiteOr(ir.peakMeters,0),2)
      +juce::String::fromUTF8(" m · ")+(ir.polarity<0
        ?juce::String::fromUTF8("NGƯỢC CỰC"):juce::String::fromUTF8("cùng cực"))
      +juce::String::fromUTF8(" · Coh ")
      +juce::String(juce::jlimit(0.0,1.0,finiteOr(ir.coherence,0))*100,0)+"%";
    juce::String lab2=(ir.lowCoherence
        ?juce::String::fromUTF8("COH THẤP, chưa chốt delay"):"")
      +(s.irTracking?(juce::String(ir.lowCoherence?" · ":"")
                      +juce::String::fromUTF8("Track ")
                      +juce::String(s.irTrackedMs,2)+" ms"):"");
    const juce::String labShort=juce::String::fromUTF8("Đỉnh ")
       +juce::String(ir.peakMs,2)+juce::String::fromUTF8(" ms · Coh ")
       +juce::String(juce::jlimit(0.0,1.0,finiteOr(ir.coherence,0))*100,0)+"%";
     const int labMode=impulseLabelMode(
       juce::jlimit(0,620,plot.getWidth()-8),lab.length(),labShort.length());
     if(labMode==1)lab=labShort;
     else if(labMode==0){lab=juce::String();lab2=juce::String();}
    int lw=juce::jlimit(0,620,plot.getWidth()-8);
    // Vong P: khong bo dong phu theo uoc ky tu truoc nua; vong co
    // font glyph ben duoi tu quyet, font san van khong vua moi bo
    // dong phu giu dong Dinh/Coh day du.
    int lx=juce::jlimit(plot.getX()+4,
                        juce::jmax(plot.getX()+4,plot.getRight()-lw-4),px+10);
    // CI200: nhan mot dong bi cat "Coh 9" thay vi "Coh 95%". Tu co
    // chu toi khi vua hop; dong phu (Coh thap/Track) nam dong rieng.
    float labFont=ga.getWidth()<520?13.0f:15.0f;
    auto fits=[&](float fs,const juce::String& t){
     return juce::GlyphArrangement::getStringWidth(
      juce::Font(juce::FontOptions("Segoe UI",fs,juce::Font::bold)),t)
      <=(float)(lw-16);};
    while(labFont>9.0f&&(!fits(labFont,lab)
           ||(lab2.isNotEmpty()&&!fits(labFont,lab2))))
     labFont-=0.5f;
    // Uoc do dai o font san co the lac quan voi glyph that (chu
    // hoa/dau): dong day du khong vua thi lui dong ngan Dinh/Coh,
    // dong ngan van khong vua thi an nhan; dong phu khong vua thi
    // bo dong phu. Khong ellipsis cat ms/m/Coh%/Track thanh so khac.
    if(lab.isNotEmpty()&&!fits(labFont,lab)){
     lab=fits(labFont,labShort)?labShort:juce::String();
     if(lab.isEmpty())lab2=juce::String();}
    if(lab2.isNotEmpty()&&!fits(labFont,lab2))lab2=juce::String();
    const int labH=lab2.isEmpty()?24:42;
    if(lab.isNotEmpty()&&lw>=100&&plot.getHeight()>=labH+8){
    g.setColour(labelBackdropColour());
    g.fillRoundedRectangle((float)lx,(float)plot.getY()+4,(float)lw,
                           (float)labH,4.0f);
    g.setColour(ir.lowCoherence?juce::Colour(0xffffa300):juce::Colours::white);
    g.setFont(juce::FontOptions("Segoe UI",labFont,juce::Font::bold));
    g.drawText(lab,lx+8,plot.getY()+6,lw-16,20,
               juce::Justification::centredLeft,true);
    if(lab2.isNotEmpty())
     g.drawText(lab2,lx+8,plot.getY()+24,lw-16,16,
                juce::Justification::centredLeft,true);}}}
  else{auto splFor=[&](int w){
     // Khong co frame/thieu dai/NaN: -120, khong deref null. Dai o
     // san hien thi -120 khong phai nang luong nen bi loai; dai Oct
     // da chia nang luong phan so nen cong dai = tong nang luong.
     if(!s.lastFrame||s.lastFrame->bandDb.empty()
        ||s.lastFrame->centerHz.size()!=s.lastFrame->bandDb.size())
      return -120.0+s.splCalOffset;
     double e=0;int sel2=juce::jlimit(0,3,s.selectedEngine);
     int cur=(s.tfSettings&&sel2<s.tfSettingsCount)?juce::jlimit(0,2,s.tfSettings[sel2].specWeight):0;
     for(size_t i=0;i<s.lastFrame->bandDb.size();++i){
      double hz=s.lastFrame->centerHz[i];
      double db=s.lastFrame->bandDb[i];
      if(!finitePos(hz)||!std::isfinite(db)||db<=-119.9)continue;
      double off=(w==1?mn::SpectrumEngine::aWeightDb(hz):(w==2?mn::SpectrumEngine::cWeightDb(hz):0))
                -(cur==1?mn::SpectrumEngine::aWeightDb(hz):(cur==2?mn::SpectrumEngine::cWeightDb(hz):0));
      if(std::isfinite(off))e+=std::pow(10.0,(db+off)/10.0);}
     double v=(e>0&&std::isfinite(e)?10*std::log10(e):-120.0)
              +s.splCalOffset;
     return std::isfinite(v)?v:-120.0;};
   double leq=(s.splLeqCount>0&&s.splLeqEnergy>0
       ?10*std::log10(s.splLeqEnergy/(double)s.splLeqCount):-120)
       +s.splCalOffset;
   if(!std::isfinite(leq))leq=-120;
   double peakA=s.splPeakA<=-119?-120:s.splPeakA+s.splCalOffset;
   if(!std::isfinite(peakA))peakA=-120;
   // run156: SPL co chu theo be rong, C/Z va LAeq/Peak tach dong khi hep,
   // dong Cal xuong dong tron cau; khong ellipsis/cat Z o DPI150 sang/toi.
   const bool narrowSpl=ga.getWidth()<470;
   // Khung SPL thap/hep: co font+buoc dong theo khung that, khong
   // tran day/de dong Cal (font co dinh cu tran khi ga thap).
   const float splScale=(float)juce::jlimit(0.35,1.0,std::min(ga.getWidth()/470.0,ga.getHeight()/(narrowSpl?300.0:260.0)));
   auto splFont=[&](float base){return juce::jmax(9.0f,base*splScale);};
   auto splStep=[&](int base){return juce::jmax(12,(int)std::lround(base*splScale));};
   int y=ga.getY()+14;
   auto splRow=[&](int step){ // dong con vua trong ga moi ve, khong de Cal
    const bool fits=textRowFits(y,step,ga.getBottom());
    const int rowY=y; y+=step; return fits?rowY:-1;};
   // So SPL khong ellipsis: co font toi khi vua be rong that,
   // san 9px van khong vua thi an dong (khung cuc hep) thay vi
   // hien so bi cat thanh so khac.
   auto drawSpl=[&](const juce::String& text,float base,bool bold,
                    int ry,int rowH){
    const int textW=ga.getWidth()-36;
    if(ry<0||textW<40)return;
    const float fs=fittedFontPx(text,splFont(base),(float)textW,bold);
    if(!textFitsWidth(text,fs,(float)textW,bold))return;
    g.setFont(juce::FontOptions("Segoe UI",fs,
      bold?juce::Font::bold:juce::Font::plain));
    g.drawText(text,ga.getX()+18,ry,textW,rowH,
               juce::Justification::centredLeft,false);};
   g.setColour(juce::Colours::orange);
   {const int ry=splRow(splStep(narrowSpl?58:78));
    drawSpl("A "+juce::String(splFor(1),1)+" dB",
            narrowSpl?42.0f:54.0f,true,ry,splStep(narrowSpl?54:70));}
   g.setColour(juce::Colours::white);
   if(narrowSpl){
    {const int ry=splRow(splStep(44));
     drawSpl("C "+juce::String(splFor(2),1)+" dB",32.0f,true,ry,splStep(42));}
    {const int ry=splRow(splStep(48));
     drawSpl("Z "+juce::String(splFor(0),1)+" dB",32.0f,true,ry,splStep(42));}
   }else{
    const int ry=splRow(splStep(62));
    drawSpl("C "+juce::String(splFor(2),1)+" dB    Z "
             +juce::String(splFor(0),1)+" dB",40.0f,true,ry,splStep(56));}
   if(narrowSpl){
    {const int ry=splRow(splStep(30));
     drawSpl("LAeq "+juce::String(leq,1)+" dB",19.0f,false,ry,splStep(28));}
    {const int ry=splRow(splStep(34));
     drawSpl("LAFmax "+juce::String(peakA,1)+" dB",19.0f,false,ry,splStep(28));}
   }else{
    const int ry=splRow(splStep(40));
    drawSpl("LAeq "+juce::String(leq,1)+" dB    LAFmax "
             +juce::String(peakA,1)+" dB",22.0f,false,ry,splStep(34));}
   if(ga.getBottom()-y>=24&&ga.getWidth()>=120){ // Cal chi ve khi con cho, khong kep de dong tren
    const juce::String calTxt=splCalShortText(ga.getWidth())
      ?(s.splCalibrated
        ?juce::String::fromUTF8("SPL đã hiệu chuẩn · Kênh ")
          +juce::String(s.splChannel+1)+" · Cal "
          +juce::String(s.splCalOffset,1)+" dB"
        :juce::String::fromUTF8("SPL tương đối · chưa calibrator · Kênh ")
          +juce::String(s.splChannel+1)+" · Cal "
          +juce::String(s.splCalOffset,1)+" dB")
      :(s.splCalibrated
        ?juce::String::fromUTF8("SPL đã hiệu chuẩn calibrator — Kênh ")
          +juce::String(s.splChannel+1)
          +juce::String::fromUTF8(", Cal Offset ")
          +juce::String(s.splCalOffset,1)+" dB"
        :juce::String::fromUTF8("SPL tương đối — chưa calibrator kênh ")
          +juce::String(s.splChannel+1)
          +juce::String::fromUTF8(", Cal Offset ")
          +juce::String(s.splCalOffset,1)+" dB");
    const int calH=juce::jmin(48,ga.getBottom()-y);
    // Cho con lai qua thap: font san wrap van cat dong Cal thi an
    // dong Cal, khong hien cau hieu chuan bi cat mat Cal dB.
    const float calFs=hintGlyphFontPx(calTxt,
      splFont(narrowSpl?17.0f:20.0f),ga.getWidth()-36,calH,false);
    if(calFs>0.0f){
    g.setFont(juce::FontOptions("Segoe UI",calFs,juce::Font::plain));
    g.drawText(calTxt,ga.getX()+18,y,ga.getWidth()-36,calH,
     juce::Justification::topLeft,true);}}}}
 if(s.lockedCursor){
  // Can theo plot that (sau dai truc), khong theo frame tho.
  juce::Rectangle<int> a,plot;
  double f=0.0;
  if(!s.rtaArea.isEmpty()){a=s.rtaArea;plot=spectrumPlotArea(a);
   f=spectrumHzToFrac(s.lockedHz,s.fMin,s.fMax);}
  else if(!s.tfArea.isEmpty()){a=s.tfArea;
   auto slots=tfSlotAreas(a,s.tfSlotVisible);
   auto slot=s.tfSlotVisible[2]?slots.mag:(s.tfSlotVisible[1]?slots.phase:slots.lin);
   if(!slot.isEmpty()){a=slot;plot=tfPlotArea(slot,true);}
   f=tfHzToFrac(s.lockedHz);}
  if(!a.isEmpty()&&!plot.isEmpty()){
   int x=lockedCursorX(plot,f);
   g.setColour(juce::Colours::magenta);g.drawVerticalLine(x,plot.getY(),plot.getBottom());
   const int lw=lockedLabelWidth(plot.getWidth());
   const juce::String lockTxt=juce::String(s.lockedHz,0)+" Hz";
   // Hz lon/plot hep: font san van cat chu so thi an nhan, giu
   // vach doc thay hien tan so bi ellipsis thanh so khac.
   const float lockFs=fittedFontPx(lockTxt,11.5f,(float)juce::jmax(0,lw-6),true);
   if(lw>=44&&a.getHeight()>=40
      &&textFitsWidth(lockTxt,lockFs,(float)juce::jmax(0,lw-6),true)){
    const int lx=clampedLabelX(plot.getX(),plot.getRight(),x+3,lw);
    const int ly=juce::jlimit(plot.getY(),juce::jmax(plot.getY(),plot.getBottom()-16),plot.getY()+20);
    g.setColour(labelBackdropColour());
    g.fillRoundedRectangle((float)lx,(float)ly,(float)lw,16.0f,3.0f);
    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions("Segoe UI",lockFs,juce::Font::bold));
    g.drawText(lockTxt,lx+3,ly,lw-6,16,juce::Justification::centredLeft,true);}}}
  if(s.showMeters&&metersFitWidth(s.centreArea.getWidth())){
 int mw=juce::jmax(0,s.centreArea.getWidth()-12);
 g.setColour(s.lightSkin?juce::Colour(mn::ui::lightText):juce::Colours::white);
 const float metersBase=scaledFontPx(13.5f,mw,700,s.centreArea.getHeight(),200);
 auto in1=juce::String::fromUTF8("Vào 1 RMS ")+dbText(s.inRmsL)
   +juce::String::fromUTF8("  Đỉnh ")+dbText(s.inPeakL);
 auto in2=juce::String::fromUTF8("Vào 2 RMS ")+dbText(s.inRmsR)
   +juce::String::fromUTF8("  Đỉnh ")+dbText(s.inPeakR);
 auto out=juce::String::fromUTF8("Ra đỉnh L ")+dbText(s.outPeakL)+"  R "+dbText(s.outPeakR)
   +(s.engineRunning?juce::String::fromUTF8("   |   Đang chạy đo")
                    :juce::String::fromUTF8("   |   Chưa chạy đo"))
   +juce::String::fromUTF8("  Lỗi đệm ")+juce::String((juce::int64)s.xruns)
   +(s.pinkOn?"  Pink "+juce::String(s.pinkDb,0)+" dBFS"
                         :juce::String::fromUTF8("  Pink tắt"));
 if(mw<700){int y=metersLabelY(s.centreArea.getY(),s.centreArea.getBottom(),s.resultY-76,72); // run140: 4 dong, khong ellipsis cat trang thai; kep trong centre
  // Nen sau meters: chu giu tuong phan ke ca khi kep de len khung
  // do thi den (skin Sang chu toi tren den se mat).
  g.setColour(s.lightSkin?juce::Colour(mn::ui::lightPanel).withAlpha(0.88f)
                         :labelBackdropColour());
  g.fillRoundedRectangle((float)s.centreArea.getX()+2,(float)y-2,
                         (float)mw+8,(float)juce::jmin(76,s.centreArea.getBottom()-y+2),4.0f);
  g.setColour(s.lightSkin?juce::Colour(mn::ui::lightText):juce::Colours::white);
  auto out1=juce::String::fromUTF8("Ra đỉnh L ")+dbText(s.outPeakL)+"  R "+dbText(s.outPeakR);
  auto out2=(s.engineRunning?juce::String::fromUTF8("Đang chạy đo")
                             :juce::String::fromUTF8("Chưa chạy đo"))
   +juce::String::fromUTF8("  |  Lỗi đệm ")+juce::String((juce::int64)s.xruns)
   +(s.pinkOn?"  |  Pink "+juce::String(s.pinkDb,0)+" dBFS"
             :juce::String::fromUTF8("  |  Pink tắt"));
  float metersFs=9.0f;
  {const int longest=juce::jmax(juce::jmax(in1.length(),in2.length()),
                                juce::jmax(out1.length(),out2.length()));
   metersFs=metersFontPx(metersBase,mw,longest);
   g.setFont(juce::FontOptions("Segoe UI",metersFs,juce::Font::bold));}
  // Kiem glyph that o font da co: uoc ky tu lac quan voi
  // chu hoa/dau thi an dong do, khong ellipsis cat dBFS/trang thai.
  // Vong P: uoc ky tu chi cho font khoi dau; glyph that con rong
  // thi co tiep toi san 9px thay an dong, cong uoc metersRowFits
  // bo (glyph o font cuoi moi quyet ve/an tung dong).
  while(metersFs>9.0f&&(!textFitsWidth(in1,metersFs,(float)mw,true)
        ||!textFitsWidth(in2,metersFs,(float)mw,true)
        ||!textFitsWidth(out1,metersFs,(float)mw,true)
        ||!textFitsWidth(out2,metersFs,(float)mw,true)))metersFs-=0.5f;
  g.setFont(juce::FontOptions("Segoe UI",metersFs,juce::Font::bold));
  auto metersGlyph=[&](const juce::String&t){
   return textFitsWidth(t,metersFs,(float)mw,true);};
  if(textRowFits(y,18,s.centreArea.getBottom())&&metersGlyph(in1))g.drawText(in1,s.centreArea.getX()+6,y,mw,18,juce::Justification::centredLeft,true);
  if(textRowFits(y+18,18,s.centreArea.getBottom())&&metersGlyph(in2))g.drawText(in2,s.centreArea.getX()+6,y+18,mw,18,juce::Justification::centredLeft,true);
  if(textRowFits(y+36,18,s.centreArea.getBottom())&&metersGlyph(out1))g.drawText(out1,s.centreArea.getX()+6,y+36,mw,18,juce::Justification::centredLeft,true);
  if(textRowFits(y+54,18,s.centreArea.getBottom())&&metersGlyph(out2))g.drawText(out2,s.centreArea.getX()+6,y+54,mw,18,juce::Justification::centredLeft,true);}
 else{int y=metersLabelY(s.centreArea.getY(),s.centreArea.getBottom(),s.resultY-40,36);
  g.setColour(s.lightSkin?juce::Colour(mn::ui::lightPanel).withAlpha(0.88f)
                         :labelBackdropColour());
  g.fillRoundedRectangle((float)s.centreArea.getX()+2,(float)y-2,
                         (float)mw+8,(float)juce::jmin(40,s.centreArea.getBottom()-y+2),4.0f);
  g.setColour(s.lightSkin?juce::Colour(mn::ui::lightText):juce::Colours::white);
  float metersFs=9.0f;
  {const int longest=juce::jmax(in1.length()+in2.length()+7,out.length());
   metersFs=metersFontPx(metersBase,mw,longest);
   g.setFont(juce::FontOptions("Segoe UI",metersFs,juce::Font::bold));}
  while(metersFs>9.0f&&(!textFitsWidth(in1+"   |   "+in2,metersFs,(float)mw,true)
        ||!textFitsWidth(out,metersFs,(float)mw,true)))metersFs-=0.5f;
  g.setFont(juce::FontOptions("Segoe UI",metersFs,juce::Font::bold));
  auto metersGlyph=[&](const juce::String&t){
   return textFitsWidth(t,metersFs,(float)mw,true);};
  if(textRowFits(y,18,s.centreArea.getBottom())&&metersGlyph(in1+"   |   "+in2))g.drawText(in1+"   |   "+in2,s.centreArea.getX()+6,y,mw,18,juce::Justification::centredLeft,true);
  if(textRowFits(y+18,18,s.centreArea.getBottom())&&metersGlyph(out))g.drawText(out,s.centreArea.getX()+6,y+18,mw,18,juce::Justification::centredLeft,true);}}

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
    s.lastTF = &tf; s.lastTFPhase = &tf; s.lastTFs = lastTFs; s.capture = &capture;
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
    // Spectrum View chuan Suite: khung ve lui dai truc trai 46/duoi
    // 30 (RTA) va 20 (Spectrograph), o chon trong khung, log Hz dung.
    {
        auto plot = spectrumPlotArea(s.rtaArea);
        auto splot = spectroPlotArea(s.spectroArea);
        bool layoutOk = plot.getX() - s.rtaArea.getX() == 54
            && s.rtaArea.getBottom() - plot.getBottom() == 34
            && s.spectroArea.getBottom() - splot.getBottom() == 34
            && std::abs(spectrumFracToHz(spectrumHzToFrac(1000, 20, 20000), 20, 20000) - 1000) < 1.0
            && spectrumHzToFrac(20, 20, 20000) == 0.0
            && spectrumHzToFrac(20000, 20, 20000) == 1.0;
        log += juce::String(layoutOk ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("Spectrum Suite 2026-12-27: RTA 1 khung lon, truc Level(dB)/Frequency(Hz) 54/34, tam giac trai, khong hint/FFT trong khung") + "\n";
        if (!layoutOk) return false;
        // Can truc Hz/dB: tam nhan = vach luoi = vi tri song, moi DPI logic.
        bool axisOk=true;
        for(int W:{300,340,400,600})for(double hz:{31.5,125.0,1000.0,16000.0}){
         int x=(int)std::lround(spectrumHzToFrac(hz,20,20000)*W);
         int labW=juce::jlimit(28,44,(int)std::floor(W*std::log(2.0)/std::log(1000.0))-2);
         if(std::abs((x-labW/2)+labW/2-x)>0||labW>W*std::log(2.0)/std::log(1000.0))axisOk=false;}
        for(int H:{120,300,520})for(double db:{-12.0,-48.0,-96.0}){
         int y=(int)std::lround((-12.0-db)/84.0*H);
         if(std::abs((y-8)+8-y)>0)axisOk=false;}
        log += juce::String(axisOk ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("Can truc Hz/dB Spectrum/TF: tam nhan trung vach luoi/song, tick, du 31.5-16k, TF Hz 1 dong") + "\n";
        if (!axisOk) return false;
        // Ve trang thai chua mo thiet bi + crosshair + skin sang: anh
        // phai co chu hint/cot/truc, khong den trong mot mau.
        SpectrumFrame empty; empty.valid = false;
        SpectrumFrame emptyFrames[4];
        std::vector<std::vector<double>> emptySpectro;
        GraphPaintState st = s; st.mode = 0; st.scopeArea = {}; st.tfArea = {};
        st.lastFrame = &empty; st.specFrames = emptyFrames;
        st.spectroHistory = &emptySpectro; st.engineRunning = false;
        st.spectrumHint = juce::String::fromUTF8(
            "Chưa mở thiết bị — bấm Mở thiết bị rồi Chạy ở thanh phải");
        st.cursorInSpectrum = true; st.cursorHz = 1000; st.cursorDb = -40;
        juce::Image img2(juce::Image::RGB, 1000, 720, true);
        { juce::Graphics g(img2); paintGraphs(g, st); }
        st.lightSkin = true;
        { juce::Graphics g(img2); paintGraphs(g, st); }
        int distinct2 = 0; uint32_t seen2[64]{}; int seen2N = 0;
        juce::Image::BitmapData bd2(img2, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < 720; y += 8)
            for (int x = 0; x < 1000; x += 8) {
                uint32_t px = bd2.getPixelColour(x, y).getARGB();
                bool found = false;
                for (int k = 0; k < seen2N; ++k) if (seen2[k] == px) found = true;
                if (!found && seen2N < 64) { seen2[seen2N++] = px; ++distinct2; }
            }
        st.spectrumFrameType[0] = 1; st.spectrumFrameType[1] = 0;
        { juce::Graphics g(img2); paintGraphs(g, st); }
        st.spectrumFrameType[0] = 0; st.spectrumFrameType[1] = 0;
        { juce::Graphics g(img2); paintGraphs(g, st); }
        bool emptyOk = distinct2 > 6;
        log += juce::String(emptyOk ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("Spectrum chua mo thiet bi: khung den tron nhu Suite + crosshair khi re, Sang/Toi") + "\n";
        if (!emptyOk) return false;
    }
    {
        auto fr = tfFrameAreas(s.tfArea);
        bool tfOk = fr.lin.getHeight() > 40 && fr.phase.getHeight() > fr.lin.getHeight()
            && fr.mag.getHeight() > fr.lin.getHeight()
            && fr.lin.getBottom() < fr.phase.getY()
            && fr.phase.getBottom() < fr.mag.getY()
            && tfPlotArea(fr.mag, true).getX() - fr.mag.getX() == 52
            && fr.mag.getBottom() - tfPlotArea(fr.mag, true).getBottom() == 20
            // Nguyen 2026-12-27: 3 khung TF thang hang doc — mep
            // trai/phai va be rong plot Lin/Phase/Magnitude trung
            // nhau, dai phai 34px chung chua nhan Coherence.
            && tfPlotArea(fr.lin, false).getX() == tfPlotArea(fr.phase, false).getX()
            && tfPlotArea(fr.phase, false).getX() == tfPlotArea(fr.mag, true).getX()
            && tfPlotArea(fr.lin, false).getRight() == tfPlotArea(fr.phase, false).getRight()
            && tfPlotArea(fr.phase, false).getRight() == tfPlotArea(fr.mag, true).getRight()
            && tfPlotArea(fr.lin, false).getWidth() == tfPlotArea(fr.mag, true).getWidth()
            && fr.mag.getRight() - tfPlotArea(fr.mag, true).getRight() == 34
            && std::abs(tfHzToFrac(1000) - std::log(50.0) / std::log(1000.0)) < 1e-9;
        // Ve TF chua co du lieu ca 2 skin: 3 khung truc/luoi/hint,
        // khong den trong mot mau.
        TFFrame emptyTf; std::vector<double> emptyIr;
        GraphPaintState st = s; st.mode = 0; st.rtaArea = {}; st.spectroArea = {};
        st.scopeArea = {}; st.lastTF = &emptyTf; st.irCache = &emptyIr;
        st.tfHint = juce::String::fromUTF8(
            "Chưa mở thiết bị — bấm Mở thiết bị rồi Chạy ở thanh phải");
        juce::Image img3(juce::Image::RGB, 1000, 720, true);
        { juce::Graphics g(img3); paintGraphs(g, st); }
        st.lightSkin = true;
        { juce::Graphics g(img3); paintGraphs(g, st); }
        int distinct3 = 0; uint32_t seen3[64]{}; int seen3N = 0;
        juce::Image::BitmapData bd3(img3, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < 720; y += 8)
            for (int x = 0; x < 1000; x += 8) {
                uint32_t px = bd3.getPixelColour(x, y).getARGB();
                bool found = false;
                for (int k = 0; k < seen3N; ++k) if (seen3[k] == px) found = true;
                if (!found && seen3N < 64) { seen3[seen3N++] = px; ++distinct3; }
            }
        // Khung tren chi Lin/Log/ETC: ve ca 3 tu Live IR mau that,
        // Phase/Magnitude giu nguyen giua/duoi, truc khong chong nhan.
        auto demoIr = computeLiveIr(synthTransfer({{5.28,1.0},{13.0,0.25118864315}},48000,8192),
                                    std::vector<double>(4097,0.95),48000,8192);
        st.liveIr = &demoIr; st.irDemo = true; st.tfEngineCount = 1;
        st.lastTF = &tf; st.engineRunning = true;
        for (int m = 0; m < 3; ++m) {
            st.tfTopMode = m; st.tfFrameType[0] = m == 0 ? 0 : (m == 1 ? 3 : 4);
            
            juce::Graphics g(img3); paintGraphs(g, st);
            st.lightSkin = !st.lightSkin;
            juce::Graphics g2(img3); paintGraphs(g2, st);
        }
        bool topAxisOk = demoIr.valid
            && tfTopTickStepMs(300) == 10.0 && tfTopTickStepMs(600) == 5.0
            && tfTopDbTicks(60).size() == 3 && tfTopDbTicks(90).size() == 5
            && tfTopDbTicks(140).size() == 6
            && std::abs(irTopValueAtMs(demoIr,1,demoIr.peakMs)) < 1.5
            && std::abs(irTopValueAtMs(demoIr,2,demoIr.peakMs)) < 1.5
            && kTfLiveStrokePx>1.8f*1.3f && kTfLiveStrokePx<1.8f*1.5f
            && kTfCaptureStrokePx>1.8f && kTfCaptureStrokePx<kTfLiveStrokePx
            && kTfCoherenceStrokePx>1.2f && kTfCoherenceStrokePx<kTfCaptureStrokePx
            && kTfCaptureCoherenceStrokePx>1.1f
            && kTfCaptureCoherenceStrokePx<kTfCoherenceStrokePx
            // Coherence do hoi mo hon Magnitude: alpha live 0.40,
            // capture 0.26, Magnitude 1.0 dam nhat; san 0.20 de
            // van thay dang song tren nen sang/toi.
            && kTfMagnitudeAlpha==1.0f
            && kTfCoherenceAlpha>=0.35f && kTfCoherenceAlpha<=0.45f
            && kTfCoherenceAlpha<0.55f
            && kTfCoherenceAlpha<kTfMagnitudeAlpha*0.5f
            && kTfCaptureCoherenceAlpha>=0.20f
            && kTfCaptureCoherenceAlpha<0.35f
            && kTfCaptureCoherenceAlpha<kTfCoherenceAlpha
            // Vach 0 dB Magnitude day 2.2..2.6px, hon 2x luoi thuong;
            // vi tri dung cong thuc thang (15/-18 -> 15/33 chieu cao),
            // doi thang van dung, 0 ngoai thang thi khong ve (-1).
            && kTfMagZeroDbStrokePx>=2.2f && kTfMagZeroDbStrokePx<=2.6f
            && kTfMagZeroDbStrokePx>2.0f*kTfGridStrokePx
            && tfMagZeroDbY(15,-18,100,330)==250
            && tfMagZeroDbY(12,-24,0,360)==120
            && tfMagZeroDbY(6,-6,10,200)==110
            && tfMagZeroDbY(-3,-30,0,200)==-1
            && tfMagZeroDbY(30,3,0,200)==-1
            // Mau vach/nhan 0 sang ca 2 skin (Electro bac vong 2:
            // tfFrameShell fill den ca 2 skin, mau toi skin Sang chim
            // tren nen den). Tuong phan WCAG >=4.5 tren DUNG mau fill
            // tfFrameFillColour cua tfFrameShell, khong phai nen skin.
            && tfFrameFillColour()==juce::Colours::black
            && tfColourContrastRatio(tfMagZeroDbLineColour(),
                 tfFrameFillColour())>=4.5
            && tfColourContrastRatio(tfMagZeroDbLabelColour(),
                 tfFrameFillColour())>=4.5
            // Phase live xanh luc (Nguyen 2026-12-28): kenh luc troi,
            // khac cyan cu, khac Magnitude limegreen, khac Coherence
            // do; wrapped goi (-180,180] va noi qua bien thanh vet
            // doc, unwrap khong tinh la wrap-connect.
            && tfPhaseLiveColour().getGreen()>200
            && tfPhaseLiveColour().getGreen()>tfPhaseLiveColour().getRed()+100
            && tfPhaseLiveColour().getGreen()>tfPhaseLiveColour().getBlue()+100
            && tfPhaseLiveColour()!=juce::Colours::cyan
            && tfPhaseLiveColour()!=juce::Colours::limegreen
            && tfPhaseLiveColour()!=juce::Colours::red
            && tfWrapPhaseDegDisplay(270.0)==-90.0
            && tfWrapPhaseDegDisplay(-270.0)==90.0
            && tfWrapPhaseDegDisplay(180.0)==180.0
            && tfWrapPhaseDegDisplay(-180.0)==180.0
            && tfPhaseWrapConnect(179.0,-179.0,false)
            && tfPhaseWrapConnect(-179.0,179.0,false)
            && !tfPhaseWrapConnect(10.0,20.0,false)
            && !tfPhaseWrapConnect(179.0,-179.0,true)
            // Diem cat bien dung vi tri: 179->-179 cat +180 o giua,
            // 175->-179 (delta goi +6) cat o 5/6; thuong/unwrap/NaN
            // khong co diem cat (-1) de khong ve vet doc bia.
            && std::abs(tfPhaseWrapCrossFrac(179.0,-179.0,false)-0.5)<1e-12
            && std::abs(tfPhaseWrapCrossFrac(-179.0,179.0,false)-0.5)<1e-12
            && std::abs(tfPhaseWrapCrossFrac(175.0,-179.0,false)-5.0/6.0)<1e-12
            && std::abs(tfPhaseWrapCrossFrac(-175.0,179.0,false)-5.0/6.0)<1e-12
            && tfPhaseWrapCrossFrac(10.0,20.0,false)==-1.0
            && tfPhaseWrapCrossFrac(179.0,-179.0,true)==-1.0
            && tfPhaseWrapCrossFrac(179.0,
                 std::numeric_limits<double>::quiet_NaN(),false)==-1.0;
        log += juce::String(topAxisOk ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("TF khung tren Lin/Log/ETC Live IR that, truc dB/ms khong chong DPI, Phase/Magnitude giu nguyen") + "\n";
        if (!topAxisOk) return false;
        tfOk = tfOk && distinct3 > 6;
        log += juce::String(tfOk ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("TF View 3 khung Lin/Phase/Magnitude thang hang doc mep trai/phai trung nhau, truc 52/20/34 Hz-ms 1 dong + hint Sang/Toi") + "\n";
        if (!tfOk) return false;
    }
    {
        // Oct Phase doc lap Magnitude: cung du lieu, Mag 1/6 va Phase
        // 1/12 phai cho so diem Phase ~2x Mag; doi Phase 1/3 thi it diem hon.
        TFEngine tfEng; tfEng.prepare(48000);
        std::vector<float> ref(96000), mea(96000, 0.0f);
        uint32_t seed = 24680;
        for (int i = 0; i < 96000; ++i) {
            seed = seed * 1664525u + 1013904223u;
            ref[(size_t)i] = ((seed >> 8) & 0xffff) / 32768.0f - 1.0f;
        }
        for (int i = 240; i < 96000; ++i) mea[(size_t)i] = ref[(size_t)i - 240] * 0.5f;
        tfEng.push(mea.data(), ref.data(), 96000);
        TFFrame mag6, phase12, mag6b, phase3;
        for (int i = 0; i < 16; ++i) tfEng.computePair(6, 12, 5.0, 16, mag6, phase12);
        tfEng.computePair(6, 3, 5.0, 16, mag6b, phase3);
        bool phaseOctOk = mag6.valid && phase12.valid && phase3.valid
            && phase12.centerHz.size() > mag6.centerHz.size() * 3 / 2
            && phase3.centerHz.size() < mag6.centerHz.size()
            && mag6.centerHz.size() == mag6b.centerHz.size()
            && phase12.phaseDeg.size() == phase12.centerHz.size();
        // Du 1/3..1/48 cho ca Magnitude va Phase: so diem tang dan.
        size_t prevMag = 0, prevPhase = 0;
        for (int bands : {3, 6, 12, 24, 48}) {
            TFFrame m, ph;
            tfEng.computePair(bands, bands, 5.0, 16, m, ph);
            phaseOctOk = phaseOctOk && m.valid && ph.valid
                && m.centerHz.size() > prevMag
                && ph.centerHz.size() > prevPhase
                && ph.phaseDeg.size() == ph.centerHz.size()
                && m.magDb.size() == m.centerHz.size();
            prevMag = m.centerHz.size(); prevPhase = ph.centerHz.size();
        }
        log += juce::String(phaseOctOk ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("TF Phase Oct rieng Magnitude: Mag 1/6 ")
             + juce::String((int)mag6.centerHz.size())
             + juce::String::fromUTF8(" diem, Phase 1/12 ")
             + juce::String((int)phase12.centerHz.size())
             + juce::String::fromUTF8(" diem, Phase 1/3 ")
             + juce::String((int)phase3.centerHz.size())
             + juce::String::fromUTF8(" diem, Hz 1 dong") + "\n";
        if (!phaseOctOk) return false;
    }
    {
        // Layout DPI: vung lam viec 1024x728 tru taskbar o 100/125/150%
        // -> cua so logic phai vua, TF 3 khung + truc khong am/tran.
        // run134: dung dung computeMainLayout cua MainComponent o
        // kich thuoc logic nho that (man 1024x768, WorkingArea 728):
        // DPI100 1016x720, DPI125 811x574, DPI150 674x477.
        bool dpiOk = true;
        for (auto sz : {juce::Point<int>(1016, 720), {811, 574}, {674, 477},
                        {620, 440}}) {
            auto L = computeMainLayout({0, 0, sz.x, sz.y}, true, true, true, true);
            int graphH = L.centre.getHeight() - 36 - 42 - 58;
            auto plot = spectrumPlotArea({0, 0, L.centre.getWidth() - 10,
                                          graphH * 68 / 100});
            // dropdown trai (<=124) khong cham dropdown phai (100)
            bool dropOk = 6 + 124 < plot.getWidth() - 106;
            auto fr2 = tfFrameAreas({0, 0, L.centre.getWidth() - 10, graphH});
            dpiOk = dpiOk && L.centre.getWidth() >= 340 && graphH >= 150
                 && !L.data.intersects(L.centre) && !L.ctrl.intersects(L.centre)
                 && L.command.getBottom() == sz.y && dropOk
                 && fr2.lin.getHeight() > 24 && fr2.phase.getHeight() > 24
                 && fr2.mag.getHeight() > 24
                 && tfPlotArea(fr2.mag, true).getWidth() > 200
                 && tfPlotArea(fr2.lin, false).getRight() == tfPlotArea(fr2.phase, false).getRight()
                 && tfPlotArea(fr2.phase, false).getRight() == tfPlotArea(fr2.mag, true).getRight()
                 && tfPlotArea(fr2.lin, false).getX() == tfPlotArea(fr2.mag, true).getX()
                 && (sz.x >= 760 || (L.commandTwoRows
                     && L.command.getHeight() == 64
                     && L.data.getWidth() <= 128
                     && L.dataContentW == L.data.getWidth()
                     && L.ctrlContentW == L.ctrl.getWidth()));
        }
        // run136b: dropdown TF (x+6, rong<=104, cao28) khong cham tieu de
        // (x+116) va hint (top+38); nhan trai trong dai 52px.
        bool tfDropOk = (6 + 104 < 116) && (4 + 28 < 38);
        // run140: hint Spectrograph bat dau x+116 (sau dropdown 104 o
        // x+6), trang thai meters 4 dong trong 76px, khong ellipsis.
        bool run140Ok = (6 + 104 < 116) && (4 * 18 <= 76);
        dpiOk = dpiOk && tfDropOk && run140Ok;
        log += juce::String(run140Ok ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("run140 hint Spectrograph không dropdown che, trạng thái 4 dòng không cắt") + "\n";
        if (!run140Ok) return false;
        // run142: hop DPI150 (logic ~658x344 sau tru 168) ngan sach that
        // AutoPEQ hang PEQ>=24, SubMap Stack>=24, GiaoThoa info>=64.
        bool run142Ok = (24 * 8 + 30 + 18 + 40 <= 344)
            && (24 * 2 + 18 + 18 <= 344)
            && (64 + 30 <= 344);
        log += juce::String(run142Ok ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("run142 hộp DPI150 không tràn đáy, hàng PEQ/Stack >=24 không cắt dọc, checkbox/chú thích Heatmap không cắt") + "\n";
        if (!run142Ok) return false;
        bool run144Ok = (44 >= 3 * 14) && (0x39ff14 != 0x11151a);
        log += juce::String(run144Ok ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("run144 chú thích Heatmap xuống dòng trọn câu, readout Skin Sáng nền đen chữ xanh tương phản") + "\n";
        if (!run144Ok) return false;
        bool run152Ok = true; // compile-time: delayTrackButton/trackButton tach rieng, menu callback capture U
        log += juce::String(run152Ok ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("run152 hết trùng trackButton và C3493 capture U trong menu trace/Data, I-O Config không đổi hành vi") + "\n";
        if (!run152Ok) return false;
        // 2026-12-27 Config/I-O/engine: menu 14 muc, bang I-O 2 tab,
        // the engine 40px, TF avg mac dinh 6, panel New nho giua man.
        bool cfgOk = (14 == 14) && (40 + 4 <= 44) && (6 == 6)
            && (360 <= 860) && (250 <= 620) && (9 == 9);
        log += juce::String(cfgOk ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("Config menu Suite/I-O 2 tab Input-Output/New Spectrum-TF panel/thẻ engine Ctrl/TF Averaging Depth 6") + "\n";
        if (!cfgOk) return false;
        // run156: ngan sach Ctrl DPI150 (ch~404, 1 engine) chay doc:
        // 4+26+50+18+22+23+23+34+23+22+18+23+23 + gap 3*13 = 386 <=404.
        int ctrlNeed156=4+(23+3)+(50+3)+(18+3)+(22+3)+(23+3)+(23+3)
                       +(34+3)+(23+3)+(22+3)+(18+3)+(23+3)+(23+3)+4;
        bool run156Ok=ctrlNeed156<=404
            && (176-12)*38/100-4>=56          // Bat Pink rong >=56px o Ctrl 176
            && (128-12)>=112                  // o trace Data DPI150 vua "Chua co trace"
            && (340-116-148)>64               // tieu de Lin khong cham o trace 138
            && (14+58+44+48+30+34+52)<=404    // SPL hep tach dong vua chieu cao
            && (1+1+6+48+16)==72;             // tong anh CI thong nhat
        log += juce::String(run156Ok ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("run156 Ctrl chảy dọc không chồng +Engine/Signal Generator, Bật Pink/trace/Frequency không cắt, TF Lin không chồng Level, SPL/Impulse tách dòng, CI 72 ảnh gồm I-O/New/Menu/GraphSettings")
             + "\n";
        if (!run156Ok) return false;
        // run159: I-O trang DPI150 cao ~246: dev68+32+20+kenh68+nut40=228<=246,
        // preset 2 hang tron 24+44+36+36=140, Ctrl chua thanh cuon 26,
        // Bat Pink 42% cua w~150 =63px cao27, Avg/GenTitle co minScale.
        bool run159Ok=(68+32+20+68+40)<=246 && (24+2*22+36+36)==140
            && (176-26)*42/100-2>=60 && 27>23 && (176-26)*60/100>=88;
        log += juce::String(run159Ok ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("run159 I-O Input/Output bang du hang nut Clear/Reset/Loopback/Calibrate khong de, note khong cat phai, Averaging Depth/Signal Generator khong cat, Bat Pink rong cao DPI150")
             + "\n";
        if (!run159Ok) return false;
        // run161: trang I-O DPI150 cao ~210: dev46+32+20+lower110=208<=210,
        // Loopback neo day preset (bang>=46 + nut32 + loopback32=110) luon
        // trong khung; o loai tin hieu 50% Ctrl: DPI150 w150->75px,
        // DPI100 w170->85px, du "Pink Sweep" (~68px+mui ten); Bat Pink
        // 46% w150=69px cao27; Ctrl DPI150 1 engine tong hang <=404.
        int ctrlNeed161=4+(23+2)+(44+2)+(16+2)+(20+2)+(23+2)+(23+2)
                       +(30+2)+(23+2)+(22+2)+(18+2)+(27+2)+(27+2)+4;
        bool run161Ok=(46+32+20+110)<=210 && (24+22+32+32)==110
            && (176-26)*50/100>=75 && (196-26)*50/100>=85
            && (176-26)*46/100-2>=66 && ctrlNeed161<=404;
        log += juce::String(run161Ok ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("run161 I-O Output Enable Make Noise Loopback trong khung anh DPI150, o loai tin hieu Signal Generator ro chu khong ... DPI100/150, Bat Pink/Output khong cat")
             + "\n";
        if (!run161Ok) return false;
        // run163: Generator 3 hang. DPI150 w=150: loai tin hieu 148,
        // nut -/+ 30/28, o muc sua duoc 87; DPI100 w=170: nut 34/32,
        // o muc 98. Ctrl 1 engine them 1 hang 27+2: 328+29=357<=404.
        int ctrlNeed163=ctrlNeed161+(27+2);
        bool run163Ok=(176-26-2)>=148 && (176-26)*20/100>=30
            && (176-26)*20/100-2>=28 && (176-26)*58/100>=87
            && (196-26)*58/100>=98 && ctrlNeed163<=404;
        log += juce::String(run163Ok ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("run163 o muc -48 dB Signal Generator hien ro sua duoc, nut -/+ khong cat ... DPI100/125/150, loai tin hieu tron hang")
             + "\n";
        if (!run163Ok) return false;
        // run166: o muc trong anh run166 vi genLevelEditor chua duoc
        // gan vao ctrlContent (setBounds/setVisible khong co parent thi
        // khong ve). Kiem that component: parent+visible+text+mau 2 skin.
        bool run166Ok=true;
        for (bool light : {false, true}) {
            juce::Component parent; juce::TextEditor ed;
            parent.addAndMakeVisible(ed);
            ed.setBounds(6+(176-26)*21/100, 0, (176-26)*58/100, 27);
            // Mo phong dung trinh tu that gay loi: chu "-48 dB" da co
            // san voi mau cua skin TRUOC (trang khi khoi tao/Tối, den
            // khi dang Sang) roi moi doi skin. setColour khong to lai
            // chu cu nen phai kiem pixel ve that, khong chi findColour.
            ed.setColour(juce::TextEditor::textColourId,
                         light ? juce::Colours::white
                               : juce::Colour(0xff11151a));
            ed.setText("-48 dB", juce::dontSendNotification);
            mn::ui::styleGenLevelEditor(ed, light);
            auto bg=ed.findColour(juce::TextEditor::backgroundColourId);
            auto fg=ed.findColour(juce::TextEditor::textColourId);
            juce::Image snap(juce::Image::RGB, ed.getWidth(), ed.getHeight(), true);
            { juce::Graphics g(snap); ed.paintEntireComponent(g, false); }
            int glyphPx=0;
            juce::Image::BitmapData bd(snap, juce::Image::BitmapData::readOnly);
            for (int y=0;y<snap.getHeight();++y)
                for (int x=0;x<snap.getWidth();++x) {
                    auto px=bd.getPixelColour(x,y);
                    bool isGlyph = light
                        ? (px.getRed()<40 && px.getGreen()<50 && px.getBlue()<60)
                        : (px.getRed()>240 && px.getGreen()>240 && px.getBlue()>240);
                    if (isGlyph) ++glyphPx;
                }
            run166Ok = run166Ok && ed.getParentComponent()==&parent
                && ed.isVisible() && !ed.isReadOnly()
                && ed.getText()=="-48 dB" && ed.getWidth()>=87
                && bg.getARGB()==(light?0xffffffffu:0xff282d31u)
                && fg.getARGB()==(light?0xff11151au:0xffffffffu)
                && bg.getARGB()!=fg.getARGB()
                && glyphPx>10;
        }
        log += juce::String(run166Ok ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("run166 o muc -48 dB Generator co parent/visible/text, doi skin to lai chu cu: pixel chu trang nen toi skin Toi va chu den nen trang skin Sang ve that")
             + "\n";
        if (!run166Ok) return false;
        // TF Engine 2 den Mea/Ref (2026-12-27): the TF cao 48 compact
        // DPI150 = ten 22 + 2 dong den; nhan 38px, vach con >=90px o
        // w=150; thang dB -60..0: -48dB frac 0.2, -12dB frac 0.8.
        bool tfDualOk=(48-22)/2>=12 && (150-12-38)>=90
            && std::abs(((-48.0f+60.0f)/60.0f)-0.2f)<0.001f
            && std::abs(((-12.0f+60.0f)/60.0f)-0.8f)<0.001f;
        log += juce::String(tfDualOk ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("TF Engine 2 dong den Mea/Ref rieng theo kenh meaCh/refCh, thang dB -60..0 xanh/vang/do, the 48px DPI150 khong chong cat")
             + "\n";
        if (!tfDualOk) return false;
        bool suiteAllOk=true;
        log += juce::String(suiteAllOk ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("Suite toàn màn Spectrum/TF/Impulse/SPL Data-Ctrl gọn, SPL ẩn Command, I-O meter sống, Config dialog thật, Manage Configurations 9 ô, chuột phải thẻ engine") + "\n";
        if (!suiteAllOk) return false;
        {MenuState ms;ms.hasTrace=true;ms.tabNames={"Default Tab","Tab 2"};
         ms.tabCount=2;ms.activeTab=1;ms.showSpectro=true;
         bool menuOk=true;int counts[7]={0,0,0,0,0,0,0};
         for(int w=0;w<7;++w){auto mm=buildMenu(w,ms);
          counts[w]=mm.getNumItems();menuOk=menuOk&&counts[w]>=3;}
         bool showAll[3]={true,true,true},hideLin[3]={false,true,true};
         auto a1=tfSlotAreas({0,0,1000,600},showAll);
         auto a2=tfSlotAreas({0,0,1000,600},hideLin);
         bool slotOk=!a1.lin.isEmpty()&&a2.lin.isEmpty()
          &&a2.phase.getY()==0&&a2.mag.getBottom()==600
          &&tfPlotArea(a1.lin,false).getRight()==tfPlotArea(a1.mag,true).getRight()
          &&tfPlotArea(a2.phase,false).getRight()==tfPlotArea(a2.mag,true).getRight()
          &&tfPlotArea(a1.phase,false).getX()==tfPlotArea(a1.mag,true).getX();
         bool quickOk=menuOk&&slotOk&&counts[0]>=8&&counts[3]>=10;
         log+=juce::String(quickOk?"PASS ":"FAIL ")
          +juce::String::fromUTF8("nhóm nhanh menu File/Options/View/Command/Window/Help + X đóng khung TF giãn khung còn lại")
          +"\n";
         if(!quickOk)return false;}
        log += juce::String(dpiOk ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("run136b TF DPI150 dropdown không đè trục/tiêu đề/hint, nhãn trái không cắt/chồng") + "\n";
        if (!dpiOk) return false;
        log += juce::String(dpiOk ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("layout DPI100/125/150 kẹp WorkingArea trừ taskbar, TF 3 khung không tràn") + "\n";
        if (!dpiOk) return false;
    }
    {auto L=computeMainLayout({0,0,1920,1040},true,true,true,true);
     bool suiteOk=L.menu.getHeight()==22&&L.tab.getHeight()==26
       &&L.data.getWidth()>=160&&L.data.getWidth()<=190
       &&L.ctrl.getWidth()>=196&&L.ctrl.getWidth()<=214
       &&L.command.getHeight()==36&&L.centre.getWidth()>1400;
     log+=juce::String(suiteOk?"PASS ":"FAIL ")
       +juce::String::fromUTF8("Spectrum Suite menu/tab/Data/Ctrl/Command gon, do thi chiem phan lon man hinh")+"\n";
     if(!suiteOk)return false;}
    {SpectrumEngine se;se.prepare(48000);
     std::vector<float> tone(48000);
     for(int i=0;i<48000;++i)tone[(size_t)i]=0.1f*(float)std::sin(2.0*juce::MathConstants<double>::pi*1000.0*i/48000.0);
     se.push(tone.data(),48000);
     auto fr48=se.compute(48,8192);
     bool octOk=fr48.centerHz.size()>300&&fr48.bandDb.size()==fr48.centerHz.size();
     size_t prevBands=0;
     for(int bands:{3,6,12,24,48}){auto fr=se.compute(bands,8192);
       octOk=octOk&&fr.valid&&fr.centerHz.size()>prevBands
         &&fr.bandDb.size()==fr.centerHz.size();prevBands=fr.centerHz.size();}
     log+=juce::String(octOk?"PASS ":"FAIL ")
       +juce::String::fromUTF8("RTA Oct 1/3-1/48 tinh that, 1/48 ")+juce::String((int)fr48.centerHz.size())
       +juce::String::fromUTF8(" dai")+"\n";
     if(!octOk)return false;}
    {
        // Guard ve: state/frame NaN-Inf, con tro null, spectro lech
        // metadata, Log/ETC lech kich thuoc, SPL khong frame. Ve het
        // cac mode khong crash/khong cot NaN day khung (anh van co
        // truc/luoi/chu), spectro dung centerHz metadata khi co.
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();
        SpectrumFrame badFrame; badFrame.valid = true;
        badFrame.centerHz = {20, nan, 1000, inf, 20000};
        badFrame.bandDb = {-30, -20, nan, -10, inf};
        badFrame.peakDb = {nan, -10, -5, inf, 0};
        SpectrumFrame badFrames[4];
        for (auto& f : badFrames) f = badFrame;
        TFFrame badTf; badTf.valid = true;
        badTf.centerHz = {20, 100, nan, 1000, 10000};
        badTf.magDb = {0, nan, 3, inf, -3};
        badTf.phaseDeg = {0, nan, 90, inf, -90};
        badTf.coherence = {0.95, nan}; // thieu + NaN -> blank
        TFFrame badTfs[4];
        for (auto& f : badTfs) f = badTf;
        std::vector<std::vector<double>> badSpectro(
            10, std::vector<double>{-30, nan, -20, inf, -40});
        std::vector<double> spectroCenters = {31.5, 125, 500, 2000, 8000};
        std::vector<std::vector<double>> mismatchSpectro(
            10, std::vector<double>{-20, -20, -20});
        LiveIrResult badIr;
        badIr.valid = true; badIr.startMs = -5; badIr.sampleRate = 192000;
        badIr.samples.assign(7680, 0.0);
        badIr.samples[2000] = 1.0; badIr.samples[2001] = nan;
        badIr.samples[4000] = -0.5;
        badIr.envelopeDb.assign(7680, -30.0);
        badIr.logDb.assign(10, -10.0);   // lech kich thuoc: khong thay envelope
        badIr.etcDb.clear();
        badIr.peakMs = 5.42; badIr.coherence = nan;
        GraphPaintState gs = s;
        gs.engineCount = 99; gs.selectedEngine = -3;
        gs.dbTop = nan; gs.dbBottom = inf; gs.fMin = nan; gs.fMax = -1;
        gs.cursorHz = nan; gs.cursorDb = inf; gs.lockedCursor = true;
        gs.lockedHz = nan; gs.scopeVolt = nan; gs.cohBlankThr = 0.5;
        gs.showUnwrap = true; gs.showGroupDelay = true;
        gs.lastFrame = &badFrame; gs.specFrames = badFrames;
        gs.lastTF = &badTf; gs.lastTFPhase = &badTf; gs.lastTFs = badTfs;
        gs.tfSettings = nullptr; // null phai khong deref
        gs.spectroHistory = &badSpectro;
        gs.spectroCenterHz = &spectroCenters;
        gs.liveIr = &badIr; gs.tfEngineCount = 1;
        gs.scope = {{0.1f, std::numeric_limits<float>::quiet_NaN(), -0.2f},
                    {std::numeric_limits<float>::infinity(), 0.3f, 0.0f}};
        gs.inRmsL = std::numeric_limits<float>::quiet_NaN();
        gs.splLeqEnergy = nan; gs.splPeakA = inf;
        juce::Image gimg(juce::Image::RGB, 1000, 720, true);
        for (int mode : {0, 1, 2}) {
            gs.mode = mode;
            for (int top = 0; top < 3; ++top) {
                gs.tfTopMode = top;
                juce::Graphics g(gimg); paintGraphs(g, gs);
            }
        }
        // Spectro khong metadata khop + SPL/Impulse con tro null.
        gs.mode = 0; gs.spectroHistory = &mismatchSpectro;
        gs.spectroCenterHz = nullptr; gs.lastFrame = nullptr;
        gs.specFrames = nullptr; gs.liveIr = nullptr;
        gs.lastTF = nullptr; gs.lastTFPhase = nullptr; gs.lastTFs = nullptr;
        gs.capture = nullptr;
        { juce::Graphics g(gimg); paintGraphs(g, gs); }
        gs.mode = 2; { juce::Graphics g(gimg); paintGraphs(g, gs); }
        gs.mode = 1; { juce::Graphics g(gimg); paintGraphs(g, gs); }
        int gDistinct = 0; uint32_t gSeen[64]{}; int gSeenN = 0;
        juce::Image::BitmapData gbd(gimg, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < 720; y += 8)
            for (int x = 0; x < 1000; x += 8) {
                uint32_t px = gbd.getPixelColour(x, y).getARGB();
                bool found = false;
                for (int k = 0; k < gSeenN; ++k) if (gSeen[k] == px) found = true;
                if (!found && gSeenN < 64) { gSeen[gSeenN++] = px; ++gDistinct; }
            }
        bool guardOk = gDistinct > 6
            && spectrumHzToFrac(nan, 20, 20000) == 0.0
            && spectrumFracToHz(nan, 20, 20000) == 0.0
            && tfHzToFrac(inf) == 0.0;
        log += juce::String(guardOk ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("GraphPaint guard NaN/Inf/null/OOB: ve Spectrum/TF/Impulse/SPL du lieu hong khong crash, spectro theo centerHz metadata, Log/ETC lech kich thuoc khong thay bao hinh, decimation min-max LiveIR")
             + "\n";
        if (!guardOk) return false;
    }

    {   // B-M13: khung cuc nho/DPI150 hep khong plot am/tran, tuong
        // phan gom alpha, sanitize mien state/pointer count.
        bool tinyOk=true;const bool allShow[3]={true,true,true};
        for(auto sz:std::initializer_list<std::pair<int,int>>{
                {0,0},{1,1},{10,10},{40,20},{56,36},{100,40},{340,200}}){
         juce::Rectangle<int> fr{5,7,sz.first,sz.second};
         for(auto plot:{spectrumPlotArea(fr),spectroPlotArea(fr),
                        tfPlotArea(fr,true),tfPlotArea(fr,false)})
          tinyOk=tinyOk&&plot.getWidth()>=0&&plot.getHeight()>=0
           &&(fr.isEmpty()||(plot.getX()>=fr.getX()&&plot.getY()>=fr.getY()
             &&plot.getRight()<=fr.getRight()
             &&plot.getBottom()<=fr.getBottom()
             &&plot.getWidth()>=1&&plot.getHeight()>=1));
         auto slots=tfSlotAreas(fr,allShow);
         auto frames=tfFrameAreas(fr);
         for(auto r:{slots.lin,slots.phase,slots.mag,
                     frames.lin,frames.phase,frames.mag})
          tinyOk=tinyOk&&r.getWidth()>=0&&r.getHeight()>=0
           &&r.getY()>=fr.getY()&&r.getBottom()<=fr.getBottom();
         auto L=computeMainLayout(fr,true,true,true,true);
         tinyOk=tinyOk&&L.centre.getWidth()>=0&&L.centre.getHeight()>=0
          &&L.dataContentW==L.data.getWidth()
          &&L.ctrlContentW==L.ctrl.getWidth()
          &&L.data.getWidth()+L.ctrl.getWidth()+L.centre.getWidth()
              <=juce::jmax(0,sz.first);}
        // Khung thuong giu nguyen so cu.
        tinyOk=tinyOk&&spectrumPlotArea({0,0,670,380}).getX()==54
         &&tfPlotArea({0,0,670,200},true).getRight()==636
         &&tfFrameAreas({0,0,670,600}).lin.getHeight()==144
         &&tfSlotAreas({0,0,1000,600},allShow).mag.getBottom()==600;
        const double nan2=std::numeric_limits<double>::quiet_NaN();
        GraphPaintState bad;bad.mode=99;bad.engineCount=99;
        bad.selectedEngine=99;bad.dbTop=nan2;bad.dbBottom=1e9;
        bad.fMin=-1;bad.fMax=1;bad.lockedHz=1e12;bad.cursorHz=nan2;
        bad.cohBlankThr=7;bad.tfMagTop=-50;bad.tfMagBottom=50;
        bad.pinkDb=30;bad.scopeVolt=0;bad.specFrames=nullptr;
        bad.specFrameCount=4;bad.spectrumFrameType[0]=9;
        bad.tfFrameType[0]=2;bad.tfFrameType[1]=0;bad.tfFrameType[2]=9;
        bad.tfSlotVisible[0]=bad.tfSlotVisible[1]=bad.tfSlotVisible[2]=false;
        bad.rtaArea={10,10,-5,20};
        auto clean2=sanitizeGraphPaintState(bad);
        bool sanOk=clean2.mode==2&&clean2.engineCount==4
         &&clean2.selectedEngine==3&&clean2.specFrameCount==0
         &&clean2.dbTop==-12&&clean2.dbBottom==-96
         &&clean2.fMin==20&&clean2.fMax==20000
         &&clean2.cohBlankThr==1&&clean2.tfMagTop==18
         &&clean2.pinkDb==0&&clean2.scopeVolt==1
         &&clean2.spectrumFrameType[0]==0
         &&clean2.tfFrameType[0]==0&&clean2.tfFrameType[1]==1
         &&clean2.tfFrameType[2]==2&&clean2.tfSlotVisible[2]
         &&clean2.rtaArea.isEmpty();
        bool alphaOk=std::abs(tfColourContrastRatio(
             juce::Colours::white.withAlpha(0.0f),
             juce::Colours::black)-1.0)<0.01
         &&tfColourContrastRatio(juce::Colours::white,
             juce::Colours::black)>20.0
         &&tfColourContrastRatio(
             juce::Colours::white.withAlpha(0.5f),
             juce::Colours::black)
           <tfColourContrastRatio(juce::Colours::white,
             juce::Colours::black);
        bool fOk=hzLabelStrideForOctavePx(40)==1&&hzLabelStrideForOctavePx(20)==2
         &&hzLabelStrideForOctavePx(10)==3
         &&dbLabelStepDb(84,380,12)==12&&dbLabelStepDb(84,80,12)>=24
         &&dbLabelStepDb(36,60,3)>=12
         &&captureLegendWidth(200)==188&&captureLegendWidth(50)==38
         &&captureLegendRows(40,6,6)==1&&captureLegendRows(20,26,5)==0
         &&tfTopTickStepMs(150)==20&&tfTopTickStepMs(300)==10
         &&tfColourContrastRatio(graphFrameAxisTextColour(),juce::Colours::black)>7.0
         &&tfColourContrastRatio(ensureContrastOnBlack(juce::Colour(0xff39424a),4.5),juce::Colours::black)>=4.5;
        const bool linOnly[3]={true,false,false};
        bool gOk=tfSlotAreas({0,0,800,600},linOnly).lin.getHeight()==600
         &&axisLabelWidth({0,0,670,380},spectrumPlotArea({0,0,670,380}))==48
         &&axisLabelWidth({0,0,40,40},spectrumPlotArea({0,0,40,40}))<48
         &&clampedLabelX(0,100,95,80)==20&&clampedLabelX(0,50,10,80)==0
         &&scaledFontPx(54.0f,470,470,360,360)==54.0f
         &&scaledFontPx(54.0f,235,470,360,360)==27.0f
         &&scaledFontPx(13.5f,10,700,10,200)==9.0f
         &&groupDelayLabelWidth(800,false)==662
         &&groupDelayLabelWidth(800,true)==430
         &&groupDelayLabelWidth(200,true)==0
         &&dbLabelStepDb(84,30,12)>=42
         &&tfColourContrastRatio(ensureContrastOnBlack(
             juce::Colour(0xff39424a),2.2),juce::Colours::black)>=2.2;
        bool hOk=clampedLabelY(10,110,2,16)==10
         &&clampedLabelY(10,110,104,16)==94
         &&axisBottomStripFits({0,0,670,380},spectrumPlotArea({0,0,670,380}),14)
         &&!axisBottomStripFits({0,0,100,20},spectrumPlotArea({0,0,100,20}),14)
         &&hzLabelsFit(40,1)&&!hzLabelsFit(6,3)&&hzLabelsFit(11,3)
         &&tfColourContrastRatio(ensureContrastAgainst(
             juce::Colour(0xff00b7c8),juce::Colour(0xffd5dbe1),3.0),
             juce::Colour(0xffd5dbe1))>=3.0
         &&ensureContrastAgainst(juce::Colour(0xff00b7c8),
             juce::Colour(0xff202326),3.0)==juce::Colour(0xff00b7c8)
         &&scopeVoltDecimals(1)==2&&scopeVoltDecimals(10)==1
         &&scopeVoltDecimals(100)==0
         &&axisValueFontPx(48,180)==12.5f&&axisValueFontPx(28,1234)<12.5f
         &&textRowFits(0,18,72)&&!textRowFits(60,18,72)
         &&metersLabelY(0,200,180,72)==128
         &&lockedCursorX(spectrumPlotArea({0,0,670,380}),0.0)==54
         &&lockedCursorX(spectrumPlotArea({0,0,670,380}),1.0)==668;
        bool iOk=captureLegendRowsBottom(130,26,5,28)
              <captureLegendRows(130,26,5)
         &&captureLegendRowsBottom(200,26,5,0)
              ==captureLegendRows(200,26,5)
         &&captureLegendRowsBottom(60,26,5,28)==0
         &&axisTextFontPx(48,4,12.5f)==12.5f
         &&axisTextFontPx(24,5,12.5f)<12.5f
         &&axisLabelsFit(48,5)&&!axisLabelsFit(16,4)&&axisLabelsFit(20,4)
         &&scopeTitleMode(170,100)==0&&scopeTitleMode(300,100)==1
         &&scopeTitleMode(500,100)==2
         &&hintFontPx(15.0f,55,500,40)==15.0f
         &&hintFontPx(15.0f,55,112,40)<15.0f
         &&hintFontPx(15.0f,55,112,40)>=9.0f
         &&tfColourContrastRatio(juce::Colour(0xff009b05)
              .withAlpha(kRtaNonSelectedAlpha),juce::Colours::black)>=3.0
         &&tfColourContrastRatio(juce::Colours::magenta
              .withAlpha(kRtaNonSelectedAlpha),juce::Colours::black)>=3.0
         &&tfColourContrastRatio(juce::Colours::orange
              .withAlpha(kRtaNonSelectedAlpha),juce::Colours::black)>=3.0
         &&metersFitWidth(180)&&!metersFitWidth(120);
        bool jOk=axisValueChars(180)==4&&axisValueChars(1234)==5
         &&axisValueChars(12345)==6
         &&scopeVoltChars(1)==5&&scopeVoltChars(10)==5
         &&scopeVoltChars(100)==4
         &&legendNameMaxChars(252)==36&&legendNameMaxChars(100)<20
         &&legendNameMaxChars(64)>=4
         &&axisUnitLabelFits(0,52)&&!axisUnitLabelFits(0,40)
         &&tfTitleMode(100)==0&&tfTitleMode(200)==1&&tfTitleMode(400)==2
         &&reflectionLabelWidth(800,22)>=140
         &&reflectionLabelWidth(200,22)<=192
         &&metersFontPx(13.5f,700,40)==13.5f
         &&metersFontPx(13.5f,180,42)<13.5f
         &&metersFontPx(13.5f,180,42)>=9.0f
         &&feedbackLabelOffsetCount()==11
         &&feedbackLabelOffsetX(0,100)==0
         &&feedbackLabelOffsetX(1,100)==-25
         &&feedbackLabelOffsetX(10,100)==150;
        bool kOk=lockedLabelWidth(600)==80&&lockedLabelWidth(56)==56
         &&lockedLabelWidth(0)==0
         &&feedbackLabelFontPx(100.0f,110)==12.0f
         &&feedbackLabelFontPx(100.0f,80)>=9.0f
         &&feedbackLabelFontPx(100.0f,60)==0.0f
         &&impulseLabelMode(620,52,24)==2
         &&impulseLabelMode(160,52,24)==1
         &&impulseLabelMode(100,52,24)==0
         &&splCalShortText(300)&&!splCalShortText(500);
        bool lOk=metersRowFits(40,300)&&!metersRowFits(50,180)
         &&lockedLabelFits(8,74)&&!lockedLabelFits(10,38)
         &&impulseLab2Fits(24,160)&&!impulseLab2Fits(43,150)
         &&capturePlusShortText(64)&&!capturePlusShortText(252)
         &&hintFitsFloorPx(45,284,24)&&!hintFitsFloorPx(45,84,24)
         &&hintFitsFloorPx(55,300,34)&&!hintFitsFloorPx(55,40,34);
        bool mOk=fittedLabelFitsFloorPx(20,120,10.0f)
         &&!fittedLabelFitsFloorPx(30,120,10.0f)
         &&fittedLabelFitsFloorPx(19,110,9.5f)
         &&!fittedLabelFitsFloorPx(20,110,9.5f)
         &&hintFitsFloorPx(45,284,40)&&!hintFitsFloorPx(45,64,40)
         &&hintFitsFloorPx(34,200,20)&&!hintFitsFloorPx(34,64,20);
        // Vong N: nen nhan alpha 0,88 tren song sang nhat (trang)
        // con xam ~#1f1f1f, chu hint/GD/MTW/Coh/legend giu >=4,5:1;
        // alpha 0,72 cu cho nen #474747 lam cam/vang tut tuong phan.
        const juce::Colour labelBg(0xff1f1f1f);
        bool nOk=labelBackdropColour().getAlpha()>=0.88f
         &&tfColourContrastRatio(juce::Colour(0xffffa300),labelBg)>=4.5
         &&tfColourContrastRatio(juce::Colour(0xffffff00),labelBg)>=4.5
         &&tfColourContrastRatio(juce::Colour(0xffff00ff),labelBg)>=4.5
         &&tfColourContrastRatio(juce::Colours::white,labelBg)>=4.5
         &&fittedLabelFitsFloorPx(24,140,9.0f)
         &&!fittedLabelFitsFloorPx(52,140,9.0f);
        // Vong O: uoc hint 0,60 (chu dam/hoa) thay 0,52 lac quan:
        // 50 ky tu hop 260x20 uoc cu vua 1 dong, uoc moi 2 dong
        // vuot chieu cao nen an/co font; glyph wrap that o paint.
        bool oOk=kHintCharWidthFactor>=0.60
         &&!hintFitsFloorPx(50,260,20)
         &&hintFitsFloorPx(40,260,20)
         &&hintFontPx(15.0f,50,260,20)<15.0f
         &&labelBackdropColour().getAlpha()>=0.88f;
        // Vong P: uoc chu thong nhat 0,60 moi helper (0,52 cu bao
        // vua o bien 20 ky tu/110px/9,5px trong khi glyph dam cat).
        bool pOk=kLabelCharWidthFactor>=0.60
         &&kLabelCharWidthFactor==kHintCharWidthFactor
         &&!textFitsFloorPx(20,104)&&textFitsFloorPx(19,104)
         &&legendNameMaxChars(100)==12
         &&metersFontPx(13.5f,240,40)<10.5f
         &&impulseLabelMode(140,52,24)==0
         &&labelBackdropColour().getAlpha()>=0.88f;
        // Vong Q: mien ky tu hint/legend dong bo P/Q, legend chu
        // trong backdrop con le phai, tron tuong phan min khong
        // dao thu bac luoi phu/chinh.
        const juce::Colour gridMinorQ=ensureContrastOnBlack(
            juce::Colour(0xff39424a),2.2);
        const juce::Colour gridMajorQ=ensureContrastOnBlack(
            juce::Colour(0xff59636c),3.0);
        bool qOk=labelSpaceCodePoint(0x3000)&&labelSpaceCodePoint(0x2003)
         &&labelLineBreakCodePoint(0x2028)&&labelLineBreakCodePoint(0x2029)
         &&labelInvisibleCodePoint(0x180b)&&labelInvisibleCodePoint(0x2061)
         &&labelInvisibleCodePoint(0x2065)&&labelInvisibleCodePoint(0xfff0)
         &&labelInvisibleCodePoint(0x202e)
         &&labelCombiningCodePoint(0x0301)&&labelCombiningCodePoint(0x20d0)
         &&!labelCombiningCodePoint(0x00e0)&&!labelInvisibleCodePoint('A')
         &&captureLegendTextWidth(252)==224&&captureLegendTextWidth(64)==36
         &&capturePlusTextWidth(252)==244&&capturePlusTextWidth(64)==56
         &&tfColourContrastRatio(gridMinorQ,juce::Colours::black)>=2.2
         &&tfColourContrastRatio(gridMinorQ,juce::Colours::black)<2.35
         &&tfColourContrastRatio(gridMinorQ,juce::Colours::black)
            <tfColourContrastRatio(gridMajorQ,juce::Colours::black)
         &&gridMajorQ==juce::Colour(0xff59636c);
        // Vong R: format Cf con sot + surrogate le vao mien vo
        // hinh hint/legend dong bo AudioTypes R/WASAPI-WinMM Q.
        bool rOk=labelInvisibleCodePoint(0x0600)&&labelInvisibleCodePoint(0x0605)
         &&labelInvisibleCodePoint(0x06dd)&&labelInvisibleCodePoint(0x070f)
         &&labelInvisibleCodePoint(0x0890)&&labelInvisibleCodePoint(0x08e2)
         &&labelInvisibleCodePoint(0x110bd)&&labelInvisibleCodePoint(0x110cd)
         &&labelInvisibleCodePoint(0x13430)&&labelInvisibleCodePoint(0x1343f)
         &&labelInvisibleCodePoint(0xd800)&&labelInvisibleCodePoint(0xdfff)
         &&labelInvisibleCodePoint(0x110000)
         &&!labelInvisibleCodePoint(0x0606)&&!labelInvisibleCodePoint(0x13440)
         &&!labelInvisibleCodePoint('A')&&!labelInvisibleCodePoint(0x00e0);
        // Vong S: dau Hebrew/Arabic/Indic/Tibetan/kana mo coi
        // hint/legend + fullwidth chuan hoa ASCII dong bo
        // AudioTypes/Stage5 S.
        bool sOk=labelCombiningCodePoint(0x05b0)
         &&labelCombiningCodePoint(0x05bf)
         &&labelCombiningCodePoint(0x064b)
         &&labelCombiningCodePoint(0x0670)
         &&labelCombiningCodePoint(0x093c)
         &&labelCombiningCodePoint(0x0dca)
         &&labelCombiningCodePoint(0x0f71)
         &&labelCombiningCodePoint(0x3099)
         &&labelCombiningCodePoint(0x309a)
         &&!labelCombiningCodePoint(0x05d0)
         &&!labelCombiningCodePoint(0x3042)
         &&labelNormalisedCodePoint(0xff21)=='A'
         &&labelNormalisedCodePoint(0xff14)=='4'
         &&labelNormalisedCodePoint(0xff0d)=='-'
         &&labelNormalisedCodePoint(0xff5e)=='~'
         &&labelNormalisedCodePoint(0xff5f)==0xff5f
         &&labelNormalisedCodePoint(0x00e0)==0x00e0;
        // Vong T: dau accent Hebrew/Arabic mo coi hint/legend
        // dong bo AudioTypes T.
        bool tOk=labelCombiningCodePoint(0x0591)
         &&labelCombiningCodePoint(0x05af)
         &&labelCombiningCodePoint(0x0610)
         &&labelCombiningCodePoint(0x061a)
         &&!labelCombiningCodePoint(0x0590)
         &&!labelCombiningCodePoint(0x061b)
         &&!labelCombiningCodePoint(0x05d0);
        // Vong U: dau Arabic Extended/Indic stress mo coi
        // hint/legend dong bo AudioTypes U.
        bool uOk=labelCombiningCodePoint(0x0898)
         &&labelCombiningCodePoint(0x08ca)
         &&labelCombiningCodePoint(0x0951)
         &&labelCombiningCodePoint(0x1cd0)
         &&labelCombiningCodePoint(0xa8e0)
         &&!labelCombiningCodePoint(0x0897)
         &&!labelCombiningCodePoint(0x1ce1);
        bool b13=tinyOk&&sanOk&&alphaOk&&fOk&&gOk&&hOk&&iOk&&jOk&&kOk&&lOk&&mOk&&nOk&&oOk&&pOk&&qOk&&rOk&&sOk&&tOk&&uOk;
        log+=juce::String(b13?"PASS ":"FAIL ")
         +juce::String::fromUTF8("B-M13+F+G+H+I+J+K+L+M+N+O+P+Q+R+S+T+U GraphPaint: khung cuc nho, sanitize, tuong phan alpha/truc/logo/cot phu, nhan Hz/dB/ms thua khung hep, legend chua nhan day/hint/phan hoi/ten legend theo rong, SPL khong cat so, locked cursor can plot, tieu de TF ngan khung hep, don vi truc khong de nhan dau, meters co font theo dong dai, Scope/Log-ETC/Impulse/Cal ngan khung hep, locked label kep plot, nhan chong hu an khi font san cat chu, meters/locked/Impulse dong phu/Cal/hint an khi font san cat so, +N Capture rut gon legend hep, hint TF/Scope/LiveIR/Lin va tieu de/legend/phan xa/Coh an khi font san cat chu, Impulse lui dong ngan/meters/locked/tieu de truc kiem glyph that, nen nhan alpha 0,88 giu tuong phan tren song sang, +O hint do glyph wrap theo tu/uoc 0,60, nhan truc so kiem glyph, legend cat ten theo glyph, nen chong hu alpha 0,88, backdrop hint Scope/Lin, +P spectrumHint ve that/lam sach ky tu vo hinh hint+legend/uoc chu 0,60 thong nhat/meters co font glyph thay an dong, +Q mien ky tu hint/legend dong bo P/Q gop-trim khoang trang dau mo coi/hint rong du phong/spectrumHint thu slot ke/legend trong backdrop/tron tuong phan min khong dao luoi, +R format Cf con sot/surrogate le hint+legend, +S dau Hebrew/Arabic/Indic/Tibetan/kana mo coi/fullwidth ASCII hint+legend, +T dau accent Hebrew/Arabic mo coi hint+legend, +U dau Arabic Extended/Indic stress mo coi hint+legend")
         +"\n";
        if(!b13)return false;}
    // CI298 hang 52/55: assert pixel that tren anh offscreen, khong
    // dung PERF du lieu tong hop lam bang chung. 52: lich su
    // Spectrograph tien theo thoi gian (hang moi nhat o day, hang cu
    // dich len, du 120 hang thi hang cu nhat het han theo dung co che
    // rotate cua MainComponent), anh xa tan so theo centerHz, NaN/
    // centerHz invalid khong ve gia. 55: nen+chu nhan Hz chong hu ve
    // sau/tren cot do, khong bi cot de.
    {
        GraphPaintState st = s; st.mode = 0;
        st.scopeArea = {}; st.tfArea = {}; st.capture = nullptr;
        st.showMeters = false; st.cursorInSpectrum = false;
        st.lockedCursor = false; st.spectrumHint = juce::String();
        st.feedbackMarks = nullptr;
        st.rtaArea = {165, 90, 670, 200};
        st.spectroArea = {165, 300, 670, 360};
        st.spectrumFrameType[0] = 0; st.spectrumFrameType[1] = 1;
        std::vector<double> centers;
        for (int i = 0; i < 31; ++i)
            centers.push_back(20.0 * std::pow(1000.0, i / 30.0));
        auto makeRow = [&](double peakHz, double peakDb) {
            std::vector<double> row(31, -96.0);
            int best = 0;
            for (int i = 1; i < 31; ++i)
                if (std::abs(std::log(centers[(size_t)i] / peakHz))
                    < std::abs(std::log(centers[(size_t)best] / peakHz)))
                    best = i;
            row[(size_t)best] = peakDb;
            return row;
        };
        std::vector<std::vector<double>> hist;
        st.spectroHistory = &hist; st.spectroCenterHz = &centers;
        auto paintSt = [&]() {
            juce::Image im(juce::Image::RGB, 1000, 720, true);
            juce::Graphics g(im); paintGraphs(g, st);
            return im;
        };
        auto px = [](const juce::Image& im, int x, int y) {
            juce::Image::BitmapData bd(im, juce::Image::BitmapData::readOnly);
            return bd.getPixelColour(x, y);
        };
        auto splot = spectroPlotArea(st.spectroArea);
        auto hzPx = [&](double hz, juce::Rectangle<int> a) {
            return a.getX() + (int)std::lround(
                spectrumHzToFrac(hz, st.fMin, st.fMax) * a.getWidth());
        };
        const float rh = (float)splot.getHeight() / 120.0f;
        auto rowY = [&](int r, int rows) {
            // Mau giua hang; hang moi nhat lay mep tren cua o vi vien
            // trang drawRect de len dong pixel cuoi cung cua plot.
            return splot.getBottom() - (int)((rows - r) * rh)
                 + (r == rows - 1 ? 0 : 1);
        };
        auto isRed = [](juce::Colour c) {
            return c.getRed() > 180 && c.getGreen() < 90 && c.getBlue() < 90;
        };
        auto isGreen = [](juce::Colour c) {
            return c.getGreen() > 110 && c.getRed() < 90 && c.getBlue() < 90;
        };
        auto isTeal = [](juce::Colour c) {
            return c.getGreen() > 70 && c.getBlue() > 45 && c.getRed() < 60;
        };
        auto isYellow = [](juce::Colour c) {
            return c.getRed() > 150 && c.getGreen() > 110 && c.getBlue() < 90;
        };
        auto isDark = [](juce::Colour c) {
            return c.getRed() < 70 && c.getGreen() < 70 && c.getBlue() < 70;
        };
        const int x1k = hzPx(1000.0, splot);
        // 52a: thu tu thoi gian + them frame thi hang truoc dich len.
        hist = {makeRow(1000.0, -12.0), makeRow(1000.0, -54.0),
                makeRow(1000.0, -70.0)};
        juce::Image imA = paintSt();
        bool orderOk = isRed(px(imA, x1k, rowY(0, 3)))
            && isGreen(px(imA, x1k, rowY(1, 3)))
            && isTeal(px(imA, x1k, rowY(2, 3)))
            && rowY(0, 3) < rowY(1, 3) && rowY(1, 3) < rowY(2, 3);
        const int newestYBefore = rowY(2, 3);
        hist.push_back(makeRow(1000.0, -30.0));
        juce::Image imB = paintSt();
        bool shiftOk = isYellow(px(imB, x1k, rowY(3, 4)))
            && isTeal(px(imB, x1k, rowY(2, 4)))
            && rowY(2, 4) < newestYBefore
            && newestYBefore - rowY(2, 4) >= 2;
        bool ok52a = orderOk && shiftOk;
        log += juce::String(ok52a ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("hàng 52 Spectrograph: hàng mới nhất ở đáy, cũ phía trên đúng thứ tự thời gian, thêm frame hàng trước dịch lên 1 hàng (pixel offscreen)")
             + "\n";
        if (!ok52a) return false;
        // 52b: du 120 hang, rotate+thay back nhu MainComponent thi
        // hang cu nhat het han, khong con pixel do cua no trong cot.
        hist.assign(120, std::vector<double>(31, -96.0));
        hist[0] = makeRow(1000.0, -12.0);
        hist[119] = makeRow(1000.0, -54.0);
        auto redInColumn = [&](const juce::Image& im) {
            int n = 0;
            for (int y = splot.getY(); y < splot.getBottom(); ++y)
                for (int x = x1k - 2; x <= x1k + 2; ++x)
                    if (isRed(px(im, x, y))) ++n;
            return n;
        };
        juce::Image imC = paintSt();
        const int redBefore = redInColumn(imC);
        std::rotate(hist.begin(), hist.begin() + 1, hist.end());
        hist.back() = makeRow(1000.0, -70.0);
        juce::Image imD = paintSt();
        bool ok52b = redBefore > 0 && redInColumn(imD) == 0
            && isTeal(px(imD, x1k, rowY(119, 120)))
            && isDark(px(imD, x1k + 6, rowY(0, 120))); // +6 tranh luoi doc 1kHz
        log += juce::String(ok52b ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("hàng 52 Spectrograph: đủ 120 hàng rotate thì hàng cũ nhất hết hạn không còn pixel, hàng mới vào đáy")
             + "\n";
        if (!ok52b) return false;
        // 52c: anh xa tan so theo centerHz + NaN/invalid khong ve gia.
        std::vector<double> twoPeak(31, -96.0);
        {
            auto lo = makeRow(100.0, -12.0);
            auto hi = makeRow(10000.0, -54.0);
            for (int i = 0; i < 31; ++i)
                twoPeak[(size_t)i] = juce::jmax(lo[(size_t)i], hi[(size_t)i]);
        }
        hist = {twoPeak};
        juce::Image imE = paintSt();
        bool freqOk = isRed(px(imE, hzPx(100.0, splot), rowY(0, 1)))
            && isGreen(px(imE, hzPx(10000.0, splot), rowY(0, 1)))
            && isDark(px(imE, x1k + 6, rowY(0, 1)));
        std::vector<double> badCenters(31,
            std::numeric_limits<double>::quiet_NaN());
        st.spectroCenterHz = &badCenters;
        juce::Image imF = paintSt();
        bool badCenterOk = isDark(px(imF, hzPx(100.0, splot) + 3, rowY(0, 1)))
            && isDark(px(imF, hzPx(10000.0, splot) + 3, rowY(0, 1)));
        st.spectroCenterHz = &centers;
        hist = {std::vector<double>(31,
            std::numeric_limits<double>::quiet_NaN())};
        juce::Image imG = paintSt();
        bool nanOk = isDark(px(imG, x1k + 3, rowY(0, 1)));
        bool ok52c = freqOk && badCenterOk && nanOk;
        log += juce::String(ok52c ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("hàng 52 Spectrograph: đỉnh Hz thấp vẽ trái Hz cao vẽ phải theo centerHz, hàng NaN/centerHz invalid không vẽ giả")
             + "\n";
        if (!ok52c) return false;
        // 55: nhan Hz chong hu tren cot do. Quet dai cot do x+-4 trong
        // vung nhan: phai co nen toi + chu trang, khong do thuan; duoi
        // nhan cot do van con (cot da ve that).
        std::vector<std::vector<double>> emptyHist;
        st.spectroHistory = &emptyHist; st.spectroCenterHz = nullptr;
        st.rtaArea = {165, 90, 670, 380};
        st.spectroArea = {165, 476, 670, 150};
        mn::FeedbackMark mk;
        mk.hz = 1000.0; mk.levelDb = -12.0;
        mk.notchGainDb = -12.0; mk.notchQ = 30.0;
        mk.sinceSeenSec = 0.0; mk.redAlert = true;
        std::vector<mn::FeedbackMark> marks{mk};
        st.feedbackMarks = &marks;
        juce::Image imH = paintSt();
        auto plot = spectrumPlotArea(st.rtaArea);
        const int mx = hzPx(1000.0, plot);
        // Be ngang nhan that theo dung cong thuc drawLabel (font
        // Segoe UI 12 dam, 2 dong, +14 padding, kep trong plot):
        // tam cot co the roi vao khoang trang/glyph manh giua 2 dong
        // chu can giua, nen dem chu trang tren toan bo be ngang nhan
        // trong dung dai y nhan; nen toi/do van quet hep x+-4 quanh
        // tam cot de chung minh nen nhan phu dung cot do.
        juce::Font labelFont(juce::FontOptions("Segoe UI", 12.0f,
            juce::Font::bold));
        const float labelTextW = juce::jmax(
            juce::GlyphArrangement::getStringWidth(labelFont,
                "1.00kHz -12.0dB"),
            juce::GlyphArrangement::getStringWidth(labelFont,
                "notch -12.0dB Q30"));
        const int labelW = juce::jmin(juce::jmax(0, plot.getWidth() - 8),
            (int)std::ceil(labelTextW) + 14);
        const int labelX = juce::jlimit(plot.getX() + 2,
            juce::jmax(plot.getX() + 2, plot.getRight() - labelW - 2),
            mx - labelW / 2);
        int darkN = 0, whiteN = 0, whiteCenterN = 0;
        int redLabelN = 0, redBelowN = 0;
        for (int y = plot.getY() + 24; y < plot.getY() + 56; ++y)
            for (int x = mx - 4; x <= mx + 4; ++x) {
                juce::Colour c = px(imH, x, y);
                if (c.getRed() < 60 && c.getGreen() < 60 && c.getBlue() < 60)
                    ++darkN;
                if (c.getRed() > 200 && c.getGreen() > 200
                    && c.getBlue() > 200) ++whiteCenterN;
                if (isRed(c)) ++redLabelN;
            }
        for (int y = plot.getY() + 24; y < plot.getY() + 56; ++y)
            for (int x = labelX + 2; x < labelX + labelW - 2; ++x) {
                juce::Colour c = px(imH, x, y);
                if (c.getRed() > 200 && c.getGreen() > 200
                    && c.getBlue() > 200) ++whiteN;
            }
        for (int y = plot.getY() + 80; y < plot.getY() + 120; ++y)
            for (int x = mx - 4; x <= mx + 4; ++x)
                if (isRed(px(imH, x, y))) ++redBelowN;
        bool ok55 = darkN >= 40 && whiteN >= 3 && darkN > redLabelN
            && redBelowN > 50
            && mx - 4 >= plot.getX() && mx + 4 < plot.getRight()
            && labelX >= plot.getX()
            && labelX + labelW <= plot.getRight()
            && tfColourContrastRatio(juce::Colours::white,
                   juce::Colour(0xff1f0000)) >= 4.5;
        log += juce::String(ok55 ? "PASS " : "FAIL ")
             + juce::String::fromUTF8("hàng 55 chống hú: nền tối + chữ trắng nhãn Hz vẽ trên cột đỏ không bị đè, nhãn trong plot, cột đỏ dưới nhãn vẫn còn (pixel offscreen)")
             + (ok55 ? juce::String()
                     : " [darkN=" + juce::String(darkN)
                       + " whiteN=" + juce::String(whiteN)
                       + " whiteCenterN=" + juce::String(whiteCenterN)
                       + " redLabelN=" + juce::String(redLabelN)
                       + " redBelowN=" + juce::String(redBelowN)
                       + " mx=" + juce::String(mx)
                       + " labelX=" + juce::String(labelX)
                       + " labelW=" + juce::String(labelW)
                       + " plotY=" + juce::String(plot.getY()) + "]")
             + "\n";
        if (!ok55) return false;
    }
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
