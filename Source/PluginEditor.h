#pragma once

#include "AboutPanel.h"
#include "PluginProcessor.h"

#include <juce_audio_utils/juce_audio_utils.h>

class BristleLookAndFeel : public juce::LookAndFeel_V4
{
public:
    BristleLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
};

// The built-in impulses, grouped. Clicking one loads it and plays it.
class ImpulseList : public juce::Component
{
public:
    explicit ImpulseList (BristleProcessor&);
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    struct Row
    {
        juce::String text;
        int index; // -1 = heading
        juce::Rectangle<int> area;
    };
    void resized() override;
    int rowAt (juce::Point<int>) const;
    BristleProcessor& proc;
    std::vector<Row> rows;
    int hovered = -1;
};

// The current impulse. Click to browse; files can be dropped anywhere on the window.
class ImpulseView : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit ImpulseView (BristleProcessor&);
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    std::function<void()> onBrowse;
    bool dragging = false;
    juce::String message;

private:
    BristleProcessor& proc;
};

// The last stroke: every dot is an impulse, left to right in time, up and down
// from left ear to right ear, and bigger the nearer it is.
class CloudView : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit CloudView (BristleProcessor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void refresh();

private:
    BristleProcessor& proc;
    BristleProcessor::Stroke stroke;
    float ageMs = 0.0f;
    bool settled = true;
};

class BristleEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit BristleEditor (BristleProcessor&);
    ~BristleEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    void timerCallback() override;
    void load (const juce::File&);
    void browse();

    using APVTS = juce::AudioProcessorValueTreeState;
    BristleProcessor& proc;
    BristleLookAndFeel look;
    ImpulseList list;
    ImpulseView impulseView;
    CloudView cloud;
    std::array<juce::Slider, numKnobs> knobs;
    std::array<juce::Label, numKnobs> names;
    juce::ToggleButton lookAhead { "Look-ahead" };
    std::unique_ptr<APVTS::ButtonAttachment> lookAheadAttachment;
    struct ModRow
    {
        juce::ComboBox source, target;
        juce::Slider amount;
        std::unique_ptr<APVTS::ComboBoxAttachment> sourceAttachment, targetAttachment;
    };
    std::array<ModRow, numModSlots> mods;
    struct KeySetting
    {
        juce::Slider slider;
        juce::Label name;
    };
    static constexpr size_t numKeySettings = 3;
    std::array<KeySetting, numKeySettings> keySettings; // Mod Keys Below, Bend Range, Glide Range
    // After every slider: an attachment must be destroyed before the slider it's on.
    std::vector<std::unique_ptr<APVTS::SliderAttachment>> sliderAttachments;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TextButton aboutButton { "About" };
    AboutPanel about;
    juce::TooltipWindow tooltips { this, 700 };
    void showModulation();
    int seenImpulse = -1;
    struct Heading
    {
        juce::String text;
        juce::Rectangle<int> area;
    };
    std::vector<Heading> headings;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BristleEditor)
};
