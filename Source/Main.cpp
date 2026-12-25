#include <JuceHeader.h>
#include "MainComponent.h"
class MakeNoiseApplication final:public juce::JUCEApplication{
public:
 const juce::String getApplicationName() override{return "Make Noise Stage 1";}
 const juce::String getApplicationVersion() override{return "0.1.0";}
 void initialise(const juce::String&) override{mainWindow.reset(new MainWindow(getApplicationName()));}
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
