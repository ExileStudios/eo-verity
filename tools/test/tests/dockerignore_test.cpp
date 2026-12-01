// server/docker/Dockerfile.dockerignore lets in every folder the Docker build's CMake adds: the root CMakeLists.txt's
// add_subdirectory calls, except those inside a block the image never builds (tests, the client, the bootstrap
// tools, the browser build, the test hooks). 1.3.0's host tools (tools/, client/tools/assets, tests/tools/cpp) were
// left out of the build context and the image's configure stopped at "not an existing directory".
#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using verity::tools::ReadFile;
using verity::tools::SplitLines;
using verity::tools::StripBlanks;

const fs::path& Repo()
{
    static const fs::path repo = fs::path(reinterpret_cast<const char8_t*>(VERITY_SOURCE_ROOT));
    return repo;
}

// The folders the image's configure adds.
std::vector<std::string> ImageFolders()
{
    static const std::vector<std::string> kNotInTheImage = {
        "VERITY_BUILD_TESTS", "VERITY_BUILD_CLIENT", "VERITY_TOOLS_BOOTSTRAP", "EMSCRIPTEN", "VERITY_TEST_HOOKS"};
    std::vector<bool> skipped; // one per open if(), true when it or an outer one is not in the image
    std::vector<std::string> folders;
    for (const std::string& raw : SplitLines(ReadFile(Repo() / "CMakeLists.txt"))) {
        const std::string line = StripBlanks(raw);
        const bool outer = !skipped.empty() && skipped.back();
        if (line.starts_with("if(")) {
            const bool notInImage =
                std::any_of(kNotInTheImage.begin(), kNotInTheImage.end(),
                            [&](const std::string& name) { return line.find(name) != std::string::npos; });
            skipped.push_back(outer || notInImage);
        } else if (line.starts_with("endif(")) {
            skipped.pop_back();
        } else if (line.starts_with("add_subdirectory(") && !outer) {
            folders.push_back(line.substr(17, line.find(')') - 17));
        }
    }
    return folders;
}

TEST(DockerIgnore, TheImageBuildSeesEveryFolderItsCMakeAdds)
{
    std::vector<std::string> allowed;
    for (const std::string& raw : SplitLines(ReadFile(Repo() / "server/docker/Dockerfile.dockerignore"))) {
        const std::string line = StripBlanks(raw);
        if (line.starts_with('!') && line.ends_with("/**")) {
            allowed.push_back(line.substr(1, line.size() - 4));
        }
    }
    const std::vector<std::string> folders = ImageFolders();
    EXPECT_NE(std::find(folders.begin(), folders.end(), "server"), folders.end());
    EXPECT_NE(std::find(folders.begin(), folders.end(), "tools"), folders.end());
    for (const std::string& folder : folders) {
        const bool in = std::any_of(allowed.begin(), allowed.end(), [&](const std::string& prefix) {
            return folder == prefix || folder.starts_with(prefix + "/");
        });
        EXPECT_TRUE(in) << folder << " is added by CMakeLists.txt but not let into the Docker build's context";
    }
}

} // namespace
