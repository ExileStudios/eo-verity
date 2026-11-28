# Unit tests: doctest, pinned by archive hash. Native tests run directly (and under ASan+UBSan with
# VERITY_SANITIZE); the web build runs the same tests under node.

include(FetchContent)
set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)
set(DOCTEST_WITH_TESTS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(doctest
    URL "https://github.com/doctest/doctest/archive/refs/tags/v2.5.3.zip"
    URL_HASH SHA256=5ddeafa34bece65b9f2e5207186fa70cd8ca44c00f41ae2c25e6e50b427c2b79
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM)
FetchContent_MakeAvailable(doctest)
add_library(verity_doctest INTERFACE)
target_link_libraries(verity_doctest INTERFACE doctest::doctest)

enable_testing()
