#include "AboutPanel.h"

#include <BinaryData.h>

namespace
{
// Colours and positions come from the devices' about window.
constexpr int cardWidth = 500, cardHeight = 537;
const juce::Colour background { 0xff363636 }, column { 0xff2a2a2a }, text { 0xffd8d8d8 }, buttonText { 0xffb5b5b5 },
    orange { 0xffffad56 }, teal { 0xff03c3d5 };

void drawText (juce::Graphics& g, const juce::String& s, juce::Rectangle<int> r, float size, juce::Colour c,
               juce::Justification j = juce::Justification::topLeft, bool bold = false)
{
    g.setColour (c);
    g.setFont (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
    g.drawFittedText (s, r, j, 6, 1.0f);
}
} // namespace

void AboutPanel::LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool highlighted, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool lit = b.getToggleState();
    g.setColour (down ? teal : lit ? orange.brighter (highlighted ? 0.2f : 0.0f) : highlighted ? column.brighter (0.1f) : column);
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (lit ? orange : teal);
    g.drawRoundedRectangle (r, 3.0f, 1.0f);
}

juce::Font AboutPanel::LookAndFeel::getTextButtonFont (juce::TextButton&, int) { return juce::FontOptions (16.0f); }

AboutPanel::AboutPanel (UpdateCheck& u) : updates (u)
{
    setLookAndFeel (&look);
    portrait = juce::Drawable::createFromImageData (BinaryData::aboutmono_svg, BinaryData::aboutmono_svgSize);
    if (portrait != nullptr)
        portrait->replaceColour (juce::Colours::black, column);
    knobblerPhoto = juce::ImageCache::getFromMemory (BinaryData::aboutknobbler_jpg, BinaryData::aboutknobbler_jpgSize);

    auto link = [this] (juce::TextButton& b, const char* url) {
        b.setColour (juce::TextButton::textColourOffId, buttonText);
        b.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        b.onClick = [url] { juce::URL (url).launchInDefaultBrowser(); };
        addAndMakeVisible (b);
    };
    link (homeButton, "https://plugins.steinkamp.us/juce-Bristle");
    link (knobblerButton, "https://plugins.steinkamp.us/m4l-Knobbler4");
    link (contributeButton, "https://plugins.steinkamp.us/contribute");

    emailLink.setFont (juce::FontOptions (12.0f), false, juce::Justification::centredLeft);
    emailLink.setColour (juce::HyperlinkButton::textColourId, teal);
    addAndMakeVisible (emailLink);

    juce::Path cross;
    cross.addLineSegment ({ 0.0f, 0.0f, 10.0f, 10.0f }, 1.6f);
    cross.addLineSegment ({ 10.0f, 0.0f, 0.0f, 10.0f }, 1.6f);
    closeButton.setShape (cross, false, true, false);
    closeButton.setColours (buttonText, juce::Colours::white, teal);
    closeButton.setBorderSize (juce::BorderSize<int> (8));
    closeButton.onClick = [this] { setVisible (false); };
    addAndMakeVisible (closeButton);
    refresh();
}

AboutPanel::~AboutPanel() { setLookAndFeel (nullptr); }

void AboutPanel::open()
{
    updates.start();
    refresh();
    setVisible (true);
    toFront (false);
}

void AboutPanel::refresh()
{
    if (const auto now = updates.getStatus(); now != shown || homeButton.getButtonText().isEmpty())
        shown = now;
    else
        return;
    const bool available = shown == UpdateCheck::Status::available;
    homeButton.setButtonText (available ? "Update Available. Download Now." : "Visit the Plugin Homepage");
    homeButton.setToggleState (available, juce::dontSendNotification);
    repaint (card().withHeight (140));
}

void AboutPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! card().contains (e.getPosition()))
        setVisible (false);
}

juce::Rectangle<int> AboutPanel::card() const { return getLocalBounds().withSizeKeepingCentre (cardWidth, cardHeight); }

void AboutPanel::resized()
{
    const auto at = card().getPosition();
    homeButton.setBounds (juce::Rectangle<int> (203, 137, 268, 34) + at);
    knobblerButton.setBounds (juce::Rectangle<int> (203, 216, 268, 34) + at);
    contributeButton.setBounds (juce::Rectangle<int> (203, 407, 268, 34) + at);
    emailLink.setBounds (juce::Rectangle<int> (202, 483, 132, 21) + at);
    closeButton.setBounds (juce::Rectangle<int> (468, 6, 26, 26) + at);
}

void AboutPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.7f));
    const auto c = card();
    juce::Path shape;
    shape.addRoundedRectangle (c.toFloat(), 6.0f);
    g.reduceClipRegion (shape);
    g.setOrigin (c.getPosition());
    g.fillAll (background);

    // Left column, running down into the portrait silhouette.
    g.setColour (column);
    g.fillRect (0, 0, 162, 291);
    if (portrait != nullptr)
        portrait->drawWithin (g, { 0.0f, 288.0f, 166.0f, 249.0f }, juce::RectanglePlacement::stretchToFit, 1.0f);
    g.setColour (column);
    g.fillRect (0, 246, 4, 291);
    g.setColour (background);
    g.fillRect (162, 246, 4, 291);

    juce::String state;
    switch (shown)
    {
        case UpdateCheck::Status::idle: break;
        case UpdateCheck::Status::checking: state = "Checking for updates..."; break;
        case UpdateCheck::Status::upToDate: state = "You have the latest version"; break;
        case UpdateCheck::Status::available: state = "Version " + updates.getLatest() + " is out"; break;
        case UpdateCheck::Status::failed: state = "Couldn't check for updates"; break;
    }
    drawText (g, "Bristle", { 203, 26, 250, 30 }, 24.0f, orange, juce::Justification::topLeft, true);
    drawText (g, "by Zack Steinkamp", { 203, 54, 268, 21 }, 12.0f, text);
    drawText (g, "Version " BR_VERSION, { 203, 84, 268, 21 }, 14.0f, text);
    drawText (g, state, { 203, 104, 268, 21 }, 14.0f, shown == UpdateCheck::Status::available ? orange : buttonText);
    drawText (g, "While you're at it,", { 203, 184, 268, 26 }, 16.0f, text);
    drawText (g,
              "Knobbler turns your iPad or Android tablet into an auto-labeling, auto-coloring, parameter and "
              "navigation focused control surface.",
              { 203, 250, 140, 107 }, 12.0f, text, juce::Justification::centredLeft);
    if (knobblerPhoto.isValid())
        g.drawImage (knobblerPhoto, { 349.0f, 258.0f, 125.0f, 88.0f }, juce::RectanglePlacement::fillDestination);
    drawText (g, "If you enjoy my work, please consider supporting me:", { 203, 359, 268, 45 }, 16.0f, text);
    drawText (g, "Ideas? Problems? Questions? Get in touch!", { 202, 460, 269, 21 }, 12.0f, text);
}
