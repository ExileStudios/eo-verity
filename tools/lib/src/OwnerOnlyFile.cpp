#include "verity/tools/OwnerOnlyFile.h"

#include "verity/tools/Text.h"

#include "NewFileBeside.h"

#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <vector>

#if defined(_WIN32)
#include <windows.h>

#include <aclapi.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace verity::tools {

namespace fs = std::filesystem;

#if defined(_WIN32)
namespace {

// The current user's SID, in a buffer the caller keeps.
std::vector<unsigned char> currentUser()
{
    HANDLE token = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) == 0) {
        throw std::runtime_error("cannot read the current user's token");
    }
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::vector<unsigned char> buffer(size);
    const BOOL ok = GetTokenInformation(token, TokenUser, buffer.data(), size, &size);
    CloseHandle(token);
    if (ok == 0) {
        throw std::runtime_error("cannot read the current user's token");
    }
    return buffer;
}

PSID sidOf(std::vector<unsigned char>& user)
{
    return reinterpret_cast<TOKEN_USER*>(user.data())->User.Sid;
}

// A new file at `where`, owner-only from its creation (CREATE_NEW: never one that is there), open for writing.
HANDLE createOwnerOnly(const fs::path& where)
{
    const std::string shown = PathToUtf8(where);
    std::vector<unsigned char> user = currentUser();
    PSID sid = sidOf(user);
    // one entry: the current user, every right; protected, so the folder's inherited entries do not apply
    const DWORD aclSize = static_cast<DWORD>(sizeof(ACL) + sizeof(ACCESS_ALLOWED_ACE) + GetLengthSid(sid));
    std::vector<unsigned char> aclBuffer(aclSize);
    auto* acl = reinterpret_cast<PACL>(aclBuffer.data());
    SECURITY_DESCRIPTOR descriptor{};
    if (InitializeAcl(acl, aclSize, ACL_REVISION) == 0 ||
        AddAccessAllowedAce(acl, ACL_REVISION, FILE_ALL_ACCESS, sid) == 0 ||
        InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION) == 0 ||
        SetSecurityDescriptorDacl(&descriptor, TRUE, acl, FALSE) == 0 ||
        SetSecurityDescriptorControl(&descriptor, SE_DACL_PROTECTED, SE_DACL_PROTECTED) == 0) {
        throw std::runtime_error("cannot make an owner-only access list for " + shown);
    }
    SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), &descriptor, FALSE};
    HANDLE file =
        CreateFileW(where.wstring().c_str(), GENERIC_WRITE, 0, &attributes, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        std::error_code ec;
        throw std::runtime_error(fs::exists(where, ec) ? shown + " exists already" : "cannot create " + shown);
    }
    return file;
}

// Writes `bytes` to the new owner-only file `where`; false (and no file) when it cannot.
bool writeNew(const fs::path& where, const std::string& bytes)
{
    HANDLE file = createOwnerOnly(where);
    std::size_t done = 0;
    bool ok = true;
    while (ok && done < bytes.size()) {
        DWORD wrote = 0;
        const auto chunk = static_cast<DWORD>(std::min<std::size_t>(bytes.size() - done, 1U << 20U));
        ok = ::WriteFile(file, bytes.data() + done, chunk, &wrote, nullptr) != 0;
        done += wrote;
    }
    ok = FlushFileBuffers(file) != 0 && ok;
    ok = CloseHandle(file) != 0 && ok;
    if (!ok) {
        std::error_code ec;
        fs::remove(where, ec);
    }
    return ok;
}

// `from` in the place of `to`: over a file that is there only with `replace`.
bool place(const fs::path& from, const fs::path& to, bool replace)
{
    const DWORD flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0U);
    return MoveFileExW(from.wstring().c_str(), to.wstring().c_str(), flags) != 0;
}

} // namespace

void CreateOwnerOnlyFile(const fs::path& path)
{
    CloseHandle(createOwnerOnly(path));
}

