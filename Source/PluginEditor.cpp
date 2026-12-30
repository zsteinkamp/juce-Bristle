#include "PluginEditor.h"

namespace
{
constexpr int listWidth = 164, margin = 14, knobW = 84, knobH = 92;
constexpr int editorWidth = margin * 3 + listWidth + knobW * 9;
constexpr int editorHeight = 706;

const juce::Colour background { 0xff000000 }, panel { 0xff141312 }, groove { 0xff2c2a28 }, text { 0xffe8e4de },
    dim { 0xff9a948b }, accent { 0xffe8a33d }, modulated { 0xff5fd0e0 };
const juce::Identifier effectiveId ("effective"); // on a dial: where modulation puts it, 0..1

juce::Font font (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
}
} // namespace

//==============================================================================
BristleLookAndFeel::BristleLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, dim);
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    setColour (juce::ComboBox::arrowColourId, dim);
    setColour (juce::PopupMenu::backgroundColourId, panel);
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::black);
    setColour (juce::TooltipWindow::backgroundColourId, groove);
    setColour (juce::TooltipWindow::textColourId, text);
    setColour (juce::TooltipWindow::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.4f));
    setColour (juce::TextEditor::focusedOutlineColourId, accent);
}

void BristleLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s)
{
    const auto area = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (3.0f);
    const float r = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 2.0f;
    const auto c = area.getCentre();
    const float angle = start + pos * (end - start);
    // Knobs that go both ways fill from zero.
    const float zero = s.getMinimum() < 0.0 && s.getMaximum() > 0.0 ? start + (float) s.valueToProportionOfLength (0.0) * (end - start) : start;
    auto arc = [&] (float from, float to, juce::Colour colour) {
        juce::Path p;
        p.addCentredArc (c.x, c.y, r, r, 0.0f, juce::jmin (from, to), juce::jmax (from, to), true);
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    arc (start, end, groove);
    if (std::abs (angle - zero) > 0.01f)
        arc (zero, angle, accent);
    if (const auto* effective = s.getProperties().getVarPointer (effectiveId))
    {
        const float to = start + (float) *effective * (end - start);
        arc (angle, to, modulated);
        g.setColour (modulated);
        g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (c.getPointOnCircumference (r, to)));
    }
    g.setColour (panel.brighter (s.isMouseOverOrDragging() ? 0.25f : 0.12f));
    g.fillEllipse (juce::Rectangle<float> (r * 1.5f, r * 1.5f).withCentre (c));
    g.setColour (text);
    g.drawLine ({ c.getPointOnCircumference (r * 0.35f, angle), c.getPointOnCircumference (r * 0.7f, angle) }, 2.5f);
}

void BristleLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle, juce::Slider& s)
{
    const auto area = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (0.0f, 2.0f);
    g.setColour (groove);
    g.fillRoundedRectangle (area, 3.0f);
    const float zero = area.getX() + (float) s.valueToProportionOfLength (juce::jmax (0.0, s.getMinimum())) * area.getWidth();
    g.setColour (accent.withAlpha (s.isEnabled() ? 0.8f : 0.2f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (zero, pos), area.getY(), juce::jmax (zero, pos) + 1.0f, area.getBottom()));
}

void BristleLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    const auto area = b.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = b.getToggleState();
    g.setColour (on ? accent : panel.brighter (over ? 0.25f : 0.12f));
    g.fillRoundedRectangle (area, 4.0f);
    g.setColour (on ? juce::Colours::black : text);
    g.setFont (font (12.0f));
    g.drawText (b.getButtonText(), area, juce::Justification::centred);
}

void BristleLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool)
{
    g.setColour (b.getToggleState() ? accent : panel.brighter (over ? 0.25f : 0.12f));
    g.fillRoundedRectangle (b.getLocalBounds().toFloat(), 4.0f);
}

juce::Font BristleLookAndFeel::getTextButtonFont (juce::TextButton&, int) { return font (12.0f); }

void BristleLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    g.setColour (panel.brighter (box.isMouseOver (true) ? 0.25f : 0.12f));
    g.fillRoundedRectangle (juce::Rectangle<int> (w, h).toFloat(), 4.0f);
    juce::Path arrow;
    const float x = (float) w - 13.0f, y = (float) h * 0.5f;
    arrow.addTriangle (x - 3.5f, y - 2.0f, x + 3.5f, y - 2.0f, x, y + 3.0f);
    g.setColour (dim);
    g.fillPath (arrow);
}

juce::Font BristleLookAndFeel::getComboBoxFont (juce::ComboBox&) { return font (12.0f); }
juce::Font BristleLookAndFeel::getPopupMenuFont() { return font (13.0f); }

juce::Label* BristleLookAndFeel::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (font (12.5f));
    return l;
}

//==============================================================================
ImpulseList::ImpulseList (BristleProcessor& p) : proc (p)
{
    juce::String category;
    const auto& all = factoryImpulses();
    for (size_t i = 0; i < all.size(); ++i)
    {
        if (category != all[i].category)
            rows.push_back ({ category = all[i].category, -1, {} });
        rows.push_back ({ all[i].name, (int) i, {} });
    }
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void ImpulseList::resized()
{
    int headingCount = 0;
    for (auto& r : rows)
        headingCount += r.index < 0;
    const float unit = (float) getHeight() / ((float) rows.size() + 0.35f * (float) headingCount);
    float y = 0.0f;
    for (auto& r : rows)
    {
        const float h = r.index < 0 ? unit * 1.35f : unit;
        r.area = juce::Rectangle<float> (0.0f, y, (float) getWidth(), h).toNearestInt();
        y += h;
    }
}

void ImpulseList::paint (juce::Graphics& g)
{
    const auto current = proc.getImpulse();
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const auto& r = rows[i];
        if (r.index < 0)
        {
            g.setColour (dim);
            g.setFont (font (10.0f, true));
            g.drawText (r.text, r.area.withTrimmedLeft (8).withTrimmedBottom (3), juce::Justification::bottomLeft);
            continue;
        }
        const bool selected = current != nullptr && current->factoryIndex == r.index;
        if (selected || (int) i == hovered)
        {
            g.setColour (selected ? accent : panel.brighter (0.1f));
            g.fillRoundedRectangle (r.area.toFloat().reduced (0.0f, 1.0f), 4.0f);
        }
        g.setColour (selected ? juce::Colours::black : text);
        g.setFont (font (13.0f));
        g.drawText (r.text, r.area.withTrimmedLeft (8), juce::Justification::centredLeft);
    }
}

int ImpulseList::rowAt (juce::Point<int> p) const
{
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].index >= 0 && rows[i].area.contains (p))
            return (int) i;
    return -1;
}

void ImpulseList::mouseMove (const juce::MouseEvent& e)
{
    if (const int r = rowAt (e.getPosition()); r != hovered)
    {
        hovered = r;
        repaint();
    }
}

void ImpulseList::mouseExit (const juce::MouseEvent&)
{
    hovered = -1;
    repaint();
}

void ImpulseList::mouseDown (const juce::MouseEvent& e)
{
    if (const int r = rowAt (e.getPosition()); r >= 0)
    {
        proc.loadFactory (rows[(size_t) r].index);
        proc.updateHostDisplay (juce::AudioProcessor::ChangeDetails().withNonParameterStateChanged (true));
        proc.audition();
    }
}

