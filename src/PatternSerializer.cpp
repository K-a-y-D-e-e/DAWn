#include "PatternSerializer.h"

#include <cmath>

namespace
{
    constexpr auto schemaName = "ai-daw.step-pattern";
    constexpr int schemaVersion = 1;
    constexpr int maxStepLengthTicks = 3840;          // one 4/4 bar at PPQ 960
    constexpr double minSwingPercent = 50.0;          // straight
    constexpr double maxSwingPercent = 75.0;
    constexpr juce::int64 maxFileBytes = 1024 * 1024;

    juce::Result fail (const juce::String& message)    { return juce::Result::fail (message); }

    bool readInt (const juce::var& value, int minimum, int maximum, int& result)
    {
        if (! (value.isInt() || value.isInt64() || value.isDouble()))
            return false;

        const auto number = static_cast<double> (value);

        if (! (number >= minimum && number <= maximum) || std::floor (number) != number)
            return false;

        result = static_cast<int> (number);
        return true;
    }

    const juce::Array<juce::var>* readStepArray (const juce::var& lane, const char* name)
    {
        const auto* array = lane[name].getArray();
        return array != nullptr && array->size() == DrumPattern::numSteps ? array : nullptr;
    }

    juce::Result readLane (const juce::var& source, int lane, DrumPattern& pattern)
    {
        const juce::String prefix = "Lane '" + juce::String (pattern.getLane (lane).id) + "': ";
        const int maxOffset = pattern.getStepLengthTicks() - 1;

        int note = 0;

        if (! readInt (source["midi_note"], 0, 127, note))
            return fail (prefix + "midi_note must be 0-127.");

        const auto* enabled    = readStepArray (source, "enabled");
        const auto* velocities = readStepArray (source, "velocities");
        const auto* offsets    = readStepArray (source, "micro_offsets_ticks");

        if (enabled == nullptr || velocities == nullptr || offsets == nullptr)
            return fail (prefix + "enabled, velocities and micro_offsets_ticks need 16 entries each.");

        pattern.setMidiNote (lane, note);

        for (int i = 0; i < DrumPattern::numSteps; ++i)
        {
            DrumPattern::Step step;
            const auto& isOn = enabled->getReference (i);

            if (! isOn.isBool())
                return fail (prefix + "enabled entries must be true or false.");

            step.enabled = static_cast<bool> (isOn);

            if (! readInt (velocities->getReference (i), 0, 127, step.velocity))
                return fail (prefix + "velocities must be 0-127.");

            if (step.enabled && step.velocity == 0)
                return fail (prefix + "an enabled step cannot have velocity 0.");

            if (! readInt (offsets->getReference (i), -maxOffset, maxOffset, step.microOffsetTicks))
                return fail (prefix + "micro offsets must be shorter than one step.");

            pattern.setStep (lane, i, step);
        }

        return juce::Result::ok();
    }

    /** JUCE's parser stops after the first value, so check that nothing follows it. */
    bool isSingleObject (const juce::String& text)
    {
        auto p = text.getCharPointer().findEndOfWhitespace();
        int depth = 0;
        juce::juce_wchar quote = 0;

        if (*p != '{')
            return false;

        while (! p.isEmpty())
        {
            const auto c = p.getAndAdvance();

            if (quote != 0)
            {
                if (c == '\\' && ! p.isEmpty())  ++p;
                else if (c == quote)             quote = 0;
            }
            else if (c == '"' || c == '\'')      quote = c;
            else if (c == '{' || c == '[')       ++depth;
            else if (c == '}' || c == ']')
            {
                if (--depth == 0)
                    return p.findEndOfWhitespace().isEmpty();
            }
        }

        return false;
    }
}

