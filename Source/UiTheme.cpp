#include "UiTheme.h"

SuiteLookAndFeel::SuiteLookAndFeel() {
    setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff2a2f33));
    setColour(juce::PopupMenu::textColourId, juce::Colours::white);
    setColour(juce::PopupMenu::highlightedBackgroundColourId,
              juce::Colour(0xff4a5560));
    setColour(juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour(juce::AlertWindow::backgroundColourId, juce::Colour(0xff202326));
    setColour(juce::AlertWindow::textColourId, juce::Colours::white);
    setColour(juce::AlertWindow::outlineColourId, juce::Colour(0xff11151a));
    setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff282d31));
    setColour(juce::TextEditor::textColourId, juce::Colours::white);
    setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff282d31));
    setColour(juce::ComboBox::textColourId, juce::Colours::white);
    setColour(juce::ComboBox::arrowColourId, juce::Colours::white);
    setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff9aa3ab));
    setColour(juce::Label::textColourId, juce::Colours::white);
    setColour(juce::ToggleButton::textColourId, juce::Colours::white);
    setColour(juce::ToggleButton::tickColourId, juce::Colours::white);
}

juce::Font SuiteLookAndFeel::getTextButtonFont(juce::TextButton& b, int) {
    return juce::FontOptions("Segoe UI", b.getWidth() < 76 ? 12.5f : 15.0f,
                             juce::Font::plain);
}
juce::Font SuiteLookAndFeel::getComboBoxFont(juce::ComboBox& b) {
    return juce::FontOptions("Segoe UI", b.getWidth() < 92 ? 13.0f : 15.0f,
                             juce::Font::plain);
}
juce::Font SuiteLookAndFeel::getLabelFont(juce::Label&) {
    return juce::FontOptions("Segoe UI", 14.0f, juce::Font::bold);
}
juce::Font SuiteLookAndFeel::getPopupMenuFont() {
    return juce::FontOptions("Segoe UI", 15.0f, juce::Font::plain);
}
void SuiteLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& b,
                                            const juce::Colour& bg, bool over, bool down) {
    auto c = b.getToggleState() ? juce::Colour(mn::ui::buttonSelected) : bg;
    if (down) c = c.darker(0.25f);
    else if (over) c = c.brighter(0.12f); // hover sang nhu anh ho so Suite
    g.setColour(c);
    g.fillRoundedRectangle(b.getLocalBounds().toFloat().reduced(0.5f), 3.0f);
    g.setColour(juce::Colour(0xff11151a));
    g.drawRoundedRectangle(b.getLocalBounds().toFloat().reduced(0.5f), 3.0f, 1.0f);
}
void SuiteLookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int w, int h) {
    g.fillAll(juce::Colour(0xff2a2f33));
    g.setColour(juce::Colour(0xff11151a));
    g.drawRect(0, 0, w, h, 1);
}
void SuiteLookAndFeel::drawComboBox(juce::Graphics& g, int w, int h, bool,
                                    int bx, int by, int bw, int bh,
                                    juce::ComboBox& box) {
    auto r = juce::Rectangle<float>(0.5f, 0.5f, (float)w - 1, (float)h - 1);
    g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle(r, 3.0f);
    g.setColour(box.findColour(juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle(r, 3.0f, 1.2f);
    juce::Path arrow;
    auto cx = (float)bx + (float)bw * 0.5f, cy = (float)by + (float)bh * 0.5f;
    arrow.addTriangle(cx - 6, cy - 3, cx + 6, cy - 3, cx, cy + 5);
    g.setColour(box.findColour(juce::ComboBox::arrowColourId));
    g.fillPath(arrow);
}
#include <functional>
namespace mn::ui {
void applySkinToTree(juce::Component& root, bool light, juce::Component* keepReadout) {
    const auto panel = light ? juce::Colour(lightButton) : juce::Colour(buttonGrey);
    const auto field = light ? juce::Colour(lightField) : juce::Colour(0xff282d31);
    const auto txt = light ? juce::Colour(lightText) : juce::Colours::white;
    std::function<void(juce::Component*)> walk = [&](juce::Component* c) {
        if (auto* b = dynamic_cast<juce::TextButton*>(c)) {
            b->setColour(juce::TextButton::buttonColourId, panel);
            b->setColour(juce::TextButton::buttonOnColourId,
                         light ? juce::Colour(0xffcfd8e3) : juce::Colour(buttonSelected));
            b->setColour(juce::TextButton::textColourOffId, txt);
            b->setColour(juce::TextButton::textColourOnId, txt);
        }
        if (auto* t = dynamic_cast<juce::ToggleButton*>(c)) {
            t->setColour(juce::ToggleButton::textColourId, txt);
            t->setColour(juce::ToggleButton::tickColourId, txt);
            t->setColour(juce::ToggleButton::tickDisabledColourId,
                         txt.withAlpha(0.45f));
        }
        if (auto* l = dynamic_cast<juce::Label*>(c); l != nullptr && l != keepReadout) {
            l->setColour(juce::Label::textColourId, txt);
            if (l->getFont().getHeight() < 14.0f)
                l->setFont(juce::FontOptions("Segoe UI", 14.0f, juce::Font::bold));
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
    const auto field = light ? juce::Colour(lightField) : juce::Colour(0xff282d31);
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
        light ? juce::Colour(0xff5b6670) : juce::Colours::grey);
    editor.setVisible(true);
    editor.repaint();
}
} // namespace mn::ui