//==============================================================================
ImpulseView::ImpulseView (BristleProcessor& p) : proc (p)
{
    setTooltip ("The sound each impulse makes. Drop a file anywhere on this window, or click to choose one");
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void ImpulseView::mouseUp (const juce::MouseEvent& e)
{
    if (e.mouseWasClicked() && onBrowse)
        onBrowse();
}

void ImpulseView::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setColour (panel);
    g.fillRoundedRectangle (area, 6.0f);

    const auto imp = proc.getImpulse();
    if (imp != nullptr)
    {
        const auto wave = area.reduced (12.0f, 10.0f).withTrimmedTop (18.0f);
        const float mid = wave.getCentreY(), half = wave.getHeight() * 0.5f;
        juce::Path top, bottom;
        top.startNewSubPath (wave.getX(), mid);
        const int w = (int) wave.getWidth();
        std::vector<float> lows;
        for (int px = 0; px < w; ++px)
        {
            const int a = (int) ((juce::int64) imp->length * px / w);
            const int b = juce::jmin (imp->length, juce::jmax (a + 1, (int) ((juce::int64) imp->length * (px + 1) / w)));
            const auto range = juce::FloatVectorOperations::findMinAndMax (imp->data.data() + a, b - a);
            top.lineTo (wave.getX() + (float) px, mid - juce::jmax (0.0f, range.getEnd()) * half - 0.5f);
            lows.push_back (mid - juce::jmin (0.0f, range.getStart()) * half + 0.5f);
        }
        for (int px = w; --px >= 0;)
            top.lineTo (wave.getX() + (float) px, lows[(size_t) px]);
        top.closeSubPath();
        g.setColour (accent.withAlpha (0.85f));
        g.fillPath (top);

        const auto line = area.reduced (12.0f, 8.0f).withHeight (16.0f);
        g.setColour (text);
        g.setFont (font (13.0f, true));
        g.drawText (imp->name, line, juce::Justification::topLeft);
        g.setColour (message.isNotEmpty() ? accent : dim);
        g.setFont (font (12.0f));
        g.drawText (message.isNotEmpty() ? message : juce::String ("Drop your own sound here, or click to choose one"), line, juce::Justification::topRight);
    }

    if (dragging)
    {
        g.setColour (background.withAlpha (0.75f));
        g.fillRoundedRectangle (area, 6.0f);
        g.setColour (accent);
        g.drawRoundedRectangle (area.reduced (1.5f), 6.0f, 3.0f);
        g.setFont (font (18.0f, true));
        g.drawText ("Drop to use this sound", area, juce::Justification::centred);
    }
}

//==============================================================================
CloudView::CloudView (BristleProcessor& p) : proc (p)
{
    setTooltip ("The last stroke. Each dot is an impulse: left to right in time, up and down from left to right, bigger when nearer. Click to play");
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void CloudView::mouseDown (const juce::MouseEvent&) { proc.audition(); }

void CloudView::refresh()
{
    const int before = stroke.number;
    proc.copyStroke (stroke);
    ageMs = proc.strokeAgeMs;
    const bool nowSettled = stroke.dots.empty() || ageMs > 3000.0f;
    if (stroke.number != before || ! settled)
        repaint();
    settled = nowSettled;
}

void CloudView::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setColour (panel);
    g.fillRoundedRectangle (area, 6.0f);
    const auto plot = area.reduced (14.0f, 12.0f).withTrimmedBottom (12.0f);

    g.setFont (font (11.0f));
    if (stroke.dots.empty())
    {
        g.setColour (dim);
        g.setFont (font (14.0f));
        g.drawText ("Play a note, or click here, to see the stroke", area, juce::Justification::centred);
        return;
    }

    float from = 0.0f, to = 10.0f;
    for (auto& d : stroke.dots)
    {
        from = juce::jmin (from, d.ms);
        to = juce::jmax (to, d.ms);
    }
    auto xOf = [&] (float ms) { return plot.getX() + (ms - from) / (to - from) * plot.getWidth(); };

    g.setColour (groove);
    g.fillRect (plot.getX(), plot.getCentreY(), plot.getWidth(), 1.0f);
    g.setColour (dim);
    g.fillRect (xOf (0.0f), plot.getY(), 1.0f, plot.getHeight());
    const auto labels = area.reduced (14.0f, 6.0f);
    g.drawText ("L", labels, juce::Justification::topRight);
    g.drawText ("R", labels.withTrimmedBottom (14.0f), juce::Justification::bottomRight);
    g.drawText ("note", juce::Rectangle<float> (60.0f, 13.0f).withPosition (juce::jlimit (labels.getX(), labels.getRight() - 120.0f, xOf (0.0f)), labels.getBottom() - 11.0f),
                juce::Justification::topLeft);
    g.drawText ("+" + juce::String (juce::roundToInt (to)) + " ms", labels, juce::Justification::bottomRight);

    for (auto& d : stroke.dots)
    {
        const float near = juce::jlimit (0.15f, 1.0f, 0.75f / d.distance);
        const float since = ageMs - d.ms;
        const float flash = since < 0.0f ? 0.0f : std::exp (-since / 180.0f);
        const float size = 2.0f + near * 4.0f + flash * 3.0f;
        const auto c = juce::Point<float> (xOf (d.ms), plot.getCentreY() + d.pan * plot.getHeight() * 0.48f);
        g.setColour (accent.interpolatedWith (juce::Colours::white, flash * 0.7f).withAlpha (since < 0.0f ? 0.12f : juce::jmin (1.0f, 0.2f + near * 0.5f + flash)));
        g.fillEllipse (juce::Rectangle<float> (size, size).withCentre (c));
    }
}

