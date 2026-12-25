#pragma once

#include <JuceHeader.h>
#include "PatternPlayback.h"

/** Hosts the VST3 plugins of a project in a Tracktion Edit: up to eight effects for each
    channel and the master, and an instrument that can play the melody.

    Only plugins that the user has scanned are ever loaded. A project can refer to others,
    and those are kept as missing, so that saving the project again does not lose them.

    Use from the message thread only.
*/
class PluginRack
{
public:
    static constexpr int masterChannel = BeatProject::numChannels;
    static constexpr int numChannels = masterChannel + 1;
    static constexpr int maxEffects = PluginState::maxEffects;

    PluginRack (tracktion::Edit&, PatternPlayback&);
    ~PluginRack();

    struct Slot
    {
        PluginState saved;               // up to date only after writeTo(), or if missing
        tracktion::Plugin::Ptr plugin;   // null if it could not be loaded
    };

    /** Replaces every plugin with those of a project. Returns the names of any that could not be loaded. */
    juce::StringArray restore (const BeatProject&);

    /** Puts all plugins, with their present settings, into a project. */
    void writeTo (BeatProject&);

    const std::vector<Slot>& getEffects (int channel) const       { return effects[static_cast<size_t> (channel)]; }
    juce::Result addEffect (int channel, const juce::PluginDescription&);
    void removeEffect (int channel, int index);
    void moveEffect (int channel, int index, int newIndex);
    void setBypassed (int channel, int index, bool bypassed);

    /** Without an instrument, the melody plays its sample or the built-in synth. */
    const std::optional<Slot>& getInstrument() const              { return instrument; }
    juce::Result setInstrument (const juce::PluginDescription&);
    void removeInstrument();

    /** Opens the plugin's own window, or brings it to the front. */
    static void showWindow (const Slot&);

    /** Turns all master effects off, or on again except for bypassed ones. */
    void setMasterEffectsActive (bool);

    /** How long the plugins can sound after the last note, up to ten seconds. */
    double getTailSeconds() const;

private:
    Slot load (const PluginState&, juce::String& error);
    tracktion::PluginList* getPluginList (int channel) const;
    int getFirstEffectIndex (int channel) const;
    void insert (int channel, int index, const Slot&);
    static void remove (Slot&);
    void clear();

    tracktion::Edit& edit;
    PatternPlayback& playback;
    std::array<std::vector<Slot>, numChannels> effects;
    std::optional<Slot> instrument;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginRack)
};
