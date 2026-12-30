#include "CommandBar.h"
#include "UiTheme.h"
namespace mn::ui {
CommandBar::CommandBar() {
    const char* names[cmdButtonCount] = {"Data Bar","Capture","Capture All","Reset Avg","Spectrum View",
                             "TF View","Clear All dB","dB +","dB -","Ctrl Bar"};
    juce::String tips[cmdButtonCount] = {juce::String::fromUTF8("Ẩn/hiện Data Bar (B)"),juce::String::fromUTF8("Chụp trace TF đang chọn (Space)"),
        juce::String::fromUTF8("Chụp mọi engine TF (Shift+Space)"),juce::String::fromUTF8("Xóa trung bình phổ/Peak (V)"),
        juce::String::fromUTF8("Màn Spectrum RTA/Spectrograph (S)"),juce::String::fromUTF8("Màn Transfer Function (T)"),
        juce::String::fromUTF8("Xóa mọi lệch dB trace (Ctrl+Y)"),juce::String::fromUTF8("Dời trace chọn lên 1 dB (Ctrl+↑)"),
        juce::String::fromUTF8("Dời trace chọn xuống 1 dB (Ctrl+↓)"),juce::String::fromUTF8("Ẩn/hiện Ctrl Bar (O)")};
    for (int i = 0; i < cmdButtonCount; ++i) {
        buttons[i].setButtonText(names[i]);
        buttons[i].setTooltip(tips[i]);
        addAndMakeVisible(buttons[i]);
    }
    applySkin(false);
}
void CommandBar::resized() {
    const char* full[cmdButtonCount] = {"Data Bar","Capture","Capture All","Reset Avg","Spectrum View",
                            "TF View","Clear All dB","dB +","dB -","Ctrl Bar"};
    const char* shortNames[cmdButtonCount] = {"Data","Capture","Cap All","Reset","Spectrum",
                                  "TF","Clear dB","dB +","dB -","Ctrl"};
    const char* tinyNames[cmdButtonCount] = {"Data","Cap","Cap+","Reset","Spec",
                                  "TF","Clear","dB +","dB -","Ctrl"};
    // Nhan ngan theo be rong o nut that (commandBarLayout): 2 hang o
    // cua so hep cung nhan ngan, khong de drawFittedText cat chu.
    const auto layout = commandBarLayout(getWidth(), getHeight());
    for (int i = 0; i < cmdButtonCount; ++i)
        buttons[i].setButtonText(layout.tinyLabels ? tinyNames[i]
                                 : layout.shortLabels ? shortNames[i] : full[i]);
    auto cmd = getLocalBounds().reduced(4, 4);
    if (cmd.getWidth() < 0) cmd.setWidth(0);
    if (cmd.getHeight() < 0) cmd.setHeight(0);
    for (int r = 0; r < layout.rows; ++r) {
        auto row = cmd.removeFromTop(
            layout.rows - r > 0 ? cmd.getHeight() / (layout.rows - r) : 0);
        const int bw = layout.columns > 0 ? row.getWidth() / layout.columns : 0;
        for (int c = 0; c < layout.columns; ++c) {
            const int i = r * layout.columns + c;
            if (i >= cmdButtonCount) break;
            auto cell = row.removeFromLeft(
                c == layout.columns - 1 ? row.getWidth() : bw);
            buttons[i].setBounds(cell.reduced(3, layout.rows == 2 ? 2 : 0));
        }
    }
}
void CommandBar::applySkin(bool light) {
    lightSkin = light;
    auto panel = light ? juce::Colour(lightButton) : juce::Colour(buttonGrey);
    auto txt = light ? juce::Colours::black : juce::Colours::white;
    for (auto& b : buttons) {
        b.setColour(juce::TextButton::buttonColourId, panel);
        b.setColour(juce::TextButton::buttonOnColourId,
                    light ? juce::Colour(lightButtonOn) : juce::Colour(buttonSelected));
        b.setColour(juce::TextButton::textColourOffId, txt);
        b.setColour(juce::TextButton::textColourOnId,
                    light ? txt : juce::Colours::black);
    }
}
} // namespace mn::ui
