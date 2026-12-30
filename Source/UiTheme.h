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
inline constexpr float fontButtonMicroPx = 10.0f;
inline constexpr float fontComboPx = 15.0f;
inline constexpr float fontComboNarrowPx = 13.0f;
inline constexpr float fontComboTinyPx = 11.0f;
inline constexpr float fontLabelPx = 14.0f;
inline constexpr float fontLabelSmallPx = 12.0f;
inline constexpr float fontLabelTinyPx = 10.5f;
inline constexpr float fontEditorPx = 15.0f;
inline constexpr float fontEditorNarrowPx = 13.0f;
inline constexpr float fontEditorTinyPx = 11.0f;
inline constexpr float fontMenuPx = 15.0f;
// Vong Q: tooltip truoc day giu font mac dinh JUCE (typeface
// mac dinh, co nho hon nhan) lech theme; chuan hoa Segoe UI
// bang co nhan, wrap toi da 400 px nhu JUCE.
inline constexpr float fontTooltipPx = 14.0f;
inline constexpr int tooltipMaxWidthPx = 400;
// Vong R: le ngang/doc cua hop tooltip (padding JUCE V2 +14/+6);
// chu phai wrap theo be rong that tru le nay, khong wrap co
// dinh 400 px roi bi cat khi hop bi kep hep hon.
inline constexpr int tooltipPaddingWidthPx = 14;
inline constexpr int tooltipPaddingHeightPx = 6;
inline constexpr float fontReadoutPx = 19.0f;
inline constexpr int buttonNarrowWidthPx = 76;
inline constexpr int buttonTinyWidthPx = 56;
inline constexpr int comboNarrowWidthPx = 92;
inline constexpr int comboTinyWidthPx = 56;
// "Spectrum View" font 15 can ~118 px; nguong cu 92 van cat nhan
// o cua so 760 px (o 94 px, 1 hang). Duoi 56 px dung nhan sieu ngan.
inline constexpr int buttonShortLabelWidthPx = 118;
inline constexpr int buttonTinyLabelWidthPx = 56;
inline constexpr int buttonMicroLabelWidthPx = 36;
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
inline constexpr juce::uint32 lightPopup = 0xffe8eaec;
inline constexpr juce::uint32 lightPopupHighlight = 0xffcfd8e3;
// Placeholder -48 dB skin toi: xam 0xff808080 cu chi 3,52:1 tren
// darkField; mau nay 6,34:1. Skin sang dung 0xff5b6670 (5,87:1).
inline constexpr juce::uint32 darkPlaceholder = 0xffa8b0b8;
inline constexpr juce::uint32 lightPlaceholder = 0xff5b6670;
// Vong J: dataGreen tren darkField chi 3,77:1 (track/rotary Slider
// kho thay o DPI thap); xanh nay 5,38:1, khong doi dataGreen cua
// du lieu/RTA Nguyen da chot. Thumb ScrollBar sang dung outline
// manh hon: 0xff5b6670 tren lightTab chi 4,20:1, mau nay 5,44:1.
inline constexpr juce::uint32 darkSliderTrack = 0xff1db954;
inline constexpr juce::uint32 lightScrollThumb = 0xff4b5560;
// Popup disabled: JUCE mac dinh mo chu con ~50% alpha (skin sang
// chi 3,30:1 tren nen, 3,18:1 tren highlight). Alpha 0,75 dat
// >=5,12:1 ca hai skin/nen/highlight, van phan biet disabled.
inline constexpr float popupDisabledAlpha = 0.75f;
// Vong K: duong phan cach popup alpha 0,45 cu chi 2,88:1 skin
// sang (<3:1 phan tu phi van ban); 0,6 dat 4,51 sang/5,93 toi.
// Combo disabled: mui ten/vien alpha 0,75 van >=3,41:1 ca hai
// skin, phan biet duoc voi combo bat ma khong tang hinh.
inline constexpr float popupSeparatorAlpha = 0.6f;
inline constexpr float comboDisabledAlpha = 0.75f;
// Vong L: chu ToggleButton disabled JUCE mac dinh alpha ~0,5,
// skin sang tren lightPanel chi 3,30:1 (<4,5). Alpha 0,75 dat
// 7,39:1 sang/9,70 toi, van phan biet disabled bang do mo.
inline constexpr float toggleDisabledAlpha = 0.75f;
// Vong M: chu Label/ComboBox disabled JUCE mac dinh alpha ~0,5,
// skin sang tren lightPanel/lightField chi ~3,3:1 (<4,5). Alpha
// 0,75 dat >=7,39:1 tren panel va >=6:1 tren field ca hai skin,
// van phan biet disabled bang do mo + vien/mui ten mo.
inline constexpr float labelDisabledAlpha = 0.75f;
// Vong N: vien focus o nhap/combo dung chung hai skin (truoc day
// TextEditor focusedOutline giu mau JUCE mac dinh lech skin, chi
// ComboBox duoc dat rieng trong applySkin). Sang 5,47:1 tren
// lightField, toi cam readout 6,95:1 tren darkField.
inline constexpr juce::uint32 lightFocusOutline = 0xff2e6da4;
inline constexpr juce::uint32 darkFocusOutline = readoutOrange;
// Vong O: san font khung cuc thap. Font 10-11 px co dinh trong
// khung cao 6-10 px bi cat doc; ha toi san nay thay cat chu.
inline constexpr float fontMinimumPx = 6.0f;
// Ban kinh bo goc nut/combo thuong; khung 1-5 px phai kep theo
// canh ngan (vong O), khong ve bo goc lon hon nua khung.
inline constexpr float cornerRadiusPx = 3.0f;
// Vong S: lam sach chu tooltip/menu/concertina dong bo mien
// GraphPaint S + AudioTypes S: dau to hop mo coi (Latin +
// Hebrew/Arabic/Indic/Tibetan/kana; vong T them dau accent
// Hebrew U+0591..U+05AF + Arabic U+0610..U+061A, vong U them
// dau Arabic Extended/Indic stress dong bo AudioTypes U/
// GraphPaint U) dau chu/sau khoang trang/
// sau xuong dong bi bo thay glyph hop, sau chu goc giu nguyen
// (tieng Viet phan ra); format Cf con sot/surrogate le/qua
// U+10FFFF bo; fullwidth U+FF01..U+FF5E ve ASCII; khoang
// trang Unicode ve space, tach dong/doan ve \n (toi da 2),
// gop space lien tiep, cat space/xuong dong dau-cuoi. Chu chi
// dau mo coi/format ve rong.
inline bool tooltipCombiningCodePoint(juce::uint32 ch) {
    return (ch >= 0x0300 && ch <= 0x036f)
        || (ch >= 0x0483 && ch <= 0x0489)
        || (ch >= 0x0591 && ch <= 0x05af)
        || (ch >= 0x05b0 && ch <= 0x05bd) || ch == 0x05bf
        || (ch >= 0x05c1 && ch <= 0x05c2)
        || (ch >= 0x05c4 && ch <= 0x05c7)
        || (ch >= 0x0610 && ch <= 0x061a)
        || (ch >= 0x0898 && ch <= 0x089f)
        || (ch >= 0x08ca && ch <= 0x08e1)
        || (ch >= 0x08e3 && ch <= 0x08ff)
        || (ch >= 0x0951 && ch <= 0x0954) || ch == 0x09fe
        || ch == 0x0a51 || ch == 0x0b55
        || (ch >= 0x1cd0 && ch <= 0x1cd2)
        || (ch >= 0x1cd4 && ch <= 0x1ce0)
        || (ch >= 0x1ce2 && ch <= 0x1ce8) || ch == 0x1ced
        || ch == 0x1cf4 || (ch >= 0x1cf8 && ch <= 0x1cf9)
        || (ch >= 0xa8e0 && ch <= 0xa8f1)
        || (ch >= 0x064b && ch <= 0x065f) || ch == 0x0670
        || (ch >= 0x06d6 && ch <= 0x06dc)
        || (ch >= 0x06df && ch <= 0x06e4)
        || (ch >= 0x06e7 && ch <= 0x06e8)
        || (ch >= 0x06ea && ch <= 0x06ed)
        || ch == 0x093c || ch == 0x09bc || ch == 0x0a3c
        || ch == 0x0b3c || ch == 0x0c56 || ch == 0x0dca
        || (ch >= 0x0f71 && ch <= 0x0f84)
        || ch == 0x3099 || ch == 0x309a
        || (ch >= 0x1ab0 && ch <= 0x1aff)
        || (ch >= 0x1dc0 && ch <= 0x1dff)
        || (ch >= 0x20d0 && ch <= 0x20ff)
        || (ch >= 0xfe20 && ch <= 0xfe2f);
}
inline bool tooltipSpaceCodePoint(juce::uint32 ch) {
    return ch == 0x09 || ch == 0x20 || ch == 0x00a0
        || ch == 0x1680 || (ch >= 0x2000 && ch <= 0x200a)
        || ch == 0x202f || ch == 0x205f || ch == 0x3000;
}
inline bool tooltipLineBreakCodePoint(juce::uint32 ch) {
    return ch == 0x0a || ch == 0x0b || ch == 0x0c
        || ch == 0x0d || ch == 0x85 || ch == 0x2028
        || ch == 0x2029;
}
inline bool tooltipInvisibleCodePoint(juce::uint32 ch) {
    if (tooltipSpaceCodePoint(ch) || tooltipLineBreakCodePoint(ch))
        return false;
    return ch < 0x20 || (ch >= 0x7f && ch <= 0x9f)
        || ch == 0x00ad || ch == 0x034f
        || (ch >= 0x0600 && ch <= 0x0605) || ch == 0x061c
        || ch == 0x06dd || ch == 0x070f || ch == 0x0890
        || ch == 0x0891 || ch == 0x08e2 || ch == 0x115f
        || ch == 0x1160 || ch == 0x17b4 || ch == 0x17b5
        || (ch >= 0x180b && ch <= 0x180d) || ch == 0x180f
        || (ch >= 0x200b && ch <= 0x200f)
        || (ch >= 0x202a && ch <= 0x202e)
        || (ch >= 0x2060 && ch <= 0x206f) || ch == 0x3164
        || (ch >= 0xfe00 && ch <= 0xfe0f) || ch == 0xfeff
        || ch == 0xffa0 || (ch >= 0xd800 && ch <= 0xdfff)
        || ch > 0x10ffff || (ch >= 0xfff0 && ch <= 0xfffc)
        || (ch >= 0xfdd0 && ch <= 0xfdef)
        || (ch & 0xfffe) == 0xfffe || ch == 0x110bd
        || ch == 0x110cd || (ch >= 0x13430 && ch <= 0x1343f)
        || ch == 0xe0001 || (ch >= 0xe0020 && ch <= 0xe007f)
        || (ch >= 0xe0100 && ch <= 0xe01ef);
}
inline juce::String cleanTooltipText(const juce::String& text) {
    juce::String out;
    auto p = text.getCharPointer();
    bool hasBase = false, pendingSpace = false, lastWasCR = false;
    int pendingBreaks = 0;
    while (!p.isEmpty()) {
        const auto raw = (juce::uint32)p.getAndAdvance();
        const juce::uint32 cp = (raw >= 0xff01 && raw <= 0xff5e)
                                    ? raw - 0xfee0 : raw;
        const auto ch = (juce::juce_wchar)cp;
        if (tooltipLineBreakCodePoint(cp)) {
            if (!(ch == '\n' && lastWasCR) && out.isNotEmpty())
                pendingBreaks = juce::jmin(2, pendingBreaks + 1);
            pendingSpace = false;
            hasBase = false;
            lastWasCR = (ch == '\r');
            continue;
        }
        lastWasCR = false;
        if (tooltipSpaceCodePoint(cp)) {
            if (out.isNotEmpty() && pendingBreaks == 0)
                pendingSpace = true;
            hasBase = false;
            continue;
        }
        if (tooltipInvisibleCodePoint(cp)) continue;
        if (tooltipCombiningCodePoint(cp)) {
            if (hasBase) out += juce::String::charToString(ch);
            continue;
        }
        if (pendingBreaks > 0)
            for (int i = 0; i < pendingBreaks; ++i)
                out += "\n";
        else if (pendingSpace)
            out += " ";
        pendingBreaks = 0;
        pendingSpace = false;
        out += juce::String::charToString(ch);
        hasBase = true;
    }
    return out;
}
} // namespace mn::ui

