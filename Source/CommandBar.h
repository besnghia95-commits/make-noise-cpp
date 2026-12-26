#pragma once
#include <JuceHeader.h>
// Command Bar 10 nut chuan Suite, tach khoi MainComponent (run98).
// MainComponent chi gan onClick; bo cuc/ten/tooltip/skin nam tai day.
namespace mn::ui {
class CommandBar final : public juce::Component {
public:
    CommandBar();
    void resized() override;
    void applySkin(bool light);
    juce::TextButton buttons[10];
private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CommandBar)
};
} // namespace mn::ui
