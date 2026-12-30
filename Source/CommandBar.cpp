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
        // Vong O: tieu de day du cho doc man hinh/accessibility;
        // nhan nut rut ngan theo be rong khong doi ten that.
        buttons[i].setTitle(names[i]);
        buttons[i].setTooltip(tips[i]);
        // Vong P: mo ta accessibility = tooltip day du kem phim
        // tat, doc man hinh khong chi nghe nhan rut ngan/pico.
        buttons[i].setDescription(tips[i]);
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
    // Nut <36 px: "Reset"/"Clear"/"Data" font 11 van bi cat; nhan
    // micro toi da 3 ky tu (vong L bo "Spec"/"Ctrl" 4 ky tu bi ep
    // o nut 24 px), tooltip giu ten day du + phim tat.
    const char* microNames[cmdButtonCount] = {"Dat","Cap","Cap+","Rst","Spc",
                                  "TF","Clr","+","-","Ctl"};
    // Vong L: nano cu "Cap"/"Rst"/"Clr"/"Spc"/"Ctl" 3 ky tu font
    // 10 o nut 16 px bi ep scale 0,65 kho doc; nano 2 ky tu van
    // phan biet tung nut, tooltip giu ten day du.
    const char* nanoNames[cmdButtonCount] = {"Da","Ca","C+","Rs","Sp",
                                  "TF","Cl","+","-","Ct"};
    // Vong K: pico cu bon nut cung "C" (Capture/Capture All/Clear/
    // Ctrl) khong phan biet duoc; A=Capture All, X=Clear, O=Ctrl
    // (phim tat O), tooltip giu ten day du.
    const char* picoNames[cmdButtonCount] = {"D","C","A","R","S",
                                  "T","X","+","-","O"};
    // Nhan ngan theo be rong o nut that (commandBarLayout): 2 hang o
    // cua so hep cung nhan ngan, khong de drawFittedText cat chu.
    const auto layout = commandBarLayout(getWidth(), getHeight());
    for (int i = 0; i < cmdButtonCount; ++i) {
        // Vong N: resized() chay moi lan keo cua so; chi dat lai
        // nhan khi doi muc ngan/dai, tranh repaint 10 nut vo ich
        // moi pixel keo (setButtonText luon repaint du trung).
        const char* name = layout.picoLabels ? picoNames[i]
                           : layout.nanoLabels ? nanoNames[i]
                           : layout.microLabels ? microNames[i]
                           : layout.tinyLabels ? tinyNames[i]
                           : layout.shortLabels ? shortNames[i] : full[i];
        if (buttons[i].getButtonText() != name)
            buttons[i].setButtonText(name);
    }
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
            auto btn = cell.reduced(3, layout.rows == 2 ? 2 : 0);
            // Khung cuc nho: reduced cho kich thuoc am, kep ve 0
            // thay vi setBounds am (JUCE khong bao dam hanh vi).
            if (btn.getWidth() < 0) btn.setWidth(0);
            if (btn.getHeight() < 0) btn.setHeight(0);
            // Khung cao bat thuong: kep chieu cao nut 40 px va can
            // giua trong cell, khong keo nut cao hang tram px.
            if (btn.getHeight() > layout.buttonHeight) {
                btn.setY(btn.getY()
                         + (btn.getHeight() - layout.buttonHeight) / 2);
                btn.setHeight(layout.buttonHeight);
            }
            buttons[i].setBounds(btn);
        }
    }
}
void CommandBar::applySkin(bool light) {
    lightSkin = light;
    auto panel = light ? juce::Colour(lightButton) : juce::Colour(buttonGrey);
    auto txt = light ? juce::Colour(lightText) : juce::Colours::white;
    for (auto& b : buttons) {
        b.setColour(juce::TextButton::buttonColourId, panel);
        b.setColour(juce::TextButton::buttonOnColourId,
                    light ? juce::Colour(lightButtonOn) : juce::Colour(buttonSelected));
        b.setColour(juce::TextButton::textColourOffId, txt);
        b.setColour(juce::TextButton::textColourOnId,
                    light ? txt : juce::Colours::black);
    }
    // Vong M: doi skin khi thanh dang hien phai ve lai ngay ca
    // khoang trong giua cac nut, khong cho timer/layout ke tiep.
    repaint();
}
} // namespace mn::ui
