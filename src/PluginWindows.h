#pragma once

#include <JuceHeader.h>

/** Lets Tracktion open plugin windows. */
class StudioUIBehaviour  : public tracktion::UIBehaviour
{
public:
    std::unique_ptr<juce::Component> createPluginWindow (tracktion::PluginWindowState&) override;
};

/** Has plugins scanned in a second process, so that one that crashes or hangs while it is
    scanned is left out and does no harm. The application starts that process by calling
    tracktion::PluginManager::startChildProcessPluginScan() when it is launched.
*/
class StudioEngineBehaviour  : public tracktion::EngineBehaviour
{
public:
    bool canScanPluginsOutOfProcess() override    { return true; }

    std::optional<std::chrono::milliseconds> getPluginScanTimeout() override    { return std::chrono::seconds (60); }
};

/** Shows the scanned plugins, with commands to scan for more. It can start a scan at once. */
void showPluginManager (tracktion::Engine&, std::unique_ptr<juce::Component>& window, bool shouldScan);
