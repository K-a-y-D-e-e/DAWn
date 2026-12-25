#include <JuceHeader.h>

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;   // Tracktion needs a message thread

    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);
    runner.runTestsInCategory ("AIDrivenDAW");

    int numFailures = 0, numPasses = 0;

    for (int i = 0; i < runner.getNumResults(); ++i)
    {
        numFailures += runner.getResult (i)->failures;
        numPasses += runner.getResult (i)->passes;
    }

    std::cout << numPasses << " checks passed, " << numFailures << " failed." << std::endl;
    return numFailures == 0 && numPasses > 0 ? 0 : 1;
}
