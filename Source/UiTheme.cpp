#include "UiTheme.h"
#include <array>
#include <cmath>
#include <memory>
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

SuiteLookAndFeel::SuiteLookAndFeel() {
    // Vong R: suiteLaf la LookAndFeel mac dinh cua app (Main
    // setDefaultLookAndFeel), nen dat typeface sans mac dinh
    // Segoe UI o day chua goc moi duong ve con dung Font(co)
    // placeholder cua JUCE: thanh tieu de DialogWindow, tieu de
    // GroupComponent, chu ProgressBar/TableHeader/Property/
    // Concertina, danh sach file va chu GraphPaint/Main dat
    // Font(co) khong ten. Truoc day cac duong nay giu typeface
    // mac dinh JUCE (rong hon Segoe UI) lech theme, va sua tung
    // ham get*Font khong bao gio du. Font Main dat ten rieng
    // (Consolas/Segoe UI) khong bi anh huong.
    setDefaultSansSerifTypefaceName("Segoe UI");
    applySkin(false);
}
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
    // Vong P: bong popup Slider (BubbleComponent) truoc day giu
    // mau JUCE mac dinh lech skin; dong bo popup/tooltip.
    setColour(juce::BubbleComponent::backgroundColourId,
              juce::Colour(light ? lightPopup : popupDark));
    setColour(juce::BubbleComponent::outlineColourId, outline);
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
    setColour(juce::CaretComponent::caretColourId, txt);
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
    // CI281: nen Label theo mau nut/card cua skin, tuong phan
    // chu txt dat tren lightButton/buttonGrey (nhom D).
    setColour(juce::Label::backgroundColourId,
              light ? juce::Colour(lightButton)
                    : juce::Colour(buttonGrey));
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
    // CI284: khoi nay truoc day ghi de ListBox::background/
    // Label::text lap lai (placeholder collapse) nen mau file
    // browser that khong bao gio duoc dat va ghi cuoi cung de
    // Label::text = outline. Dat dung colourId that.
    setColour(juce::ListBox::backgroundColourId,
              juce::Colour(light ? lightPanel : panelDark));
    setColour(juce::TreeView::backgroundColourId,
              juce::Colour(light ? lightPanel : panelDark));
    setColour(juce::FileBrowserComponent::currentPathBoxBackgroundColourId,
              field);
    setColour(juce::FileBrowserComponent::currentPathBoxTextColourId, txt);
    setColour(juce::FileBrowserComponent::currentPathBoxArrowColourId, txt);
    setColour(juce::FileBrowserComponent::filenameBoxBackgroundColourId,
              field);
    setColour(juce::FileBrowserComponent::filenameBoxTextColourId, txt);
    setColour(juce::DirectoryContentsDisplayComponent::highlightColourId,
              juce::Colour(light ? lightPopupHighlight : popupHighlight));
    setColour(juce::DirectoryContentsDisplayComponent::highlightedTextColourId, txt);
    setColour(juce::DirectoryContentsDisplayComponent::textColourId, txt);
    setColour(juce::TreeView::selectedItemBackgroundColourId,
              juce::Colour(light ? lightPopupHighlight : popupHighlight));
    setColour(juce::GroupComponent::outlineColourId, outline);
    setColour(juce::GroupComponent::textColourId, txt);
    // Vong Q: ProgressBar/ListBox/TableHeader/TreeView/SidePanel
    // truoc day khong duoc set mau o dau, giu mau JUCE mac dinh
    // lech skin (skin sang van nen toi/chu nhat neu Main dung
    // cac component nay trong dialog/danh sach trace). Mau lay
    // tu bang mau skin hien co, tuong phan kiem trong selftest.
    setColour(juce::ProgressBar::backgroundColourId, field);
    setColour(juce::ProgressBar::foregroundColourId,
              light ? juce::Colour(0xff2e6da4)
                    : juce::Colour(darkSliderTrack));
    setColour(juce::ListBox::backgroundColourId, field);
    setColour(juce::ListBox::outlineColourId, outline);
    setColour(juce::ListBox::textColourId, txt);
    setColour(juce::TableHeaderComponent::textColourId, txt);
    setColour(juce::TableHeaderComponent::backgroundColourId,
              juce::Colour(light ? lightTab : panelTab));
    setColour(juce::TableHeaderComponent::outlineColourId, outline);
    setColour(juce::TableHeaderComponent::highlightColourId,
              juce::Colour(light ? lightPopupHighlight
                                 : popupHighlight));
    setColour(juce::TreeView::backgroundColourId, field);
    setColour(juce::TreeView::linesColourId, outline);
    setColour(juce::TreeView::dragAndDropIndicatorColourId,
              juce::Colour(light ? lightFocusOutline
                                 : darkFocusOutline));
    setColour(juce::TreeView::selectedItemBackgroundColourId,
              juce::Colour(light ? lightPopupHighlight
                                 : popupHighlight));
    setColour(juce::TreeView::oddItemsColourId, field);
    setColour(juce::TreeView::evenItemsColourId,
              juce::Colour(light ? lightPanel : panelTab));
    setColour(juce::SidePanel::backgroundColour,
              juce::Colour(light ? lightPanel : panelDark));
    setColour(juce::SidePanel::titleTextColour, txt);
    setColour(juce::SidePanel::shadowBaseColour,
              juce::Colours::black.withAlpha(0.4f));
    setColour(juce::SidePanel::dismissButtonNormalColour,
              txt.withAlpha(0.65f));
    setColour(juce::SidePanel::dismissButtonOverColour, txt);
    setColour(juce::SidePanel::dismissButtonDownColour,
              juce::Colour(light ? lightFocusOutline
                                 : darkFocusOutline));
    // Vong R: PropertyComponent/CodeEditorComponent/
    // DrawableButton/ColourSelector truoc day khong duoc set
    // mau o dau, giu mau JUCE mac dinh lech skin (skin sang van
    // nen toi/chu nhat neu Main dung trong dialog/cai dat).
    // Mau lay tu bang mau skin hien co, tuong phan kiem trong
    // selftest; chua xac minh Main dung cac component nay.
    // CI284: dung colourId that thay placeholder ListBox/Label.
    setColour(juce::PropertyComponent::backgroundColourId,
              juce::Colour(light ? lightPanel : panelDark));
    setColour(juce::PropertyComponent::labelTextColourId, txt);
    // CI287: juce_gui_extra da link tu CI285 nen
    // CodeEditorComponent co mat; dat mau that thay khoi chet
    // placeholder (CI270 C3083 la khi module chua duoc link).
    setColour(juce::CodeEditorComponent::backgroundColourId, field);
    setColour(juce::CodeEditorComponent::highlightColourId,
              light ? juce::Colour(0xffbfe3f2)
                    : juce::Colour(0xff3a4147));
    setColour(juce::CodeEditorComponent::defaultTextColourId, txt);
    setColour(juce::CodeEditorComponent::lineNumberBackgroundId,
              juce::Colour(light ? lightTab : panelTab));
    setColour(juce::CodeEditorComponent::lineNumberTextId, txt);
    setColour(juce::DrawableButton::backgroundColourId,
              light ? juce::Colour(lightButton)
                    : juce::Colour(buttonGrey));
    setColour(juce::DrawableButton::backgroundOnColourId,
              light ? juce::Colour(lightButtonOn)
                    : juce::Colour(buttonSelected));
    setColour(juce::DrawableButton::textColourId, txt);
    setColour(juce::DrawableButton::textColourOnId,
              light ? txt : juce::Colours::black);
    setColour(juce::ColourSelector::backgroundColourId,
              juce::Colour(light ? lightPanel : panelDark));
    setColour(juce::ColourSelector::labelTextColourId, txt);
    // Vong S: Toolbar/KeyMappingEditor/FileChooserDialogBox/
    // Boolean+TextPropertyComponent/FileSearchPathList truoc
    // day khong duoc set mau o dau, giu mau JUCE mac dinh lech
    // skin. Mau lay tu bang mau skin hien co, tuong phan kiem
    // trong selftest; chua xac minh Main dung cac component
    // nay (KeyMapping lien quan phim tat, FileChooser lien
    // quan hop chon file neu Main dung ban JUCE).
    // CI281: mau Toolbar that (nen/separator/label/vien sua),
    // separator chu mo alpha 0,75, vien sua sang xanh dam
    // 0xff1d5fa8, toi giu cam (nhom D tuong phan). CI284 bo
    // sung mouseOver/mouseDown/customisation + KeyMapping/
    // FileChooser/Boolean/TextProperty/FileSearchPath bang
    // colourId that thay placeholder ListBox/Label; nen down
    // toi khong dung buttonSelected (chu trang chi 2,97:1).
    setColour(juce::Toolbar::backgroundColourId,
              juce::Colour(light ? lightPanel : panelDark));
    setColour(juce::Toolbar::separatorColourId,
              txt.withAlpha(0.75f));
    setColour(juce::Toolbar::buttonMouseOverBackgroundColourId,
              juce::Colour(light ? lightPopupHighlight
                                 : popupHighlight));
    setColour(juce::Toolbar::buttonMouseDownBackgroundColourId,
              juce::Colour(light ? lightButtonOn
                                 : popupHighlight));
    setColour(juce::Toolbar::labelTextColourId, txt);
    setColour(juce::Toolbar::editingModeOutlineColourId,
              juce::Colour(light ? 0xff1d5fa8
                                 : darkFocusOutline));
    setColour(juce::Toolbar::customisationDialogBackgroundColourId,
              juce::Colour(light ? lightPanel : panelDark));
    setColour(juce::KeyMappingEditorComponent::backgroundColourId,
              juce::Colour(light ? lightPanel : panelDark));
    setColour(juce::KeyMappingEditorComponent::textColourId, txt);
    setColour(juce::FileChooserDialogBox::titleTextColourId, txt);
    setColour(juce::BooleanPropertyComponent::backgroundColourId,
              field);
    setColour(juce::BooleanPropertyComponent::outlineColourId,
              outline);
    setColour(juce::TextPropertyComponent::backgroundColourId,
              field);
    setColour(juce::TextPropertyComponent::textColourId, txt);
    setColour(juce::TextPropertyComponent::outlineColourId,
              outline);
    setColour(juce::FileSearchPathListComponent::backgroundColourId,
              field);
    // CI284 chot cuoi applySkin: Label::text phai la txt va
    // ListBox::background la field sau moi khoi tren (placeholder
    // cu de Label::text = outline, chu Label disabled alpha
    // 0,75 chi 3,03:1 sang/4,21:1 toi tren panel).
    setColour(juce::Label::textColourId, txt);
    setColour(juce::ListBox::backgroundColourId, field);
    setColour(juce::ListBox::textColourId, txt);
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
    // Vong Q: chi coi la mac dinh JUCE khi typeface cung la mac
    // dinh (rong hoac ten sans mac dinh). Truoc day Label Main
    // dat rieng Consolas/Segoe UI 15 plain cung bi ep theme 14
    // bold, trai y ton trong font rieng vong M/O; nay font rieng
    // 15 plain duoc giu nguyen co/style/typeface.
    const auto ownFace = own.getTypefaceName();
    const bool themeDefault = own.getHeight() == 15.0f && !own.isBold()
                              && !own.isItalic() && !own.isUnderlined()
                              && (ownFace.isEmpty()
                                  || ownFace == juce::Font::
                                         getDefaultSansSerifFontName());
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
    const auto family = !themeDefault && ownFace.isNotEmpty()
                            ? ownFace
                            : juce::String("Segoe UI");
    auto result = juce::Font(juce::FontOptions(family, px, style));
    if (!themeDefault) {
        // Vong Q: dung lai font tu family/co/style lam mat kerning
        // va ti le ngang Main da dat; giu ca hai, kep gia tri le
        // (NaN/am) ve mac dinh thay vi truyen thang vao JUCE.
        const float kerning = own.getExtraKerningFactor();
        const float scale = own.getHorizontalScale();
        result = result.withExtraKerningFactor(
                     std::isfinite(kerning)
                         ? juce::jlimit(-0.5f, 1.0f, kerning) : 0.0f)
                     .withHorizontalScale(
                         std::isfinite(scale) && scale > 0.0f
                             ? juce::jlimit(0.25f, 4.0f, scale) : 1.0f);
    }
    return result;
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
            // Vong P: minScale >1 lam drawFittedText keo chu rong
            // hon khung; NaN/<=0 lui ve 0,75 nhu truoc.
            const float rawScale = label.getMinimumHorizontalScale();
            const float minScale = rawScale > 0.0f
                                       ? juce::jmin(1.0f, rawScale)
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
juce::Font SuiteLookAndFeel::getAlertWindowTitleFont() {
    return juce::FontOptions("Segoe UI", mn::ui::fontMenuPx, juce::Font::bold);
}
juce::Font SuiteLookAndFeel::getAlertWindowMessageFont() {
    return juce::FontOptions("Segoe UI", mn::ui::fontMenuPx, juce::Font::plain);
}
juce::Font SuiteLookAndFeel::getAlertWindowFont() {
    return juce::FontOptions("Segoe UI", mn::ui::fontButtonPx,
                             juce::Font::plain);
}
juce::Font SuiteLookAndFeel::getTabButtonFont(juce::TabBarButton&,
                                              float height) {
    // Tab thap ha font theo chieu cao tab, tab thuong giu 15 px
    // nhu nut/menu; height <=0/NaN lui ve co theme.
    const float px = height > 0.0f
                         ? juce::jlimit(mn::ui::fontMinimumPx,
                                        mn::ui::fontButtonPx, height * 0.6f)
                         : mn::ui::fontButtonPx;
    return juce::FontOptions("Segoe UI", px, juce::Font::plain);
}
juce::Font SuiteLookAndFeel::getSliderPopupFont(juce::Slider&) {
    return juce::FontOptions("Segoe UI", mn::ui::fontButtonPx,
                             juce::Font::plain);
}
juce::Font SuiteLookAndFeel::getMenuBarFont(juce::MenuBarComponent&, int,
                                            const juce::String&) {
    return juce::FontOptions("Segoe UI", mn::ui::fontMenuPx,
                             juce::Font::plain);
}
juce::Font SuiteLookAndFeel::getSidePanelTitleFont(juce::SidePanel&) {
    return juce::FontOptions("Segoe UI", mn::ui::fontMenuPx,
                             juce::Font::bold);
}
juce::Label* SuiteLookAndFeel::createSliderTextBox(juce::Slider& s) {
    // Vong Q: ban V4 tao Label font mac dinh JUCE; hien thi qua
    // drawLabel/getLabelFont nen truoc day ra 14 bold Segoe UI,
    // nhung luc bam sua TextEditor dung font cua Label (mac
    // dinh) lech theme. Dat san 14 bold Segoe UI de hien thi
    // khong doi va luc sua cung mot font.
    auto* box = juce::LookAndFeel_V4::createSliderTextBox(s);
    if (box != nullptr)
        box->setFont(juce::FontOptions("Segoe UI", mn::ui::fontLabelPx,
                                       juce::Font::bold));
    return box;
}
namespace {
juce::TextLayout layoutTooltipText(const juce::String& text,
                                   juce::Colour colour,
                                   float maxWidthPx) {
    juce::AttributedString s;
    s.setJustification(juce::Justification::centred);
    // Vong S: do va ve cung mot ban chu da lam sach (dau mo
    // coi/format/fullwidth) de kich thuoc khop chu hien.
    s.append(mn::ui::cleanTooltipText(text),
             juce::Font(juce::FontOptions("Segoe UI",
                                          mn::ui::fontTooltipPx,
                                          juce::Font::plain)),
             colour);
    juce::TextLayout tl;
    tl.createLayout(s, juce::jmax(1.0f, maxWidthPx));
    return tl;
}
} // namespace
juce::Rectangle<int> SuiteLookAndFeel::getTooltipBounds(
    const juce::String& tipText, juce::Point<int> screenPos,
    juce::Rectangle<int> parentArea) {
    // Vong Q: giu nguyen cong thuc vi tri/le cua JUCE V2 (lech
    // +24/+6, sat mep phai/duoi thi lat sang trai/tren, kep
    // trong parentArea), chi doi font do chu sang Segoe UI 14
    // de kich thuoc khop chu ve trong drawTooltip.
    // Vong R: parent hep hon 400 px thi wrap chu theo be rong
    // parent tru le ngay tu luc do, hop cao len thay vi bi
    // constrainedWithin kep ngang roi cat chu luc ve.
    // Vong S: chu chi dau mo coi/format lam sach ve rong thi
    // hop 1 px thay hop rong co le day du.
    if (mn::ui::cleanTooltipText(tipText).isEmpty()) {
        const juce::Rectangle<int> tiny(screenPos.x, screenPos.y,
                                        1, 1);
        return parentArea.isEmpty()
                   ? tiny : tiny.constrainedWithin(parentArea);
    }
    const float wrapPx = parentArea.isEmpty()
        ? (float)mn::ui::tooltipMaxWidthPx
        : juce::jmin((float)mn::ui::tooltipMaxWidthPx,
                     (float)juce::jmax(
                         1, parentArea.getWidth()
                                - mn::ui::tooltipPaddingWidthPx));
    const auto tl = layoutTooltipText(tipText, juce::Colours::black,
                                      wrapPx);
    const int w = juce::jmax(
        1, (int)(tl.getWidth()
                 + (float)mn::ui::tooltipPaddingWidthPx));
    const int h = juce::jmax(
        1, (int)(tl.getHeight()
                 + (float)mn::ui::tooltipPaddingHeightPx));
    juce::Rectangle<int> bounds(
        screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12)
                                              : screenPos.x + 24,
        screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 6)
                                              : screenPos.y + 6,
        w, h);
    return parentArea.isEmpty() ? bounds
                                : bounds.constrainedWithin(parentArea);
}
void SuiteLookAndFeel::drawTooltip(juce::Graphics& g,
                                   const juce::String& text, int width,
                                   int height) {
    if (width <= 0 || height <= 0) return;
    g.fillAll(findColour(juce::TooltipWindow::backgroundColourId));
    g.setColour(findColour(juce::TooltipWindow::outlineColourId));
    g.drawRect(0, 0, width, height, 1);
    // Vong R: ve theo be rong that cua hop (co the da bi kep
    // hep hon luc do), wrap lai thay vi layout co dinh 400 px
    // bi cat ngang.
    const auto tl = layoutTooltipText(
        text, findColour(juce::TooltipWindow::textColourId),
        juce::jmin((float)mn::ui::tooltipMaxWidthPx,
                   (float)juce::jmax(
                       1, width - mn::ui::tooltipPaddingWidthPx)));
    tl.draw(g, juce::Rectangle<float>((float)width, (float)height)
                   .reduced(7.0f, 3.0f));
}
void SuiteLookAndFeel::drawMenuBarBackground(
    juce::Graphics& g, int width, int height, bool,
    juce::MenuBarComponent&) {
    if (width <= 0 || height <= 0) return;
    g.fillAll(findColour(juce::PopupMenu::backgroundColourId));
    g.setColour(findColour(juce::PopupMenu::textColourId)
                    .withAlpha(0.75f));
    g.drawHorizontalLine(height - 1, 0.0f, (float)width);
}
void SuiteLookAndFeel::drawMenuBarItem(
    juce::Graphics& g, int width, int height, int itemIndex,
    const juce::String& itemText, bool isMouseOverItem,
    bool isMenuOpen, bool, juce::MenuBarComponent& menuBar) {
    if (width <= 0 || height <= 0) return;
    const bool highlighted = isMouseOverItem || isMenuOpen;
    if (highlighted) {
        g.setColour(findColour(
            juce::PopupMenu::highlightedBackgroundColourId));
        g.fillRect(0, 0, width, height);
    }
    g.setColour(findColour(
        highlighted ? juce::PopupMenu::highlightedTextColourId
                    : juce::PopupMenu::textColourId));
    g.setFont(getMenuBarFont(menuBar, itemIndex, itemText));
    g.drawFittedText(mn::ui::cleanTooltipText(itemText),
                     0, 0, width, height,
                     juce::Justification::centred, 1, 0.75f);
}
void SuiteLookAndFeel::drawConcertinaPanelHeader(
    juce::Graphics& g, const juce::Rectangle<int>& area,
    bool isMouseOver, bool isMouseDown,
    juce::ConcertinaPanel&, juce::Component& panel) {
    if (area.isEmpty()) return;
    const bool highlighted = isMouseOver || isMouseDown;
    g.setColour(highlighted
                    ? findColour(juce::PopupMenu::
                                     highlightedBackgroundColourId)
                    : juce::Colour(lightSkin ? mn::ui::lightTab
                                             : mn::ui::panelTab));
    g.fillRect(area);
    g.setColour(findColour(juce::PopupMenu::textColourId)
                    .withAlpha(0.75f));
    g.drawRect(area, 1);
    g.setColour(findColour(juce::PopupMenu::textColourId));
    g.setFont(juce::FontOptions("Segoe UI", mn::ui::fontMenuPx,
                                juce::Font::bold));
    g.drawFittedText(mn::ui::cleanTooltipText(panel.getName()),
                     area.reduced(6, 0),
                     juce::Justification::centredLeft, 1, 0.75f);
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
                        .withMultipliedAlpha(juce::jmax(
                            mn::ui::popupSeparatorAlpha, 0.75f)));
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
    // Vong P: icon co mat nhung gutter <=6/dong thap lam icon
    // suy bien va nhanh else-if cu nuot luon tick; chi ve icon
    // khi vung ve that khong rong, khong thi roi xuong tick.
    const auto iconArea = gutterArea.reduced(
        juce::jmax(1, gutter / 8), juce::jmax(1, area.getHeight() / 8));
    if (icon != nullptr && gutter > 6 && !iconArea.isEmpty())
        icon->drawWithin(g, iconArea.toFloat(),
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
            (int)std::ceil((float)shortcutKeyText.length() * font.getHeight() * 0.6f) + 12);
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
    drawPopupItem(g, area, false, false,
                  true, isHighlighted, false, hasSubMenu,
                  item.text, item.shortcutKeyDescription, nullptr,
                  nullptr);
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
    // Mui ten co theo o that: co dinh 12x8 tran khoi combo hep/thap.
    const float aw = juce::jlimit(0.0f, 6.0f, (float)bw * 0.30f);
    const float ah = juce::jlimit(0.0f, 4.0f, (float)bh * 0.22f);
    // Vong P: tam mui ten kep trong khung tru nua mui ten; kep
    // tam vao [0,w] cu van de dinh mui ten tran khoi combo khi
    // o nut nam sat mep (bx/bw lech do layout hep).
    auto cx = juce::jlimit(juce::jmin(aw, (float)w * 0.5f),
                           juce::jmax((float)w * 0.5f, (float)w - aw),
                           (float)bx + (float)bw * 0.5f);
    auto cy = juce::jlimit(juce::jmin(ah, (float)h * 0.5f),
                           juce::jmax((float)h * 0.5f, (float)h - ah * 1.25f),
                           (float)by + (float)bh * 0.5f);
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
                  && contrastRatio(laf.findColour(juce::Label::textColourId),
                                   laf.findColour(juce::TreeView::selectedItemBackgroundColourId)) >= 4.5
                  && contrastRatio(laf.findColour(juce::Label::textColourId),
                                   laf.findColour(juce::ListBox::backgroundColourId)) >= 4.5,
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
    // Vong P: font Alert/Tab/Slider popup theo theme Segoe UI,
    // font editor khoi phuc hai chieu, gen editor thap kep font.
    {
        juce::TabbedButtonBar bar(juce::TabbedButtonBar::TabsAtTop);
        bar.addTab("TF", juce::Colours::black, 0);
        juce::Slider slider;
        auto* tab = bar.getTabButton(0);
        check(laf.getAlertWindowTitleFont().getTypefaceName() == "Segoe UI"
                  && laf.getAlertWindowTitleFont().isBold()
                  && laf.getAlertWindowMessageFont().getTypefaceName()
                         == "Segoe UI"
                  && laf.getAlertWindowFont().getHeight() == fontButtonPx
                  && tab != nullptr
                  && laf.getTabButtonFont(*tab, 30.0f).getTypefaceName()
                         == "Segoe UI"
                  && laf.getTabButtonFont(*tab, 30.0f).getHeight()
                         == fontButtonPx
                  && laf.getTabButtonFont(*tab, 16.0f).getHeight() < 10.0f
                  && laf.getSliderPopupFont(slider).getTypefaceName()
                         == "Segoe UI",
              "Font Alert/Tab/Slider popup Segoe UI theo theme");
        juce::Component root;
        juce::TextEditor editor;
        editor.setFont(juce::FontOptions("Segoe UI", 13.5f,
                                         juce::Font::bold));
        editor.setSize(60, 30);
        root.addAndMakeVisible(editor);
        applySkinToTree(root, true, nullptr);
        const float narrowPx = editor.getFont().getHeight();
        editor.setSize(160, 30);
        applySkinToTree(root, false, nullptr);
        check(narrowPx == 13.0f
                  && editor.getFont().getHeight() == 13.5f
                  && editor.getFont().isBold(),
              "Font editor hep kep 13, rong lai khoi phuc 13,5");
        juce::TextEditor gen;
        gen.setSize(80, 10);
        styleGenLevelEditor(gen, false);
        check(gen.getFont().getHeight() <= 8.0f,
              "Font gen editor khung 10 px kep <=8");
    }
    // Vong Q: font Label rieng 15 plain giu nguyen (khong ep
    // theme 14 bold), kerning/ti le ngang duoc giu, Label mac
    // dinh van theme 14 bold.
    {
        juce::Label consolas, segoe, plain, kerned;
        consolas.setFont(juce::FontOptions("Consolas", 15.0f,
                                           juce::Font::plain));
        segoe.setFont(juce::FontOptions("Segoe UI", 15.0f,
                                        juce::Font::plain));
        kerned.setFont(juce::Font(juce::FontOptions(
                           "Segoe UI", 13.0f, juce::Font::plain))
                           .withExtraKerningFactor(0.05f)
                           .withHorizontalScale(0.9f));
        for (auto* l : {&consolas, &segoe, &plain, &kerned})
            l->setSize(200, 30);
        const auto kernedFont = laf.getLabelFont(kerned);
        check(laf.getLabelFont(consolas).getHeight() == 15.0f
                  && !laf.getLabelFont(consolas).isBold()
                  && laf.getLabelFont(consolas).getTypefaceName()
                         == "Consolas"
                  && laf.getLabelFont(segoe).getHeight() == 15.0f
                  && !laf.getLabelFont(segoe).isBold()
                  && laf.getLabelFont(plain).getHeight() == fontLabelPx
                  && laf.getLabelFont(plain).isBold()
                  && std::abs(kernedFont.getExtraKerningFactor()
                              - 0.05f) < 0.001f
                  && std::abs(kernedFont.getHorizontalScale() - 0.9f)
                         < 0.001f,
              "Font Label rieng 15 plain/kerning giu, mac dinh theme");
    }
    // Vong Q: font MenuBar/SidePanel/o so slider/tooltip theo
    // theme; tooltip nam trong parentArea ke ca sat mep.
    {
        juce::MenuBarComponent menuBar;
        juce::SidePanel sidePanel("Panel", 200, true);
        juce::Slider slider;
        std::unique_ptr<juce::Label> box(laf.createSliderTextBox(slider));
        const juce::Rectangle<int> parent(0, 0, 1920, 1040);
        const auto tip = laf.getTooltipBounds(
            juce::String::fromUTF8("Chụp trace TF đang chọn (Space)"),
            {100, 100}, parent);
        const auto tipEdge = laf.getTooltipBounds(
            juce::String::fromUTF8("Chụp mọi engine TF (Shift+Space)"),
            {1910, 1030}, parent);
        check(laf.getMenuBarFont(menuBar, 0, "File").getTypefaceName()
                      == "Segoe UI"
                  && laf.getSidePanelTitleFont(sidePanel)
                             .getTypefaceName() == "Segoe UI"
                  && laf.getSidePanelTitleFont(sidePanel).isBold()
                  && box != nullptr
                  && box->getFont().getTypefaceName() == "Segoe UI"
                  && box->getFont().getHeight() == fontLabelPx
                  && box->getFont().isBold()
                  && parent.contains(tip) && parent.contains(tipEdge)
                  && tip.getWidth() > 14 && tip.getHeight() > 6,
              "Font MenuBar/SidePanel/slider/tooltip Segoe UI, tooltip trong khung");
    }
    // Vong Q: mau ProgressBar/ListBox/TableHeader/TreeView/
    // SidePanel theo skin hai chieu dat tuong phan.
    for (bool light : {true, false}) {
        laf.applySkin(light);
        const auto txt = laf.findColour(juce::ListBox::textColourId);
        check(contrastRatio(
                  laf.findColour(juce::ProgressBar::foregroundColourId),
                  laf.findColour(juce::ProgressBar::backgroundColourId))
                      >= 4.5
                  && contrastRatio(txt, laf.findColour(
                      juce::ListBox::backgroundColourId)) >= 4.5
                  && contrastRatio(
                         laf.findColour(
                             juce::TableHeaderComponent::textColourId),
                         laf.findColour(
                             juce::TableHeaderComponent::
                                 backgroundColourId)) >= 4.5
                  && contrastRatio(
                         laf.findColour(
                             juce::TableHeaderComponent::textColourId),
                         laf.findColour(
                             juce::TableHeaderComponent::
                                 highlightColourId)) >= 4.5
                  && contrastRatio(txt, laf.findColour(
                      juce::TreeView::selectedItemBackgroundColourId))
                         >= 4.5
                  && contrastRatio(txt, laf.findColour(
                      juce::TreeView::evenItemsColourId)) >= 4.5
                  && contrastRatio(
                         laf.findColour(juce::SidePanel::titleTextColour),
                         laf.findColour(juce::SidePanel::backgroundColour))
                         >= 4.5
                  && contrastRatio(
                         laf.findColour(
                             juce::SidePanel::dismissButtonNormalColour),
                         laf.findColour(juce::SidePanel::backgroundColour))
                         >= 3.0,
              light ? "Mau Progress/List/Table/Tree/SidePanel skin sang dat"
                    : "Mau Progress/List/Table/Tree/SidePanel skin toi dat");
    }
    // Vong R: typeface sans mac dinh Segoe UI (chua goc font
    // thanh tieu de/group/progress/table/property/file list),
    // tooltip trong parent hep khong vuot be rong parent, mau
    // Property/CodeEditor/DrawableButton/ColourSelector dat.
    // JUCE LookAndFeel chi co setter
    // setDefaultSansSerifTypefaceName, khong co getter; doc
    // typeface that ma placeholder sans mac dinh giai qua laf.
    const auto defaultSansTypeface = laf.getTypefaceForFont(
        juce::Font(juce::FontOptions()));
    check(defaultSansTypeface != nullptr
              && defaultSansTypeface->getName() == "Segoe UI",
          "Typeface mac dinh Segoe UI");
    {
        const juce::Rectangle<int> narrow(0, 0, 160, 600);
        const auto tipNarrow = laf.getTooltipBounds(
            juce::String::fromUTF8(
                "Chụp mọi engine TF đang chạy (Shift+Space)"),
            {80, 100}, narrow);
        check(narrow.contains(tipNarrow)
                  && tipNarrow.getWidth() <= narrow.getWidth()
                  && tipNarrow.getHeight() > 6,
              "Tooltip parent hep 160 px wrap trong khung");
    }
    // CI287: check doc dung colourId that cua tung component
    // (ban placeholder cu doc Label/ListBox lap lai, khong cham
    // mau Property/CodeEditor/Drawable/ColourSelector).
    for (bool light : {true, false}) {
        laf.applySkin(light);
        check(contrastRatio(
                  laf.findColour(
                      juce::PropertyComponent::labelTextColourId),
                  laf.findColour(
                      juce::PropertyComponent::backgroundColourId))
                      >= 4.5
                  && contrastRatio(
                         laf.findColour(juce::CodeEditorComponent::
                                            defaultTextColourId),
                         laf.findColour(juce::CodeEditorComponent::
                                            backgroundColourId))
                         >= 4.5
                  && contrastRatio(
                         laf.findColour(juce::CodeEditorComponent::
                                            defaultTextColourId),
                         laf.findColour(juce::CodeEditorComponent::
                                            highlightColourId))
                         >= 4.5
                  && contrastRatio(
                         laf.findColour(juce::CodeEditorComponent::
                                            lineNumberTextId),
                         laf.findColour(juce::CodeEditorComponent::
                                            lineNumberBackgroundId))
                         >= 4.5
                  && contrastRatio(
                         laf.findColour(
                             juce::DrawableButton::textColourId),
                         laf.findColour(
                             juce::DrawableButton::backgroundColourId))
                         >= 4.5
                  && contrastRatio(
                         laf.findColour(
                             juce::DrawableButton::textColourOnId),
                         laf.findColour(juce::DrawableButton::
                                            backgroundOnColourId))
                         >= 4.5
                  && contrastRatio(
                         laf.findColour(
                             juce::ColourSelector::labelTextColourId),
                         laf.findColour(
                             juce::ColourSelector::backgroundColourId))
                         >= 4.5,
              light ? "Mau Property/CodeEditor/Drawable/ColourSelector sang dat"
                    : "Mau Property/CodeEditor/Drawable/ColourSelector toi dat");
    }
    // Vong S: lam sach chu tooltip/menu (dau mo coi Hebrew/
    // kana, format Cf, fullwidth, khoang trang Unicode), mau
    // Toolbar/KeyMapping/FileChooser/Property con dat.
    check(cleanTooltipText(juce::String::fromUTF8(
              "゙ְTF ​Ｆｉｌｅ ְx"))
                  == juce::String::fromUTF8("TF File x")
              && cleanTooltipText(juce::String::fromUTF8(
                     "aְ ́b"))
                     == juce::String::fromUTF8("aְ b")
              && cleanTooltipText(juce::String::fromUTF8(
                     "ְ​"))
                     .isEmpty(),
          "Lam sach tooltip dau mo coi/format/fullwidth");
    // Vong T: dau accent Hebrew U+0591..U+05AF + Arabic
    // U+0610..U+061A mo coi dau chu/sau khoang trang bi bo,
    // sau chu goc giu nguyen, chu chi dau accent ve rong.
    check(cleanTooltipText(juce::String::fromUTF8(
              "\xd6\x91\xd8\x90" "TF \xd6\xaf\xd8\x9a" "x"))
                  == juce::String::fromUTF8("TF x")
              && cleanTooltipText(juce::String::fromUTF8(
                     "a\xd6\x91\xd8\x90 b"))
                     == juce::String::fromUTF8(
                            "a\xd6\x91\xd8\x90 b")
              && cleanTooltipText(juce::String::fromUTF8(
                     "\xd6\x91\xd8\x90"))
                     .isEmpty(),
          "Lam sach tooltip dau accent mo coi");
    // Vong U: dau Arabic Extended/Indic stress mo coi dau
    // chu/sau khoang trang bi bo, sau chu goc giu nguyen, chu
    // chi dau stress ve rong.
    check(cleanTooltipText(juce::String::fromUTF8(
              "\xe0\xa2\x98\xe0\xa5\x91" "TF \xe1\xb3\x90" "x"))
                  == juce::String::fromUTF8("TF x")
              && cleanTooltipText(juce::String::fromUTF8(
                     "a\xe0\xa2\x98\xe0\xa5\x91 b"))
                     == juce::String::fromUTF8(
                            "a\xe0\xa2\x98\xe0\xa5\x91 b")
              && cleanTooltipText(juce::String::fromUTF8(
                     "\xe0\xa2\x98\xe0\xa5\x91"))
                     .isEmpty(),
          "Lam sach tooltip dau Arabic Extended/Indic stress mo coi");
    {
        const juce::Rectangle<int> parent(0, 0, 1920, 1040);
        const auto tipEmpty = laf.getTooltipBounds(
            juce::String::fromUTF8("゙ְ"), {100, 100},
            parent);
        check(tipEmpty.getWidth() == 1
                  && tipEmpty.getHeight() == 1,
              "Tooltip chi dau mo coi hop 1 px");
    }
    // CI287: check cu doc placeholder Label/ListBox va mot cap
    // Label::text/Label::text tu tuong phan 1,0 nen FAIL ca hai
    // skin du mau that dat; doc dung colourId that, nguong 4,5
    // giu nguyen.
    for (bool light : {true, false}) {
        laf.applySkin(light);
        check(contrastRatio(
                  laf.findColour(juce::Toolbar::labelTextColourId),
                  laf.findColour(juce::Toolbar::backgroundColourId))
                      >= 4.5
                  && contrastRatio(
                         laf.findColour(
                             juce::Toolbar::labelTextColourId),
                         laf.findColour(juce::Toolbar::
                                            buttonMouseOverBackgroundColourId))
                         >= 4.5
                  && contrastRatio(
                         laf.findColour(
                             juce::Toolbar::labelTextColourId),
                         laf.findColour(juce::Toolbar::
                                            buttonMouseDownBackgroundColourId))
                         >= 4.5
                  && contrastRatio(
                         laf.findColour(juce::KeyMappingEditorComponent::
                                            textColourId),
                         laf.findColour(juce::KeyMappingEditorComponent::
                                            backgroundColourId))
                         >= 4.5
                  && contrastRatio(
                         laf.findColour(
                             juce::FileChooserDialogBox::
                                 titleTextColourId),
                         laf.findColour(
                             juce::ResizableWindow::
                                 backgroundColourId))
                         >= 4.5
                  && contrastRatio(
                         laf.findColour(
                             juce::TextPropertyComponent::
                                 textColourId),
                         laf.findColour(
                             juce::TextPropertyComponent::
                                 backgroundColourId))
                         >= 4.5
                  && contrastRatio(
                         laf.findColour(
                             juce::PropertyComponent::
                                 labelTextColourId),
                         laf.findColour(
                             juce::BooleanPropertyComponent::
                                 backgroundColourId))
                         >= 4.5,
              light ? "Mau Toolbar/KeyMapping/FileChooser/Property con sang dat"
                    : "Mau Toolbar/KeyMapping/FileChooser/Property con toi dat");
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
            l->setColour(juce::Label::backgroundColourId, panel);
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
            e->setColour(juce::CaretComponent::caretColourId, txt);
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
            // Vong P tra no kep mot chieu vong N/O: doi skin luc
            // editor hep kep 13,5 -> 13 vinh vien ke ca khi rong
            // lai. Luu font goc + font da ap vao properties; lan
            // sau font hien tai trung font da ap thi khoi phuc
            // goc truoc khi kep lai, Main dat font moi khac font
            // da ap thi font moi thanh goc moi.
            const auto curFont = e->getFont();
            const int curStyle = (curFont.isBold() ? juce::Font::bold : 0)
                                 | (curFont.isItalic() ? juce::Font::italic : 0)
                                 | (curFont.isUnderlined()
                                        ? juce::Font::underlined : 0);
            auto& props = e->getProperties();
            const bool matchesApplied =
                props.contains("mnUiEditorAppliedPx")
                && std::abs(curFont.getHeight()
                            - (float)(double)(props.contains("mnUiEditorAppliedPx") ? props["mnUiEditorAppliedPx"] : juce::var(0.0))) < 0.01f
                && curStyle == (int)(props.contains("mnUiEditorAppliedStyle") ? props["mnUiEditorAppliedStyle"] : juce::var(-1))
                && curFont.getTypefaceName()
                       == (props.contains("mnUiEditorAppliedFace") ? props["mnUiEditorAppliedFace"] : juce::var(""))
                              .toString();
            float ownPx;
            int ownStyle;
            juce::String ownFace;
            if (matchesApplied) {
                ownPx = (float)(double)(props.contains("mnUiEditorOwnPx") ? props["mnUiEditorOwnPx"] : juce::var((double)editorPx));
                ownStyle = (int)(props.contains("mnUiEditorOwnStyle") ? props["mnUiEditorOwnStyle"] : juce::var(0));
                ownFace = (props.contains("mnUiEditorOwnFace") ? props["mnUiEditorOwnFace"] : juce::var(""))
                              .toString();
            } else {
                ownPx = curFont.getHeight() > 0.0f ? curFont.getHeight()
                                                   : editorPx;
                ownStyle = curStyle;
                ownFace = curFont.getTypefaceName();
                props.set("mnUiEditorOwnPx", (double)ownPx);
                props.set("mnUiEditorOwnStyle", ownStyle);
                props.set("mnUiEditorOwnFace", ownFace);
            }
            if (ownFace.isEmpty()) ownFace = "Segoe UI";
            // Khung cuc thap kep them theo chieu cao nhu nut/combo
            // (san editorPx 11 van cao hon khung 10 px).
            const float appliedPx = clampFontToHeight(
                juce::jmin(ownPx, editorPx), e->getHeight());
            e->setFont(juce::FontOptions(ownFace, appliedPx, ownStyle));
            props.set("mnUiEditorAppliedPx", (double)appliedPx);
            props.set("mnUiEditorAppliedStyle", ownStyle);
            props.set("mnUiEditorAppliedFace", ownFace);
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
            fb->setColour(juce::ListBox::backgroundColourId,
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
            fb->setColour(juce::DirectoryContentsDisplayComponent::highlightColourId,
                          juce::Colour(light ? lightPopupHighlight
                                             : popupHighlight));
            fb->setColour(juce::DirectoryContentsDisplayComponent::highlightedTextColourId,
                          txt);
        }
        if (auto* dc = dynamic_cast<juce::DirectoryContentsDisplayComponent*>(c)) {  // DirectoryContentsDisplayComponent khong ke thua Component: setColour qua c
            c->setColour(juce::ListBox::backgroundColourId,
                          juce::Colour(light ? lightPanel : panelDark));
            c->setColour(juce::TreeView::backgroundColourId,
                          juce::Colour(light ? lightPanel : panelDark));
            c->setColour(juce::DirectoryContentsDisplayComponent::highlightColourId,
                          juce::Colour(light ? lightPopupHighlight
                                             : popupHighlight));
            c->setColour(juce::DirectoryContentsDisplayComponent::textColourId,
                          txt);
            c->setColour(juce::DirectoryContentsDisplayComponent::highlightedTextColourId,
                          txt);
        }
        if (auto* grp = dynamic_cast<juce::GroupComponent*>(c)) {
            grp->setColour(juce::GroupComponent::outlineColourId,
                           light ? juce::Colour(0xff5b6670)
                                 : juce::Colour(0xff9aa3ab));
            grp->setColour(juce::GroupComponent::textColourId, txt);
        }
        // Vong Q: component da ton tai trong cay phai doi mau
        // theo skin ngay (mau tren LookAndFeel chi ap cho
        // component chua setColour rieng), cung bang mau voi
        // applySkin.
        if (auto* pb = dynamic_cast<juce::ProgressBar*>(c)) {
            pb->setColour(juce::ProgressBar::backgroundColourId, field);
            pb->setColour(juce::ProgressBar::foregroundColourId,
                          light ? juce::Colour(0xff2e6da4)
                                : juce::Colour(darkSliderTrack));
        }
        if (auto* lb = dynamic_cast<juce::ListBox*>(c)) {
            lb->setColour(juce::ListBox::backgroundColourId, field);
            lb->setColour(juce::ListBox::outlineColourId, outline);
            lb->setColour(juce::ListBox::textColourId, txt);
        }
        if (auto* th = dynamic_cast<juce::TableHeaderComponent*>(c)) {
            th->setColour(juce::TableHeaderComponent::textColourId, txt);
            th->setColour(juce::TableHeaderComponent::backgroundColourId,
                          juce::Colour(light ? lightTab : panelTab));
            th->setColour(juce::TableHeaderComponent::outlineColourId,
                          outline);
            th->setColour(juce::TableHeaderComponent::highlightColourId,
                          juce::Colour(light ? lightPopupHighlight
                                             : popupHighlight));
        }
        if (auto* tv = dynamic_cast<juce::TreeView*>(c)) {
            tv->setColour(juce::TreeView::backgroundColourId, field);
            tv->setColour(juce::TreeView::linesColourId, outline);
            tv->setColour(juce::TreeView::dragAndDropIndicatorColourId,
                          juce::Colour(light ? lightFocusOutline
                                             : darkFocusOutline));
            tv->setColour(
                juce::TreeView::selectedItemBackgroundColourId,
                juce::Colour(light ? lightPopupHighlight
                                   : popupHighlight));
            tv->setColour(juce::TreeView::oddItemsColourId, field);
            tv->setColour(juce::TreeView::evenItemsColourId,
                          juce::Colour(light ? lightPanel : panelTab));
        }
        if (auto* sp = dynamic_cast<juce::SidePanel*>(c)) {
            sp->setColour(juce::SidePanel::backgroundColour,
                          juce::Colour(light ? lightPanel : panelDark));
            sp->setColour(juce::SidePanel::titleTextColour, txt);
            sp->setColour(juce::SidePanel::shadowBaseColour,
                          juce::Colours::black.withAlpha(0.4f));
            sp->setColour(juce::SidePanel::dismissButtonNormalColour,
                          txt.withAlpha(0.65f));
            sp->setColour(juce::SidePanel::dismissButtonOverColour, txt);
            sp->setColour(juce::SidePanel::dismissButtonDownColour,
                          juce::Colour(light ? lightFocusOutline
                                             : darkFocusOutline));
        }
        // Vong R: cung bang mau voi applySkin cho component da
        // ton tai trong cay.
        if (auto* pc = dynamic_cast<juce::PropertyComponent*>(c)) {
            pc->setColour(juce::PropertyComponent::backgroundColourId,
                          juce::Colour(light ? lightPanel : panelDark));
            pc->setColour(juce::PropertyComponent::labelTextColourId,
                          txt);
        }
        if (auto* ce = dynamic_cast<juce::CodeEditorComponent*>(c)) {
            ce->setColour(juce::CodeEditorComponent::backgroundColourId,
                          field);
            ce->setColour(juce::CodeEditorComponent::highlightColourId,
                          light ? juce::Colour(0xffbfe3f2)
                                : juce::Colour(0xff3a4147));
            ce->setColour(
                juce::CodeEditorComponent::defaultTextColourId, txt);
            ce->setColour(
                juce::CodeEditorComponent::lineNumberBackgroundId,
                juce::Colour(light ? lightTab : panelTab));
            ce->setColour(juce::CodeEditorComponent::lineNumberTextId,
                          txt);
        }
        if (auto* db = dynamic_cast<juce::DrawableButton*>(c)) {
            db->setColour(juce::DrawableButton::backgroundColourId,
                          panel);
            db->setColour(juce::DrawableButton::backgroundOnColourId,
                          light ? juce::Colour(lightButtonOn)
                                : juce::Colour(buttonSelected));
            db->setColour(juce::DrawableButton::textColourId, txt);
            db->setColour(juce::DrawableButton::textColourOnId,
                          light ? txt : juce::Colours::black);
        }
        if (auto* cs = dynamic_cast<juce::ColourSelector*>(c)) {
            cs->setColour(juce::ColourSelector::backgroundColourId,
                          juce::Colour(light ? lightPanel : panelDark));
            cs->setColour(juce::ColourSelector::labelTextColourId, txt);
        }
        // Vong S: cung bang mau voi applySkin cho component da
        // ton tai trong cay.
        // CI284: Toolbar trong cay doi mau that khi doi skin
        // (khoi chet (false?c:nullptr) cu khong bao gio chay),
        // cung mau CI281 voi applySkin.
        if (auto* tb = dynamic_cast<juce::Toolbar*>(c)) {
            tb->setColour(juce::Toolbar::backgroundColourId,
                          juce::Colour(light ? lightPanel
                                             : panelDark));
            tb->setColour(juce::Toolbar::separatorColourId,
                          txt.withAlpha(0.75f));
            tb->setColour(
                juce::Toolbar::buttonMouseOverBackgroundColourId,
                juce::Colour(light ? lightPopupHighlight
                                   : popupHighlight));
            tb->setColour(
                juce::Toolbar::buttonMouseDownBackgroundColourId,
                juce::Colour(light ? lightButtonOn
                                   : popupHighlight));
            tb->setColour(juce::Toolbar::labelTextColourId, txt);
            tb->setColour(juce::Toolbar::editingModeOutlineColourId,
                          juce::Colour(light ? 0xff1d5fa8
                                             : darkFocusOutline));
            tb->setColour(
                juce::Toolbar::customisationDialogBackgroundColourId,
                juce::Colour(light ? lightPanel : panelDark));
        }
        if (auto* km = dynamic_cast<
                juce::KeyMappingEditorComponent*>(c)) {
            km->setColour(
                juce::KeyMappingEditorComponent::backgroundColourId,
                juce::Colour(light ? lightPanel : panelDark));
            km->setColour(
                juce::KeyMappingEditorComponent::textColourId, txt);
        }
        if (auto* bp = dynamic_cast<
                juce::BooleanPropertyComponent*>(c)) {
            bp->setColour(
                juce::BooleanPropertyComponent::backgroundColourId,
                field);
            bp->setColour(
                juce::BooleanPropertyComponent::outlineColourId,
                outline);
        }
        if (auto* tp = dynamic_cast<
                juce::TextPropertyComponent*>(c)) {
            tp->setColour(
                juce::TextPropertyComponent::backgroundColourId,
                field);
            tp->setColour(
                juce::TextPropertyComponent::textColourId, txt);
            tp->setColour(
                juce::TextPropertyComponent::outlineColourId,
                outline);
        }
        if (auto* fs = dynamic_cast<
                juce::FileSearchPathListComponent*>(c)) {
            fs->setColour(
                juce::FileSearchPathListComponent::backgroundColourId,
                field);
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
    editor.setColour(juce::CaretComponent::caretColourId, txt);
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
    // Vong P: san genPx 11 trong editor cao 10 px bi cat doc;
    // kep theo chieu cao nhu nut/combo, khung thuong khong doi.
    editor.setFont(juce::FontOptions(
        "Segoe UI", clampFontToHeight(genPx, editor.getHeight()),
        juce::Font::bold));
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
