#include <JuceHeader.h>
#include "PianoRollComponent.h"

class PianoRollTests  : public juce::UnitTest
{
public:
    PianoRollTests()  : juce::UnitTest ("Piano roll", "AIDrivenDAW") {}

    void runTest() override
    {
        beginTest ("A note added at the very end of the loop is not too short to use");
        {
            BeatPattern pattern;
            const auto& melody = pattern.melody;
            PianoRollComponent pianoRoll (pattern);
            pianoRoll.setBounds (0, 0, 900, 300);

            juce::Component* grid = nullptr;

            for (auto* child : pianoRoll.getChildren())
            {
                if (auto* viewport = dynamic_cast<juce::Viewport*> (child))
                    grid = viewport->getViewedComponent();

                if (auto* box = dynamic_cast<juce::ComboBox*> (child); box != nullptr && box->getTitle() == "Snap")
                    box->setSelectedId (1, juce::sendNotificationSync);    // off
            }

            expect (grid != nullptr);

            if (grid != nullptr)
                click (*grid, { static_cast<float> (grid->getWidth()) - 0.5f, 100.0f });

            expectEquals (static_cast<int> (melody.notes.size()), 1);

            if (! melody.notes.empty())
            {
                expectEquals (melody.notes[0].lengthTicks, 30);
                expectEquals (melody.notes[0].getEndTick(), 3840);
            }
        }

        beginTest ("The selected note can be given a glide");
        {
            BeatPattern pattern;
            pattern.melody.notes = { { 0, 1920, 36, 100 } };
            const auto& note = pattern.melody.notes[0];
            PianoRollComponent pianoRoll (pattern);
            pianoRoll.setBounds (0, 0, 900, 300);

            juce::Component* grid = nullptr;
            juce::ComboBox* glide = nullptr;

            for (auto* child : pianoRoll.getChildren())
            {
                if (auto* viewport = dynamic_cast<juce::Viewport*> (child))
                    grid = viewport->getViewedComponent();

                if (auto* box = dynamic_cast<juce::ComboBox*> (child); box != nullptr && box->getTitle() == "Glide")
                    glide = box;
            }

            expect (grid != nullptr && glide != nullptr);

            if (grid == nullptr || glide == nullptr)
                return;

            expect (! glide->isEnabled());
            click (*grid, { 100.0f, (127.5f - 36.0f) * static_cast<float> (grid->getHeight()) / 128.0f });
            expect (glide->isEnabled());

            glide->setSelectedItemIndex (glide->indexOfItemId (107), juce::sendNotificationSync);
            expectEquals (glide->getText(), juce::String ("+7"));
            expect (note.glideSemitones == 7 && note.glideStartTick == 960 && note.glideLengthTicks == 240);

            glide->setSelectedItemIndex (0, juce::sendNotificationSync);
            expect (note == MelodyNote { 0, 1920, 36, 100 });
        }

        beginTest ("The piano has its own notes");
        {
            BeatPattern pattern;
            pattern.melody.notes = { { 0, 1920, 36, 100 } };
            PianoRollComponent pianoRoll (pattern);
            pianoRoll.setBounds (0, 0, 900, 300);
            int numChannelChanges = 0;
            pianoRoll.onChannelChange = [&] { ++numChannelChanges; };

            juce::Component* grid = nullptr;
            juce::TextButton* pianoButton = nullptr;

            for (auto* child : pianoRoll.getChildren())
            {
                if (auto* viewport = dynamic_cast<juce::Viewport*> (child))
                    grid = viewport->getViewedComponent();

                if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->getButtonText() == "Piano")
                    pianoButton = button;
            }

            expect (grid != nullptr && pianoButton != nullptr);

            if (grid == nullptr || pianoButton == nullptr)
                return;

            pianoButton->setToggleState (true, juce::sendNotificationSync);
            expectEquals (pianoRoll.getChannel(), BeatProject::pianoChannel);
            expectEquals (numChannelChanges, 1);

            // Where the bass has its note, the piano can have another.
            click (*grid, { 100.0f, (127.5f - 36.0f) * static_cast<float> (grid->getHeight()) / 128.0f });
            expect (pattern.melody.notes == std::vector<MelodyNote> { { 0, 1920, 36, 100 } });
            expectEquals (static_cast<int> (pattern.piano.size()), 1);

            if (! pattern.piano.empty())
                expectEquals (pattern.piano[0].note, 36);

            pianoRoll.setChannel (BeatProject::leadChannel);
            click (*grid, { 100.0f, (127.5f - 72.0f) * static_cast<float> (grid->getHeight()) / 128.0f });
            expect (pattern.piano.size() == 1 && pattern.lead.size() == 1);
        }
    }

private:
    static void click (juce::Component& component, juce::Point<float> position)
    {
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent event (juce::Desktop::getInstance().getMainMouseSource(), position,
                                      juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                      &component, &component, now, position, now, 1, false);
        component.mouseDown (event);
        component.mouseUp (event);
    }
};

static PianoRollTests pianoRollTests;
