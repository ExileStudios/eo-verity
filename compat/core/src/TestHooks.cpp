// Test-only hooks (compat/TestHooks.h): the file-open observer of a lockstep replay. Empty in a normal build.
#include <compat/TestHooks.h>

#if defined(VERITY_TEST_HOOKS)

#include <utility>

namespace compat::test {

namespace {
std::function<void(const char*)>& fileOpenObserver()
{
    static std::function<void(const char*)> observer;
    return observer;
}
} // namespace

void SetFileOpenObserver(std::function<void(const char*)> observer)
{
    fileOpenObserver() = std::move(observer);
}

void FileOpening(const char* fileName)
{
    if (fileOpenObserver()) {
        fileOpenObserver()(fileName);
    }
}

} // namespace compat::test

#endif