bool IsOwnerOnlyFile(const fs::path& path)
{
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    const std::wstring wide = path.wstring();
    if (GetNamedSecurityInfoW(wide.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &dacl, nullptr,
                              &descriptor) != ERROR_SUCCESS) {
        return false;
    }
    std::vector<unsigned char> user = currentUser();
    PSID sid = sidOf(user);
    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    bool only = dacl != nullptr && GetSecurityDescriptorControl(descriptor, &control, &revision) != 0 &&
                (control & SE_DACL_PROTECTED) != 0 && dacl->AceCount > 0;
    for (DWORD i = 0; only && i < dacl->AceCount; ++i) {
        void* ace = nullptr;
        if (GetAce(dacl, i, &ace) == 0) {
            only = false;
            break;
        }
        const auto* header = static_cast<ACE_HEADER*>(ace);
        if (header->AceType == ACCESS_ALLOWED_ACE_TYPE) {
            auto* allowed = static_cast<ACCESS_ALLOWED_ACE*>(ace);
            only = EqualSid(reinterpret_cast<PSID>(&allowed->SidStart), sid) != 0;
        }
    }
    LocalFree(descriptor);
    return only;
}

#else

namespace {

// A new file at `path`, mode 0600 from its creation (O_EXCL: never one that is there), open for writing.
int createOwnerOnly(const fs::path& path)
{
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, S_IRUSR | S_IWUSR);
    if (fd < 0) {
        std::error_code ec;
        throw std::runtime_error(fs::exists(path, ec) ? path.string() + " exists already"
                                                      : "cannot create " + path.string());
    }
    if (::fchmod(fd, S_IRUSR | S_IWUSR) != 0) { // the umask can only narrow it; set it exactly
        ::close(fd);
        ::unlink(path.c_str());
        throw std::runtime_error("cannot make " + path.string() + " owner-only");
    }
    return fd;
}

bool writeNew(const fs::path& where, const std::string& bytes)
{
    const int fd = createOwnerOnly(where);
    bool ok = true;
    std::size_t done = 0;
    while (ok && done < bytes.size()) {
        const ssize_t wrote = ::write(fd, bytes.data() + done, bytes.size() - done);
        ok = wrote > 0;
        done += ok ? static_cast<std::size_t>(wrote) : 0;
    }
    ok = ::fsync(fd) == 0 && ok;
    ok = (::close(fd) == 0) && ok;
    if (!ok) {
        ::unlink(where.c_str());
    }
    return ok;
}

// `from` in the place of `to`: over a file that is there only with `replace`. Without it, a second name made by
// link(2), which fails on a name that is there, then the first one removed.
bool place(const fs::path& from, const fs::path& to, bool replace)
{
    if (replace) {
        return ::rename(from.c_str(), to.c_str()) == 0;
    }
    if (::link(from.c_str(), to.c_str()) == 0) {
        ::unlink(from.c_str());
        return true;
    }
    if (errno == EEXIST) {
        return false;
    }
    // a file system without hard links: the name was free a moment ago
    std::error_code ec;
    return !fs::exists(to, ec) && ::rename(from.c_str(), to.c_str()) == 0;
}

} // namespace

void CreateOwnerOnlyFile(const fs::path& path)
{
    if (::close(createOwnerOnly(path)) != 0) {
        ::unlink(path.c_str());
        throw std::runtime_error("cannot create " + path.string());
    }
}

bool IsOwnerOnlyFile(const fs::path& path)
{
    struct stat st{};
    return ::stat(path.c_str(), &st) == 0 && (st.st_mode & (S_IRWXG | S_IRWXO)) == 0;
}

#endif

void WriteOwnerOnlyFile(const fs::path& path, const std::string& bytes, bool mustBeNew)
{
    const std::string shown = PathToUtf8(path);
    std::error_code ec;
    if (mustBeNew && fs::exists(path, ec)) {
        throw std::runtime_error(shown + " exists already");
    }
    const fs::path fresh = detail::NewFileBeside(path);
    if (!writeNew(fresh, bytes)) {
        throw std::runtime_error("cannot write " + shown);
    }
    if (!place(fresh, path, !mustBeNew)) {
        fs::remove(fresh, ec); // the file this call made: no part of it stays
        throw std::runtime_error(mustBeNew && fs::exists(path, ec) ? shown + " exists already"
                                                                   : "cannot write " + shown);
    }
}

} // namespace verity::tools
