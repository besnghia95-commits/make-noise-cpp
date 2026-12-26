#include "UiTheme.h"

juce::Font SuiteLookAndFeel::getTextButtonFont(juce::TextButton&, int) {
    return juce::FontOptions("Segoe UI", 13.0f, juce::Font::plain);
}
juce::Font SuiteLookAndFeel::getComboBoxFont(juce::ComboBox&) {
    return juce::FontOptions("Segoe UI", 13.0f, juce::Font::plain);
}
juce::Font SuiteLookAndFeel::getLabelFont(juce::Label&) {
    return juce::FontOptions("Segoe UI", 12.0f, juce::Font::plain);
}
juce::Font SuiteLookAndFeel::getPopupMenuFont() {
    return juce::FontOptions("Segoe UI", 13.0f, juce::Font::plain);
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
        if (auto* l = dynamic_cast<juce::Label*>(c); l != nullptr && l != keepReadout)
            l->setColour(juce::Label::textColourId, txt);
        if (auto* b = dynamic_cast<juce::ComboBox*>(c)) {
            b->setColour(juce::ComboBox::backgroundColourId, field);
            b->setColour(juce::ComboBox::textColourId, txt);
            b->setColour(juce::ComboBox::arrowColourId, txt);
            b->setColour(juce::ComboBox::outlineColourId,
                         light ? juce::Colour(0xff8a939c) : juce::Colour(0xff11151a));
        }
        if (auto* e = dynamic_cast<juce::TextEditor*>(c)) {
            e->setColour(juce::TextEditor::backgroundColourId, field);
            e->setColour(juce::TextEditor::textColourId, txt);
            e->setColour(juce::TextEditor::outlineColourId,
                         light ? juce::Colour(0xff8a939c) : juce::Colour(0xff11151a));
            e->setColour(juce::TextEditor::highlightedTextColourId, txt);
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
} // namespace mn::ui