//==============================================================================
BristleEditor::BristleEditor (BristleProcessor& p)
    : AudioProcessorEditor (p), proc (p), list (p), impulseView (p), cloud (p), about (*p.updates)
{
    setLookAndFeel (&look);
    addAndMakeVisible (list);
    addAndMakeVisible (impulseView);
    addAndMakeVisible (cloud);
    impulseView.onBrowse = [this] { browse(); };

    for (size_t k = 0; k < numKnobs; ++k)
    {
        const auto& info = knobInfo()[k];
        auto& s = knobs[k];
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, knobW - 8, 17);
        s.setTooltip (info.help);
        addAndMakeVisible (s);
        sliderAttachments.push_back (std::make_unique<APVTS::SliderAttachment> (proc.apvts, info.id, s));
        s.setDoubleClickReturnValue (true, info.initial);
        names[k].setText (info.name, juce::dontSendNotification);
        names[k].setFont (font (12.0f));
        names[k].setJustificationType (juce::Justification::centred);
        addAndMakeVisible (names[k]);
    }

    lookAhead.setTooltip ("Lets impulses land before the note, for sequenced parts. Adds 100 ms, which your DAW hides on playback, so turn it off to play live");
    addAndMakeVisible (lookAhead);
    lookAheadAttachment = std::make_unique<APVTS::ButtonAttachment> (proc.apvts, ParamIds::lookAhead, lookAhead);

    juce::StringArray targets;
    for (auto& info : knobInfo())
        targets.add (info.name);
    for (int i = 0; i < numModSlots; ++i)
    {
        auto& m = mods[(size_t) i];
        const auto sources = modSourceNames();
        for (int k = 0; k < sources.size(); ++k)
        {
            if (k == msSlide)
                m.source.addSectionHeading ("MPE, per finger");
            m.source.addItem (sources[k], k + 1);
        }
        m.target.addItemList (targets, 1);
        m.source.setTooltip ("What does the modulating. On an MPE controller, Velocity and Pressure are per finger too");
        m.target.setTooltip ("The knob it moves. Tune, Pan, Distance, Low-pass, Reverb and Level follow while a note sounds; the rest are read when it starts");
        m.amount.setSliderStyle (juce::Slider::LinearHorizontal);
        m.amount.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 18);
        m.amount.setTooltip ("How far it moves the knob. 100% is the knob's full travel");
        addAndMakeVisible (m.source);
        addAndMakeVisible (m.target);
        addAndMakeVisible (m.amount);
        m.sourceAttachment = std::make_unique<APVTS::ComboBoxAttachment> (proc.apvts, modId (i, "source"), m.source);
        m.targetAttachment = std::make_unique<APVTS::ComboBoxAttachment> (proc.apvts, modId (i, "target"), m.target);
        sliderAttachments.push_back (std::make_unique<APVTS::SliderAttachment> (proc.apvts, modId (i, "amount"), m.amount));
        m.amount.setDoubleClickReturnValue (true, 0.0);
    }

    struct Info
    {
        const char *id, *name, *help;
    };
    static constexpr Info info[numKeySettings] {
        { ParamIds::modKeys, "Mod Keys Below", "Notes below this one make no sound. The two octaves under it set the Mod Keys source instead, low to high" },
        { ParamIds::bendRange, "Bend Range", "How far the pitch wheel bends every note" },
        { ParamIds::glideRange, "Glide Range", "MPE: how far one finger can bend its own note. Match your controller, usually 48" },
    };
    for (size_t i = 0; i < numKeySettings; ++i)
    {
        auto& k = keySettings[i];
        k.slider.setSliderStyle (juce::Slider::LinearHorizontal);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 18);
        k.slider.setTooltip (info[i].help);
        addAndMakeVisible (k.slider);
        sliderAttachments.push_back (std::make_unique<APVTS::SliderAttachment> (proc.apvts, info[i].id, k.slider));
        auto* param = proc.apvts.getParameter (info[i].id);
        k.slider.setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
        k.name.setText (info[i].name, juce::dontSendNotification);
        k.name.setFont (font (12.0f));
        addAndMakeVisible (k.name);
    }

    aboutButton.onClick = [this] { about.open(); };
    addAndMakeVisible (aboutButton);
    addChildComponent (about);
    if (proc.updates->getStatus() == UpdateCheck::Status::idle)
        proc.updates->start(); // once per session; opening About checks again

    sendLookAndFeelChange(); // the sliders built their value boxes before they had this look
    setSize (editorWidth, editorHeight);
    startTimerHz (30);
}

