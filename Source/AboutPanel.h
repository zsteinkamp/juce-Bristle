#pragma once

#include "UpdateCheck.h"

#include <juce_gui_basics/juce_gui_basics.h>

// The "About" window from the Max for Live devices, drawn over the plug-in's own
// window so it can't get lost behind the DAW. Click outside it to close.
class AboutPanel : public juce::Component
{
public:
    explicit AboutPanel (UpdateCheck&);
    ~AboutPanel() override;
    void open(); // shows it and checks for updates
    void refresh(); // call regularly while it's visible
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    class LookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
        juce::Font getTextButtonFont (juce::TextButton&, int) override;
    };
    juce::Rectangle<int> card() const;
    UpdateCheck& updates;
    UpdateCheck::Status shown = UpdateCheck::Status::idle;
    LookAndFeel look;
    std::unique_ptr<juce::Drawable> portrait;
    juce::Image knobblerPhoto;
    juce::TextButton homeButton, knobblerButton { "Check out Knobbler" }, contributeButton { "Contribute <3" };
    juce::HyperlinkButton emailLink { "zack@steinkamp.us", juce::URL ("mailto:zack@steinkamp.us") };
    juce::ShapeButton closeButton { "Close", {}, {}, {} };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AboutPanel)
};
