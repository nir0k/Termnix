// The main window tests: one window on a library of its own, driven by the classes in turn
// (MainWindowTest.h), each going on from where the one before left it.

#include "MainWindowTest.h"

int main(int argc, char **argv)
{
    return runMainWindowTests(
        argc, argv,
        {runPagesTests, runTabsTests, runPreferencesTests, runSessionTests, runSecurityTests});
}
