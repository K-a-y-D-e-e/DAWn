#include "ProjectSerializer.h"
#include "PatternSerializer.h"

namespace
{
    constexpr auto schemaName = "ai-daw.project";
    constexpr int schemaVersion = 1;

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

        return juce::Result::ok();
    }

    juce::Result fromVar (const juce::var& source, const juce::File& projectFile, BeatProject& destination)
    {
        if (source["schema"] != juce::var (schemaName))
            return fail ("Not an ai-daw.project file.");

        double version = 0.0;

        if (! readNumber (source["version"], schemaVersion, schemaVersion, version))
            return fail ("Unsupported project version.");

        BeatProject loaded;   // only copied to the destination if everything is valid

        if (! readNumber (source["tempo_bpm"], BeatProject::minTempoBpm, BeatProject::maxTempoBpm, loaded.tempoBpm))
            return fail ("tempo_bpm must be 20-300.");

        if (const auto result = PatternSerializer::fromVar (source["pattern"], loaded.pattern); result.failed())
            return result;

        const auto* channels = source["channels"].getArray();

        if (channels == nullptr)
            return fail ("The project has no channels.");

        juce::StringArray seenIds;

        for (const auto& channel : *channels)
        {
            const auto id = channel["id"].toString();
            const int lane = PatternSerializer::findLane (loaded.pattern, id);

            if (lane < 0)
                return fail ("Unknown or missing channel id.");

            if (seenIds.contains (id))
                return fail ("Duplicate channel id '" + id + "'.");

            seenIds.add (id);

            if (const auto result = readChannel (channel, projectFile, loaded.channels[static_cast<size_t> (lane)]); result.failed())
                return fail ("Channel '" + id + "': " + result.getErrorMessage());
        }

        destination = loaded;
        return juce::Result::ok();
    }
}

namespace ProjectSerializer
{
    juce::String toJson (const BeatProject& project, const juce::File& projectFile)
    {
        juce::Array<juce::var> channels;

        for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
        {
            const auto& channel = project.channels[static_cast<size_t> (lane)];

            auto* object = new juce::DynamicObject();
            object->setProperty ("id", juce::String (project.pattern.getLane (lane).id));
            object->setProperty ("sample", sampleToVar (channel.sample, projectFile));
            object->setProperty ("volume_db", channel.volumeDb);
            object->setProperty ("pan", channel.pan);
            object->setProperty ("muted", channel.muted);
            object->setProperty ("soloed", channel.soloed);
            channels.add (juce::var (object));
        }

        auto* root = new juce::DynamicObject();
        root->setProperty ("schema", juce::String (schemaName));
        root->setProperty ("version", schemaVersion);
        root->setProperty ("tempo_bpm", project.tempoBpm);
        root->setProperty ("channels", channels);
        root->setProperty ("pattern", PatternSerializer::toVar (project.pattern));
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

    juce::Result loadFromFile (const juce::File& file, BeatProject& destination)
    {
        juce::String text;
        juce::var parsed;

        if (const auto result = PatternSerializer::readText (file, text); result.failed())
            return result;

        if (const auto result = PatternSerializer::parseObject (text, parsed); result.failed())
            return result;

        if (PatternSerializer::isPattern (parsed))
            return PatternSerializer::fromVar (parsed, destination.pattern);

        return fromVar (parsed, file, destination);
    }
}
