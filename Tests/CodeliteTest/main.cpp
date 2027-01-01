#define DOCTEST_CONFIG_IMPLEMENT

#include <doctest.h>
#include <wx/log.h>

int main(int argc, char** argv)
{
    // An error that wxWidgets logs goes to the console. On Windows, the default is a message box, and a test run would
    // wait for someone to close it
    delete wxLog::SetActiveTarget(new wxLogStderr);
    return doctest::Context(argc, argv).run();
}
