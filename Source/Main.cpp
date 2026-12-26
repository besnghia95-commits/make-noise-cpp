#include <JuceHeader.h>
#include "MainComponent.h"
#include "SettingsStore.h"
class MakeNoiseApplication final:public juce::JUCEApplication{
public:
 const juce::String getApplicationName() override{return "Make Noise Stage 2";}
 const juce::String getApplicationVersion() override{return "0.1.0";}
 void initialise(const juce::String& cmd) override{
  if(cmd.contains("selftest")){
   juce::String log; bool ok=mn::settingsSelfTest(log); (void)ok;
   juce::File::getCurrentWorkingDirectory().getChildFile("selftest.log").replaceWithText(log);
   quit(); return; }
  mainWindow.reset(new MainWindow(getApplicationName()));}
 void shutdown() override{mainWindow=nullptr;}
 void systemRequestedQuit() override{quit();}
private:
 class MainWindow final:public juce::DocumentWindow{
 public:
  explicit MainWindow(juce::String name):DocumentWindow(name,juce::Colour(0xff101820),DocumentWindow::allButtons){
   setUsingNativeTitleBar(true); setContentOwned(new MainComponent(),true);
   setResizable(true,true); setResizeLimits(760,540,10000,10000); centreWithSize(juce::jmin(getWidth(),1000),juce::jmin(getHeight(),720)); setVisible(true);} // vua 1024x768
  void closeButtonPressed() override{JUCEApplication::getInstance()->systemRequestedQuit();}
 };
 std::unique_ptr<MainWindow> mainWindow;
};
START_JUCE_APPLICATION(MakeNoiseApplication)
