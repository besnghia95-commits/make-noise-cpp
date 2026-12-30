#pragma once
#include <JuceHeader.h>
// Theme giao dien tach khoi MainComponent (run93): font/mau/nut chuan Suite.
// Font goc Suite chua xac minh tren may that: dung Segoe UI Windows,
// menu/tab/command/nut/o chon 15, nhan 14, readout cam 19 dam chu den (Nguyen: thanh cam vua, chu to ro).
namespace mn::ui {
// B-M11: hang font dung chung thay so trong comment. Don vi px logic
// JUCE (DPI he dieu hanh tu nhan), khong phai px vat ly man hinh.
inline constexpr float fontButtonPx = 15.0f;
inline constexpr float fontButtonNarrowPx = 12.5f;
inline constexpr float fontButtonTinyPx = 11.0f;
inline constexpr float fontComboPx = 15.0f;
inline constexpr float fontComboNarrowPx = 13.0f;
inline constexpr float fontLabelPx = 14.0f;
inline constexpr float fontLabelSmallPx = 12.0f;
inline constexpr float fontMenuPx = 15.0f;
inline constexpr float fontReadoutPx = 19.0f;
inline constexpr int buttonNarrowWidthPx = 76;
inline constexpr int buttonTinyWidthPx = 56;
inline constexpr int comboNarrowWidthPx = 92;
// "Spectrum View" font 15 can ~118 px; nguong cu 92 van cat nhan
// o cua so 760 px (o 94 px, 1 hang). Duoi 56 px dung nhan sieu ngan.
inline constexpr int buttonShortLabelWidthPx = 118;
inline constexpr int buttonTinyLabelWidthPx = 56;
inline constexpr juce::uint32 panelDark = 0xff1c2022;
inline constexpr juce::uint32 panelTab = 0xff202326;
inline constexpr juce::uint32 dataBar = 0xff0a0a0a;
inline constexpr juce::uint32 buttonGrey = 0xff646b70;
// CANH BAO tuong phan: buttonSelected chi dung chu DEN (7,08:1);
// chu trang tren mau nay chi 2,97:1, khong dat.
inline constexpr juce::uint32 buttonSelected = 0xff92969e;
inline constexpr juce::uint32 menuGrey = 0xffa5a5a5;
// CANH BAO tuong phan: readoutOrange chi dung chu DEN (10,49:1);
// chu trang tren cam chi 2,00:1, khong dat.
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
inline constexpr juce::uint32 lightButtonOn = 0xffcfd8e3;
inline constexpr juce::uint32 darkField = 0xff282d31;
inline constexpr juce::uint32 popupDark = 0xff2a2f33;
inline constexpr juce::uint32 popupHighlight = 0xff4a5560;
// Placeholder -48 dB skin toi: xam 0xff808080 cu chi 3,52:1 tren
// darkField; mau nay 6,34:1. Skin sang dung 0xff5b6670 (5,87:1).
inline constexpr juce::uint32 darkPlaceholder = 0xffa8b0b8;
inline constexpr juce::uint32 lightPlaceholder = 0xff5b6670;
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
// Nen nut hover/down co gioi han tuong phan: brighter(0,12) cu lam
// chu trang tren buttonGrey con 3,61:1, darker(0,25) lam chu den
// tren buttonSelected con 3,0:1. Ham giam buoc toi khi chu (ke ca
// alpha 0,9 khi disabled) dat >=4,5:1, hoac buoc nho nhat neu nen
// goc da khong dat.
juce::Colour buttonStateBackground(juce::Colour bg, juce::Colour text,
                                   bool over, bool down, bool enabled);
bool ctrlRepaintSelfTest(juce::String& log);
} // namespace mn::ui
