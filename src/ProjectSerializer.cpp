#include "ProjectSerializer.h"
#include "PatternSerializer.h"

#include <cmath>

namespace
{
    constexpr auto schemaName = "ai-daw.project";
    constexpr int schemaVersion = 2;    // version 1 had one pattern and no playlist
    constexpr int maxMelodyTicks = Melody::maxBars * DrumPattern::numSteps * 3840;    // with the longest step length

    juce::Result fail (const juce::String& message)    { return juce::Result::fail (message); }

    bool readNumber (const juce::var& value, double minimum, double maximum, double& result)
    {
        if (! (value.isInt() || value.isInt64() || value.isDouble()))
            return false;

        const auto number = static_cast<double> (value);

        if (! (number >= minimum && number <= maximum))
            return false;

        result = number;
        return true;
    }

    bool readBool (const juce::var& value, bool& result)
    {
        if (! value.isBool())
            return false;

        result = static_cast<bool> (value);
        return true;
    }

    juce::var sampleToVar (const juce::File& sample, const juce::File& projectFile)
    {
        if (sample == juce::File())
            return {};   // written as null

        auto* object = new juce::DynamicObject();
        object->setProperty ("path", sample.getFullPathName());

        // This is an absolute path if the two files are on different drives.
        const auto relative = sample.getRelativePathFrom (projectFile.getParentDirectory());

        if (! juce::File::isAbsolutePath (relative))
            object->setProperty ("relative_path", relative.replaceCharacter ('\\', '/'));

        return juce::var (object);
    }

    juce::Result readSample (const juce::var& source, const juce::File& projectFile, juce::File& result)
    {
        if (source.isVoid())
            return juce::Result::ok();

        const auto& path = source["path"];
        const auto& relativePath = source["relative_path"];

        if (! path.isString() || path.toString().isEmpty() || ! (relativePath.isVoid() || relativePath.isString()))
            return fail ("sample must be null or have a path.");

        // The relative path goes first, so a copied folder uses its own samples.
        if (relativePath.toString().isNotEmpty())
        {
            result = projectFile.getParentDirectory().getChildFile (relativePath.toString());

            if (result.existsAsFile())
                return juce::Result::ok();
        }

        if (juce::File::isAbsolutePath (path.toString()))
            result = juce::File (path.toString());
        else if (result == juce::File())   // the path is from another operating system
            result = projectFile.getSiblingFile (path.toString().replaceCharacter ('\\', '/')
                                                     .fromLastOccurrenceOf ("/", false, false));

        return juce::Result::ok();
    }

    bool readInt (const juce::var& value, int minimum, int maximum, int& result)
    {
        double number = 0.0;

        if (! readNumber (value, minimum, maximum, number) || ! juce::exactlyEqual (std::floor (number), number))
            return false;

        result = static_cast<int> (number);
        return true;
    }

    // In pitch_bend, this value is a full octave up.
    constexpr int octaveBend = 8192;

    juce::var glideToVar (const MelodyNote& note)
    {
        juce::Array<juce::var> bends;

        const auto add = [&bends] (int offset, int value)
        {
            auto* object = new juce::DynamicObject();
            object->setProperty ("offset_ticks", offset);
            object->setProperty ("value", value);
            bends.add (juce::var (object));
        };

        if (note.glideLengthTicks > 0)
            add (note.glideStartTick, 0);

        add (note.glideStartTick + note.glideLengthTicks, juce::roundToInt (note.glideSemitones * octaveBend / 12.0));
        return bends;
    }

    /** Reads one glide: a jump to a new pitch, or a slide from the note's own pitch. */
    bool readGlide (const juce::var& source, MelodyNote& note)
    {
        if (source.isVoid())
            return true;

        const auto* bends = source.getArray();

        if (bends == nullptr || bends->size() > 2)
            return false;

        if (bends->isEmpty())
            return true;

        int start = 0, startValue = 0, end = 0, endValue = 0;
        const auto read = [] (const juce::var& bend, int& offset, int& value)
        {
            return readInt (bend["offset_ticks"], 0, maxMelodyTicks, offset) && readInt (bend["value"], -octaveBend, octaveBend, value);
        };

        if (! read (bends->getLast(), end, endValue) || ! read (bends->getFirst(), start, startValue)
             || start > end || (bends->size() == 2 && startValue != 0))
            return false;

        // Glides are kept in whole semitones.
        note.glideSemitones = juce::roundToInt (endValue * 12.0 / octaveBend);

        if (note.glideSemitones != 0)
        {
            note.glideStartTick = start;
            note.glideLengthTicks = end - start;
        }

        return true;
    }

