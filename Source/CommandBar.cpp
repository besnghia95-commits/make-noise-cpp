#include "CommandBar.h"
#include "UiTheme.h"
namespace mn::ui {
CommandBar::CommandBar() {
    const char* names[10] = {"Data Bar","Capture","Capture All","Reset Avg","Spectrum View",
                             "TF View","Clear All dB","dB +","dB -","Ctrl Bar"};
    const char* tips[10] = {"Ẩn/hiện Data Bar (B)","Chụp trace TF đang chọn (Space)",
        "Chụp mọi engine TF (Shift+Space)","Xóa trung bình phổ/Peak (V)",
        "Màn Spectrum RTA/Spectrograph (S)","Màn Transfer Function (T)",
        "Xóa mọi lệch dB trace (Ctrl+Y)","Dời trace chọn lên 1 dB (Ctrl+↑)",
        "Dời trace chọn xuống 1 dB (Ctrl+↓)","Ẩn/hiện Ctrl Bar (O)"};
    for (int i = 0; i < 10; ++i) {
        buttons[i].setButtonText(names[i]);
        buttons[i].setTooltip(juce::String::fromUTF8(tips[i]));
        addAndMakeVisible(buttons[i]);
    }
    applySkin(false);
}
void CommandBar::resized() {
    auto cmd = getLocalBounds().reduced(4, 4);
    int bw = cmd.getWidth() / 10;
    for (int i = 0; i < 10; ++i)
        buttons[i].setBounds(cmd.removeFromLeft(i == 9 ? cmd.getWidth() : bw).reduced(3, 0));
}
void CommandBar::applySkin(bool light) {
    auto panel = light ? juce::Colour(0xfff4f6f8) : juce::Colour(buttonGrey);
    auto txt = light ? juce::Colours::black : juce::Colours::white;
    for (auto& b : buttons) {
        b.setColour(juce::TextButton::buttonColourId, panel);
        b.setColour(juce::TextButton::buttonOnColourId,
                    light ? juce::Colour(0xffcfd8e3) : juce::Colour(buttonSelected));
        b.setColour(juce::TextButton::textColourOffId, txt);
        b.setColour(juce::TextButton::textColourOnId, txt);
    }
}
} // namespace mn::ui
