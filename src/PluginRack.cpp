#include "PluginRack.h"

namespace te = tracktion;

namespace
{
    /** The scanned plugin that a saved one refers to. Its file may have moved since. */
    std::optional<juce::PluginDescription> findScannedPlugin (te::Engine& engine, const juce::PluginDescription& wanted)
    {
        std::optional<juce::PluginDescription> found;

        for (const auto& known : engine.getPluginManager().knownPluginList.getTypes())
        {
            if (known.pluginFormatName != wanted.pluginFormatName || known.uniqueId != wanted.uniqueId || known.name != wanted.name)
                continue;

            if (known.fileOrIdentifier == wanted.fileOrIdentifier)
                return known;

            if (! found)
                found = known;
        }

        return found;
    }
}

PluginRack::PluginRack (te::Edit& e, PatternPlayback& p)  : edit (e), playback (p) {}

PluginRack::~PluginRack()
{
    clear();
}

te::PluginList* PluginRack::getPluginList (int channel) const
{
    if (channel == masterChannel)
        return &edit.getMasterPluginList();

    auto* track = te::getAudioTracks (edit)[channel];
    return track != nullptr ? &track->pluginList : nullptr;
}

int PluginRack::getFirstEffectIndex (int channel) const
{
    if (channel == masterChannel)
        return 0;

    // Between whatever makes the sound and the channel's volume.
    auto* track = te::getAudioTracks (edit)[channel];
    const auto& slots = effects[static_cast<size_t> (channel)];
    const auto numLoaded = std::count_if (slots.begin(), slots.end(), [] (const auto& slot) { return slot.plugin != nullptr && slot.plugin->getOwnerList() != nullptr; });
    return track->pluginList.indexOf (track->getVolumePlugin()) - static_cast<int> (numLoaded);
}

PluginRack::Slot PluginRack::load (const PluginState& wanted, juce::String& error)
{
    JUCE_ASSERT_MESSAGE_THREAD

    Slot slot { wanted, nullptr };
    const auto description = findScannedPlugin (edit.engine, wanted.description);

    if (! description)
    {
        error = wanted.description.name + " has not been found on this computer.";
        return slot;
    }

    auto state = te::ExternalPlugin::create (edit.engine, *description);

    if (wanted.state.isNotEmpty())
        state.setProperty (te::IDs::state, wanted.state, nullptr);

    auto plugin = edit.getPluginCache().createNewPlugin (state);
    auto* external = dynamic_cast<te::ExternalPlugin*> (plugin.get());

    if (external == nullptr || external->getAudioPluginInstance() == nullptr)
    {
        error = wanted.description.name + " could not be loaded.";

        if (external != nullptr && external->getLoadError().isNotEmpty())
            error << " " << external->getLoadError();

        return slot;
    }

    slot.saved.description = *description;
    slot.plugin = plugin;
    plugin->setEnabled (! wanted.bypassed);
    return slot;
}

void PluginRack::insert (int channel, int index, const Slot& slot)
{
    auto* list = getPluginList (channel);

    if (list == nullptr || slot.plugin == nullptr)
        return;

    // Missing effects have a place in the slots, but not in the engine.
    const auto& slots = effects[static_cast<size_t> (channel)];
    int position = getFirstEffectIndex (channel);

    for (int i = 0; i < index; ++i)
        if (slots[static_cast<size_t> (i)].plugin != nullptr)
            ++position;

    list->insertPlugin (slot.plugin, position, nullptr);
}

void PluginRack::remove (Slot& slot)
{
    if (slot.plugin != nullptr)
    {
        slot.plugin->windowState->closeWindowExplicitly();
        slot.plugin->deleteFromParent();
        slot.plugin = nullptr;
    }
}

juce::Result PluginRack::addEffect (int channel, const juce::PluginDescription& description)
{
    auto& slots = effects[static_cast<size_t> (channel)];

    if (static_cast<int> (slots.size()) >= maxEffects)
        return juce::Result::fail ("A channel can have up to " + juce::String (maxEffects) + " effects.");

    juce::String error;
    const auto slot = load ({ description, {}, false }, error);

    if (slot.plugin == nullptr)
        return juce::Result::fail (error);

    insert (channel, static_cast<int> (slots.size()), slot);
    slots.push_back (slot);
    return juce::Result::ok();
}

void PluginRack::removeEffect (int channel, int index)
{
    auto& slots = effects[static_cast<size_t> (channel)];
    remove (slots[static_cast<size_t> (index)]);
    slots.erase (slots.begin() + index);
}

void PluginRack::moveEffect (int channel, int index, int newIndex)
{
    auto& slots = effects[static_cast<size_t> (channel)];

    if (newIndex < 0 || newIndex >= static_cast<int> (slots.size()) || newIndex == index)
        return;

    const auto slot = slots[static_cast<size_t> (index)];

    if (slot.plugin != nullptr)
        slot.plugin->removeFromParent();

    slots.erase (slots.begin() + index);
    insert (channel, newIndex, slot);
    slots.insert (slots.begin() + newIndex, slot);
}

