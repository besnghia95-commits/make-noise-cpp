#include "UiTheme.h"
#include <array>
#include <cmath>
namespace {
double relLuminance(juce::Colour c) {
    // Vong O: bang tra 256 muc thay std::pow moi kenh mau.
    // buttonStateBackground quet toi ~200 mau moi lan ve nut
    // hover/disabled; pow lap lai la phan nang nhat cua paint.
    // Gia tri bang dung cong thuc cu, tuong phan khong doi.
    static const auto table = [] {
        std::array<double, 256> t {};
        for (int i = 0; i < 256; ++i) {
            const double v = i / 255.0;
            t[(size_t)i] = v <= 0.03928 ? v / 12.92
                                        : std::pow((v + 0.055) / 1.055, 2.4);
        }
        return t;
    }();
    return 0.2126 * table[c.getRed()] + 0.7152 * table[c.getGreen()]
         + 0.0722 * table[c.getBlue()];
}
// Font khong cao hon khung tru le doc 2 px (san fontMinimumPx);
// khung thuong khong doi co.
float clampFontToHeight(float px, int height) {
    if (height <= 0) return px;
    return juce::jmin(px, juce::jmax(mn::ui::fontMinimumPx,
                                     (float)height - 2.0f));
}
// Bo goc khong lon hon nua canh ngan: khung 2 px bo goc 3 px
// cua JUCE khong bao dam hinh dang.
float cornerRadiusFor(float w, float h) {
    return juce::jmin(mn::ui::cornerRadiusPx,
                      juce::jmax(0.0f, juce::jmin(w, h) * 0.5f));
}
double contrastRatio(juce::Colour fg, juce::Colour bg) {
    // B-M11/B-M13: tron alpha tien canh tren nen truoc luminance;
    // chu trang alpha 0 tren den la 1,0 chu khong phai 21.
    const double alpha = fg.getAlpha() / 255.0;
    const juce::Colour a(
        (juce::uint8)std::lround(alpha * fg.getRed() + (1.0 - alpha) * bg.getRed()),
        (juce::uint8)std::lround(alpha * fg.getGreen() + (1.0 - alpha) * bg.getGreen()),
        (juce::uint8)std::lround(alpha * fg.getBlue() + (1.0 - alpha) * bg.getBlue()));
    double la = relLuminance(a), lb = relLuminance(bg);
    if (la < lb) std::swap(la, lb);
    return (la + 0.05) / (lb + 0.05);
}
} // namespace

SuiteLookAndFeel::SuiteLookAndFeel() { applySkin(false); }
void SuiteLookAndFeel::applySkin(bool light) {
    lightSkin = light;
    using namespace mn::ui;
    const auto txt = light ? juce::Colour(lightText) : juce::Colours::white;
    const auto field = light ? juce::Colour(lightField) : juce::Colour(darkField);
    const auto outline = light ? juce::Colour(0xff5b6670)
                               : juce::Colour(0xff9aa3ab);
    setColour(juce::PopupMenu::backgroundColourId,
              juce::Colour(light ? lightPopup : popupDark));
    setColour(juce::PopupMenu::textColourId, txt);
    setColour(juce::PopupMenu::highlightedBackgroundColourId,
              juce::Colour(light ? lightPopupHighlight : popupHighlight));
    setColour(juce::PopupMenu::highlightedTextColourId, txt);
    // Vong I: header popup/tooltip/nut mac dinh (AlertWindow) truoc
    // day giu mau JUCE mac dinh, skin sang van tooltip toi/chu nhat.
    setColour(juce::PopupMenu::headerTextColourId, txt);
    setColour(juce::TooltipWindow::backgroundColourId,
              juce::Colour(light ? lightPopup : popupDark));
    setColour(juce::TooltipWindow::textColourId, txt);
    setColour(juce::TooltipWindow::outlineColourId, outline);
    setColour(juce::CaretComponent::caretColourId, txt);
    setColour(juce::TextButton::buttonColourId,
              light ? juce::Colour(lightButton) : juce::Colour(buttonGrey));
    setColour(juce::TextButton::buttonOnColourId,
              light ? juce::Colour(lightButtonOn)
                    : juce::Colour(buttonSelected));
    setColour(juce::TextButton::textColourOffId, txt);
    setColour(juce::TextButton::textColourOnId,
              light ? txt : juce::Colours::black);
    setColour(juce::AlertWindow::backgroundColourId,
              juce::Colour(light ? lightPanel : panelTab));
    setColour(juce::AlertWindow::textColourId, txt);
    setColour(juce::AlertWindow::outlineColourId, outline);
    setColour(juce::TextEditor::backgroundColourId, field);
    setColour(juce::TextEditor::textColourId, txt);
    setColour(juce::TextEditor::outlineColourId, outline);
    setColour(juce::TextEditor::highlightedTextColourId, txt);
    setColour(juce::TextEditor::highlightColourId,
              light ? juce::Colour(0xffbfe3f2) : juce::Colour(0xff3a4147));
    setColour(juce::TextEditor::caretColourId, txt);
    // Vong N: vien focus + bong o nhap truoc day giu mau JUCE mac
    // dinh lech skin (chi outline thuong duoc dat); focus dung
    // chung chuan combo, bong tat han thay bong mac dinh.
    setColour(juce::TextEditor::focusedOutlineColourId,
              juce::Colour(light ? lightFocusOutline : darkFocusOutline));
    setColour(juce::TextEditor::shadowColourId,
              juce::Colours::transparentBlack);
    setColour(juce::ComboBox::backgroundColourId, field);
    setColour(juce::ComboBox::textColourId, txt);
    setColour(juce::ComboBox::arrowColourId, txt);
    setColour(juce::ComboBox::outlineColourId, outline);
    setColour(juce::ComboBox::focusedOutlineColourId,
              juce::Colour(light ? lightFocusOutline : darkFocusOutline));
    setColour(juce::ComboBox::buttonColourId,
              light ? juce::Colour(lightButton) : juce::Colour(buttonGrey));
    setColour(juce::Label::textColourId, txt);
    // Vong M: nen/vien Label + trang thai dang sua (editable label
    // trong dialog) truoc day giu mau JUCE mac dinh lech skin.
    setColour(juce::Label::backgroundColourId,
              juce::Colours::transparentBlack);
    setColour(juce::Label::outlineColourId,
              juce::Colours::transparentBlack);
    setColour(juce::Label::backgroundWhenEditingColourId, field);
    setColour(juce::Label::textWhenEditingColourId, txt);
    setColour(juce::Label::outlineWhenEditingColourId, outline);
    setColour(juce::HyperlinkButton::textColourId,
              light ? juce::Colour(0xff1d5fa8) : juce::Colour(0xff7ec8ff));
    setColour(juce::ToggleButton::textColourId, txt);
    setColour(juce::ToggleButton::tickColourId, txt);
    setColour(juce::ToggleButton::tickDisabledColourId, txt.withAlpha(0.65f));
    setColour(juce::Slider::textBoxTextColourId, txt);
    setColour(juce::Slider::textBoxBackgroundColourId, field);
    setColour(juce::Slider::textBoxOutlineColourId, outline);
    setColour(juce::Slider::textBoxHighlightColourId,
              light ? juce::Colour(0xffbfe3f2) : juce::Colour(0xff3a4147));
    setColour(juce::Slider::trackColourId,
              light ? juce::Colour(0xff2e6da4) : juce::Colour(darkSliderTrack));
    setColour(juce::Slider::thumbColourId, txt);
    setColour(juce::Slider::backgroundColourId, field);
    setColour(juce::Slider::rotarySliderFillColourId,
              light ? juce::Colour(0xff2e6da4) : juce::Colour(darkSliderTrack));
    setColour(juce::Slider::rotarySliderOutlineColourId, outline);
    setColour(juce::ScrollBar::backgroundColourId,
              juce::Colour(light ? lightBackground : panelDark));
    setColour(juce::ScrollBar::trackColourId,
              juce::Colour(light ? lightTab : panelTab));
    setColour(juce::ScrollBar::thumbColourId,
              light ? juce::Colour(lightScrollThumb) : outline);
    // Vong J: TabbedComponent trong Main chua duoc set mau o dau,
    // tab giu mau JUCE mac dinh lech skin (nhat tren skin sang).
    setColour(juce::TabbedButtonBar::tabTextColourId, txt);
    setColour(juce::TabbedButtonBar::frontTextColourId, txt);
    setColour(juce::TabbedButtonBar::tabOutlineColourId, outline);
    setColour(juce::TabbedButtonBar::frontOutlineColourId, outline);
    setColour(juce::TabbedComponent::backgroundColourId,
              juce::Colour(light ? lightPanel : panelDark));
    setColour(juce::TabbedComponent::outlineColourId, outline);
    // Nen tung tab do Main dat khi addTab (JUCE khong co colourId
    // nen tab); selftest kiem chu tab tren lightTab/panelTab.
    // Vong K: DialogWindow/FileBrowserComponent trong Main (hop
    // chon file/trace/config) chua duoc set mau o dau, giu mau
    // JUCE mac dinh lech skin: skin sang hop thoai van nen toi,
    // chu duong dan/ten file nhat. Set ca cua so, duong dan, o ten
    // file, muc chon va cay thu muc theo skin.
    setColour(juce::ResizableWindow::backgroundColourId,
              juce::Colour(light ? lightPanel : panelDark));
    setColour(juce::DocumentWindow::textColourId, txt);
    setColour(juce::FileBrowserComponent::backgroundColourId,
              juce::Colour(light ? lightPanel : panelDark));
    setColour(juce::FileBrowserComponent::currentPathBoxBackgroundColourId,
              field);
    setColour(juce::FileBrowserComponent::currentPathBoxTextColourId, txt);
    setColour(juce::FileBrowserComponent::currentPathBoxArrowColourId, txt);
    setColour(juce::FileBrowserComponent::filenameBoxBackgroundColourId,
              field);
    setColour(juce::FileBrowserComponent::filenameBoxTextColourId, txt);
    setColour(juce::FileBrowserComponent::selectedItemBackgroundColourId,
              juce::Colour(light ? lightPopupHighlight : popupHighlight));
    setColour(juce::FileBrowserComponent::selectedItemTextColourId, txt);
    setColour(juce::DirectoryContentsDisplayComponent::highlightColourId,
              juce::Colour(light ? lightPopupHighlight : popupHighlight));
    setColour(juce::DirectoryContentsDisplayComponent::textColourId, txt);
    setColour(juce::DirectoryContentsDisplayComponent::highlightedTextColourId,
              txt);
    setColour(juce::GroupComponent::outlineColourId, outline);
    setColour(juce::GroupComponent::textColourId, txt);
}

