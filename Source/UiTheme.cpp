#include "UiTheme.h"

SuiteLookAndFeel::SuiteLookAndFeel() {
    setColour(juce::PopupMenu::backgroundColourId, juce::Colour(mn::ui::popupDark));
    setColour(juce::PopupMenu::textColourId, juce::Colours::white);
    setColour(juce::PopupMenu::highlightedBackgroundColourId,
              juce::Colour(mn::ui::popupHighlight));
    setColour(juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour(juce::AlertWindow::backgroundColourId, juce::Colour(0xff202326));
    setColour(juce::AlertWindow::textColourId, juce::Colours::white);
    setColour(juce::AlertWindow::outlineColourId, juce::Colour(0xff11151a));
    setColour(juce::TextEditor::backgroundColourId, juce::Colour(mn::ui::darkField));
    setColour(juce::TextEditor::textColourId, juce::Colours::white);
    setColour(juce::ComboBox::backgroundColourId, juce::Colour(mn::ui::darkField));
    setColour(juce::ComboBox::textColourId, juce::Colours::white);
    setColour(juce::ComboBox::arrowColourId, juce::Colours::white);
    setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff9aa3ab));
    setColour(juce::Label::textColourId, juce::Colours::white);
    setColour(juce::ToggleButton::textColourId, juce::Colours::white);
    setColour(juce::ToggleButton::tickColourId, juce::Colours::white);
}

