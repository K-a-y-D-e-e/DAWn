#include "GeneratedBeat.h"
#include "Sequence.h"

void GeneratedBeat::replaceIn (BeatProject& project) const
{
    project.tempoBpm = tempoBpm;
    project.patterns = patterns;
    project.playlist = playlist;
}

juce::Result GeneratedBeat::addTo (BeatProject& project) const
{
    const auto numPatterns = static_cast<int> (project.patterns.size());

    if (numPatterns + static_cast<int> (patterns.size()) > BeatProject::maxPatterns)
        return juce::Result::fail ("A project can have " + juce::String (BeatProject::maxPatterns) + " patterns. Delete some first.");

    // The next whole bar after everything that is in the song.
    const int songTicks = Sequence::fromSong (project).lengthTicks;
    const int firstBar = (songTicks + PlaylistClip::ticksPerBar - 1) / PlaylistClip::ticksPerBar;

    for (const auto& clip : playlist)
        if (firstBar + clip.startBar >= PlaylistClip::maxBars)
            return juce::Result::fail ("The playlist has no room for this arrangement. Remove some clips first.");

    project.patterns.insert (project.patterns.end(), patterns.begin(), patterns.end());

    for (auto clip : playlist)
    {
        clip.pattern += numPatterns;
        clip.startBar += firstBar;
        project.playlist.push_back (clip);
    }

    return juce::Result::ok();
}