juce::Font SuiteLookAndFeel::getTextButtonFont(juce::TextButton& b, int height) {
    // O thap (2 hang CommandBar/DPI) cung phai nho font, khong chi hep:
    // truoc day tham so height bi bo, font 15 trong o cao 18 px bi cat.
    const int h = height > 0 ? height : b.getHeight();
    // Vong K: nut chua duoc dat kich thuoc (width 0, truoc layout
    // dau) khong phai nut hep: chi xet chieu cao, tranh font micro
    // o khung dau roi nhay font khi layout xong.
    const int w = b.getWidth();
    const float px = ((w > 0 && w < mn::ui::buttonMicroLabelWidthPx)
                          || (h > 0 && h < 16))
                         ? mn::ui::fontButtonMicroPx
                     : ((w > 0 && w < mn::ui::buttonTinyWidthPx)
                            || (h > 0 && h < 20))
                         ? mn::ui::fontButtonTinyPx
                     : ((w > 0 && w < mn::ui::buttonNarrowWidthPx)
                            || (h > 0 && h < 26))
                         ? mn::ui::fontButtonNarrowPx
                         : mn::ui::fontButtonPx;
    return juce::FontOptions("Segoe UI", clampFontToHeight(px, h),
                             juce::Font::plain);
}
juce::Font SuiteLookAndFeel::getComboBoxFont(juce::ComboBox& b) {
    // Combo thap cung nho font nhu nut: vong F chi xet be rong,
    // font 15 trong combo cao 18 px bi cat doc.
    const int h = b.getHeight();
    const float px = (h > 0 && h < 20
                          || (b.getWidth() > 0
                              && b.getWidth() < mn::ui::comboTinyWidthPx))
                         ? mn::ui::fontComboTinyPx
                     : ((b.getWidth() > 0
                             && b.getWidth() < mn::ui::comboNarrowWidthPx)
                            || (h > 0 && h < 26))
                         ? mn::ui::fontComboNarrowPx
                         : mn::ui::fontComboPx;
    return juce::FontOptions("Segoe UI", clampFontToHeight(px, h),
                             juce::Font::plain);
}
juce::Font SuiteLookAndFeel::getLabelFont(juce::Label& l) {
    // Vong M: truoc day moi Label deu bi ep 14 bold theo chieu cao,
    // font rieng Main da dat (12,5 subHead, 15 group, 19/34
    // readout) khong bao gio hien dung co. Ton trong font rieng,
    // chi kep khi khung thap hon font (cat doc); Label mac dinh
    // JUCE 15 plain giu chuan theme 14 bold nhu truoc.
    const auto own = l.getFont();
    const bool themeDefault = own.getHeight() == 15.0f && !own.isBold()
                              && !own.isItalic() && !own.isUnderlined();
    float px = themeDefault ? mn::ui::fontLabelPx
               : own.getHeight() > 0.0f ? own.getHeight()
                                        : mn::ui::fontLabelPx;
    const int style = themeDefault ? juce::Font::bold
                      : (own.isBold() ? juce::Font::bold : 0)
                            | (own.isItalic() ? juce::Font::italic : 0)
                            | (own.isUnderlined() ? juce::Font::underlined : 0);
    if (l.getHeight() >= 14)
        px = juce::jmin(px, juce::jmax(mn::ui::fontLabelTinyPx,
                                       (float)l.getHeight() - 4.0f));
    else if (l.getHeight() > 0)
        // Vong O: khung <14 px san 10,5 cu cao gan bang khung,
        // chu bi cat doc; ha theo khung nhu nut/combo.
        px = clampFontToHeight(px, l.getHeight());
    // Vong O: giu typeface rieng Main da dat, khong ep Segoe UI
    // len moi Label (font rieng chi giu co/style o vong M/N).
    const auto family = !themeDefault && own.getTypefaceName().isNotEmpty()
                            ? own.getTypefaceName()
                            : juce::String("Segoe UI");
    return juce::FontOptions(family, px, style);
}
void SuiteLookAndFeel::drawLabel(juce::Graphics& g, juce::Label& label) {
    // Vong M: nhu LookAndFeel_V4 nhung chu/vien disabled alpha
    // 0,75 thay ~0,5 (skin sang chi ~3,3:1). Nen/justification/
    // border/min-scale giu cua Label; dang sua thi editor con ve.
    g.fillAll(label.findColour(juce::Label::backgroundColourId));
    if (!label.isBeingEdited()) {
        const float alpha = label.isEnabled()
                                ? 1.0f : mn::ui::labelDisabledAlpha;
        const auto font = getLabelFont(label);
        g.setColour(label.findColour(juce::Label::textColourId)
                        .withMultipliedAlpha(alpha));
        g.setFont(font);
        const auto textArea = getLabelBorderSize(label)
                                  .subtractedFrom(label.getLocalBounds());
        if (!textArea.isEmpty() && font.getHeight() > 0.0f) {
            const float minScale = label.getMinimumHorizontalScale() > 0.0f
                                       ? label.getMinimumHorizontalScale()
                                       : 0.75f;
            g.drawFittedText(label.getText(), textArea,
                             label.getJustificationType(),
                             juce::jmax(1, (int)((float)textArea.getHeight()
                                                 / font.getHeight())),
                             minScale);
        }
        g.setColour(label.findColour(juce::Label::outlineColourId)
                        .withMultipliedAlpha(alpha));
    } else {
        // Vong N: dang sua ma bi tat truoc day khong dat mau vien,
        // drawRect dung mau con sot tu lan ve truoc; dat ro alpha
        // disabled nhu nhanh khong sua.
        g.setColour(label.findColour(juce::Label::outlineColourId)
                        .withMultipliedAlpha(label.isEnabled()
                                                 ? 1.0f
                                                 : mn::ui::labelDisabledAlpha));
    }
    g.drawRect(label.getLocalBounds());
}
juce::Font SuiteLookAndFeel::getPopupMenuFont() {
    return juce::FontOptions("Segoe UI", mn::ui::fontMenuPx, juce::Font::plain);
}
void SuiteLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& b,
                                            const juce::Colour& bg, bool over, bool down) {
    // Vong N: nut 0-1 px (cua so cuc hep, CommandBar kep nut 0)
    // reduced(0,5) cho kich thuoc am, fillRoundedRectangle khong
    // bao dam hanh vi; khong co gi de ve thi bo qua.
    if (b.getWidth() <= 1 || b.getHeight() <= 1) return;
    // JUCE da chon buttonColourId/buttonOnColourId theo toggle, khong
    // ep xam. Hover/down qua ham gioi han tuong phan (vong F): buoc
    // co dinh cu lam chu trang hover con 3,61:1, chu den down 3,0:1.
    const auto text = b.findColour(b.getToggleState()
                                       ? juce::TextButton::textColourOnId
                                       : juce::TextButton::textColourOffId);
    auto c = mn::ui::buttonStateBackground(bg, text, over, down, b.isEnabled());
    g.setColour(c);
    const auto bounds = b.getLocalBounds().toFloat().reduced(0.5f);
    const float radius = cornerRadiusFor(bounds.getWidth(),
                                         bounds.getHeight());
    g.fillRoundedRectangle(bounds, radius);
    if (b.isEnabled() && b.hasKeyboardFocus(true)
        && b.getWidth() > 2 && b.getHeight() > 2) {
        // Vong F khong co dau focus ban phim: Tab qua nut khong
        // biet dang o dau. Vien 2 px mau tuong phan cao hon voi nen.
        g.setColour(contrastRatio(juce::Colours::white, c)
                            >= contrastRatio(juce::Colours::black, c)
                        ? juce::Colours::white : juce::Colours::black);
        const auto focus = b.getLocalBounds().toFloat().reduced(1.0f);
        g.drawRoundedRectangle(focus,
                               cornerRadiusFor(focus.getWidth(),
                                               focus.getHeight()),
                               2.0f);
    } else {
        g.setColour(juce::Colour(0xff11151a));
        g.drawRoundedRectangle(bounds, radius, 1.0f);
    }
}
void SuiteLookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int w, int h) {
    // Theo mau da set tren LookAndFeel (Main doi skin sang cap nhat
    // duoc), khong hardcode popupDark nhu vong F.
    g.fillAll(findColour(juce::PopupMenu::backgroundColourId));
    g.setColour(findColour(juce::PopupMenu::textColourId).withAlpha(0.75f));
    if (w > 0 && h > 0) g.drawRect(0, 0, w, h, 1);
}
void SuiteLookAndFeel::drawPopupItem(juce::Graphics& g, juce::Rectangle<int> area,
                                     bool isSeparator, bool isSectionHeader,
                                     bool isActive, bool isHighlighted,
                                     bool isTicked, bool hasSubMenu,
                                     const juce::String& text,
                                     const juce::String& shortcutKeyText,
                                     const juce::Drawable* icon,
                                     const juce::Colour* textColourToUse) {
    if (area.isEmpty()) return;
    const float alpha = isActive ? 1.0f : mn::ui::popupDisabledAlpha;
    if (isSeparator) {
        // Vong M: khung hep <12 px reduced(4,0) cho be rong am/0,
        // duong phan cach bien mat; dung nguyen khung khi hep.
        auto line = area.getWidth() >= 12 ? area.reduced(4, 0) : area;
        g.setColour(findColour(juce::PopupMenu::textColourId)
                        .withMultipliedAlpha(mn::ui::popupSeparatorAlpha));
        g.fillRect(line.withY(area.getCentreY()).withHeight(1));
        return;
    }
    if (isHighlighted && isActive) {
        g.setColour(findColour(juce::PopupMenu::highlightedBackgroundColourId));
        g.fillRect(area);
    }
    auto r = area.reduced(1, 0);
    const auto baseText = textColourToUse != nullptr ? *textColourToUse
                          : isSectionHeader
                              ? findColour(juce::PopupMenu::headerTextColourId)
                          : isHighlighted && isActive
                              ? findColour(juce::PopupMenu::highlightedTextColourId)
                              : findColour(juce::PopupMenu::textColourId);
    const auto textColour = baseText.withMultipliedAlpha(alpha);
    // Gutter tick/icon co theo chieu cao dong, khung hep khong an
    // het cho chu; icon va tick cung alpha disabled nhu chu.
    const int gutter = juce::jlimit(0, 24, juce::jmin(area.getHeight(),
                                                      area.getWidth() / 3));
    auto gutterArea = r.removeFromLeft(gutter);
    if (icon != nullptr && gutter > 6)
        icon->drawWithin(g, gutterArea.reduced(juce::jmax(1, gutter / 8),
                                               juce::jmax(1, area.getHeight() / 8))
                                .toFloat(),
                         juce::RectanglePlacement::centred
                             | juce::RectanglePlacement::onlyReduceInSize,
                         alpha);
    else if (isTicked && gutter >= 10 && area.getHeight() >= 14) {
        // Vong M: reduced(5,6) co dinh lam tick suy bien (rong/cao
        // <=0) o dong 11-13 px/gutter hep; inset theo ti le khung.
        juce::Path tick;
        const auto b = gutterArea.reduced(juce::jmax(2, gutter / 4),
                                          juce::jmax(2, area.getHeight() / 4))
                           .toFloat();
        tick.startNewSubPath(b.getX(), b.getCentreY());
        tick.lineTo(b.getX() + b.getWidth() * 0.38f, b.getBottom());
        tick.lineTo(b.getRight(), b.getY());
        g.setColour(textColour);
        g.strokePath(tick, juce::PathStrokeType(1.8f,
                                                juce::PathStrokeType::curved,
                                                juce::PathStrokeType::rounded));
    }
    if (hasSubMenu && r.getWidth() > 44) { // Vong M: hep hon thi mui ten an het chu
        auto arrowArea = r.removeFromRight(16);
        juce::Path arrow;
        const float cx = (float)arrowArea.getCentreX();
        const float cy = (float)arrowArea.getCentreY();
        arrow.addTriangle(cx - 2.5f, cy - 4.0f, cx - 2.5f, cy + 4.0f,
                          cx + 3.5f, cy);
        g.setColour(textColour);
        g.fillPath(arrow);
    }
    auto font = getPopupMenuFont();
    if (isSectionHeader)
        font = font.boldened();
    // Dong popup thap (standard height nho/DPI) ha font thay cat doc.
    // Vong O: dong <14 px san 10 cu cao gan bang dong, chu cat
    // doc; ha theo chieu cao dong nhu nut/combo.
    const float maxPx = area.getHeight() >= 14
                            ? (float)juce::jmax(10, area.getHeight() - 4)
                            : clampFontToHeight(font.getHeight(),
                                                area.getHeight());
    if (font.getHeight() > maxPx) font = font.withHeight(maxPx);
    g.setFont(font);
    g.setColour(textColour);
    if (shortcutKeyText.isNotEmpty() && r.getWidth() > 100) {
        // Vong M: shortcut toi da 1/3 dong, chu chinh giu >=2/3;
        // dong <=100 px bo shortcut thay cat ca hai thanh ellipsis.
        const int shortcutW = juce::jlimit(
            24, r.getWidth() / 3,
            (int)std::ceil(font.getStringWidthFloat(shortcutKeyText)) + 12);
        auto shortcutArea = r.removeFromRight(shortcutW);
        g.drawFittedText(shortcutKeyText, shortcutArea.reduced(2, 0),
                         juce::Justification::centredRight, 1, 0.8f);
    }
    // Vong N: dong con <8 px reduced(4,0) cho be rong am; hep thi
    // dung nguyen vung con lai, rong thi khong ve chu.
    const auto textArea = r.getWidth() >= 8 ? r.reduced(4, 0) : r;
    if (!textArea.isEmpty())
        g.drawFittedText(text, textArea,
                         juce::Justification::centredLeft, 1, 0.8f);
}
void SuiteLookAndFeel::drawPopupMenuItem(
    juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator,
    bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
    const juce::String& text, const juce::String& shortcutKeyText,
    const juce::Drawable* icon, const juce::Colour* textColourToUse) {
    drawPopupItem(g, area, isSeparator, false, isActive, isHighlighted,
                  isTicked, hasSubMenu, text, shortcutKeyText, icon,
                  textColourToUse);
}
void SuiteLookAndFeel::drawPopupMenuItemWithOptions(
    juce::Graphics& g, const juce::Rectangle<int>& area, bool isHighlighted,
    const juce::PopupMenu::Item& item, const juce::PopupMenu::Options&) {
    // Custom component tu ve trong vung cua no; ve de len se che noi dung.
    if (item.customComponent != nullptr) return;
    const bool hasSubMenu = item.subMenu != nullptr
                            && (item.itemID == 0
                                || item.subMenu->getNumItems() > 0);
    drawPopupItem(g, area, item.isSeparator, item.isSectionHeader,
                  item.isEnabled, isHighlighted, item.isTicked, hasSubMenu,
                  item.text, item.shortcutKeyDescription, item.icon.get(),
                  item.useColour ? &item.colour : nullptr);
}
void SuiteLookAndFeel::drawPopupMenuUpDownArrow(juce::Graphics& g, int w,
                                                int h, bool isScrollUpArrow) {
    if (w <= 0 || h <= 0) return;
    juce::Path arrow;
    const float cx = (float)w * 0.5f;
    const float cy = (float)h * 0.5f;
    const float aw = juce::jmin(6.0f, (float)w * 0.18f);
    const float ah = juce::jmin(4.0f, (float)h * 0.28f);
    if (isScrollUpArrow)
        arrow.addTriangle(cx - aw, cy + ah, cx + aw, cy + ah, cx, cy - ah);
    else
        arrow.addTriangle(cx - aw, cy - ah, cx + aw, cy - ah, cx, cy + ah);
    g.setColour(findColour(juce::PopupMenu::textColourId)
                    .withMultipliedAlpha(0.9f));
    g.fillPath(arrow);
}
void SuiteLookAndFeel::drawComboBox(juce::Graphics& g, int w, int h, bool,
                                    int bx, int by, int bw, int bh,
                                    juce::ComboBox& box) {
    auto r = juce::Rectangle<float>(0.5f, 0.5f,
                                    (float)juce::jmax(0, w - 1),
                                    (float)juce::jmax(0, h - 1));
    g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
    const float radius = cornerRadiusFor(r.getWidth(), r.getHeight());
    g.fillRoundedRectangle(r, radius);
    // Vong K: combo disabled truoc day mui ten/vien day alpha nhu
    // combo bat, bam khong an ma khong phan biet duoc; alpha 0,75
    // van >=3,41:1 ca hai skin. Focus chi khi dang bat.
    const float alpha = box.isEnabled() ? 1.0f
                                        : mn::ui::comboDisabledAlpha;
    const bool focused = box.isEnabled() && box.hasKeyboardFocus(true);
    g.setColour(box.findColour(focused
                                   ? juce::ComboBox::focusedOutlineColourId
                                   : juce::ComboBox::outlineColourId)
                    .withMultipliedAlpha(alpha));
    g.drawRoundedRectangle(r, radius, focused ? 2.0f : 1.2f);
    if (bw < 6 || bh < 6 || w <= 0 || h <= 0) return;
    juce::Path arrow;
    auto cx = juce::jlimit(0.0f, (float)w, (float)bx + (float)bw * 0.5f);
    auto cy = juce::jlimit(0.0f, (float)h, (float)by + (float)bh * 0.5f);
    // Mui ten co theo o that: co dinh 12x8 tran khoi combo hep/thap.
    const float aw = juce::jlimit(0.0f, 6.0f, (float)bw * 0.30f);
    const float ah = juce::jlimit(0.0f, 4.0f, (float)bh * 0.22f);
    arrow.addTriangle(cx - aw, cy - ah, cx + aw, cy - ah, cx, cy + ah * 1.25f);
    g.setColour(box.findColour(juce::ComboBox::arrowColourId)
                    .withMultipliedAlpha(alpha));
    g.fillPath(arrow);
}
void SuiteLookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& b,
                                      bool, bool) {
    // JUCE mac dinh lam mo chu nut disabled con 50% alpha: tren Ctrl Bar
    // toi chu Bat/Tat Pink nhat kho doc (video Nguyen 2026-12-28).
    // Giu alpha >= 0.9, trang thai disabled phan biet bang nen nut.
    auto colour = b.findColour(b.getToggleState()
                                   ? juce::TextButton::textColourOnId
                                   : juce::TextButton::textColourOffId)
                      .withMultipliedAlpha(b.isEnabled() ? 1.0f : 0.9f);
    g.setColour(colour);
    g.setFont(getTextButtonFont(b, b.getHeight()));
    // O thap 1 dong (2 dong font nho bi cat doc), o hep bot padding.
    // Vong N: khung 1-2 px reduced cho kich thuoc am; vung chu
    // rong thi khong ve (nen nut da bo qua o drawButtonBackground).
    const auto textArea = b.getLocalBounds().reduced(
        b.getWidth() < mn::ui::buttonMicroLabelWidthPx ? 1
        : b.getWidth() < 56 ? 2 : 4, 1);
    if (!textArea.isEmpty())
        g.drawFittedText(b.getButtonText(), textArea,
                         juce::Justification::centred,
                         b.getHeight() < 30 ? 1 : 2,
                         b.getWidth() < mn::ui::buttonMicroLabelWidthPx
                             ? 0.65f : 0.75f);
}
void SuiteLookAndFeel::drawComboBoxTextWhenNothingSelected(
    juce::Graphics& g, juce::ComboBox& box, juce::Label& label) {
    // Vong M: JUCE mac dinh placeholder alpha 0,5 (skin sang tren
    // field trang ~3,3:1). Bat: mau placeholder skin dat >=5,8:1;
    // tat: chu chinh alpha 0,75 dat >=6:1, van thay la chua chon.
    const auto font = getComboBoxFont(box);
    if (font.getHeight() <= 0.0f || label.getWidth() <= 4
        || label.getHeight() <= 2)
        return;
    g.setColour(box.isEnabled()
                    ? juce::Colour(lightSkin ? mn::ui::lightPlaceholder
                                             : mn::ui::darkPlaceholder)
                    : box.findColour(juce::ComboBox::textColourId)
                          .withMultipliedAlpha(mn::ui::labelDisabledAlpha));
    g.setFont(font);
    g.drawFittedText(box.getTextWhenNothingSelected(),
                     label.getBounds().reduced(2, 1),
                     label.getJustificationType(),
                     juce::jmax(1, (int)((float)label.getHeight()
                                         / font.getHeight())),
                     0.75f);
}
void SuiteLookAndFeel::drawToggleButton(juce::Graphics& g,
                                        juce::ToggleButton& button,
                                        bool highlighted, bool down) {
    // Vong L: JUCE mac dinh lam mo chu ToggleButton disabled con
    // alpha ~0,5, skin sang tren lightPanel chi 3,30:1. Giu tick
    // box ke thua, chu disabled alpha 0,75 (>=7,39:1 ca hai skin
    // tren panel), van phan biet disabled bang do mo + tick mo.
    const float fontSize = button.getHeight() > 0
                               ? clampFontToHeight(
                                     juce::jlimit(10.0f, 15.0f,
                                                  (float)button.getHeight()
                                                      * 0.75f),
                                     button.getHeight())
                               : 15.0f;
    if (button.getWidth() <= 0 || button.getHeight() <= 0)
        return;
    // Vong M: o tick khong vuot chieu cao khung va khong chiem
    // qua 1/2 be rong nut hep, chu con cho thay ellipsis.
    // Vong O: san tick 8 px + inset 4 cu tran khoi nut rong
    // <12 px (tick ve ngoai khung). Tick khong vuot nua be
    // rong nut, inset co theo cho con lai.
    const float tickWidth = juce::jmin(
        fontSize * 1.1f, (float)button.getHeight(),
        (float)button.getWidth() * 0.5f);
    const float tickX = juce::jmin(
        4.0f, juce::jmax(0.0f, ((float)button.getWidth() - tickWidth)
                                   * 0.5f));
    drawTickBox(g, button, tickX,
                ((float)button.getHeight() - tickWidth) * 0.5f,
                tickWidth, tickWidth, button.getToggleState(),
                button.isEnabled(), highlighted, down);
    const auto textColour =
        button.findColour(juce::ToggleButton::textColourId)
            .withMultipliedAlpha(button.isEnabled()
                                     ? 1.0f
                                     : mn::ui::toggleDisabledAlpha);
    g.setColour(textColour);
    g.setFont(juce::FontOptions("Segoe UI", fontSize, juce::Font::plain));
    auto textBounds = button.getLocalBounds()
                          .withTrimmedLeft(juce::roundToInt(tickX + tickWidth)
                                           + (button.getWidth() < 48 ? 4 : 10))
                          .withTrimmedRight(2);
    if (!textBounds.isEmpty())
        g.drawFittedText(button.getButtonText(), textBounds,
                         juce::Justification::centredLeft,
                         button.getHeight() < 30 ? 1 : 2, 0.75f);
    if (button.isEnabled() && button.hasKeyboardFocus(true)
        && button.getWidth() > 2 && button.getHeight() > 2) {
        g.setColour(textColour.withAlpha(0.9f));
        const auto focus = button.getLocalBounds().toFloat().reduced(1.0f);
        g.drawRoundedRectangle(focus,
                               cornerRadiusFor(focus.getWidth(),
                                               focus.getHeight()),
                               2.0f);
    }
}
#include <functional>
namespace mn::ui {
juce::Colour buttonStateBackground(juce::Colour bg, juce::Colour text,
                                   bool over, bool down, bool enabled) {
    const auto effective = text.withMultipliedAlpha(enabled ? 1.0f : 0.9f);
    if (!over && !down) {
        if (enabled || contrastRatio(effective, bg) >= 4.5) return bg;
        // Disabled khong hover van phai doc duoc: chu trang alpha
        // 0,9 tren dataGreen chi 3,26:1 o nen goc. Doi nen it nhat
        // theo ca hai huong toi khi dat, khong doi mau nut enabled.
        auto best = bg;
        double bestRatio = contrastRatio(effective, bg);
        for (float amount = 0.01f; amount <= 1.0f; amount += 0.01f) {
            for (const auto c : {bg.darker(amount), bg.brighter(amount)}) {
                const double ratio = contrastRatio(effective, c);
                if (ratio >= 4.5) return c;
                if (ratio > bestRatio) { bestRatio = ratio; best = c; }
            }
        }
        return best;
    }
    // Huong uu tien: hover sang hon, down toi hon; giam buoc toi 0.
    const float preferred = down ? -0.25f : 0.12f;
    for (float amount = preferred;
         down ? amount <= 0.0f : amount >= 0.0f;
         amount += down ? 0.01f : -0.01f) {
        const auto c = amount >= 0.0f ? bg.brighter(amount)
                                      : bg.darker(-amount);
        if (contrastRatio(effective, c) >= 4.5) return c;
    }
    // Nen goc von khong dat (vd chu trang tren readoutOrange 2,0:1,
    // chu den tren buttonGrey 3,88:1): vong F tra nguyen nen. Di
    // nguoc huong tang dan toi khi dat; khong dat duoc (chu xam
    // giua + alpha thap) thi tra nen tuong phan cao nhat.
    auto best = bg;
    double bestRatio = contrastRatio(effective, bg);
    for (float amount = 0.01f; amount <= 1.0f; amount += 0.01f) {
        const auto c = down ? bg.brighter(amount) : bg.darker(amount);
        const double ratio = contrastRatio(effective, c);
        if (ratio >= 4.5) return c;
        if (ratio > bestRatio) { bestRatio = ratio; best = c; }
    }
    return best;
}
bool ctrlRepaintSelfTest(juce::String& log) {
    bool ok = true;
    auto check = [&](bool cond, const char* name) {
        log += (cond ? "PASS: " : "FAIL: ") + juce::String(name) + "\n";
        ok = ok && cond;
    };
    PanelContent panel;
    panel.setSize(160, 120);
    check(panel.isOpaque(), "Ctrl PanelContent opaque tu xoa nen");
    // Gia lap bong chu dropdown: anh trang, panel ve lai phai xoa sach
    // thanh mau nen skin o moi diem, ke ca cho truoc do la chu trang.
    for (auto bg : {juce::Colour(panelDark), juce::Colour(lightCtrlBar)}) {
        panel.setBackground(bg);
        juce::Image img(juce::Image::RGB, 160, 120, true);
        { juce::Graphics g0(img); g0.fillAll(juce::Colours::white);
          g0.setColour(juce::Colours::white);
          g0.drawText("Noise White Sine", img.getBounds(),
                      juce::Justification::centred); }
        { juce::Graphics g(img); panel.paint(g); }
        check(img.getPixelAt(80, 60) == bg
                  && img.getPixelAt(2, 2) == bg
                  && img.getPixelAt(157, 117) == bg,
              bg == juce::Colour(panelDark)
                  ? "Ctrl repaint xoa bong chu skin toi"
                  : "Ctrl repaint xoa bong chu skin sang");
    }
    check(contrastRatio(juce::Colours::white, juce::Colour(pinkOnButton)) > 4.5,
          "Nut Tat Pink chu trang tren xanh dam tuong phan >4.5");
    check(contrastRatio(juce::Colour(lightText), juce::Colour(lightButton)) > 4.5,
          "Nut Bat Pink skin sang chu toi tuong phan >4.5");
    check(contrastRatio(juce::Colours::black, juce::Colour(buttonSelected)) > 4.5,
          "Nut bat skin toi chu den tren xam chon tuong phan >4.5");
    check(contrastRatio(juce::Colour(lightText), juce::Colour(lightButtonOn)) > 4.5,
          "Nut bat skin sang chu toi tuong phan >4.5");
    check(contrastRatio(juce::Colours::white, juce::Colour(buttonGrey)) > 3.0,
          "Nut Bat Pink skin toi chu trang doc duoc");
    // Alpha: trong suot hoan toan = nen, disabled 0,9 van dat 4,5.
    check(std::abs(contrastRatio(juce::Colours::white.withAlpha(0.0f),
                                 juce::Colours::black) - 1.0) < 0.01,
          "Tuong phan alpha 0 bang 1");
    check(contrastRatio(juce::Colours::white.withAlpha(0.9f),
                        juce::Colour(buttonGrey)) > 4.5,
          "Nut disabled skin toi alpha 0,9 tuong phan >4.5");
    check(contrastRatio(juce::Colours::white.withAlpha(0.9f),
                        juce::Colour(pinkOnButton)) > 4.5,
          "Nut Pink disabled alpha 0,9 tuong phan >4.5");
    check(contrastRatio(juce::Colours::black.withAlpha(0.9f),
                        juce::Colour(buttonSelected)) > 4.5,
          "Nut bat disabled alpha 0,9 tuong phan >4.5");
    check(contrastRatio(juce::Colours::black, juce::Colour(readoutOrange)) > 4.5,
          "Readout cam chu den tuong phan >4.5");
    check(contrastRatio(juce::Colours::white, juce::Colour(popupHighlight)) > 4.5,
          "Menu highlight chu trang tuong phan >4.5");
    check(contrastRatio(juce::Colour(darkPlaceholder), juce::Colour(darkField)) > 4.5,
          "Placeholder -48 dB skin toi tuong phan >4.5");
    check(contrastRatio(juce::Colour(lightPlaceholder), juce::Colour(lightField)) > 4.5,
          "Placeholder -48 dB skin sang tuong phan >4.5");
    // Tick disabled alpha 0,65 (cu 0,45 chi 2,87 skin sang).
    check(contrastRatio(juce::Colours::white.withAlpha(0.65f),
                        juce::Colour(panelDark)) > 4.5,
          "Tick disabled skin toi alpha 0,65 tuong phan >4.5");
    check(contrastRatio(juce::Colour(lightText).withAlpha(0.65f),
                        juce::Colour(lightPanel)) > 4.5,
          "Tick disabled skin sang alpha 0,65 tuong phan >4.5");
    // Vong F: hover/down khong duoc pha tuong phan chu nut.
    check(contrastRatio(juce::Colours::white,
                        buttonStateBackground(juce::Colour(buttonGrey),
                                              juce::Colours::white,
                                              true, false, true)) >= 4.5,
          "Nut hover skin toi chu trang tuong phan >=4.5");
    check(contrastRatio(juce::Colours::white,
                        buttonStateBackground(juce::Colour(pinkOnButton),
                                              juce::Colours::white,
                                              true, false, true)) >= 4.5,
          "Nut Pink hover chu trang tuong phan >=4.5");
    check(contrastRatio(juce::Colours::black,
                        buttonStateBackground(juce::Colour(buttonSelected),
                                              juce::Colours::black,
                                              false, true, true)) >= 4.5,
          "Nut bat down chu den tuong phan >=4.5");
    check(contrastRatio(juce::Colours::white.withAlpha(0.9f),
                        buttonStateBackground(juce::Colour(buttonGrey),
                                              juce::Colours::white,
                                              true, false, false)) >= 4.5,
          "Nut disabled hover alpha 0,9 tuong phan >=4.5");
    check(buttonStateBackground(juce::Colour(buttonGrey),
                                juce::Colours::white, false, false, true)
              == juce::Colour(buttonGrey),
          "Nut khong hover/down giu nguyen nen");
    // Vong G: nen goc khong dat thi hover/down di nguoc huong.
    check(contrastRatio(juce::Colours::white,
                        buttonStateBackground(juce::Colour(readoutOrange),
                                              juce::Colours::white,
                                              true, false, true)) >= 4.5,
          "Nut cam hover chu trang tuong phan >=4.5");
    check(contrastRatio(juce::Colours::black,
                        buttonStateBackground(juce::Colour(buttonGrey),
                                              juce::Colours::black,
                                              false, true, true)) >= 4.5,
          "Nut xam down chu den tuong phan >=4.5");
    check(contrastRatio(juce::Colours::white.withAlpha(0.9f),
                        buttonStateBackground(juce::Colour(dataGreen),
                                              juce::Colours::white,
                                              true, false, false)) >= 4.5,
          "Nut xanh disabled hover alpha 0,9 tuong phan >=4.5");
    // Vong H: disabled khong hover cung dat, popup skin sang dat.
    check(contrastRatio(juce::Colours::white.withAlpha(0.9f),
                        buttonStateBackground(juce::Colour(dataGreen),
                                              juce::Colours::white,
                                              false, false, false)) >= 4.5,
          "Nut xanh disabled khong hover alpha 0,9 tuong phan >=4.5");
    SuiteLookAndFeel laf;
    laf.applySkin(true);
    check(laf.isLightSkin()
              && contrastRatio(laf.findColour(juce::PopupMenu::textColourId),
                               laf.findColour(juce::PopupMenu::backgroundColourId)) >= 4.5
              && contrastRatio(laf.findColour(juce::PopupMenu::highlightedTextColourId),
                               laf.findColour(juce::PopupMenu::highlightedBackgroundColourId)) >= 4.5
              && contrastRatio(laf.findColour(juce::AlertWindow::textColourId),
                               laf.findColour(juce::AlertWindow::backgroundColourId)) >= 4.5,
          "Popup/alert skin sang tuong phan >=4.5");
    laf.applySkin(false);
    check(!laf.isLightSkin()
              && contrastRatio(laf.findColour(juce::PopupMenu::textColourId),
                               laf.findColour(juce::PopupMenu::backgroundColourId)) >= 4.5,
          "Popup skin toi tuong phan >=4.5");
    // Vong I: tooltip/header theo skin ca hai chieu.
    for (bool light : {true, false}) {
        laf.applySkin(light);
        check(contrastRatio(laf.findColour(juce::TooltipWindow::textColourId),
                            laf.findColour(juce::TooltipWindow::backgroundColourId)) >= 4.5
                  && contrastRatio(laf.findColour(juce::PopupMenu::headerTextColourId),
                                   laf.findColour(juce::PopupMenu::backgroundColourId)) >= 4.5
                  && contrastRatio(laf.findColour(juce::TextButton::textColourOffId),
                                   laf.findColour(juce::TextButton::buttonColourId)) >= 4.5,
              light ? "Tooltip/header/nut mac dinh skin sang >=4.5"
                    : "Tooltip/header/nut mac dinh skin toi >=4.5");
    }
    // Vong J: popup disabled alpha 0,75 dat ca nen/highlight hai
    // skin (alpha ~0,5 cua JUCE chi 3,18-4,60); slider/scroll/tab.
    for (bool light : {true, false}) {
        laf.applySkin(light);
        const auto popupText = laf.findColour(juce::PopupMenu::textColourId)
                                   .withMultipliedAlpha(popupDisabledAlpha);
        check(contrastRatio(popupText,
                            laf.findColour(juce::PopupMenu::backgroundColourId)) >= 4.5
                  && contrastRatio(popupText,
                                   laf.findColour(juce::PopupMenu::highlightedBackgroundColourId)) >= 4.5
                  && contrastRatio(laf.findColour(juce::TabbedButtonBar::tabTextColourId),
                                   laf.findColour(juce::TabbedComponent::backgroundColourId)) >= 4.5
                  && contrastRatio(laf.findColour(juce::ScrollBar::thumbColourId),
                                   laf.findColour(juce::ScrollBar::trackColourId)) >= 4.5,
              light ? "Popup disabled/tab/scroll skin sang >=4.5"
                    : "Popup disabled/tab/scroll skin toi >=4.5");
    }
    check(contrastRatio(juce::Colour(darkSliderTrack),
                        juce::Colour(darkField)) >= 4.5,
          "Slider track skin toi tuong phan >=4.5");
    // Vong K: separator/combo disabled/dialog/file browser.
    for (bool light : {true, false}) {
        laf.applySkin(light);
        check(contrastRatio(laf.findColour(juce::PopupMenu::textColourId)
                                .withMultipliedAlpha(popupSeparatorAlpha),
                            laf.findColour(juce::PopupMenu::backgroundColourId)) >= 3.0
                  && contrastRatio(laf.findColour(juce::ComboBox::arrowColourId)
                                       .withMultipliedAlpha(comboDisabledAlpha),
                                   laf.findColour(juce::ComboBox::backgroundColourId)) >= 3.0
                  && contrastRatio(laf.findColour(juce::DocumentWindow::textColourId),
                                   laf.findColour(juce::ResizableWindow::backgroundColourId)) >= 4.5
                  && contrastRatio(laf.findColour(juce::FileBrowserComponent::selectedItemTextColourId),
                                   laf.findColour(juce::FileBrowserComponent::selectedItemBackgroundColourId)) >= 4.5
                  && contrastRatio(laf.findColour(juce::DirectoryContentsDisplayComponent::textColourId),
                                   laf.findColour(juce::FileBrowserComponent::backgroundColourId)) >= 4.5,
              light ? "Separator/combo disabled/dialog/file skin sang dat"
                    : "Separator/combo disabled/dialog/file skin toi dat");
    }
    // Vong L: chu ToggleButton disabled alpha 0,75 dat ca hai skin
    // tren panel (alpha ~0,5 cua JUCE skin sang chi 3,30:1).
    for (bool light : {true, false}) {
        laf.applySkin(light);
        check(contrastRatio(laf.findColour(juce::ToggleButton::textColourId)
                                .withMultipliedAlpha(toggleDisabledAlpha),
                            juce::Colour(light ? lightPanel : panelDark)) >= 4.5,
              light ? "Toggle disabled skin sang alpha 0,75 >=4.5"
                    : "Toggle disabled skin toi alpha 0,75 >=4.5");
    }
    // Vong M: chu Label/Combo disabled alpha 0,75 dat tren panel
    // va field hai skin; nen tab + highlight slider textbox dat.
    for (bool light : {true, false}) {
        laf.applySkin(light);
        const auto labelText = laf.findColour(juce::Label::textColourId)
                                   .withMultipliedAlpha(labelDisabledAlpha);
        check(contrastRatio(labelText,
                            juce::Colour(light ? lightPanel : panelDark)) >= 4.5
                  && contrastRatio(labelText,
                                   laf.findColour(juce::ComboBox::backgroundColourId)) >= 4.5
                  && contrastRatio(laf.findColour(juce::TabbedButtonBar::tabTextColourId),
                                   juce::Colour(light ? lightTab : panelTab)) >= 4.5
                  && contrastRatio(laf.findColour(juce::TabbedButtonBar::frontTextColourId),
                                   juce::Colour(light ? lightPanel : panelDark)) >= 4.5
                  && contrastRatio(laf.findColour(juce::Slider::textBoxTextColourId),
                                   laf.findColour(juce::Slider::textBoxHighlightColourId)) >= 4.5,
              light ? "Label disabled/tab/highlight skin sang >=4.5"
                    : "Label disabled/tab/highlight skin toi >=4.5");
    }
    // Vong M: getLabelFont ton trong font rieng, kep khung thap,
    // Label mac dinh 15 plain giu chuan theme 14 bold.
    {
        juce::Label custom, plain;
        custom.setFont(juce::FontOptions("Segoe UI", 19.0f, juce::Font::bold));
        custom.setSize(200, 30);
        plain.setSize(200, 30);
        check(laf.getLabelFont(custom).getHeight() == 19.0f
                  && laf.getLabelFont(custom).isBold()
                  && laf.getLabelFont(plain).getHeight() == fontLabelPx
                  && laf.getLabelFont(plain).isBold(),
              "Font Label rieng 19 giu, mac dinh theme 14 bold");
        custom.setSize(200, 14);
        check(laf.getLabelFont(custom).getHeight() == fontLabelTinyPx,
              "Font Label khung 14 px kep san 10,5");
    }
    // Vong N: vien focus o nhap hai skin dat; placeholder editor
    // xam cu 0xff808080 chi 3,52 toi/3,95 sang, mau placeholder
    // skin dat >=4,5; cay skin giu font editor rieng + chu
    // placeholder, dong bo highlight slider + hyperlink.
    for (bool light : {true, false}) {
        laf.applySkin(light);
        check(contrastRatio(laf.findColour(juce::TextEditor::focusedOutlineColourId),
                            laf.findColour(juce::TextEditor::backgroundColourId)) >= 4.5
                  && contrastRatio(juce::Colour(light ? lightPlaceholder
                                                      : darkPlaceholder),
                                   laf.findColour(juce::TextEditor::backgroundColourId)) >= 4.5,
              light ? "Focus/placeholder editor skin sang >=4.5"
                    : "Focus/placeholder editor skin toi >=4.5");
    }
    {
        juce::Component root;
        juce::TextEditor editor;
        juce::Slider slider;
        juce::HyperlinkButton link;
        editor.setSize(160, 30);
        editor.setFont(juce::FontOptions("Segoe UI", 13.5f, juce::Font::bold));
        editor.setTextToShowWhenEmpty("Hz", juce::Colours::grey);
        root.addAndMakeVisible(editor);
        root.addAndMakeVisible(slider);
        root.addAndMakeVisible(link);
        applySkinToTree(root, true, nullptr);
        check(editor.getFont().getHeight() == 13.5f && editor.getFont().isBold()
                  && editor.getTextToShowWhenEmpty() == "Hz"
                  && slider.findColour(juce::Slider::textBoxHighlightColourId)
                         == juce::Colour(0xffbfe3f2)
                  && link.findColour(juce::HyperlinkButton::textColourId)
                         == juce::Colour(0xff1d5fa8),
              "Cay skin sang giu font/placeholder editor, highlight/link dong bo");
        applySkinToTree(root, false, nullptr);
        check(editor.getFont().getHeight() == 13.5f && editor.getFont().isBold()
                  && editor.getTextToShowWhenEmpty() == "Hz"
                  && slider.findColour(juce::Slider::textBoxHighlightColourId)
                         == juce::Colour(0xff3a4147)
                  && link.findColour(juce::HyperlinkButton::textColourId)
                         == juce::Colour(0xff7ec8ff),
              "Cay skin toi giu font/placeholder editor, highlight/link dong bo");
    }
    // Vong O: font khung cuc thap khong cao hon khung, typeface
    // Label rieng duoc giu, tick Toggle hep khong tran khung.
    {
        juce::TextButton tinyButton;
        tinyButton.setSize(60, 10);
        juce::ComboBox tinyCombo;
        tinyCombo.setSize(60, 10);
        juce::Label custom;
        custom.setFont(juce::FontOptions("Consolas", 13.0f,
                                         juce::Font::plain));
        custom.setSize(120, 30);
        juce::Label tinyLabel;
        tinyLabel.setFont(juce::FontOptions("Segoe UI", 15.0f,
                                            juce::Font::bold));
        tinyLabel.setSize(120, 10);
        check(laf.getTextButtonFont(tinyButton, 10).getHeight() <= 8.0f
                  && laf.getComboBoxFont(tinyCombo).getHeight() <= 8.0f
                  && laf.getLabelFont(tinyLabel).getHeight() <= 8.0f
                  && laf.getLabelFont(custom).getTypefaceName()
                         == "Consolas",
              "Font khung 10 px kep, typeface Label rieng giu");
    }
    return ok;
}
void applySkinToTree(juce::Component& root, bool light, juce::Component* keepReadout) {
    const auto panel = light ? juce::Colour(lightButton) : juce::Colour(buttonGrey);
    const auto field = light ? juce::Colour(lightField) : juce::Colour(mn::ui::darkField);
    const auto txt = light ? juce::Colour(lightText) : juce::Colours::white;
    const auto outline = light ? juce::Colour(0xff5b6670)
                               : juce::Colour(0xff9aa3ab);
    std::function<void(juce::Component*)> walk = [&](juce::Component* c) {
        if (auto* b = dynamic_cast<juce::TextButton*>(c)) {
            b->setColour(juce::TextButton::buttonColourId, panel);
            b->setColour(juce::TextButton::buttonOnColourId,
                         light ? juce::Colour(lightButtonOn) : juce::Colour(buttonSelected));
            b->setColour(juce::TextButton::textColourOffId, txt);
            b->setColour(juce::TextButton::textColourOnId, light ? txt : juce::Colours::black);
        }
        if (auto* link = dynamic_cast<juce::HyperlinkButton*>(c)) {
            // Vong N: hyperlink trong cay truoc day khong duoc doi
            // mau (chi LAF applySkin co), giu mau skin cu neu Main
            // da setColour rieng.
            link->setColour(juce::HyperlinkButton::textColourId,
                            light ? juce::Colour(0xff1d5fa8)
                                  : juce::Colour(0xff7ec8ff));
        }
        if (auto* t = dynamic_cast<juce::ToggleButton*>(c)) {
            t->setColour(juce::ToggleButton::textColourId, txt);
            t->setColour(juce::ToggleButton::tickColourId, txt);
            t->setColour(juce::ToggleButton::tickDisabledColourId,
                         txt.withAlpha(0.65f));
        }
        if (auto* l = dynamic_cast<juce::Label*>(c); l != nullptr && l != keepReadout) {
            l->setColour(juce::Label::textColourId, txt);
            // Nen/vien nhan cu theo skin truoc de lai o mau lech skin.
            l->setColour(juce::Label::backgroundColourId,
                         juce::Colours::transparentBlack);
            l->setColour(juce::Label::outlineColourId,
                         juce::Colours::transparentBlack);
            // Vong M: khong ghi de font Label nua. getLabelFont
            // ton trong font rieng Main da dat (12,5/15/19) va tu
            // kep theo chieu cao luc ve; ghi de o day nang 12,5
            // len 14 va khong khoi phuc duoc khi doi skin/layout.
            l->setColour(juce::Label::backgroundWhenEditingColourId, field);
            l->setColour(juce::Label::textWhenEditingColourId, txt);
            l->setColour(juce::Label::outlineWhenEditingColourId, outline);
        }
        if (auto* b = dynamic_cast<juce::ComboBox*>(c)) {
            b->setColour(juce::ComboBox::backgroundColourId, field);
            b->setColour(juce::ComboBox::textColourId, txt);
            b->setColour(juce::ComboBox::arrowColourId, txt);
            b->setColour(juce::ComboBox::outlineColourId,
                         light ? juce::Colour(0xff5b6670) : juce::Colour(0xff9aa3ab));
            b->setColour(juce::ComboBox::focusedOutlineColourId,
                         juce::Colour(light ? lightFocusOutline
                                            : darkFocusOutline));
            b->setColour(juce::ComboBox::buttonColourId,
                         light ? juce::Colour(lightButton)
                               : juce::Colour(buttonGrey));
            // Vong M: chi dat placeholder khi Main chua dat rieng;
            // truoc day ghi de ca placeholder rieng cua Main
            // (tfDeviceBox "Thiet bi chung").
            if (b->getTextWhenNothingSelected().isEmpty())
                b->setTextWhenNothingSelected(
                    juce::String::fromUTF8("Chưa có lựa chọn"));
        }
        if (auto* e = dynamic_cast<juce::TextEditor*>(c)) {
            e->setColour(juce::TextEditor::backgroundColourId, field);
            e->setColour(juce::TextEditor::textColourId, txt);
            // Outline cu skin toi 0xff11151a tren darkField chi
            // 1,32:1 gan nhu tang hinh; dung chung outline voi LAF.
            e->setColour(juce::TextEditor::outlineColourId,
                         light ? juce::Colour(0xff5b6670)
                               : juce::Colour(0xff9aa3ab));
            e->setColour(juce::TextEditor::highlightedTextColourId, txt);
            e->setColour(juce::TextEditor::highlightColourId,
                         light ? juce::Colour(0xffbfe3f2)
                               : juce::Colour(0xff3a4147));
            e->setColour(juce::TextEditor::caretColourId, txt);
            e->setColour(juce::TextEditor::focusedOutlineColourId,
                         juce::Colour(light ? lightFocusOutline
                                            : darkFocusOutline));
            e->setColour(juce::TextEditor::shadowColourId,
                         juce::Colours::transparentBlack);
            // Vong N: placeholder Main dat mau xam 0xff808080 chi
            // 3,52:1 toi/3,95:1 sang; to lai theo placeholder skin
            // (>=5,87:1), giu nguyen chu placeholder cua Main.
            if (e->getTextToShowWhenEmpty().isNotEmpty())
                e->setTextToShowWhenEmpty(
                    e->getTextToShowWhenEmpty(),
                    juce::Colour(light ? lightPlaceholder : darkPlaceholder));
            // JUCE: setColour(textColourId) khong doi mau chu DA co san
            // trong editor (chu trang skin Toi giu nguyen tren nen trang
            // skin Sang). Phai to lai toan bo chu hien co.
            e->applyColourToAllText(txt);
            // Vong L: editor width 0 (truoc layout dau) khong phai
            // editor hep, cung chuan nut/combo vong K.
            const float editorPx = (e->getHeight() > 0 && e->getHeight() < 20)
                                       ? fontEditorTinyPx
                                   : ((e->getWidth() > 0
                                           && e->getWidth() < comboNarrowWidthPx)
                                          || (e->getHeight() > 0
                                              && e->getHeight() < 26))
                                       ? fontEditorNarrowPx : fontEditorPx;
            // Vong N: ton trong font editor rieng Main da dat
            // (13,5 trong dialog) nhu Label vong M, chi kep xuong
            // theo khung hep/thap; truoc day ghi de 15/13/11 plain
            // lam mat co/bold rieng moi lan doi skin.
            const auto ownFont = e->getFont();
            const float ownPx = ownFont.getHeight() > 0.0f
                                    ? ownFont.getHeight() : editorPx;
            const int ownStyle = (ownFont.isBold() ? juce::Font::bold : 0)
                                 | (ownFont.isItalic() ? juce::Font::italic : 0)
                                 | (ownFont.isUnderlined()
                                        ? juce::Font::underlined : 0);
            // Vong O: giu typeface rieng nhu Label, chi kep co.
            e->setFont(juce::FontOptions(
                ownFont.getTypefaceName().isNotEmpty()
                    ? ownFont.getTypefaceName()
                    : juce::String("Segoe UI"),
                juce::jmin(ownPx, editorPx), ownStyle));
        }
        if (auto* s = dynamic_cast<juce::Slider*>(c)) {
            s->setColour(juce::Slider::textBoxTextColourId, txt);
            s->setColour(juce::Slider::textBoxBackgroundColourId, field);
            s->setColour(juce::Slider::trackColourId,
                         light ? juce::Colour(0xff2e6da4) : juce::Colour(darkSliderTrack));
            s->setColour(juce::Slider::thumbColourId, txt);
            s->setColour(juce::Slider::backgroundColourId, field);
            s->setColour(juce::Slider::rotarySliderFillColourId,
                         light ? juce::Colour(0xff2e6da4)
                               : juce::Colour(darkSliderTrack));
            s->setColour(juce::Slider::rotarySliderOutlineColourId,
                         light ? juce::Colour(0xff5b6670)
                               : juce::Colour(0xff9aa3ab));
            s->setColour(juce::Slider::textBoxOutlineColourId,
                         light ? juce::Colour(0xff5b6670)
                               : juce::Colour(0xff9aa3ab));
            // Vong N: highlight o so slider trong cay thieu dong
            // bo (vong M chi them o LAF applySkin), doi skin giu
            // highlight skin cu.
            s->setColour(juce::Slider::textBoxHighlightColourId,
                         light ? juce::Colour(0xffbfe3f2)
                               : juce::Colour(0xff3a4147));
        }
        if (auto* sb = dynamic_cast<juce::ScrollBar*>(c)) {
            sb->setColour(juce::ScrollBar::backgroundColourId,
                          juce::Colour(light ? lightBackground : panelDark));
            sb->setColour(juce::ScrollBar::trackColourId,
                          juce::Colour(light ? lightTab : panelTab));
            sb->setColour(juce::ScrollBar::thumbColourId,
                          light ? juce::Colour(lightScrollThumb)
                                : juce::Colour(0xff9aa3ab));
        }
        if (auto* tabs = dynamic_cast<juce::TabbedComponent*>(c)) {
            tabs->setColour(juce::TabbedComponent::backgroundColourId,
                            juce::Colour(light ? lightPanel : panelDark));
            tabs->setColour(juce::TabbedComponent::outlineColourId,
                            light ? juce::Colour(0xff5b6670)
                                  : juce::Colour(0xff9aa3ab));
            auto& bar = tabs->getTabbedButtonBar();
            bar.setColour(juce::TabbedButtonBar::tabTextColourId, txt);
            bar.setColour(juce::TabbedButtonBar::frontTextColourId, txt);
            bar.setColour(juce::TabbedButtonBar::tabOutlineColourId,
                          light ? juce::Colour(0xff5b6670)
                                : juce::Colour(0xff9aa3ab));
            bar.setColour(juce::TabbedButtonBar::frontOutlineColourId,
                          light ? juce::Colour(0xff5b6670)
                                : juce::Colour(0xff9aa3ab));
        }
        if (auto* fb = dynamic_cast<juce::FileBrowserComponent*>(c)) {
            fb->setColour(juce::FileBrowserComponent::backgroundColourId,
                          juce::Colour(light ? lightPanel : panelDark));
            fb->setColour(juce::FileBrowserComponent::currentPathBoxBackgroundColourId,
                          field);
            fb->setColour(juce::FileBrowserComponent::currentPathBoxTextColourId,
                          txt);
            fb->setColour(juce::FileBrowserComponent::currentPathBoxArrowColourId,
                          txt);
            fb->setColour(juce::FileBrowserComponent::filenameBoxBackgroundColourId,
                          field);
            fb->setColour(juce::FileBrowserComponent::filenameBoxTextColourId,
                          txt);
            fb->setColour(juce::FileBrowserComponent::selectedItemBackgroundColourId,
                          juce::Colour(light ? lightPopupHighlight
                                             : popupHighlight));
            fb->setColour(juce::FileBrowserComponent::selectedItemTextColourId,
                          txt);
        }
        if (auto* dc = dynamic_cast<juce::DirectoryContentsDisplayComponent*>(c)) {
            dc->setColour(juce::DirectoryContentsDisplayComponent::highlightColourId,
                          juce::Colour(light ? lightPopupHighlight
                                             : popupHighlight));
            dc->setColour(juce::DirectoryContentsDisplayComponent::textColourId,
                          txt);
            dc->setColour(juce::DirectoryContentsDisplayComponent::highlightedTextColourId,
                          txt);
        }
        if (auto* grp = dynamic_cast<juce::GroupComponent*>(c)) {
            grp->setColour(juce::GroupComponent::outlineColourId,
                           light ? juce::Colour(0xff5b6670)
                                 : juce::Colour(0xff9aa3ab));
            grp->setColour(juce::GroupComponent::textColourId, txt);
        }
        for (int i = 0; i < c->getNumChildComponents(); ++i) walk(c->getChildComponent(i));
    };
    walk(&root);
}

void styleGenLevelEditor(juce::TextEditor& editor, bool light) {
    const auto field = light ? juce::Colour(lightField) : juce::Colour(mn::ui::darkField);
    const auto txt = light ? juce::Colour(lightText) : juce::Colours::white;
    editor.setColour(juce::TextEditor::backgroundColourId, field);
    editor.setColour(juce::TextEditor::textColourId, txt);
    editor.setColour(juce::TextEditor::outlineColourId,
                     light ? juce::Colour(0xff5b6670) : juce::Colour(0xff9aa3ab));
    editor.setColour(juce::TextEditor::highlightedTextColourId, txt);
    editor.setColour(juce::TextEditor::highlightColourId,
                     light ? juce::Colour(0xffbfe3f2) : juce::Colour(0xff3a4147));
    editor.setColour(juce::TextEditor::caretColourId, txt);
    editor.setColour(juce::TextEditor::focusedOutlineColourId,
                     juce::Colour(light ? lightFocusOutline
                                        : darkFocusOutline));
    editor.setColour(juce::TextEditor::shadowColourId,
                     juce::Colours::transparentBlack);
    const float genPx = (editor.getHeight() > 0 && editor.getHeight() < 20)
                            ? fontEditorTinyPx
                        : ((editor.getWidth() > 0
                                && editor.getWidth() < buttonNarrowWidthPx)
                               || (editor.getHeight() > 0
                                   && editor.getHeight() < 26))
                            ? fontLabelSmallPx : fontLabelPx;
    editor.setFont(juce::FontOptions("Segoe UI", genPx, juce::Font::bold));
    editor.setJustification(juce::Justification::centred);
    editor.setIndents(2, 2);
    editor.setReadOnly(false);
    if (editor.getText().trim().isEmpty())
        editor.setText("-48 dB", juce::dontSendNotification);
    // Nguyen nhan chu trang tren nen trang skin Sang: "-48 dB" duoc
    // setText luc khoi tao (LookAndFeel chu trang); setColour o tren
    // chi doi mau chu GO MOI, chu da co giu mau trang cu. To lai
    // toan bo chu hien co theo skin moi thi moi thay duoc.
    editor.applyColourToAllText(txt);
    editor.setTextToShowWhenEmpty("-48 dB",
        light ? juce::Colour(lightPlaceholder)
              : juce::Colour(darkPlaceholder));
    editor.setVisible(true);
    editor.repaint();
}

} // namespace mn::ui
