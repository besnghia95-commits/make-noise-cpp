#pragma once
#include <JuceHeader.h>
#include <array>
#include <functional>
#include <vector>

// Dung menu File/Config/Options/View/Command/Window/Help tach khoi
// MainComponent (run102). MenuBuilder chi dung PopupMenu tu MenuState
// (anh chup trang thai luc mo menu) va tra id muc chon qua callback;
// xu ly id van o MainComponent::handleMenuId. Chi muc chay that, muc
// dang chon co tick; khong doi id/hanh vi menu cu.
namespace mn::ui {
struct MenuState {
    std::vector<juce::String> backendItems, genItems, octItems, weightItems, fftItems;
    int backendId = 1, genId = 1, octId = 1, weightId = 1, fftId = 1;
    int engineCount = 1, mode = 0;   // mode: 0 Real Time, 1 Impulse, 2 SPL
    int specEngineCount = 1, tfEngineCount = 1, tabCount = 1;
    bool tfEnabled = true, pinkOn = false;
    bool showData = true, showCtrl = true, showTab = true, showCommand = true;
    bool tfView = false, showMeters = true, lightSkin = false;
    bool readoutSpl = false, peakHoldOn = true;
    bool hasTrace=false, traceVisible=true, showArchived=false, showSpectro=false;
    bool tfSlot[3]{true,true,true}; int tabNamesCount=1; juce::StringArray tabNames; int activeTab=0;
    std::array<bool, 9> presetValid{};
};
juce::PopupMenu buildMenu(int which, const MenuState& st);
void showMenu(int which, juce::Component* target, const MenuState& st,
              std::function<void(int)> onId);
} // namespace mn::ui