    juce::var notesToVar (const std::vector<MelodyNote>& notes)
    {
        juce::Array<juce::var> events;

        for (const auto& note : notes)
        {
            auto* object = new juce::DynamicObject();
            object->setProperty ("type", "note");
            object->setProperty ("start_tick", note.startTick);
            object->setProperty ("duration_ticks", note.lengthTicks);
            object->setProperty ("note", note.note);
            object->setProperty ("velocity", note.velocity);

            if (note.glideSemitones != 0)
                object->setProperty ("pitch_bend", glideToVar (note));

            events.add (juce::var (object));
        }

        return events;
    }

    juce::Result readNotes (const juce::var& source, const juce::String& name, std::vector<MelodyNote>& notes)
    {
        const auto* events = source["events"].getArray();

        if (events == nullptr)
            return fail ("The " + name + " has no events.");

        for (const auto& event : *events)
        {
            MelodyNote note;

            if (event["type"] != juce::var ("note")
                 || ! readInt (event["start_tick"], 0, maxMelodyTicks - 1, note.startTick)
                 || ! readInt (event["duration_ticks"], 1, maxMelodyTicks, note.lengthTicks)
                 || ! readInt (event["note"], 0, 127, note.note)
                 || ! readInt (event["velocity"], 1, 127, note.velocity)
                 || ! readGlide (event["pitch_bend"], note))
                return fail ("The " + name + " has an invalid note.");

            notes.push_back (note);
        }

        return juce::Result::ok();
    }

    juce::Result readMelody (const juce::var& source, Melody& melody)
    {
        if (source.isVoid())
            return juce::Result::ok();   // saved before there was a piano roll

        if (! readInt (source["bars"], 1, Melody::maxBars, melody.bars))
            return fail ("melody bars must be 1-8.");

        return readNotes (source, "melody", melody.notes);
    }

    juce::var patternToVar (const BeatPattern& pattern)
    {
        auto* object = new juce::DynamicObject();
        object->setProperty ("name", pattern.name);
        object->setProperty ("drums", PatternSerializer::toVar (pattern.drums));

        auto* melody = new juce::DynamicObject();
        melody->setProperty ("bars", pattern.melody.bars);
        melody->setProperty ("events", notesToVar (pattern.melody.notes));
        object->setProperty ("melody", juce::var (melody));

        auto* piano = new juce::DynamicObject();
        piano->setProperty ("events", notesToVar (pattern.piano));
        object->setProperty ("piano", juce::var (piano));

        auto* lead = new juce::DynamicObject();
        lead->setProperty ("events", notesToVar (pattern.lead));
        object->setProperty ("lead", juce::var (lead));
        return juce::var (object);
    }

    juce::Result readPatterns (const juce::var& source, std::vector<BeatPattern>& patterns)
    {
        const auto* list = source.getArray();

        if (list == nullptr || list->isEmpty() || list->size() > BeatProject::maxPatterns)
            return fail ("A project needs 1-" + juce::String (BeatProject::maxPatterns) + " patterns.");

        patterns.clear();

        for (const auto& item : *list)
        {
            BeatPattern pattern;

            if (! item["name"].isString())
                return fail ("A pattern has no name.");

            pattern.name = item["name"].toString();

            if (const auto result = PatternSerializer::fromVar (item["drums"], pattern.drums); result.failed())
                return result;

            if (const auto result = readMelody (item["melody"], pattern.melody); result.failed())
                return result;

            // Files from before the piano and lead channels do not have them.
            if (const auto& piano = item["piano"]; ! piano.isVoid())
                if (const auto result = readNotes (piano, "piano", pattern.piano); result.failed())
                    return result;

            if (const auto& lead = item["lead"]; ! lead.isVoid())
                if (const auto result = readNotes (lead, "lead", pattern.lead); result.failed())
                    return result;

            patterns.push_back (std::move (pattern));
        }

        return juce::Result::ok();
    }

    juce::Result readPlaylist (const juce::var& source, int numPatterns, std::vector<PlaylistClip>& playlist)
    {
        const auto* list = source.getArray();

        if (list == nullptr)
            return fail ("The project has no playlist.");

        for (const auto& item : *list)
        {
            PlaylistClip clip;

            if (! readInt (item["pattern"], 0, numPatterns - 1, clip.pattern)
                 || ! readInt (item["track"], 0, PlaylistClip::numTracks - 1, clip.track)
                 || ! readInt (item["start_bar"], 0, PlaylistClip::maxBars - 1, clip.startBar))
                return fail ("The playlist has an invalid clip.");

            playlist.push_back (clip);
        }

        return juce::Result::ok();
    }

