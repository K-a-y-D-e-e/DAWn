#pragma once

#include <JuceHeader.h>
#include "PluginRack.h"
#include "StudioLookAndFeel.h"

/** Lists the plugins of the channel selected in the mixer, in the order that the sound
    passes through them. A click on a name opens the plugin's window.
*/
class PluginPanel  : public juce::Component
{
public:
    PluginPanel (tracktion::Engine&, PluginRack&);
    ~PluginPanel() override;

    void setChannel (int newChannel);

    /** Updates the list after plugins have been changed elsewhere. */
    void refresh();

    /** Called when the instrument may have changed. */
    std::function<void()> onInstrumentChange;
    std::function<void (const juce::String& message)> onError;
    std::function<void (bool shouldScan)> onManagePlugins;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Row;

    void showMenu (juce::Component& button, bool isForInstrument);
    void pluginChosen (const juce::PluginDescription&, bool isForInstrument);
    juce::String getChannelName() const;

    tracktion::Engine& engine;
    PluginRack& rack;
    int channel = 0;

    std::unique_ptr<Row> instrumentRow;
    std::vector<std::unique_ptr<Row>> rows;
    juce::TextButton addButton { "+ Add Effect" }, instrumentButton { "Use a VST3 Instrument" }, manageButton { "Plugins..." };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginPanel)
};
