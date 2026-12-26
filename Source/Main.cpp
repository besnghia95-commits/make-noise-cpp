#include <JuceHeader.h>
#include "MainComponent.h"
class MakeNoiseApplication final:public juce::JUCEApplication{
public:
 const juce::String getApplicationName() override{return "Make Noise Stage 2";}
 const juce::String getApplicationVersion() override{return "0.1.0";}
 void initialise(const juce::String& cmd) override{
  if(cmd.contains("selftest")){
   auto good=juce::JSON::parse("{\"engines\":2,\"oct\":2,\"backend\":1,\"rate\":1,\"buffer\":1,\"tfDelay0\":0,\"tfDelay1\":0,\"tfDelay2\":0,\"tfDelay3\":0,\"tfName0\":\"a\",\"tfName1\":\"b\",\"tfName2\":\"c\",\"tfName3\":\"d\",\"specFft0\":8192,\"specFft1\":8192,\"specFft2\":8192,\"specFft3\":8192,\"specAvg0\":4,\"specAvg1\":4,\"specAvg2\":4,\"specAvg3\":4,\"specColor0\":0,\"specColor1\":1,\"specColor2\":2,\"specColor3\":3,\"specChan0\":0,\"specChan1\":0,\"specChan2\":0,\"specChan3\":0,\"specWeight0\":0,\"specWeight1\":0,\"specWeight2\":0,\"specWeight3\":0,\"tfOct0\":6,\"tfOct1\":6,\"tfOct2\":6,\"tfOct3\":6,\"tfAvg0\":16,\"tfAvg1\":16,\"tfAvg2\":16,\"tfAvg3\":16}");
   bool ok=mnAllSchema(good)&&!mnAllSchema(juce::JSON::parse("{\"engines\":2}"))&&!mnAllSchema(juce::JSON::parse("hong"));
   juce::File::getCurrentWorkingDirectory().getChildFile("selftest.log").replaceWithText(ok?"SELFTEST PASS schema good/bad/corrupt\n":"SELFTEST FAIL\n");
   quit(); return; }
  mainWindow.reset(new MainWindow(getApplicationName()));}
 void shutdown() override{mainWindow=nullptr;}
 void systemRequestedQuit() override{quit();}
private:
 class MainWindow final:public juce::DocumentWindow{
 public:
  explicit MainWindow(juce::String name):DocumentWindow(name,juce::Colour(0xff101820),DocumentWindow::allButtons){
   setUsingNativeTitleBar(true); setContentOwned(new MainComponent(),true);
   setResizable(true,true); centreWithSize(getWidth(),getHeight()); setVisible(true);}
  void closeButtonPressed() override{JUCEApplication::getInstance()->systemRequestedQuit();}
 };
 std::unique_ptr<MainWindow> mainWindow;
};
START_JUCE_APPLICATION(MakeNoiseApplication)
