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
