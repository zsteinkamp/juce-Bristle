#include "UpdateCheck.h"

namespace
{
bool isVersion (const juce::String& s) { return s.isNotEmpty() && s.length() < 32 && s.containsOnly ("0123456789."); }
} // namespace

bool isNewerVersion (const juce::String& latest, const juce::String& current)
{
    if (! isVersion (latest) || ! isVersion (current))
        return false;
    const auto a = juce::StringArray::fromTokens (latest, ".", ""), b = juce::StringArray::fromTokens (current, ".", "");
    for (int i = 0; i < juce::jmax (a.size(), b.size()); ++i)
        if (const int x = a[i].getIntValue(), y = b[i].getIntValue(); x != y)
            return x > y;
    return false;
}

UpdateCheck::UpdateCheck (juce::String currentVersion) : juce::Thread ("Bristle update check"), current (std::move (currentVersion)) {}

UpdateCheck::~UpdateCheck()
{
    signalThreadShouldExit();
    {
        const juce::ScopedLock sl (lock);
        if (stream != nullptr)
            stream->cancel();
    }
    stopThread (-1); // the request has its own time limit
}

void UpdateCheck::start()
{
    if (isThreadRunning())
        return;
    status = Status::checking;
    if (! startThread())
        status = Status::failed;
}

juce::String UpdateCheck::getLatest() const
{
    const juce::ScopedLock sl (lock);
    return latest;
}

void UpdateCheck::run()
{
    juce::WebInputStream* request = nullptr;
    {
        const juce::ScopedLock sl (lock);
        if (threadShouldExit())
            return;
        stream = std::make_unique<juce::WebInputStream> (juce::URL ("https://plugins.steinkamp.us/version/juce-Bristle"), false);
        stream->withConnectionTimeout (8000);
        request = stream.get();
    }
    juce::String answer;
    if (request->connect (nullptr) && request->getStatusCode() == 200)
    {
        char data[64] {};
        const int n = request->read (data, (int) sizeof (data) - 1);
        answer = juce::String::fromUTF8 (data, juce::jmax (0, n)).trim();
    }
    const juce::ScopedLock sl (lock);
    stream.reset();
    if (isVersion (answer))
    {
        latest = answer;
        status = isNewerVersion (answer, current) ? Status::available : Status::upToDate;
    }
    else
        status = Status::failed;
}
