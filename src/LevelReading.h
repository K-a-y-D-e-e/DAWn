#pragma once

/** The highest left and right levels since the last reading, in decibels below full scale. */
struct LevelReading
{
    static constexpr float silence = -100.0f;

    float leftDb = silence, rightDb = silence;
};