namespace PatternSerializer
{
    juce::var toVar (const DrumPattern& pattern)
    {
        juce::Array<juce::var> lanes;

        for (int i = 0; i < DrumPattern::numLanes; ++i)
        {
            const auto& lane = pattern.getLane (i);
            juce::Array<juce::var> enabled, velocities, offsets;

            for (const auto& step : lane.steps)
            {
                enabled.add (step.enabled);
                velocities.add (step.velocity);
                offsets.add (step.microOffsetTicks);
            }

            auto* object = new juce::DynamicObject();
            object->setProperty ("id", juce::String (lane.id));
            object->setProperty ("midi_note", lane.midiNote);
            object->setProperty ("enabled", enabled);
            object->setProperty ("velocities", velocities);
            object->setProperty ("micro_offsets_ticks", offsets);
            lanes.add (juce::var (object));
        }

        auto* root = new juce::DynamicObject();
        root->setProperty ("schema", juce::String (schemaName));
        root->setProperty ("version", schemaVersion);
        root->setProperty ("steps", DrumPattern::numSteps);
        root->setProperty ("step_length_ticks", pattern.getStepLengthTicks());
        root->setProperty ("swing_percent", pattern.getSwingPercent());
        root->setProperty ("lanes", lanes);
        return juce::var (root);
    }

    juce::Result fromVar (const juce::var& source, DrumPattern& destination)
    {
        if (source.getDynamicObject() == nullptr)
            return fail ("The document is not a JSON object.");

        if (! isPattern (source))
            return fail ("Not an ai-daw.step-pattern file.");

        int version = 0, steps = 0, stepLength = 0;

        if (! readInt (source["version"], schemaVersion, schemaVersion, version))
            return fail ("Unsupported pattern version.");

        if (! readInt (source["steps"], DrumPattern::numSteps, DrumPattern::numSteps, steps))
            return fail ("The pattern must have exactly 16 steps.");

        if (! readInt (source["step_length_ticks"], 1, maxStepLengthTicks, stepLength))
            return fail ("step_length_ticks must be 1-3840.");

        const auto& swing = source["swing_percent"];
        const bool swingIsNumber = swing.isInt() || swing.isInt64() || swing.isDouble();
        const auto swingValue = swingIsNumber ? static_cast<double> (swing) : 0.0;

        if (! (swingValue >= minSwingPercent && swingValue <= maxSwingPercent))
            return fail ("swing_percent must be 50-75.");

        const auto* lanes = source["lanes"].getArray();

        if (lanes == nullptr || lanes->isEmpty())
            return fail ("The pattern has no lanes.");

        DrumPattern loaded;   // only copied to the destination if everything is valid
        loaded.setStepLengthTicks (stepLength);
        loaded.setSwingPercent (swingValue);

        juce::StringArray seenIds;

        for (const auto& lane : *lanes)
        {
            const auto id = lane["id"].toString();
            const int index = findLane (loaded, id);

            if (index < 0)
                return fail ("Unknown or missing lane id.");

            if (seenIds.contains (id))
                return fail ("Duplicate lane id '" + id + "'.");

            seenIds.add (id);

            if (const auto result = readLane (lane, index, loaded); result.failed())
                return result;
        }

        destination = loaded;
        return juce::Result::ok();
    }

    juce::String toJson (const DrumPattern& pattern)
    {
        return juce::JSON::toString (toVar (pattern));
    }

    bool isPattern (const juce::var& source)
    {
        return source["schema"].isString() && source["schema"].toString() == schemaName;
    }

    int findLane (const DrumPattern& pattern, const juce::String& id)
    {
        for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
            if (id == pattern.getLane (lane).id)
                return lane;

        return -1;
    }

    juce::Result parseObject (const juce::String& text, juce::var& result)
    {
        if (! isSingleObject (text) || juce::JSON::parse (text, result).failed())
            return fail ("The file is not valid JSON.");

        return juce::Result::ok();
    }

    juce::Result readText (const juce::File& file, juce::String& result)
    {
        if (! file.existsAsFile())
            return fail ("The file does not exist.");

        if (file.getSize() > maxFileBytes)
            return fail ("The file is too large.");

        result = file.loadFileAsString();
        return juce::Result::ok();
    }

    juce::Result writeText (const juce::String& text, const juce::File& file)
    {
        // replaceWithText writes a temporary file first, so a failed save keeps the old one.
        if (! file.replaceWithText (text, false, false, "\n"))
            return fail ("Could not write the file.");

        return juce::Result::ok();
    }

    juce::Result fromJson (const juce::String& text, DrumPattern& destination)
    {
        juce::var parsed;

        if (const auto result = parseObject (text, parsed); result.failed())
            return result;

        return fromVar (parsed, destination);
    }
}
