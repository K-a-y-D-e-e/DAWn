#include <JuceHeader.h>

/** Runs all tests, or only those whose name is given. Those of the installed app only run by name. */
int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juce;   // Tracktion needs a message thread

    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);

    juce::Array<juce::UnitTest*> tests;

    for (auto* test : juce::UnitTest::getAllTests())
        if (argc < 2 ? test->getCategory() == "AIDrivenDAW" : test->getName() == argv[1])
            tests.add (test);

    runner.runTests (tests);

    int numFailures = 0, numPasses = 0;

    for (int i = 0; i < runner.getNumResults(); ++i)
    {
        numFailures += runner.getResult (i)->failures;
        numPasses += runner.getResult (i)->passes;
    }

    std::cout << numPasses << " checks passed, " << numFailures << " failed." << std::endl;
    return numFailures == 0 && numPasses > 0 ? 0 : 1;
}