juce::Font SuiteLookAndFeel::getTextButtonFont(juce::TextButton& b, int height) {
    // O thap (2 hang CommandBar/DPI) cung phai nho font, khong chi hep:
    // truoc day tham so height bi bo, font 15 trong o cao 18 px bi cat.
    const int h = height > 0 ? height : b.getHeight();
    const float px = (b.getWidth() < mn::ui::buttonTinyWidthPx || (h > 0 && h < 20))
                         ? mn::ui::fontButtonTinyPx
                     : (b.getWidth() < mn::ui::buttonNarrowWidthPx || (h > 0 && h < 26))
                         ? mn::ui::fontButtonNarrowPx
                         : mn::ui::fontButtonPx;
    return juce::FontOptions("Segoe UI", px, juce::Font::plain);
}
juce::Font SuiteLookAndFeel::getComboBoxFont(juce::ComboBox& b) {
    return juce::FontOptions("Segoe UI", b.getWidth() < mn::ui::comboNarrowWidthPx ? mn::ui::fontComboNarrowPx : mn::ui::fontComboPx,
                             juce::Font::plain);
}
juce::Font SuiteLookAndFeel::getLabelFont(juce::Label& l) {
    const float px = (l.getHeight() > 0 && l.getHeight() < 18)
                         ? mn::ui::fontLabelSmallPx : mn::ui::fontLabelPx;
    return juce::FontOptions("Segoe UI", px, juce::Font::bold);
}
juce::Font SuiteLookAndFeel::getPopupMenuFont() {
    return juce::FontOptions("Segoe UI", mn::ui::fontMenuPx, juce::Font::plain);
}
void SuiteLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& b,
                                            const juce::Colour& bg, bool over, bool down) {
    // JUCE da chon buttonColourId/buttonOnColourId theo toggle, khong
    // ep xam. Hover/down qua ham gioi han tuong phan (vong F): buoc
    // co dinh cu lam chu trang hover con 3,61:1, chu den down 3,0:1.
    const auto text = b.findColour(b.getToggleState()
                                       ? juce::TextButton::textColourOnId
                                       : juce::TextButton::textColourOffId);
    auto c = mn::ui::buttonStateBackground(bg, text, over, down, b.isEnabled());
    g.setColour(c);
    g.fillRoundedRectangle(b.getLocalBounds().toFloat().reduced(0.5f), 3.0f);
    g.setColour(juce::Colour(0xff11151a));
    g.drawRoundedRectangle(b.getLocalBounds().toFloat().reduced(0.5f), 3.0f, 1.0f);
}
void SuiteLookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int w, int h) {
    g.fillAll(juce::Colour(mn::ui::popupDark));
    g.setColour(juce::Colour(0xff11151a));
    if (w > 0 && h > 0) g.drawRect(0, 0, w, h, 1);
}
void SuiteLookAndFeel::drawComboBox(juce::Graphics& g, int w, int h, bool,
                                    int bx, int by, int bw, int bh,
                                    juce::ComboBox& box) {
    auto r = juce::Rectangle<float>(0.5f, 0.5f,
                                    (float)juce::jmax(0, w - 1),
                                    (float)juce::jmax(0, h - 1));
    g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle(r, 3.0f);
    g.setColour(box.findColour(juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle(r, 3.0f, 1.2f);
    juce::Path arrow;
    auto cx = (float)bx + (float)bw * 0.5f, cy = (float)by + (float)bh * 0.5f;
    // Mui ten co theo o that: co dinh 12x8 tran khoi combo hep/thap.
    const float aw = juce::jlimit(0.0f, 6.0f, (float)bw * 0.30f);
    const float ah = juce::jlimit(0.0f, 4.0f, (float)bh * 0.22f);
    arrow.addTriangle(cx - aw, cy - ah, cx + aw, cy - ah, cx, cy + ah * 1.25f);
    g.setColour(box.findColour(juce::ComboBox::arrowColourId));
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
    g.drawFittedText(b.getButtonText(),
                     b.getLocalBounds().reduced(b.getWidth() < 56 ? 2 : 4, 1),
                     juce::Justification::centred,
                     b.getHeight() < 30 ? 1 : 2, 0.75f);
}
#include <functional>
#include <cmath>
namespace mn::ui {
namespace {
double relLuminance(juce::Colour c) {
    auto lin = [](double v) {
        v /= 255.0;
        return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * lin(c.getRed()) + 0.7152 * lin(c.getGreen())
         + 0.0722 * lin(c.getBlue());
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
juce::Colour buttonStateBackground(juce::Colour bg, juce::Colour text,
                                   bool over, bool down, bool enabled) {
    if (!over && !down) return bg;
    const auto effective = text.withMultipliedAlpha(enabled ? 1.0f : 0.9f);
    if (down) {
        for (float amount = 0.25f; amount >= 0.0f; amount -= 0.01f) {
            const auto c = bg.darker(amount);
            if (contrastRatio(effective, c) >= 4.5) return c;
        }
        return bg;
    }
    for (float amount = 0.12f; amount >= 0.0f; amount -= 0.01f) {
        const auto c = bg.brighter(amount);
        if (contrastRatio(effective, c) >= 4.5) return c;
    }
    return bg;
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
    return ok;
}
void applySkinToTree(juce::Component& root, bool light, juce::Component* keepReadout) {
    const auto panel = light ? juce::Colour(lightButton) : juce::Colour(buttonGrey);
    const auto field = light ? juce::Colour(lightField) : juce::Colour(mn::ui::darkField);
    const auto txt = light ? juce::Colour(lightText) : juce::Colours::white;
    std::function<void(juce::Component*)> walk = [&](juce::Component* c) {
        if (auto* b = dynamic_cast<juce::TextButton*>(c)) {
            b->setColour(juce::TextButton::buttonColourId, panel);
            b->setColour(juce::TextButton::buttonOnColourId,
                         light ? juce::Colour(lightButtonOn) : juce::Colour(buttonSelected));
            b->setColour(juce::TextButton::textColourOffId, txt);
            b->setColour(juce::TextButton::textColourOnId, light ? txt : juce::Colours::black);
        }
        if (auto* t = dynamic_cast<juce::ToggleButton*>(c)) {
            t->setColour(juce::ToggleButton::textColourId, txt);
            t->setColour(juce::ToggleButton::tickColourId, txt);
            t->setColour(juce::ToggleButton::tickDisabledColourId,
                         txt.withAlpha(0.65f));
        }
        if (auto* l = dynamic_cast<juce::Label*>(c); l != nullptr && l != keepReadout) {
            l->setColour(juce::Label::textColourId, txt);
            // Nhan thap (<18 px) khong ep font 14 gay cat chu.
            const float want = (l->getHeight() > 0 && l->getHeight() < 18)
                                   ? fontLabelSmallPx : fontLabelPx;
            if (l->getFont().getHeight() < want)
                l->setFont(juce::FontOptions("Segoe UI", want, juce::Font::bold));
        }
        if (auto* b = dynamic_cast<juce::ComboBox*>(c)) {
            b->setColour(juce::ComboBox::backgroundColourId, field);
            b->setColour(juce::ComboBox::textColourId, txt);
            b->setColour(juce::ComboBox::arrowColourId, txt);
            b->setColour(juce::ComboBox::outlineColourId,
                         light ? juce::Colour(0xff5b6670) : juce::Colour(0xff9aa3ab));
            b->setTextWhenNothingSelected(
                juce::String::fromUTF8("Chưa có lựa chọn"));
        }
        if (auto* e = dynamic_cast<juce::TextEditor*>(c)) {
            e->setColour(juce::TextEditor::backgroundColourId, field);
            e->setColour(juce::TextEditor::textColourId, txt);
            e->setColour(juce::TextEditor::outlineColourId,
                         light ? juce::Colour(0xff8a939c) : juce::Colour(0xff11151a));
            e->setColour(juce::TextEditor::highlightedTextColourId, txt);
            // JUCE: setColour(textColourId) khong doi mau chu DA co san
            // trong editor (chu trang skin Toi giu nguyen tren nen trang
            // skin Sang). Phai to lai toan bo chu hien co.
            e->applyColourToAllText(txt);
            e->setFont(juce::FontOptions("Segoe UI", 15.0f, juce::Font::plain));
        }
        if (auto* s = dynamic_cast<juce::Slider*>(c)) {
            s->setColour(juce::Slider::textBoxTextColourId, txt);
            s->setColour(juce::Slider::textBoxBackgroundColourId, field);
            s->setColour(juce::Slider::trackColourId,
                         light ? juce::Colour(0xff2e6da4) : juce::Colour(dataGreen));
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
    editor.setFont(juce::FontOptions("Segoe UI", 14.0f, juce::Font::bold));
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
