// The game-unit test programs' heap rules, as the game's: the program's zero-filling operator new is linked in beside
// this file (platform/src/legacy/Heap.cpp, tests/client/CMakeLists.txt), and no leak check at exit.
//
// The game's objects live for the whole run and are never freed: its destructors are empty, and units such as
// Config::LoadSettings make lists they never delete, as the original did. The tests make the same objects, so a leak
// check at exit would list the game's own design (the server's game tests turn it off the same way,
// tests/server/CMakeLists.txt). AddressSanitizer reads these options as it starts; without it nothing calls this.
extern "C" const char* __asan_default_options()
{
    return "detect_leaks=0";
}