void PluginRack::setBypassed (int channel, int index, bool bypassed)
{
    auto& slot = effects[static_cast<size_t> (channel)][static_cast<size_t> (index)];
    slot.saved.bypassed = bypassed;

    if (slot.plugin != nullptr)
        slot.plugin->setEnabled (! bypassed);
}

juce::Result PluginRack::setInstrument (int channel, const juce::PluginDescription& description)
{
    juce::String error;
    const auto slot = load ({ description, {}, false }, error);

    if (slot.plugin == nullptr)
        return juce::Result::fail (error);

    removeInstrument (channel);
    playback.setBuiltInInstrumentEnabled (channel, false);
    instruments[static_cast<size_t> (channel)] = slot;
    getPluginList (channel)->insertPlugin (slot.plugin, 0, nullptr);
    return juce::Result::ok();
}

void PluginRack::removeInstrument (int channel)
{
    auto& instrument = instruments[static_cast<size_t> (channel)];

    if (! instrument)
        return;

    remove (*instrument);
    instrument.reset();
    playback.setBuiltInInstrumentEnabled (channel, true);
}

void PluginRack::clear()
{
    for (auto& slots : effects)
    {
        for (auto& slot : slots)
            remove (slot);

        slots.clear();
    }

    for (int channel = 0; channel < numChannels; ++channel)
        removeInstrument (channel);
}

juce::StringArray PluginRack::restore (const BeatProject& project)
{
    clear();
    juce::StringArray missing;

    const auto restoreSlot = [&] (const PluginState& state)
    {
        juce::String error;
        auto slot = load (state, error);

        if (slot.plugin == nullptr)
            missing.addIfNotAlreadyThere (state.description.name);

        return slot;
    };

    for (int channel = 0; channel < numChannels; ++channel)
    {
        auto& slots = effects[static_cast<size_t> (channel)];

        for (const auto& state : channel == masterChannel ? project.masterEffects : project.channels[static_cast<size_t> (channel)].effects)
        {
            const auto slot = restoreSlot (state);
            insert (channel, static_cast<int> (slots.size()), slot);
            slots.push_back (slot);
        }
    }

    for (int channel = BeatProject::melodyChannel; channel < BeatProject::numChannels; ++channel)
    {
        const auto& state = project.channels[static_cast<size_t> (channel)].instrument;

        if (! state)
            continue;

        auto& instrument = instruments[static_cast<size_t> (channel)];
        instrument = restoreSlot (*state);

        // While the instrument is missing, the notes play as they would without it.
        if (instrument->plugin != nullptr)
        {
            playback.setBuiltInInstrumentEnabled (channel, false);
            getPluginList (channel)->insertPlugin (instrument->plugin, 0, nullptr);
        }
    }

    return missing;
}

void PluginRack::writeTo (BeatProject& project)
{
    JUCE_ASSERT_MESSAGE_THREAD

    const auto update = [] (Slot& slot)
    {
        if (slot.plugin != nullptr)
        {
            slot.plugin->flushPluginStateToValueTree();
            slot.saved.state = slot.plugin->state[te::IDs::state].toString();
        }

        return slot.saved;
    };

    for (int channel = 0; channel < numChannels; ++channel)
    {
        auto& states = channel == masterChannel ? project.masterEffects : project.channels[static_cast<size_t> (channel)].effects;
        states.clear();

        for (auto& slot : effects[static_cast<size_t> (channel)])
            states.push_back (update (slot));
    }

    for (int channel = BeatProject::melodyChannel; channel < BeatProject::numChannels; ++channel)
    {
        auto& instrument = instruments[static_cast<size_t> (channel)];
        auto& saved = project.channels[static_cast<size_t> (channel)].instrument;
        saved.reset();

        if (instrument)
            saved = update (*instrument);
    }
}

void PluginRack::showWindow (const Slot& slot)
{
    if (slot.plugin != nullptr)
        slot.plugin->showWindowExplicitly();
}

void PluginRack::setMasterEffectsActive (bool active)
{
    for (auto& slot : effects[masterChannel])
        if (slot.plugin != nullptr)
            slot.plugin->setEnabled (active && ! slot.saved.bypassed);
}

double PluginRack::getTailSeconds() const
{
    const auto getTail = [] (const Slot& slot)
    {
        return slot.plugin != nullptr && ! slot.saved.bypassed ? juce::jmax (0.0, slot.plugin->getTailLength()) : 0.0;
    };

    double longest = 0.0, master = 0.0;

    for (int channel = 0; channel < numChannels; ++channel)
    {
        double tail = 0.0;

        for (const auto& slot : effects[static_cast<size_t> (channel)])
            tail += getTail (slot);

        // Synths rarely report how long their notes take to fade.
        if (const auto& instrument = instruments[static_cast<size_t> (channel)]; instrument && instrument->plugin != nullptr)
            tail += juce::jmax (2.0, getTail (*instrument));

        (channel == masterChannel ? master : longest) = juce::jmax (channel == masterChannel ? master : longest, tail);
    }

    return juce::jmin (10.0, longest + master);
}
