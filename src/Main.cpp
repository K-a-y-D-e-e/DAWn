#include <JuceHeader.h>

namespace te = tracktion;

namespace
{
    constexpr auto appName = "AI Driven DAW";

    const juce::Colour backgroundColour { 0xff1b1d21 };
    const juce::Colour accentColour     { 0xffff8c1a };

    //==============================================================================
    /** Owns the Tracktion objects. Use from the message thread only.

        The Engine owns the audio device manager (engine.getDeviceManager()) and
        opens the default devices when it is constructed. The Edit is in-memory
        (no project file) and owns the transport. `edit` is declared after
        `engine` so that it is destroyed first.
    */
    class EngineHost
    {
    public:
        EngineHost()
        {
            JUCE_ASSERT_MESSAGE_THREAD
            edit = te::Edit::createSingleTrackEdit (engine);
            jassert (edit != nullptr);
        }

        ~EngineHost()
        {
            JUCE_ASSERT_MESSAGE_THREAD
            stopTransport();
            edit.reset();
        }

        void startTransport()
        {
            JUCE_ASSERT_MESSAGE_THREAD

            if (edit != nullptr)
                edit->getTransport().play (false);
        }

        void stopTransport()
        {
            JUCE_ASSERT_MESSAGE_THREAD

            if (edit != nullptr)
                edit->getTransport().stop (false, false);
        }

    private:
        te::Engine engine { appName };
        std::unique_ptr<te::Edit> edit;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EngineHost)
    };

    //==============================================================================
    class MainComponent  : public juce::Component
    {
    public:
        MainComponent()
        {
            setSize (960, 600);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (backgroundColour);

            auto area = getLocalBounds().withSizeKeepingCentre (getWidth(), 130);

            g.setColour (juce::Colours::white);
            g.setFont (juce::FontOptions (40.0f, juce::Font::bold));
            g.drawText (appName, area.removeFromTop (60), juce::Justification::centred);

            g.setColour (juce::Colours::lightgrey);
            g.setFont (juce::FontOptions (20.0f));
            g.drawText (juce::String::fromUTF8 ("Milestone 1 \xe2\x80\x94 Engine Shell"),
                        area.removeFromTop (35), juce::Justification::centred);

            g.setColour (accentColour);
            g.drawText ("Tracktion Engine ready",
                        area.removeFromTop (35), juce::Justification::centred);
        }

    private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
    };

    //==============================================================================
    class MainWindow  : public juce::DocumentWindow
    {
    public:
        MainWindow()
            : DocumentWindow (appName, backgroundColour, DocumentWindow::allButtons)
        {
            setContentOwned (new MainComponent(), true);
            setResizable (true, false);
            setResizeLimits (480, 320, 10000, 10000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

    private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
    };
}

//==============================================================================
class AIDrivenDAWApplication  : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override       { return appName; }
    const juce::String getApplicationVersion() override    { return ProjectInfo::versionString; }

    void initialise (const juce::String&) override
    {
        engineHost = std::make_unique<EngineHost>();
        mainWindow = std::make_unique<MainWindow>();
    }

    void shutdown() override
    {
        // UI first: later milestones will have components referring to the engine.
        mainWindow.reset();
        engineHost.reset();
    }

private:
    std::unique_ptr<EngineHost> engineHost;
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (AIDrivenDAWApplication)
