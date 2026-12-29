#pragma once
#include <JuceHeader.h>
// Theme giao dien tach khoi MainComponent (run93): font/mau/nut chuan Suite.
// Font goc Suite chua xac minh tren may that: dung Segoe UI Windows,
// menu/tab/command/nut/o chon 15, nhan 14, readout cam 19 dam chu den (Nguyen: thanh cam vua, chu to ro).
namespace mn::ui {
inline constexpr juce::uint32 panelDark = 0xff1c2022;
inline constexpr juce::uint32 panelTab = 0xff202326;
inline constexpr juce::uint32 dataBar = 0xff0a0a0a;
inline constexpr juce::uint32 buttonGrey = 0xff646b70;
inline constexpr juce::uint32 buttonSelected = 0xff92969e;
inline constexpr juce::uint32 menuGrey = 0xffa5a5a5;
inline constexpr juce::uint32 readoutOrange = 0xffffa300;
inline constexpr juce::uint32 dataGreen = 0xff009b05;
inline constexpr juce::uint32 lightPanel = 0xffe8eaec;
inline constexpr juce::uint32 lightBackground = 0xffdfe3e6;
inline constexpr juce::uint32 lightDataBar = 0xfff2f4f6;
inline constexpr juce::uint32 lightCtrlBar = 0xffe8eaec;
inline constexpr juce::uint32 lightTab = 0xffd5dbe1;
inline constexpr juce::uint32 lightButton = 0xfff4f6f8;
inline constexpr juce::uint32 lightField = 0xffffffff;
inline constexpr juce::uint32 lightText = 0xff11151a;
} // namespace mn::ui

struct SuiteLookAndFeel final : juce::LookAndFeel_V4 {
    SuiteLookAndFeel();
    juce::Font getTextButtonFont(juce::TextButton&, int) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    juce::Font getLabelFont(juce::Label&) override;
    juce::Font getPopupMenuFont() override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&,
                              bool over, bool down) override;
    void drawPopupMenuBackground(juce::Graphics&, int, int) override;
    void drawComboBox(juce::Graphics&, int, int, bool, int, int, int, int,
                      juce::ComboBox&) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool, bool) override;
};
namespace mn::ui {
// Ap skin de quy len cay component (nut/nhan/combo/editor/slider).
// cursorLabel (readout cam) duoc giu nguyen mau rieng.
void applySkinToTree(juce::Component& root, bool light, juce::Component* keepReadout);
// run166: o muc Generator luon co text/mau tuong phan ca 2 skin.
void styleGenLevelEditor(juce::TextEditor& editor, bool light);
// Video Nguyen 2026-12-28: Ctrl/Data content truoc day la Component trong
// suot, khong tu xoa nen; dong dropdown Generator de lai bong chu
// Noise/White/Sine tren nut +Spectrum/View vi vung duoi popup khong duoc
// invalidate, timer repaint() cua MainComponent bi cat quanh nut con.
// PanelContent opaque + tu fillAll nen skin: moi lan repaint panel la
// xoa sach bong chu o khoang trong giua cac nut.
struct PanelContent final : juce::Component {
    juce::Colour background{panelDark};
    PanelContent() { setOpaque(true); }
    void setBackground(juce::Colour c) { background = c; repaint(); }
    void paint(juce::Graphics& g) override { g.fillAll(background); }
};
// Mau nut Pink khi dang bat: xanh dam chu trang, tuong phan > 4.5 ca
// 2 skin (truoc day buttonSelected xam sang + chu trang = nhat kho doc).
inline constexpr juce::uint32 pinkOnButton = 0xff1b7a2e;
bool ctrlRepaintSelfTest(juce::String& log);
} // namespace mn::ui