struct SuiteLookAndFeel final : juce::LookAndFeel_V4 {
    SuiteLookAndFeel();
    // Main goi khi doi skin de popup/alert/combo/editor/slider mac
    // dinh (khong nam trong cay applySkinToTree) doi theo; vong G
    // constructor chi co mau toi nen skin sang popup van toi.
    void applySkin(bool light);
    bool isLightSkin() const { return lightSkin; }
    juce::Font getTextButtonFont(juce::TextButton&, int) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    juce::Font getLabelFont(juce::Label&) override;
    juce::Font getPopupMenuFont() override;
    // Vong P: font Alert/Tab/Slider popup truoc day giu typeface
    // mac dinh JUCE (Verdana rong hon Segoe UI), lech theme va co
    // the cat nut/nhan tieng Viet; dong bo Segoe UI nhu menu/nut.
    juce::Font getAlertWindowTitleFont() override;
    juce::Font getAlertWindowMessageFont() override;
    juce::Font getAlertWindowFont() override;
    juce::Font getTabButtonFont(juce::TabBarButton&, float height) override;
    juce::Font getSliderPopupFont(juce::Slider&) override;
    // Vong Q: cac duong font con lai truoc day giu typeface mac
    // dinh JUCE lech theme: thanh menu, tieu de SidePanel, o so
    // slider khi sua (hien thi qua drawLabel/getLabelFont, luc
    // sua TextEditor dung font cua Label) va tooltip. Co chu
    // theo chuan theme menu/nhan, khong doi bo cuc.
    juce::Font getMenuBarFont(juce::MenuBarComponent&, int,
                              const juce::String&) override;
    juce::Font getSidePanelTitleFont(juce::SidePanel&) override;
    juce::Label* createSliderTextBox(juce::Slider&) override;
    juce::Rectangle<int> getTooltipBounds(const juce::String&,
                                          juce::Point<int>,
                                          juce::Rectangle<int>) override;
    void drawTooltip(juce::Graphics&, const juce::String&, int,
                     int) override;
    // Vong S: MenuBar/ConcertinaPanel khong co ColourIds rieng,
    // V4 ve nen/chu mac dinh lech skin (font MenuBar da dong bo
    // vong Q nhung nen/chu chua); ve theo mau popup/tab skin,
    // chu qua cleanTooltipText nhu tooltip.
    void drawMenuBarBackground(juce::Graphics&, int, int, bool,
                               juce::MenuBarComponent&) override;
    void drawMenuBarItem(juce::Graphics&, int, int, int,
                         const juce::String&, bool, bool, bool,
                         juce::MenuBarComponent&) override;
    void drawConcertinaPanelHeader(juce::Graphics&,
                                   const juce::Rectangle<int>&,
                                   bool, bool,
                                   juce::ConcertinaPanel&,
                                   juce::Component&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&,
                              bool over, bool down) override;
    void drawPopupMenuBackground(juce::Graphics&, int, int) override;
    // Vong J tra no popup disabled vong I: ve lai item voi alpha
    // 0,75 thay ~0,5 cua JUCE, giu tick/icon/submenu/shortcut/
    // section header/custom component. Override ca duong
    // WithOptions (duong JUCE hien tai goi) lan duong cu.
    void drawPopupMenuItem(juce::Graphics&, const juce::Rectangle<int>&,
                           bool isSeparator, bool isActive,
                           bool isHighlighted, bool isTicked,
                           bool hasSubMenu, const juce::String& text,
                           const juce::String& shortcutKeyText,
                           const juce::Drawable* icon,
                           const juce::Colour* textColourToUse) override;
    void drawPopupMenuItemWithOptions(juce::Graphics&,
                                      const juce::Rectangle<int>&,
                                      bool isHighlighted,
                                      const juce::PopupMenu::Item& item,
                                      const juce::PopupMenu::Options&) override;
    void drawPopupMenuUpDownArrow(juce::Graphics&, int, int, bool) override;
    void drawComboBox(juce::Graphics&, int, int, bool, int, int, int, int,
                      juce::ComboBox&) override;
    // Vong M: placeholder ComboBox (textWhenNothingSelected) JUCE
    // mac dinh alpha 0,5; ve bang mau placeholder skin khi bat,
    // alpha labelDisabledAlpha khi tat, font theo combo hep/thap.
    void drawComboBoxTextWhenNothingSelected(juce::Graphics&,
                                             juce::ComboBox&,
                                             juce::Label&) override;
    // Vong M: ve lai Label de chu disabled alpha 0,75 thay ~0,5
    // cua JUCE; nen/vien/justification/min-scale giu cua Label,
    // font qua getLabelFont (ton trong font rieng Main da dat).
    void drawLabel(juce::Graphics&, juce::Label&) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool, bool) override;
    // Vong L: ve lai ToggleButton de chu disabled alpha 0,75 thay
    // ~0,5 cua JUCE (skin sang chi 3,30:1); tick box giu
    // drawTickBox ke thua, them vien focus ban phim.
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&,
                          bool highlighted, bool down) override;
private:
    void drawPopupItem(juce::Graphics&, juce::Rectangle<int>, bool isSeparator,
                       bool isSectionHeader, bool isActive, bool isHighlighted,
                       bool isTicked, bool hasSubMenu, const juce::String& text,
                       const juce::String& shortcutKeyText,
                       const juce::Drawable* icon,
                       const juce::Colour* textColourToUse);
    bool lightSkin = false;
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
// tren buttonSelected con 3,0:1. Ham giam buoc uu tien toi khi chu
// (ke ca alpha 0,9 khi disabled) dat >=4,5:1; nen goc von khong dat
// (vd chu trang tren readoutOrange 2,0:1) thi di nguoc huong toi
// khi dat, thay vi tra nguyen nen khong doc duoc nhu vong F. Chu
// xam giua + alpha thap khong the dat 4,5 o bat ky nen nao thi tra
// nen tuong phan cao nhat tim duoc.
juce::Colour buttonStateBackground(juce::Colour bg, juce::Colour text,
                                   bool over, bool down, bool enabled);
bool ctrlRepaintSelfTest(juce::String& log);
} // namespace mn::ui