    juce::var pluginToVar (const PluginState& plugin)
    {
        auto* object = new juce::DynamicObject();
        object->setProperty ("format", plugin.description.pluginFormatName);
        object->setProperty ("name", plugin.description.name);
        object->setProperty ("manufacturer", plugin.description.manufacturerName);
        object->setProperty ("unique_id", juce::String::toHexString (plugin.description.uniqueId));
        object->setProperty ("file", plugin.description.fileOrIdentifier);
        object->setProperty ("bypassed", plugin.bypassed);
        object->setProperty ("state", plugin.state);
        return juce::var (object);
    }

    juce::var effectsToVar (const std::vector<PluginState>& effects)
    {
        juce::Array<juce::var> list;

        for (const auto& effect : effects)
            list.add (pluginToVar (effect));

        return list;
    }

    juce::Result readPlugin (const juce::var& source, PluginState& plugin)
    {
        for (const auto* name : { "format", "name", "manufacturer", "unique_id", "file", "state" })
            if (! source[name].isString())
                return fail (juce::String ("A plugin has no ") + name + ".");

        const auto id = source["unique_id"].toString();

        if (id.isEmpty() || id.length() > 8 || ! id.containsOnly ("0123456789abcdefABCDEF"))
            return fail ("A plugin has an invalid unique_id.");

        auto& description = plugin.description;
        description.pluginFormatName = source["format"].toString();
        description.name = source["name"].toString();
        description.manufacturerName = source["manufacturer"].toString();
        description.uniqueId = id.getHexValue32();
        description.fileOrIdentifier = source["file"].toString();
        plugin.state = source["state"].toString();

        juce::MemoryBlock decoded;

        if (plugin.state.isNotEmpty() && ! decoded.fromBase64Encoding (plugin.state))
            return fail ("The state of " + description.name + " is damaged.");

        if (! readBool (source["bypassed"], plugin.bypassed))
            return fail ("bypassed must be true or false.");

        return juce::Result::ok();
    }

    juce::Result readEffects (const juce::var& source, std::vector<PluginState>& effects)
    {
        if (source.isVoid())
            return juce::Result::ok();   // saved before there were plugins

        const auto* list = source.getArray();

        if (list == nullptr || list->size() > PluginState::maxEffects)
            return fail ("A channel or the master can have 0-" + juce::String (PluginState::maxEffects) + " effects.");

        for (const auto& item : *list)
        {
            PluginState plugin;

            if (const auto result = readPlugin (item, plugin); result.failed())
                return result;

            effects.push_back (std::move (plugin));
        }

        return juce::Result::ok();
    }

    juce::Result readChannel (const juce::var& source, const juce::File& projectFile, ChannelSettings& channel)
    {
        if (const auto result = readSample (source["sample"], projectFile, channel.sample); result.failed())
            return result;

        if (! readNumber (source["volume_db"], ChannelSettings::minVolumeDb, ChannelSettings::maxVolumeDb, channel.volumeDb))
            return fail ("volume_db must be -60 to 6.");

        if (! readNumber (source["pan"], -1.0, 1.0, channel.pan))
            return fail ("pan must be -1 to 1.");

        if (! readBool (source["muted"], channel.muted) || ! readBool (source["soloed"], channel.soloed))
            return fail ("muted and soloed must be true or false.");

        return readEffects (source["effects"], channel.effects);
    }

    juce::Result fromVar (const juce::var& source, const juce::File& projectFile, BeatProject& destination)
    {
        if (source["schema"] != juce::var (schemaName))
            return fail ("Not an ai-daw.project file.");

        int version = 0;

        if (! readInt (source["version"], 1, schemaVersion, version))
            return fail ("Unsupported project version.");

        BeatProject loaded;   // only copied to the destination if everything is valid

        if (! readNumber (source["tempo_bpm"], BeatProject::minTempoBpm, BeatProject::maxTempoBpm, loaded.tempoBpm))
            return fail ("tempo_bpm must be 20-300.");

        // Files from before the mixer do not have it.
        if (! source["master_volume_db"].isVoid()
             && ! readNumber (source["master_volume_db"], ChannelSettings::minVolumeDb, ChannelSettings::maxVolumeDb, loaded.masterVolumeDb))
            return fail ("master_volume_db must be -60 to 6.");

        if (const auto result = readEffects (source["master_effects"], loaded.masterEffects); result.failed())
            return result;

        if (version == 1)
        {
            auto& pattern = loaded.patterns.front();

            if (const auto result = PatternSerializer::fromVar (source["pattern"], pattern.drums); result.failed())
                return result;

            if (const auto result = readMelody (source["melody"], pattern.melody); result.failed())
                return result;
        }
        else
        {
            if (const auto result = ProjectSerializer::readArrangement (source, loaded); result.failed())
                return result;
        }

        const auto* channels = source["channels"].getArray();

        if (channels == nullptr)
            return fail ("The project has no channels.");

        juce::StringArray seenIds;

        for (const auto& channel : *channels)
        {
            const auto id = channel["id"].toString();
            int index = 0;

            while (index < BeatProject::numChannels && BeatProject::getChannelId (index) != id)
                ++index;

            if (index == BeatProject::numChannels)
                return fail ("Unknown or missing channel id.");

            if (seenIds.contains (id))
                return fail ("Duplicate channel id '" + id + "'.");

            seenIds.add (id);

            if (const auto result = readChannel (channel, projectFile, loaded.channels[static_cast<size_t> (index)]); result.failed())
                return fail ("Channel '" + id + "': " + result.getErrorMessage());

            if (const auto& instrument = channel["instrument"]; BeatProject::playsNotes (index) && ! instrument.isVoid())
            {
                PluginState plugin;

                if (const auto result = readPlugin (instrument, plugin); result.failed())
                    return result;

                loaded.channels[static_cast<size_t> (index)].instrument = std::move (plugin);
            }
        }

        destination = loaded;
        return juce::Result::ok();
    }
}