BristleEditor::~BristleEditor() { setLookAndFeel (nullptr); }

void BristleEditor::resized()
{
    auto area = getLocalBounds().reduced (margin);
    about.setBounds (getLocalBounds());
    auto side = area.removeFromLeft (listWidth);
    aboutButton.setBounds (side.removeFromBottom (24));
    side.removeFromBottom (10);
    list.setBounds (side);
    area.removeFromLeft (margin);

    impulseView.setBounds (area.removeFromTop (100));
    area.removeFromTop (10);
    auto bottom = area.removeFromBottom (2 * (18 + knobH + 7) + 22 + numModSlots / 2 * 31 + 3 + 22 + 24);
    area.removeFromBottom (6);
    cloud.setBounds (area);

    headings.clear();
    auto place = [this] (int k, juce::Rectangle<int> cell) {
        names[(size_t) k].setBounds (cell.removeFromTop (15));
        knobs[(size_t) k].setBounds (cell.reduced (4, 0));
    };
    auto row = [&] (int first, int split, int last, const char* left, const char* right) {
        auto titles = bottom.removeFromTop (18);
        headings.push_back ({ left, titles.removeFromLeft (split * knobW) });
        headings.push_back ({ right, titles });
        auto cells = bottom.removeFromTop (knobH);
        for (int k = first; k <= last; ++k)
            place (k, cells.removeFromLeft (knobW));
        bottom.removeFromTop (7);
        return cells;
    };
    row (kCount, 5, kLength, "TIMING", "IMPULSE");
    lookAhead.setBounds (row (kPan, 7, kLevel, "SPACE", "OUTPUT").withSizeKeepingCentre (knobW - 6, 24));

    headings.push_back ({ "MODULATION", bottom.removeFromTop (18) });
    bottom.removeFromTop (4);
    for (int i = 0; i < numModSlots; ++i)
    {
        auto cell = bottom.withHeight (24).translated (0, (i / 2) * 31);
        cell = i % 2 == 0 ? cell.removeFromLeft (cell.getWidth() / 2 - 8) : cell.removeFromRight (cell.getWidth() / 2 - 8);
        auto& m = mods[(size_t) i];
        m.source.setBounds (cell.removeFromLeft (100));
        cell.removeFromLeft (6);
        m.target.setBounds (cell.removeFromLeft (100));
        cell.removeFromLeft (6);
        m.amount.setBounds (cell);
    }
    bottom.removeFromTop (numModSlots / 2 * 31 + 3);
    headings.push_back ({ "KEYS", bottom.removeFromTop (18) });
    bottom.removeFromTop (4);
    const int widths[numKeySettings] { 266, 236, 238 };
    for (size_t i = 0; i < numKeySettings; ++i)
    {
        auto cell = bottom.removeFromLeft (widths[i]).withHeight (24);
        keySettings[i].name.setBounds (cell.removeFromLeft (i == 0 ? 104 : 78));
        keySettings[i].slider.setBounds (cell);
        bottom.removeFromLeft (8);
    }
}

