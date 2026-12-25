#pragma once

#include <JuceHeader.h>
#include "BeatProject.h"

/** Converts a BeatProject to and from the "ai-daw.project" JSON schema, which
    embeds each drum pattern as an "ai-daw.step-pattern" document.

    These functions allocate and block, so call them from the message thread only.

    Samples are referenced, not copied. Each reference holds an absolute path and,
    where possible, one relative to the project file, so a project folder can be
    moved or sent to another computer together with its samples.
*/
namespace ProjectSerializer
{
    /** The project file is needed to write relative sample paths. It need not exist. */
    juce::String toJson (const BeatProject&, const juce::File& projectFile);

    /** All-or-nothing: the destination changes only if the whole document is valid.
        A missing sample file is not an error; its path is kept.
    */
    juce::Result fromJson (const juce::String&, const juce::File& projectFile, BeatProject& destination);

    /** Reads only the tempo, patterns and playlist, which other documents have too. The
        destination changes only if all of them are valid.
    */
    juce::Result readArrangement (const juce::var&, BeatProject& destination);

    juce::Result saveToFile (const BeatProject&, const juce::File&);

    /** Also accepts a pattern file from before projects existed. That replaces only
        the drums of the given pattern and leaves the rest of the destination as it is.
    */
    juce::Result loadFromFile (const juce::File&, BeatProject& destination, int patternIndex = 0);
}