namespace ProjectSerializer
{
    juce::Result readArrangement (const juce::var& source, BeatProject& destination)
    {
        double tempo = 0.0;
        std::vector<BeatPattern> patterns;
        std::vector<PlaylistClip> playlist;

        if (! readNumber (source["tempo_bpm"], BeatProject::minTempoBpm, BeatProject::maxTempoBpm, tempo))
            return fail ("tempo_bpm must be 20-300.");

        if (const auto result = readPatterns (source["patterns"], patterns); result.failed())
            return result;

        if (const auto result = readPlaylist (source["playlist"], static_cast<int> (patterns.size()), playlist); result.failed())
            return result;

        destination.tempoBpm = tempo;
        destination.patterns = std::move (patterns);
        destination.playlist = std::move (playlist);
        return juce::Result::ok();
    }

    juce::String toJson (const BeatProject& project, const juce::File& projectFile)
    {
        juce::Array<juce::var> channels;

        for (int i = 0; i < BeatProject::numChannels; ++i)
        {
            const auto& channel = project.channels[static_cast<size_t> (i)];

            auto* object = new juce::DynamicObject();
            object->setProperty ("id", BeatProject::getChannelId (i));
            object->setProperty ("sample", sampleToVar (channel.sample, projectFile));
            object->setProperty ("volume_db", channel.volumeDb);
            object->setProperty ("pan", channel.pan);
            object->setProperty ("muted", channel.muted);
            object->setProperty ("soloed", channel.soloed);
            object->setProperty ("effects", effectsToVar (channel.effects));

            if (BeatProject::playsNotes (i))
                object->setProperty ("instrument", channel.instrument ? pluginToVar (*channel.instrument) : juce::var());

            channels.add (juce::var (object));
        }

        juce::Array<juce::var> patterns, playlist;

        for (const auto& pattern : project.patterns)
            patterns.add (patternToVar (pattern));

        for (const auto& clip : project.playlist)
        {
            auto* object = new juce::DynamicObject();
            object->setProperty ("pattern", clip.pattern);
            object->setProperty ("track", clip.track);
            object->setProperty ("start_bar", clip.startBar);
            playlist.add (juce::var (object));
        }

        auto* root = new juce::DynamicObject();
        root->setProperty ("schema", juce::String (schemaName));
        root->setProperty ("version", schemaVersion);
        root->setProperty ("tempo_bpm", project.tempoBpm);
        root->setProperty ("master_volume_db", project.masterVolumeDb);
        root->setProperty ("master_effects", effectsToVar (project.masterEffects));
        root->setProperty ("channels", channels);
        root->setProperty ("patterns", patterns);
        root->setProperty ("playlist", playlist);
        return juce::JSON::toString (juce::var (root));
    }

    juce::Result fromJson (const juce::String& text, const juce::File& projectFile, BeatProject& destination)
    {
        juce::var parsed;

        if (const auto result = PatternSerializer::parseObject (text, parsed); result.failed())
            return result;

        return fromVar (parsed, projectFile, destination);
    }

    juce::Result saveToFile (const BeatProject& project, const juce::File& file)
    {
        return PatternSerializer::writeText (toJson (project, file), file);
    }

    juce::Result loadFromFile (const juce::File& file, BeatProject& destination, int patternIndex)
    {
        juce::String text;
        juce::var parsed;

        if (const auto result = PatternSerializer::readText (file, text); result.failed())
            return result;

        if (const auto result = PatternSerializer::parseObject (text, parsed); result.failed())
            return result;

        if (PatternSerializer::isPattern (parsed))
            return PatternSerializer::fromVar (parsed, destination.patterns[static_cast<size_t> (patternIndex)].drums);

        return fromVar (parsed, file, destination);
    }
}
