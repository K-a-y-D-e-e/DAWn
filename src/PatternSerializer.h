#pragma once

#include <JuceHeader.h>
#include "DrumPattern.h"

/** Converts a DrumPattern to and from the "ai-daw.step-pattern" JSON schema.

    These functions allocate and the file functions block, so call them from the
    message thread only, never from an audio callback.

    Loading is all-or-nothing: the destination pattern is changed only if the
    whole document is valid. Lanes are matched by id. A lane missing from the
    document is loaded empty; unknown or duplicate ids are rejected.
*/
namespace PatternSerializer
{
    juce::var toVar (const DrumPattern&);
    juce::Result fromVar (const juce::var&, DrumPattern& destination);

    juce::String toJson (const DrumPattern&);
    juce::Result fromJson (const juce::String&, DrumPattern& destination);

    juce::Result saveToFile (const DrumPattern&, const juce::File&);
    juce::Result loadFromFile (const juce::File&, DrumPattern& destination);
}
