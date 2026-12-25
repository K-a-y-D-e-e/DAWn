#include "PluginPanel.h"

namespace C = Studio::Colours;
namespace M = Studio::Metrics;

/** One plugin: an on/off light, its name, and buttons to move it up and remove it. */
class PluginPanel::Row  : public juce::Component
{
public:
    Row (const PluginRack::Slot& slot, bool isEffect, bool canMoveUp)
    {
        const auto pluginName = slot.saved.description.name;
        const bool isMissing = slot.plugin == nullptr;

        name.setButtonText (isMissing ? "Missing: " + pluginName : pluginName);
        name.setTooltip (isMissing ? "This plugin has not been found on this computer. It is kept in the project. Scan for it, and then open the project again."
                                   : "Open the window of " + pluginName);
        name.setEnabled (! isMissing);
        name.onClick = [this] { onOpen(); };
        addAndMakeVisible (name);

        remove.setTitle ("Remove " + pluginName);
        remove.setTooltip (remove.getTitle());
        remove.onClick = [this] { onRemove(); };
        addAndMakeVisible (remove);

        if (! isEffect)
            return;

        active.setTitle ("Turn on " + pluginName);
        active.setTooltip ("Turn this effect on or off");
        active.setClickingTogglesState (true);
        active.setToggleState (! slot.saved.bypassed, juce::dontSendNotification);
        active.onClick = [this] { onActiveChange (active.getToggleState()); };
        addAndMakeVisible (active);

        up.setTitle ("Move " + pluginName + " up");
        up.setTooltip ("Move this effect before the one above it");
        up.setEnabled (canMoveUp);
        up.onClick = [this] { onMoveUp(); };
        addAndMakeVisible (up);
    }

    std::function<void()> onOpen, onRemove, onMoveUp;
    std::function<void (bool)> onActiveChange;

    void resized() override
    {
        auto area = getLocalBounds();

        if (active.isVisible())
        {
            active.setBounds (area.removeFromLeft (34));
            area.removeFromLeft (2);
        }

        remove.setBounds (area.removeFromRight (24));
        area.removeFromRight (2);

        if (up.isVisible())
        {
            up.setBounds (area.removeFromRight (30));
            area.removeFromRight (2);
        }

        name.setBounds (area);
    }

private:
    juce::TextButton active { "On" }, name, up { "Up" }, remove { "x" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Row)
};

//==============================================================================
PluginPanel::PluginPanel (tracktion::Engine& e, PluginRack& r)  : engine (e), rack (r)
{
    addButton.onClick = [this] { showMenu (addButton, false); };
    instrumentButton.setTooltip ("Play the notes with a plugin instead of the sample or the built-in instrument");
    instrumentButton.onClick = [this] { showMenu (instrumentButton, true); };
    manageButton.setTooltip ("Scan for VST3 plugins, and see the ones that were found");
    manageButton.onClick = [this] { if (onManagePlugins) onManagePlugins (false); };

    addAndMakeVisible (addButton);
    addChildComponent (instrumentButton);
    addAndMakeVisible (manageButton);
    refresh();
}

PluginPanel::~PluginPanel() = default;

void PluginPanel::setChannel (int newChannel)
{
    channel = newChannel;
    refresh();
}

juce::String PluginPanel::getChannelName() const
{
    return channel == PluginRack::masterChannel ? juce::String ("Master") : BeatProject::getChannelName (channel);
}

