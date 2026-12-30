#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <memory>

// Is `latest` a higher version than `current`? Compares number by number, so
// 2027.1.3 is newer than 2026.12.29. Anything that isn't a version is not newer.
bool isNewerVersion (const juce::String& latest, const juce::String& current);

// Asks the website for the latest version, in the background. Sends nothing but
// the request itself.
class UpdateCheck : private juce::Thread
{
public:
    enum class Status
    {
        idle,
        checking,
        upToDate,
        available,
        failed
    };

    explicit UpdateCheck (juce::String currentVersion = BR_VERSION);
    ~UpdateCheck() override;
    void start(); // does nothing while a check is running
    Status getStatus() const { return status; }
    juce::String getLatest() const;

private:
    void run() override;
    const juce::String current;
    std::atomic<Status> status { Status::idle };
    juce::CriticalSection lock; // guards latest and stream
    juce::String latest;
    std::unique_ptr<juce::WebInputStream> stream;
};
