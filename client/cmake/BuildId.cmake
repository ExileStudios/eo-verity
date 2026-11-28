# Writes verity-version.json: the page's build id, a digest of the program and the page files (cmake -P, after each
# link), and EO Verity's version (the VERSION file). A reconnect compares the build id with the file the server
# serves then (platform/src/net/Resume.cpp); the version is for operators and the release packages.
#   -DDIR=<the page folder> -DFILES=<file,file,...> -DVERSION=<x.y.z>
string(REPLACE "," ";" _files "${FILES}")
set(_combined "")
foreach(_file IN LISTS _files)
    file(SHA256 "${DIR}/${_file}" _digest)
    string(APPEND _combined "${_file}=${_digest}\n")
endforeach()
string(SHA256 _build "${_combined}")
string(SUBSTRING "${_build}" 0 16 _build)
file(WRITE "${DIR}/verity-version.json" "{\"build\": \"${_build}\", \"version\": \"${VERSION}\"}\n")