void PluginPanel::refresh()
{
    rows.clear();
    instrumentRow.reset();

    // A change replaces the rows, so it waits until the row's own button is done.
    const auto later = [this] (std::function<void()> change)
    {
        juce::MessageManager::callAsync ([safeThis = juce::Component::SafePointer (this), change = std::move (change)]
        {
            if (safeThis != nullptr)
            {
                change();
                safeThis->refresh();
            }
        });
    };

    const bool playsNotes = BeatProject::playsNotes (channel);

    if (const auto& instrument = rack.getInstrument (channel); playsNotes && instrument)
    {
        instrumentRow = std::make_unique<Row> (*instrument, false, false);
        instrumentRow->onOpen = [this] { if (rack.getInstrument (channel)) PluginRack::showWindow (*rack.getInstrument (channel)); };
        instrumentRow->onRemove = [this, later, clicked = channel] { later ([this, clicked] { rack.removeInstrument (clicked); }); };
        addAndMakeVisible (*instrumentRow);
    }

    const auto& slots = rack.getEffects (channel);

    for (int i = 0; i < static_cast<int> (slots.size()); ++i)
    {
        auto row = std::make_unique<Row> (slots[static_cast<size_t> (i)], true, i > 0);
        row->onOpen = [this, i] { PluginRack::showWindow (rack.getEffects (channel)[static_cast<size_t> (i)]); };
        row->onRemove = [this, i, later, clicked = channel] { later ([this, i, clicked] { rack.removeEffect (clicked, i); }); };
        row->onMoveUp = [this, i, later, clicked = channel] { later ([this, i, clicked] { rack.moveEffect (clicked, i, i - 1); }); };
        row->onActiveChange = [this, i] (bool isActive) { rack.setBypassed (channel, i, ! isActive); };
        addAndMakeVisible (*row);
        rows.push_back (std::move (row));
    }

    instrumentButton.setVisible (playsNotes && instrumentRow == nullptr);
    addButton.setVisible (static_cast<int> (slots.size()) < PluginRack::maxEffects);
    resized();
    repaint();

    if (onInstrumentChange != nullptr)
        onInstrumentChange();
}

void PluginPanel::showMenu (juce::Component& button, bool isForInstrument)
{
    juce::Array<juce::PluginDescription> choices;

    for (const auto& plugin : engine.getPluginManager().knownPluginList.getTypes())
        if (plugin.isInstrument == isForInstrument)
            choices.add (plugin);

    juce::PopupMenu menu;

    if (choices.isEmpty())
        menu.addItem (isForInstrument ? "No instruments found yet" : "No effects found yet", false, false, nullptr);

    juce::KnownPluginList::addToMenu (menu, choices, juce::KnownPluginList::sortByManufacturer);
    menu.addSeparator();
    menu.addItem ("Scan for plugins...", [safeThis = juce::Component::SafePointer (this)]
    {
        if (safeThis != nullptr && safeThis->onManagePlugins != nullptr)
            safeThis->onManagePlugins (true);
    });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button),
                        [safeThis = juce::Component::SafePointer (this), choices, isForInstrument] (int result)
    {
        const int index = juce::KnownPluginList::getIndexChosenByMenu (choices, result);

        if (safeThis != nullptr && juce::isPositiveAndBelow (index, choices.size()))
            safeThis->pluginChosen (choices[index], isForInstrument);
    });
}

void PluginPanel::pluginChosen (const juce::PluginDescription& description, bool isForInstrument)
{
    const auto result = isForInstrument ? rack.setInstrument (channel, description) : rack.addEffect (channel, description);
    refresh();

    if (result.failed())
    {
        if (onError != nullptr)
            onError (result.getErrorMessage());

        return;
    }

    PluginRack::showWindow (isForInstrument ? *rack.getInstrument (channel) : rack.getEffects (channel).back());
}

void PluginPanel::paint (juce::Graphics& g)
{
    Studio::drawSurface (g, getLocalBounds().toFloat(), C::raised);
    g.setColour (C::text);
    g.setFont (Studio::Fonts::heading());
    g.drawText ("EFFECTS: " + getChannelName().toUpperCase(), getLocalBounds().reduced (M::padding, 0).withTop (4).withHeight (22),
                juce::Justification::centredLeft, true);
}

void PluginPanel::resized()
{
    constexpr int rowHeight = 24;
    auto area = getLocalBounds().reduced (M::padding, 4);
    manageButton.setBounds (area.removeFromTop (22).removeFromRight (80));
    area.removeFromTop (M::gap);

    const auto addRow = [&area] (juce::Component& component)
    {
        component.setBounds (area.removeFromTop (rowHeight));
        area.removeFromTop (2);
    };

    if (instrumentRow != nullptr)
        addRow (*instrumentRow);
    else if (instrumentButton.isVisible())
        addRow (instrumentButton);

    for (auto& row : rows)
        addRow (*row);

    if (addButton.isVisible())
        addRow (addButton);
}
