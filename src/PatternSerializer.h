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

    /** True if the document says it is a pattern. It may still be invalid. */
    bool isPattern (const juce::var&);

    /** The lane with this id, or -1. */
    int findLane (const DrumPattern&, const juce::String& id);

    // JSON and file helpers shared with ProjectSerializer.
    juce::Result parseObject (const juce::String& text, juce::var& result);
    juce::Result readText (const juce::File&, juce::String& result);
    juce::Result writeText (const juce::String& text, const juce::File&);
}
