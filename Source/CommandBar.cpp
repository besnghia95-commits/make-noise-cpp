#include "CommandBar.h"
#include "UiTheme.h"
namespace mn::ui {
CommandBar::CommandBar() {
    const char* names[10] = {"Data Bar","Capture","Capture All","Reset Avg","Spectrum View",
                             "TF View","Clear All dB","dB +","dB -","Ctrl Bar"};
    juce::String tips[10] = {juce::String::fromUTF8("Ẩn/hiện Data Bar (B)"),juce::String::fromUTF8("Chụp trace TF đang chọn (Space)"),
        juce::String::fromUTF8("Chụp mọi engine TF (Shift+Space)"),juce::String::fromUTF8("Xóa trung bình phổ/Peak (V)"),
        juce::String::fromUTF8("Màn Spectrum RTA/Spectrograph (S)"),juce::String::fromUTF8("Màn Transfer Function (T)"),
        juce::String::fromUTF8("Xóa mọi lệch dB trace (Ctrl+Y)"),juce::String::fromUTF8("Dời trace chọn lên 1 dB (Ctrl+↑)"),
        juce::String::fromUTF8("Dời trace chọn xuống 1 dB (Ctrl+↓)"),juce::String::fromUTF8("Ẩn/hiện Ctrl Bar (O)")};
    for (int i = 0; i < 10; ++i) {
        buttons[i].setButtonText(names[i]);
        buttons[i].setTooltip(tips[i]);
        addAndMakeVisible(buttons[i]);
    }
    applySkin(false);
}
void CommandBar::resized() {
    const char* full[10] = {"Data Bar","Capture","Capture All","Reset Avg","Spectrum View",
                            "TF View","Clear All dB","dB +","dB -","Ctrl Bar"};
    const char* shortNames[10] = {"Data","Capture","Cap All","Reset","Spectrum",
                                  "TF","Clear dB","dB +","dB -","Ctrl"};
    bool twoRows = getWidth() < 760; // DPI150 logic 674: 2 hang du chu
    bool narrow = getWidth() < 900 && !twoRows;
    for (int i = 0; i < 10; ++i)
        buttons[i].setButtonText(narrow ? shortNames[i] : full[i]);
    auto cmd = getLocalBounds().reduced(4, 4);
    if (twoRows) {
        for (int r = 0; r < 2; ++r) {
            auto row = cmd.removeFromTop(cmd.getHeight() / (2 - r));
            int bw = row.getWidth() / 5;
            for (int i = 0; i < 5; ++i)
                buttons[r * 5 + i].setBounds(
                    row.removeFromLeft(i == 4 ? row.getWidth() : bw).reduced(3, 2));
        }
        return;
    }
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
        b.setColour(juce::TextButton::textColourOnId,
                    light ? txt : juce::Colours::black);
    }
}
} // namespace mn::ui
