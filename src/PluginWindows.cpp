#include "PluginWindows.h"
#include "StudioLookAndFeel.h"

namespace te = tracktion;

namespace
{
    /** Holds the interface that a plugin brings along, or a plain list of its parameters. */
    class PluginWindow  : public juce::DocumentWindow
    {
    public:
        explicit PluginWindow (te::Plugin& p)
            : DocumentWindow (p.getName(), Studio::Colours::canvas, DocumentWindow::closeButton),
              plugin (p), editor (p.createEditor())
        {
            if (editor == nullptr)
                return;

            setUsingNativeTitleBar (true);
            setContentNonOwned (editor.get(), true);
            setResizable (editor->allowWindowResizing(), false);

            if (auto* limits = editor->getBoundsConstrainer(); limits != nullptr && editor->allowWindowResizing())
                setConstrainer (limits);

            setTopLeftPosition (plugin.windowState->choosePositionForPluginWindow());
        }

        ~PluginWindow() override
        {
            setConstrainer (nullptr);
            clearContentComponent();
        }

        bool hasEditor() const                        { return editor != nullptr; }

        // This deletes the window.
        void closeButtonPressed() override            { plugin.windowState->closeWindowExplicitly(); }

        void moved() override
        {
            if (hasEditor())
                plugin.windowState->lastWindowBounds = getBounds();
        }

    private:
        te::Plugin& plugin;
        std::unique_ptr<te::Plugin::EditorComponent> editor;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginWindow)
    };

    class PluginManagerWindow  : public juce::DocumentWindow
    {
    public:
        PluginManagerWindow (te::Engine& engine, std::unique_ptr<juce::Component>& o)
            : DocumentWindow ("Plugins", Studio::Colours::canvas, DocumentWindow::closeButton), owner (o),
              formats (engine.getPluginManager().pluginFormatManager),
              list (formats, engine.getPluginManager().knownPluginList,
                    engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("PluginBeingScanned"),
                    &engine.getPropertyStorage().getPropertiesFile())
        {
            setUsingNativeTitleBar (true);
            list.setOptionsButtonText ("Scan and Options...");
            setContentNonOwned (&list, false);
            setResizable (true, false);
            centreWithSize (760, 480);
        }

        ~PluginManagerWindow() override               { clearContentComponent(); }

        void closeButtonPressed() override            { owner.reset(); }

        void scan()
        {
            for (auto* format : formats.getFormats())
                if (format->getName() == "VST3")
                    list.scanFor (*format);
        }

    private:
        std::unique_ptr<juce::Component>& owner;
        juce::AudioPluginFormatManager& formats;
        juce::PluginListComponent list;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginManagerWindow)
    };
}

std::unique_ptr<juce::Component> StudioUIBehaviour::createPluginWindow (te::PluginWindowState& state)
{
    if (auto* pluginState = dynamic_cast<te::Plugin::WindowState*> (&state))
        if (auto window = std::make_unique<PluginWindow> (pluginState->plugin); window->hasEditor())
            return window;

    return {};
}

void showPluginManager (te::Engine& engine, std::unique_ptr<juce::Component>& window, bool shouldScan)
{
    if (window == nullptr)
        window = std::make_unique<PluginManagerWindow> (engine, window);

    window->setVisible (true);
    window->toFront (true);

    if (auto* manager = dynamic_cast<PluginManagerWindow*> (window.get()); shouldScan && manager != nullptr)
        manager->scan();
}