void BristleEditor::paint (juce::Graphics& g)
{
    g.fillAll (background);
    g.setColour (accent);
    g.setFont (font (10.0f, true));
    for (auto& h : headings)
        g.drawText (h.text, h.area.withTrimmedLeft (8), juce::Justification::centredLeft);
}

void BristleEditor::timerCallback()
{
    if (const int v = proc.impulseVersion; v != seenImpulse)
    {
        seenImpulse = v;
        impulseView.message.clear();
        impulseView.repaint();
        list.repaint();
    }
    cloud.refresh();
    showModulation();
    const bool newer = proc.updates->getStatus() == UpdateCheck::Status::available;
    aboutButton.setButtonText (newer ? "Update available" : "About");
    aboutButton.setToggleState (newer, juce::dontSendNotification);
    if (about.isVisible())
        about.refresh();
    // Nothing can land early without look-ahead.
    knobs[kEarly].setAlpha (lookAhead.getToggleState() ? 1.0f : 0.4f);
    names[kEarly].setAlpha (lookAhead.getToggleState() ? 1.0f : 0.4f);
    for (auto& m : mods)
    {
        const bool on = m.source.getSelectedItemIndex() > 0;
        m.target.setAlpha (on ? 1.0f : 0.4f);
        m.amount.setAlpha (on ? 1.0f : 0.4f);
    }
}

// Marks where modulation has put each dial, and shows that value under it. With
// the mouse on a dial, the number is the one you set.
void BristleEditor::showModulation()
{
    std::array<float, numKnobs> at {};
    const bool played = proc.effectiveKnobs (at);
    for (size_t k = 0; k < numKnobs; ++k)
    {
        auto& s = knobs[k];
        const bool apart = played && std::abs (at[k] - (float) s.valueToProportionOfLength (s.getValue())) > 0.004f;
        const auto* before = s.getProperties().getVarPointer (effectiveId);
        if (apart ? before == nullptr || std::abs ((float) *before - at[k]) > 0.001f : before != nullptr)
        {
            if (apart)
                s.getProperties().set (effectiveId, at[k]);
            else
                s.getProperties().remove (effectiveId);
            s.repaint();
        }
        for (auto* child : s.getChildren())
            if (auto* number = dynamic_cast<juce::Label*> (child); number != nullptr && ! number->isBeingEdited())
            {
                const bool showIt = apart && ! s.isMouseOverOrDragging (true);
                number->setColour (juce::Label::textColourId, showIt ? modulated : text);
                number->setText (s.getTextFromValue (showIt ? s.proportionOfLengthToValue (at[k]) : s.getValue()), juce::dontSendNotification);
            }
    }
}

void BristleEditor::load (const juce::File& file)
{
    if (proc.loadFile (file))
        proc.audition();
    else
    {
        impulseView.message = "Couldn't read " + file.getFileName();
        impulseView.repaint();
    }
}

void BristleEditor::browse()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a sound", juce::File(), proc.getFormatManager().getWildcardForAllFormats());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& c) {
        if (const auto f = c.getResult(); f.existsAsFile())
            load (f);
    });
}

bool BristleEditor::isInterestedInFileDrag (const juce::StringArray& files) { return files.size() > 0; }

void BristleEditor::fileDragEnter (const juce::StringArray&, int, int)
{
    impulseView.dragging = true;
    impulseView.repaint();
}

void BristleEditor::fileDragExit (const juce::StringArray&)
{
    impulseView.dragging = false;
    impulseView.repaint();
}

void BristleEditor::filesDropped (const juce::StringArray& files, int, int)
{
    impulseView.dragging = false;
    impulseView.repaint();
    load (juce::File (files[0]));
}
