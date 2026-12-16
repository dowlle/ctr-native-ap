#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include <platform/native_custom_package.h>
#include <platform/native_custom_offline.h>
#include "native_track_identity.hpp"
#include "native_xdelta_names.hpp"
#include "native_xdelta_legacy_titles.hpp"
#include <platform/native_custom_music.h>
#include <platform/native_sha256.h>
extern "C" {
#include <platform/native_custom_content_verify.h>
}
#include <nlohmann/json.hpp>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>
#include <atomic>
#include <array>
#include <chrono>
#include <future>
#include <memory>
#include <algorithm>
#include <map>
#include <mutex>
#include <filesystem>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#include <sys/syscall.h>
#include <dirent.h>
#endif

namespace {
bool revision_name(const std::string &name)
{
    return name.size() == 64 && name.find_first_not_of("0123456789abcdef") == std::string::npos;
}
#ifdef CTR_PACKAGE_TESTING
thread_local int installFailureCountdown = -1;
extern "C" void CustomPackage_TestInstallFailure(int checkpoints) { installFailureCountdown = checkpoints; }
#endif
void install_checkpoint()
{
#ifdef CTR_PACKAGE_TESTING
    if (installFailureCountdown == 0) throw std::runtime_error("Injected package install interruption");
    if (installFailureCountdown > 0) --installFailureCountdown;
#endif
}
std::vector<std::string> components(const std::string &path)
{
    std::vector<std::string> parts;
    size_t start = 0;
    while (start < path.size())
    {
        auto end = path.find('/', start);
        auto part = path.substr(start, end == std::string::npos ? end : end - start);
        if (part.empty() || part == "." || part == ".." || part.find('\\') != std::string::npos)
            throw std::runtime_error("Ambiguous package directory component");
        parts.push_back(part);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return parts;
}

#ifdef _WIN32
struct Handle
{
    HANDLE value;
    explicit Handle(HANDLE handle) : value(handle) { if (value == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot open package path"); }
    ~Handle() { CloseHandle(value); }
    Handle(const Handle &) = delete;
    Handle &operator=(const Handle &) = delete;
    Handle(Handle &&other) noexcept : value(other.value) { other.value = INVALID_HANDLE_VALUE; }
};

std::wstring wide(const std::string &text)
{
    int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), (int)text.size(), nullptr, 0);
    if (!size) throw std::runtime_error("Package directory is not valid UTF-8");
    std::wstring result((size_t)size, 0);
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), (int)text.size(), &result[0], size) != size)
        throw std::runtime_error("Package directory conversion failed");
    return result;
}

Handle open_windows(const std::wstring &path, bool directory, bool renameable = false)
{
    Handle result(CreateFileW(path.c_str(), (directory ? FILE_READ_ATTRIBUTES : GENERIC_READ) | (renameable ? DELETE : 0),
        FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | (directory ? FILE_FLAG_BACKUP_SEMANTICS : 0), nullptr));
    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(result.value, &info) || GetFileType(result.value) != FILE_TYPE_DISK ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        bool(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != directory)
        throw std::runtime_error("Package path is reparse-pointed or has wrong file type");
    return result;
}

struct Directory
{
    std::wstring path;
    std::vector<Handle> pinned;
    explicit Directory(std::string root, bool renameable = false)
    {
        for (char &c : root) if (c == '\\') c = '/';
        if (root.size() < 3 || root[1] != ':' || root[2] != '/' ||
            !((root[0] >= 'A' && root[0] <= 'Z') || (root[0] >= 'a' && root[0] <= 'z')))
            throw std::runtime_error("Package directory needs an absolute Windows drive path");
        path = L"\\\\?\\" + wide(root.substr(0, 3));
        path.back() = L'\\';
        pinned.push_back(open_windows(path, true));
        const auto parts = components(root.substr(3));
        for (size_t i = 0; i < parts.size(); i++)
        {
            const auto &part = parts[i];
            if (part.find(':') != std::string::npos || part.back() == '.' || part.back() == ' ')
                throw std::runtime_error("Ambiguous Windows package directory");
            if (path.back() != L'\\') path += L'\\';
            path += wide(part);
            pinned.push_back(open_windows(path, true, renameable && i + 1 == parts.size()));
        }
    }
    std::wstring child(const std::string &name) const { return path + (path.back() == L'\\' ? L"" : L"\\") + wide(name); }
    std::vector<std::string> revisions()
    {
        WIN32_FIND_DATAW data;
        HANDLE search = FindFirstFileW(child("*").c_str(), &data);
        if (search == INVALID_HANDLE_VALUE)
        {
            if (GetLastError() == ERROR_FILE_NOT_FOUND) return {};
            throw std::runtime_error("Cannot enumerate package store");
        }
        std::vector<std::string> names;
        try
        {
            do
            {
                std::string name;
                for (size_t i = 0; data.cFileName[i] && i < 65; i++)
                {
                    if (data.cFileName[i] > 127) { name.clear(); break; }
                    name += (char)data.cFileName[i];
                }
                if (!revision_name(name)) continue;
                if (names.size() == 1024) throw std::runtime_error("Package store exceeds 1024 revisions");
                names.push_back(name);
            } while (FindNextFileW(search, &data));
            if (GetLastError() != ERROR_NO_MORE_FILES) throw std::runtime_error("Package store enumeration failed");
        }
        catch (...) { FindClose(search); throw; }
        FindClose(search);
        std::sort(names.begin(), names.end());
        return names;
    }
    bool exists(const std::string &name)
    {
        if (GetFileAttributesW(child(name).c_str()) != INVALID_FILE_ATTRIBUTES) return true;
        if (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND) return false;
        throw std::runtime_error("Cannot inspect existing package revision");
    }
    bool mkdir(const std::string &name)
    {
        if (CreateDirectoryW(child(name).c_str(), nullptr)) return true;
        if (GetLastError() == ERROR_ALREADY_EXISTS) return false;
        throw std::runtime_error("Cannot create package staging directory");
    }
    void write(const std::string &relative, const void *data, size_t size)
    {
        auto parts = components(relative);
        std::wstring current = path;
        std::vector<Handle> directories;
        for (size_t i = 0; i + 1 < parts.size(); i++)
        {
            if (current.back() != L'\\') current += L'\\';
            current += wide(parts[i]);
            if (!CreateDirectoryW(current.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
                throw std::runtime_error("Cannot create package payload directory");
            directories.push_back(open_windows(current, true));
        }
        if (current.back() != L'\\') current += L'\\';
        Handle file(CreateFileW((current + wide(parts.back())).c_str(), GENERIC_WRITE, 0, nullptr,
                                CREATE_NEW, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        DWORD written = 0;
        if (!WriteFile(file.value, data, (DWORD)size, &written, nullptr) || written != size || !FlushFileBuffers(file.value))
            throw std::runtime_error("Package payload write/flush failed");
    }
    void publish(Directory &stage, const std::string &, const std::string &name)
    {
        auto destination = child(name);
        std::vector<unsigned char> storage(sizeof(FILE_RENAME_INFO) + destination.size() * sizeof(wchar_t), 0);
        auto *info = reinterpret_cast<FILE_RENAME_INFO *>(storage.data());
        info->ReplaceIfExists = FALSE;
        info->RootDirectory = nullptr;
        info->FileNameLength = (DWORD)(destination.size() * sizeof(wchar_t));
        std::memcpy(info->FileName, destination.data(), info->FileNameLength);
        if (!SetFileInformationByHandle(stage.pinned.back().value, FileRenameInfo, info, (DWORD)storage.size()))
            throw std::runtime_error("Cannot publish package without replacement (Windows error " + std::to_string(GetLastError()) + ")");
    }
    bool replace_file(const std::string &source, const std::string &target)
    {
        return MoveFileExW(child(source).c_str(), child(target).c_str(),
                           MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    }
    void discard_file(const std::string &name) { DeleteFileW(child(name).c_str()); }
    Handle lock_music()
    {
        Handle lock(CreateFileW(child(".lock").c_str(), GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        BY_HANDLE_FILE_INFORMATION info;
        OVERLAPPED offset{};
        if (GetFileType(lock.value) != FILE_TYPE_DISK || !GetFileInformationByHandle(lock.value, &info) ||
            (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) ||
            !LockFileEx(lock.value, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &offset))
            throw std::runtime_error("Cannot lock restored music");
        return lock;
    }
    void sync_publication() {} // Payloads were flushed; do not claim a Windows directory-flush guarantee.
    Handle open_input(const std::string &relative, std::vector<Handle> &directories)
    {
        auto parts = components(relative);
        if (parts.empty()) throw std::runtime_error("Package file path required");
        std::wstring current = path;
        for (size_t i = 0; i + 1 < parts.size(); i++)
        {
            if (current.back() != L'\\') current += L'\\';
            current += wide(parts[i]);
            directories.push_back(open_windows(current, true));
        }
        if (current.back() != L'\\') current += L'\\';
        return open_windows(current + wide(parts.back()), false);
    }
    std::vector<unsigned char> read(const std::string &relative, size_t maximum)
    {
        std::vector<Handle> directories;
        auto file = open_input(relative, directories);
        LARGE_INTEGER size;
        if (!GetFileSizeEx(file.value, &size) || size.QuadPart <= 0 || (unsigned long long)size.QuadPart > maximum)
            throw std::runtime_error("Package file size outside bounds");
        std::vector<unsigned char> bytes((size_t)size.QuadPart);
        DWORD got = 0;
        if (!ReadFile(file.value, bytes.data(), (DWORD)bytes.size(), &got, nullptr) || got != bytes.size())
            throw std::runtime_error("Package file short read");
        unsigned char extra;
        if (!ReadFile(file.value, &extra, 1, &got, nullptr) || got)
            throw std::runtime_error("Package file grew during read");
        return bytes;
    }
};
#else
struct Handle
{
    int value;
    explicit Handle(int fd) : value(fd)
    {
        if (value >= 0) return;
        const int saved = errno;
        if (saved == ENOENT) throw std::runtime_error("Package file or directory is missing");
        if (saved == EACCES || saved == EPERM) throw std::runtime_error("Package path access was denied");
        if (saved == ELOOP) throw std::runtime_error("Package path contains a symbolic link");
        throw std::runtime_error(std::string("Cannot open package path: ") + std::strerror(saved));
    }
    ~Handle() { if (value >= 0) close(value); }
    Handle(const Handle &) = delete;
    Handle &operator=(const Handle &) = delete;
    Handle(Handle &&other) noexcept : value(other.value) { other.value = -1; }
    Handle &operator=(Handle &&other) noexcept
    {
        if (value >= 0) close(value);
        value = other.value; other.value = -1; return *this;
    }
};
constexpr int directoryFlags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
struct Directory
{
    Handle root;
    explicit Directory(const std::string &path, bool = false) : root(open("/", directoryFlags))
    {
        if (path.empty() || path[0] != '/') throw std::runtime_error("Package directory must be absolute");
        for (const auto &part : components(path.substr(1)))
            root = Handle(openat(root.value, part.c_str(), directoryFlags));
    }
    std::vector<std::string> revisions()
    {
        int copy = dup(root.value);
        if (copy < 0) throw std::runtime_error("Cannot duplicate package store handle");
        DIR *directory = fdopendir(copy);
        if (!directory) { close(copy); throw std::runtime_error("Cannot enumerate package store"); }
        std::vector<std::string> names;
        try
        {
            for (;;)
            {
                errno = 0;
                auto *entry = readdir(directory);
                if (!entry)
                {
                    if (errno) throw std::runtime_error("Package store enumeration failed");
                    break;
                }
                if (!revision_name(entry->d_name)) continue;
                if (names.size() == 1024) throw std::runtime_error("Package store exceeds 1024 revisions");
                names.emplace_back(entry->d_name);
            }
        }
        catch (...) { closedir(directory); throw; }
        closedir(directory);
        std::sort(names.begin(), names.end());
        return names;
    }
    bool exists(const std::string &name)
    {
        struct stat info;
        if (!fstatat(root.value, name.c_str(), &info, AT_SYMLINK_NOFOLLOW)) return true;
        if (errno == ENOENT) return false;
        throw std::runtime_error("Cannot inspect existing package revision");
    }
    bool mkdir(const std::string &name)
    {
        if (!mkdirat(root.value, name.c_str(), 0700)) return true;
        if (errno == EEXIST) return false;
        throw std::runtime_error("Cannot create package staging directory");
    }
    void write(const std::string &relative, const void *data, size_t size)
    {
        auto parts = components(relative);
        Handle directory(dup(root.value));
        for (size_t i = 0; i + 1 < parts.size(); i++)
        {
            if (mkdirat(directory.value, parts[i].c_str(), 0700) && errno != EEXIST)
                throw std::runtime_error("Cannot create package payload directory");
            if (fsync(directory.value)) throw std::runtime_error("Package directory sync failed");
            directory = Handle(openat(directory.value, parts[i].c_str(), directoryFlags));
        }
        Handle file(openat(directory.value, parts.back().c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
        size_t offset = 0;
        while (offset < size)
        {
            auto count = ::write(file.value, (const unsigned char *)data + offset, size - offset);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) throw std::runtime_error("Package payload write failed");
            offset += (size_t)count;
        }
        if (fsync(file.value) || fsync(directory.value)) throw std::runtime_error("Package payload sync failed");
    }
    void publish(Directory &stage, const std::string &stageName, const std::string &name)
    {
        if (fsync(stage.root.value)) throw std::runtime_error("Package staging sync failed");
        // Linux RENAME_NOREPLACE. Never fall back to overwriting rename().
        if (syscall(SYS_renameat2, root.value, stageName.c_str(), root.value, name.c_str(), 1u))
            throw std::runtime_error("Cannot publish package without replacement");
    }
    bool replace_file(const std::string &source, const std::string &target)
    {
        return renameat(root.value, source.c_str(), root.value, target.c_str()) == 0;
    }
    void discard_file(const std::string &name) { unlinkat(root.value, name.c_str(), 0); }
    Handle lock_music()
    {
        Handle lock(openat(root.value, ".lock", O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600));
        struct stat info;
        if (fstat(lock.value, &info) || !S_ISREG(info.st_mode))
            throw std::runtime_error("Cannot lock restored music");
        int result;
        do { result = flock(lock.value, LOCK_EX); } while (result && errno == EINTR);
        if (result) throw std::runtime_error("Cannot lock restored music");
        return lock;
    }
    void sync_publication()
    {
        if (fsync(root.value)) throw std::runtime_error("Revision published but store sync failed; verify before retry");
    }
    Handle open_input(const std::string &relative)
    {
        auto parts = components(relative);
        if (parts.empty()) throw std::runtime_error("Package file path required");
        Handle directory(dup(root.value));
        for (size_t i = 0; i + 1 < parts.size(); i++)
            directory = Handle(openat(directory.value, parts[i].c_str(), directoryFlags));
        return Handle(openat(directory.value, parts.back().c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
    }
    std::vector<unsigned char> read(const std::string &relative, size_t maximum)
    {
        auto file = open_input(relative);
        struct stat info;
        if (fstat(file.value, &info) || !S_ISREG(info.st_mode) || info.st_size <= 0 || (unsigned long long)info.st_size > maximum)
            throw std::runtime_error("Package input is not a bounded regular file");
        std::vector<unsigned char> bytes((size_t)info.st_size);
        size_t offset = 0;
        while (offset < bytes.size())
        {
            auto got = ::read(file.value, bytes.data() + offset, bytes.size() - offset);
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) throw std::runtime_error("Package file short read");
            offset += (size_t)got;
        }
        unsigned char extra;
        ssize_t got;
        do { got = ::read(file.value, &extra, 1); } while (got < 0 && errno == EINTR);
        if (got != 0) throw std::runtime_error("Package file changed during read");
        return bytes;
    }
};
#endif
constexpr const char *musicDirectory = ".saphi-music";

std::string music_hash(const void *bytes, size_t size)
{
    unsigned char digest[32];
    char hex[65];
    NativeSha256_Buffer(bytes, size, digest);
    NativeSha256_ToHex(digest, hex);
    return hex;
}

std::vector<unsigned char> read_local_music(Directory &directory, const char *pin,
                                           std::string *hash = nullptr, int *media = nullptr)
{
    try
    {
        if (!directory.exists(musicDirectory)) return {};
        const auto metadata = directory.read(".saphi-music/source.json", 1024);
        const auto source = nlohmann::json::parse(metadata);
        if (source.at("schema_version") != 1 || source.at("package_pin") != pin ||
            !source.at("media_id").is_number_integer() || source["media_id"] <= 0 ||
            source["media_id"] > 2147483647 || !source.at("bytes").is_number_integer()) return {};
        const auto sha = source.at("sha256").get<std::string>();
        if (!revision_name(sha)) return {};
        auto bytes = directory.read(std::string(musicDirectory) + "/" + sha + ".sca", CTR_SCA_MAX_BYTES);
        if (source["bytes"] != bytes.size() || music_hash(bytes.data(), bytes.size()) != sha) return {};
        if (hash) *hash = sha;
        if (media) *media = source["media_id"].get<int>();
        return bytes;
    }
    catch (const std::exception &) { return {}; }
}

bool manifest_has_music(const CustomPackageManifest &manifest)
{
    return std::any_of(manifest.files, manifest.files + manifest.count,
        [](const CustomPackageFile &file) { return !std::strcmp(file.role, "sca"); });
}
}

extern "C" int CustomPackage_SetLocalAudio(CustomPackageOwned *package, const void *data, size_t size);

extern "C" int CustomPackage_AcquireDirectory(const char *path, const char *expected,
    CustomPackageOwned **out, char *error, size_t errorSize)
{
    if (error && errorSize) error[0] = 0;
    try
    {
        if (!path || std::strlen(path) > 32700 || !out || *out)
            throw std::runtime_error("Expected bounded directory and empty package output");
        Directory directory(path);
        auto json = directory.read("manifest.json", 65536);
        CustomPackageManifest manifest;
        if (!CustomPackage_ParseManifest((const char *)json.data(), json.size(), expected, &manifest, error, errorSize)) return 0;
        std::vector<std::vector<unsigned char>> buffers;
        std::vector<CustomPackageInput> inputs;
        buffers.reserve(manifest.count);
        for (unsigned int i = 0; i < manifest.count; i++)
        {
            const auto &file = manifest.files[i];
            buffers.push_back(directory.read(file.path, file.bytes));
            inputs.push_back({file.role, buffers.back().data(), buffers.back().size()});
        }
        if (!CustomPackage_AcquireBuffers((const char *)json.data(), json.size(), expected,
            inputs.data(), inputs.size(), out, error, errorSize)) return 0;
        if (!manifest_has_music(manifest))
        {
            auto audio = read_local_music(directory, manifest.sha256);
            if (!audio.empty()) CustomPackage_SetLocalAudio(*out, audio.data(), audio.size());
        }
        return 1;
    }
    catch (const std::exception &exception)
    {
        if (error && errorSize) std::snprintf(error, errorSize, "%s", exception.what());
        return 0;
    }
}

extern "C" int CustomPackage_InstallMusic(const char *path, const char *pin, const void *data,
    size_t size, const char *sha256, int mediaID, const char *previousSha256)
{
    try
    {
        if (!path || std::strlen(path) > 32000 || !pin || !revision_name(pin) || !data ||
            !size || size > CTR_SCA_MAX_BYTES || !sha256 || !revision_name(sha256) || mediaID <= 0 ||
            music_hash(data, size) != sha256) return 0;
        Directory directory(path);
        const auto json = directory.read("manifest.json", 65536);
        CustomPackageManifest manifest;
        if (!CustomPackage_ParseManifest((const char *)json.data(), json.size(), pin, &manifest, nullptr, 0) ||
            manifest_has_music(manifest)) return 0;
        auto existing = [&] {
            int media = 0;
            std::string hash;
            auto bytes = read_local_music(directory, pin, &hash, &media);
            if (bytes.empty()) return 0;
            if (bytes.size() != size || hash != sha256)
                return previousSha256 && hash == previousSha256 ? 0 : -1;
            return media == mediaID ? 2 : 0;
        };
        directory.mkdir(musicDirectory);
        Directory music(std::string(path) + "/" + musicDirectory);
        const auto lock = music.lock_music();
        if (const int result = existing()) return result == 2 ? 2 : 0;

        static std::atomic<unsigned long> serial{0};
#ifdef _WIN32
        const auto process = GetCurrentProcessId();
#else
        const auto process = getpid();
#endif
        const auto stage = ".pending-" + std::to_string(process) + "-" + std::to_string(++serial);
        const auto audioStage = stage + ".sca";
        const auto sourceStage = stage + ".json";
        const auto source = nlohmann::json({{"schema_version", 1}, {"package_pin", pin},
            {"media_id", mediaID}, {"bytes", size}, {"sha256", sha256}}).dump();
        bool audioStaged = false, sourceStaged = false;
        try
        {
            install_checkpoint();
            music.write(audioStage, data, size);
            audioStaged = true;
            install_checkpoint();
            music.write(sourceStage, source.data(), source.size());
            sourceStaged = true;
            install_checkpoint();
            // Publish bytes by digest first. Every committed source record
            // names complete bytes, including when two clients write at once.
            if (!music.replace_file(audioStage, std::string(sha256) + ".sca"))
                throw std::runtime_error("Cannot publish restored audio");
            audioStaged = false;
            music.sync_publication();
            if (!music.replace_file(sourceStage, "source.json"))
                throw std::runtime_error("Cannot publish restored audio source");
            sourceStaged = false;
            music.sync_publication();
            directory.sync_publication();
            return 1;
        }
        catch (const std::exception &)
        {
            if (audioStaged) music.discard_file(audioStage);
            if (sourceStaged) music.discard_file(sourceStage);
            return existing() == 2 ? 2 : 0;
        }
    }
    catch (const std::exception &) { return 0; }
}

extern "C" int CustomPackage_ReconcileMusic(const char *path, const char *pin, size_t size,
    const char *sha256, int mediaID, char previousSha256[65])
{
    if (!previousSha256) return 0;
    previousSha256[0] = '\0';
    try
    {
        Directory directory(path);
        int media = 0;
        std::string hash;
        auto bytes = read_local_music(directory, pin, &hash, &media);
        if (bytes.empty()) return 0;
        if (bytes.size() != size || hash != sha256)
        {
            std::memcpy(previousSha256, hash.c_str(), 65);
            return 0;
        }
        if (media == mediaID) return 1;
        return CustomPackage_InstallMusic(path, pin, bytes.data(), bytes.size(), sha256, mediaID, nullptr) ? 2 : 0;
    }
    catch (const std::exception &) { return 0; }
}

extern "C" int CustomPackage_Install(const CustomPackageOwned *package, const char *path,
                                     char *error, size_t errorSize)
{
    std::string staging;
    if (error && errorSize) error[0] = 0;
    try
    {
        CustomPackageManifest manifest;
        if (!path || std::strlen(path) > 32000 || !CustomPackage_GetManifest(package, &manifest))
            throw std::runtime_error("Expected verified package and bounded existing store directory");
        Directory store(path);
        std::string prefix(path);
        if (prefix.back() != '/' && prefix.back() != '\\') prefix += '/';
        if (store.exists(manifest.sha256))
        {
            CustomPackageOwned *existing = nullptr;
            if (!CustomPackage_AcquireDirectory((prefix + manifest.sha256).c_str(), manifest.sha256,
                                                 &existing, error, errorSize)) return 0;
            CustomPackage_Free(&existing);
            return 2;
        }
        static std::atomic<unsigned long> serial{0};
#ifdef _WIN32
        auto process = GetCurrentProcessId();
#else
        auto process = getpid();
#endif
        bool created = false;
        for (unsigned int attempt = 0; attempt < 100 && !created; attempt++)
        {
            staging = ".pending-" + std::string(manifest.sha256) + "-" + std::to_string(process) + "-" + std::to_string(++serial);
            created = store.mkdir(staging);
        }
        if (!created) { staging.clear(); throw std::runtime_error("No unused staging name available"); }
        Directory stage(prefix + staging, true);
        std::vector<unsigned char> bytes;
        for (unsigned int i = 0; i < manifest.count; i++)
        {
            install_checkpoint();
            const auto &file = manifest.files[i];
            bytes.resize(file.bytes);
            if (!CustomPackage_CopyFile(package, file.role, bytes.data(), bytes.size(), nullptr))
                throw std::runtime_error("Verified package copy failed");
            stage.write(file.path, bytes.data(), bytes.size());
        }
        bytes.resize(65536);
        size_t size = 0;
        if (!CustomPackage_CopyManifestJSON(package, bytes.data(), bytes.size(), &size))
            throw std::runtime_error("Verified manifest serialization failed");
        install_checkpoint();
        stage.write("manifest.json", bytes.data(), size);
        install_checkpoint();
        store.publish(stage, staging, manifest.sha256);
        staging.clear();
        store.sync_publication();
        return 1;
    }
    catch (const std::exception &exception)
    {
        if (error && errorSize) std::snprintf(error, errorSize, "%s%s%s", exception.what(),
            staging.empty() ? "" : "; staging retained: ", staging.c_str());
        return 0;
    }
}

extern "C" int CustomPackage_InstallAssets(const CustomPackageOwned *package, const char *assets,
    char *error, size_t errorSize)
{
    try
    {
        if (!package || !assets || std::strlen(assets) > 31000)
            throw std::runtime_error("Expected verified package and assets directory");
        std::string root(assets);
        while (root.size() > 1 && !(root.size() == 3 && root[1] == ':') &&
               (root.back() == '/' || root.back() == '\\')) root.pop_back();
        Directory assetDirectory(root);
        assetDirectory.mkdir("tracks");
        Directory tracks(root + "/tracks");
        tracks.mkdir("packages");
        return CustomPackage_Install(package, (root + "/tracks/packages").c_str(), error, errorSize);
    }
    catch (const std::exception &e)
    {
        if (error && errorSize) std::snprintf(error, errorSize, "%s", e.what());
        return 0;
    }
}

extern "C" int CustomPackage_InstallInbox(const char *assets, const char *pin, char *error, size_t errorSize)
{
    CustomPackageOwned *package = nullptr;
    if (error && errorSize) error[0] = 0;
    try
    {
        if (!assets || std::strlen(assets) > 31000 || !pin || std::strlen(pin) != 64 ||
            std::strspn(pin, "0123456789abcdef") != 64)
            throw std::runtime_error("Expected assets directory and exact lowercase package pin");
        std::string root(assets);
        while (root.size() > 1 && !(root.size() == 3 && root[1] == ':') &&
               (root.back() == '/' || root.back() == '\\')) root.pop_back();
        if (!CustomPackage_AcquireDirectory((root + "/tracks/inbox/" + pin).c_str(), pin,
                                             &package, error, errorSize)) return 0;
        int result = CustomPackage_InstallAssets(package, assets, error, errorSize);
        CustomPackage_Free(&package);
        return result;
    }
    catch (const std::exception &exception)
    {
        CustomPackage_Free(&package);
        if (error && errorSize) std::snprintf(error, errorSize, "%s", exception.what());
        return 0;
    }
}

/* Relic and CTR Challenge capability, plus xdelta provenance. Display and
   admission hints only: a missing or damaged provenance file only clears the
   hints, it never refuses the package. */
static bool package_capabilities(CustomPackageOwned *package, CustomPackageStoreEntry &entry)
{
    bool excludeRelic = false, excludeTokens = false, generatedTitle = false;
    for (unsigned int i = 0; i < entry.manifest.count; i++)
    {
        const auto &file = entry.manifest.files[i];
        if (std::strcmp(file.role, "presentation") || file.bytes > 4096) continue;
        std::string bytes(file.bytes, '\0');
        if (!CustomPackage_CopyFile(package, "presentation", bytes.data(), bytes.size(), nullptr)) continue;
        try
        {
            auto source = nlohmann::json::parse(bytes);
            if (source.at("schema_version") != 1) continue;
            const auto &provider = source.at("provider");
            const bool seed = provider == "ctr-seed" && !std::strcmp(file.path, "metadata/seed-source.json");
            const bool saphi = provider == "projectsaphi" && !std::strcmp(file.path, "metadata/saphi-source.json") &&
                               source.at("version") == entry.manifest.version;
            if (seed || saphi)
            {
                entry.local.saphi = saphi;
                /* A4-74: the ids a seed install recorded, for the permission check. */
                if (seed && source.contains("saphi_track_id") && source["saphi_track_id"].is_number_integer() &&
                    source["saphi_track_id"] > 0 && source["saphi_track_id"] <= 100000000)
                    entry.local.permissionTrackID = source["saphi_track_id"].get<int>();
                if (seed && source.contains("saphi_author_id") && source["saphi_author_id"].is_number_integer() &&
                    source["saphi_author_id"] > 0 && source["saphi_author_id"] <= 100000000)
                    entry.local.authorID = source["saphi_author_id"].get<int>();
                if (seed && source.contains("track_key") && source["track_key"].is_string())
                {
                    auto key = source["track_key"].get<std::string>();
                    if (!key.empty() && key.size() < sizeof entry.local.trackKey &&
                        key.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-.") == std::string::npos)
                        std::memcpy(entry.local.trackKey, key.c_str(), key.size() + 1);
                }
                if (source.contains("author") && source["author"].is_string())
                {
                    auto author = source["author"].get<std::string>();
                    if (!author.empty() && author.size() < sizeof entry.local.author &&
                        std::none_of(author.begin(), author.end(), [](unsigned char c) { return c < 32 || c == 127; }))
                        std::memcpy(entry.local.author, author.c_str(), author.size() + 1);
                }
                continue;
            }
            if (provider != "xdelta" || std::strcmp(file.path, "metadata/xdelta-source.json")) continue;
            auto patch = source.at("patch_sha256").get<std::string>();
            int index = source.at("bigfile_index").get<int>();
            if (patch.size() != 64 || patch.find_first_not_of("0123456789abcdef") != std::string::npos || index < 0) continue;
            entry.local.xdelta = 1;
            entry.local.bigfileIndex = index;
            std::memcpy(entry.local.patchSha256, patch.c_str(), sizeof entry.local.patchSha256);
            if (source.contains("edited_title") && source["edited_title"] == true)
                std::memcpy(entry.displayTitle, entry.manifest.title, sizeof entry.displayTitle);
            generatedTitle = source.contains("generated_title") && source["generated_title"] == true;
            if (source.contains("source_url") && source["source_url"].is_string())
            {
                const auto url = source["source_url"].get<std::string>();
                if (url.size() > 8 && url.size() <= 128 && url.compare(0, 8, "https://") == 0 &&
                    std::all_of(url.begin(), url.end(), [](unsigned char c) { return c >= 0x21 && c <= 0x7e; }))
                    std::memcpy(entry.local.sourceUrl, url.c_str(), url.size() + 1);
            }
            if (source.contains("excluded"))
                for (const auto &e : source["excluded"])
                {
                    if (e == "relic") excludeRelic = true;
                    if (e == "ctr_tokens") excludeTokens = true;
                }
            if (source.contains("author") && source["author"].is_string())
            {
                auto author = source["author"].get<std::string>();
                if (!author.empty() && author.size() < sizeof entry.local.author &&
                    std::none_of(author.begin(), author.end(), [](unsigned char c) { return c < 32 || c == 127; }))
                    std::memcpy(entry.local.author, author.c_str(), author.size() + 1);
            }
        }
        catch (const std::exception &) { /* Optional display metadata cannot grant admission. */ }
    }
    CustomContentVerification report;
    if (!CustomPackage_GetPairReport(package, &report)) return generatedTitle;
    const auto &m = report.measured;
    CustomPackageRelicTargets targets;
    unsigned int raceLaps = 0;
    entry.local.hasRaceSettings = CustomPackage_GetRaceLaps(package, &raceLaps, nullptr, 0);
    const char *relic = excludeRelic ? "Relic excluded"
        : !m.relicCrates ? "No time crates"
        : !entry.local.hasRaceSettings ? "No verified lap count"
        : !CustomPackage_GetRelicTargets(package, &targets, nullptr, 0) ? "No verified Relic targets"
        : targets.laps != raceLaps ? "Relic lap count differs" : "";
    const char *ctr = !(m.letterC == 1 && m.letterT == 1 && m.letterR == 1) ? "No CTR letters"
        : excludeTokens ? "Letters excluded" : "";
    entry.local.relic = !*relic;
    if (entry.local.relic)
        std::copy(std::begin(targets.ticks), std::end(targets.ticks), entry.local.relicTicks);
    entry.local.ctrChallenge = !*ctr;
    std::snprintf(entry.local.relicReason, sizeof entry.local.relicReason, "%s", relic);
    std::snprintf(entry.local.ctrChallengeReason, sizeof entry.local.ctrChallengeReason, "%s", ctr);
    return generatedTitle;
}

extern "C" void CustomPackage_TrackCreditInfo(CustomPackageOwned *package, CustomPackageLocalInfo *out)
{
    CustomPackageStoreEntry entry{};
    if (CustomPackage_GetManifest(package, &entry.manifest))
    {
        package_capabilities(package, entry);
        for (unsigned int i = 0; i < entry.manifest.count; ++i)
        {
            const auto &file = entry.manifest.files[i];
            if (!std::strcmp(file.role, "lev"))
                std::memcpy(entry.local.levSha256, file.sha256, sizeof entry.local.levSha256);
            if (!std::strcmp(file.role, "vrm"))
                std::memcpy(entry.local.vrmSha256, file.sha256, sizeof entry.local.vrmSha256);
        }
    }
    *out = entry.local;
}

namespace {
std::string descriptor_title_key(const char *title);

void resolve_display_title(const CustomPackageOwned *package, CustomPackageStoreEntry &entry, bool generatedTitle)
{
    if (!entry.local.xdelta || entry.displayTitle[0]) return;
    const auto &manifest = entry.manifest;
    // Labels from before generated_title was recorded need a known patch,
    // slot and title. An arbitrary player title may also end in "track 1".
    const bool generic = generatedTitle || std::any_of(
        std::begin(XdeltaNames::kLegacyLabels), std::end(XdeltaNames::kLegacyLabels), [&](const auto &row) {
            return row.slot == entry.local.bigfileIndex && !std::strcmp(row.patch, entry.local.patchSha256) &&
                   !std::strcmp(row.title, manifest.title);
        });
    for (unsigned int i = 0; i < manifest.count; ++i)
    {
        const auto &file = manifest.files[i];
        if (std::strcmp(file.role, "lev") != 0) continue;
        std::string title = manifest.title;
        const std::string old_key = generic ? std::string() : descriptor_title_key(manifest.title);
        std::string key = old_key;
        std::vector<unsigned char> lev(file.bytes);
        if (!CustomPackage_CopyFile(package, "lev", lev.data(), lev.size(), nullptr)) return;
        if (TrackIdentity::resolve(lev.data(), lev.size(), file.sha256, key, title))
        {
            const char *shipped_title = TrackIdentity::find(key, TrackIdentityData::titles);
            if (!generic && TrackIdentity::canonical_key(old_key) != key &&
                (!shipped_title || std::strcmp(manifest.title, shipped_title) != 0)) return;
        }
        else
        {
            const bool old_known = title == "Luigis Mansion" || title == "Knightmare A Thon" ||
                                   title == "Dark Forest Dash" || title == "Boss race 3";
            if (!generic && !old_known) return;
            for (const auto &row : XdeltaNames::kKnownTracks)
                if (std::strcmp(file.sha256, row.lev) == 0) title = row.name;
            if (generic)
                for (const auto &row : XdeltaNames::kCuratedTracks)
                    if (row.slot == entry.local.bigfileIndex && std::strcmp(row.patch, entry.local.patchSha256) == 0)
                        title = row.name;
        }
        if (title != manifest.title)
            std::snprintf(entry.displayTitle, sizeof entry.displayTitle, "%s", title.c_str());
        return;
    }
}

/* One store revision, fully re-acquired, as CustomPackage_ScanStore reports it. */
CustomPackageStoreEntry scan_entry(const std::string &prefix, const std::string &pin)
{
    CustomPackageStoreEntry entry = {};
    std::memcpy(entry.pin, pin.c_str(), sizeof entry.pin);
    CustomPackageOwned *package = nullptr;
    entry.verified = CustomPackage_AcquireDirectory((prefix + pin).c_str(), pin.c_str(),
        &package, entry.error, sizeof entry.error);
    if (entry.verified)
    {
        CustomPackage_GetManifest(package, &entry.manifest);
        std::error_code clockError;
        const auto installed = std::filesystem::last_write_time(
            std::filesystem::u8path(prefix + pin + "/manifest.json"), clockError);
        entry.local.installedOrder = (clockError ? std::filesystem::file_time_type::min() : installed)
            .time_since_epoch().count();
        std::memcpy(entry.local.uuid, entry.manifest.uuid, sizeof entry.local.uuid);
        entry.local.arcade = CustomOffline_PackageArcadeReason(package, entry.local.arcadeReason,
            sizeof entry.local.arcadeReason);
        entry.local.timeTrial = CustomOffline_PackageTimeTrialReason(package, entry.local.timeTrialReason,
            sizeof entry.local.timeTrialReason);
        if (!CustomOffline_PackageLaps(package, &entry.local.laps, nullptr, 0)) entry.local.laps = 0;
        for (unsigned int i=0;i<entry.manifest.count && i<CTR_PACKAGE_FILE_MAX;i++)
        {
            const auto &file=entry.manifest.files[i];
            if (!std::strcmp(file.role,"lev"))
            {
                std::memcpy(entry.local.levSha256, file.sha256, sizeof entry.local.levSha256);
                entry.local.levBytes = file.bytes;
            }
            else if (!std::strcmp(file.role,"vrm"))
            {
                std::memcpy(entry.local.vrmSha256, file.sha256, sizeof entry.local.vrmSha256);
                entry.local.vrmBytes = file.bytes;
            }
        }
        const bool generatedTitle = package_capabilities(package, entry);
        resolve_display_title(package, entry, generatedTitle);
        for (unsigned int i=0;i<entry.manifest.count;i++)
        {
            const auto &file=entry.manifest.files[i];
            if (std::strcmp(file.role,"presentation") || std::strcmp(file.path,"metadata/saphi-source.json") || file.bytes>4096) continue;
            std::string bytes(file.bytes,'\0');
            if (!CustomPackage_CopyFile(package,"presentation",bytes.data(),bytes.size(),nullptr)) continue;
            try {
                auto source=nlohmann::json::parse(bytes);
                if (source.at("provider")!="projectsaphi" || source.at("schema_version")!=1 || source.at("version")!=entry.manifest.version) continue;
                int track=source.at("track_id").get<int>(), lev=source.at("lev_media_id").get<int>(), vrm=source.at("vrm_media_id").get<int>();
                auto author=source.at("author").get<std::string>();
                if (track<=0 || lev<=0 || vrm<=0 || author.size()>=sizeof entry.local.author ||
                    std::any_of(author.begin(),author.end(),[](unsigned char c){return c<32 || c==127;})) continue;
                entry.local.trackID=track;entry.local.levID=lev;entry.local.vrmID=vrm;entry.local.permissionTrackID=track;
                entry.local.reviewedRaceData = entry.local.laps && source.contains("reviewed_race_data") &&
                    source["reviewed_race_data"] == true;
                if (source.contains("sca_media_id") && source["sca_media_id"].is_number_integer() && source["sca_media_id"]>0)
                    entry.local.scaID=source["sca_media_id"].get<int>();
                std::memcpy(entry.local.author,author.c_str(),author.size()+1);
                if (source.contains("author_id") && source["author_id"].is_number_integer() &&
                    source["author_id"]>0 && source["author_id"]<=100000000)
                    entry.local.authorID=source["author_id"].get<int>();
                if (source.contains("track_key") && source["track_key"].is_string())
                {
                    auto key=source["track_key"].get<std::string>();
                    if (!key.empty() && key.size()<sizeof entry.local.trackKey &&
                        key.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-")==std::string::npos)
                        std::memcpy(entry.local.trackKey,key.c_str(),key.size()+1);
                }
            } catch (const std::exception &) { /* Optional display metadata cannot grant admission. */ }
        }
        if (!entry.local.scaID && !manifest_has_music(entry.manifest))
        {
            try
            {
                Directory directory(prefix + pin);
                read_local_music(directory, pin.c_str(), nullptr, &entry.local.scaID);
            }
            catch (const std::exception &) {}
        }
    }
    CustomPackage_Free(&package);
    return entry;
}

/* The parsed manifest of a store revision, read alone (no payload is read or
   hashed), or null when it cannot be read or does not hash to its pin. The
   directory name is the SHA-256 of the manifest, so a parse is valid for as
   long as that name exists and is cached by it; the full acquire that follows
   for a wanted revision checks the manifest on disk again. */
std::shared_ptr<const CustomPackageManifest> store_manifest(const std::string &prefix, const std::string &pin)
{
    static std::mutex lock;
    static std::map<std::string, std::shared_ptr<const CustomPackageManifest>> parsed;
    {
        std::lock_guard<std::mutex> hold(lock);
        auto found = parsed.find(pin);
        if (found != parsed.end()) return found->second;
    }
    try
    {
        Directory directory(prefix + pin);
        auto json = directory.read("manifest.json", 65536);
        auto manifest = std::make_shared<CustomPackageManifest>();
        char error[256];
        if (!CustomPackage_ParseManifest((const char *)json.data(), json.size(), pin.c_str(), manifest.get(),
                                         error, sizeof error)) return nullptr;
        std::lock_guard<std::mutex> hold(lock);
        if (parsed.size() >= 1024) parsed.clear(); /* the store bound; a store this size starts over */
        parsed[pin] = manifest;
        return manifest;
    }
    catch (const std::exception &) { return nullptr; }
}
}

extern "C" int CustomPackage_ScanStore(const char *path, CustomPackageStoreVisitor visitor, void *context,
                                      char *error, size_t errorSize)
{
    return CustomPackage_ScanStoreMatching(path, nullptr, visitor, context, error, errorSize);
}

extern "C" int CustomPackage_ScanStoreMatching(const char *path, CustomPackageStoreFilter want,
                                              CustomPackageStoreVisitor visitor, void *context,
                                              char *error, size_t errorSize)
{
    if (error && errorSize) error[0] = 0;
    try
    {
        if (!path || std::strlen(path) > 32000 || !visitor)
            throw std::runtime_error("Expected bounded store path and visitor");
        Directory store(path);
        std::string prefix(path);
        if (prefix.back() != '/' && prefix.back() != '\\') prefix += '/';
        for (const auto &pin : store.revisions())
        {
            if (want && !want(pin.c_str(), store_manifest(prefix, pin).get(), context)) continue;
            const CustomPackageStoreEntry entry = scan_entry(prefix, pin);
            visitor(&entry, context);
        }
        return 1;
    }
    catch (const std::exception &exception)
    {
        if (error && errorSize) std::snprintf(error, errorSize, "%s", exception.what());
        return 0;
    }
}

namespace {
struct PinnedSearch
{
    const char *revision, *uuid, *levHash, *vrmHash;
    unsigned long levBytes, vrmBytes;
    std::string directory, lev, vrm, matchedUuid;
};
/* The pins a revision must carry for find_pinned; any other revision is never
   acquired. Once a pair is found the walk acquires nothing more. */
bool pinned_pair(const CustomPackageManifest &m, const char *revision, const char *uuid,
                 const char *levHash, unsigned long levBytes, const char *vrmHash, unsigned long vrmBytes)
{
    if (std::strcmp(m.version, revision) || (uuid && *uuid && std::strcmp(m.uuid, uuid))) return false;
    bool lev = false, vrm = false;
    for (unsigned int i = 0; i < m.count; i++)
    {
        const auto &f = m.files[i];
        lev = lev || (!std::strcmp(f.role, "lev") && !std::strcmp(f.sha256, levHash) && f.bytes == levBytes);
        vrm = vrm || (!std::strcmp(f.role, "vrm") && !std::strcmp(f.sha256, vrmHash) && f.bytes == vrmBytes);
    }
    return lev && vrm;
}
int want_pinned(const char *, const CustomPackageManifest *manifest, void *opaque)
{
    const auto &search = *static_cast<const PinnedSearch *>(opaque);
    return search.lev.empty() && manifest && pinned_pair(*manifest, search.revision, search.uuid,
        search.levHash, search.levBytes, search.vrmHash, search.vrmBytes);
}
void find_pinned(const CustomPackageStoreEntry *entry, void *opaque)
{
    auto &search = *static_cast<PinnedSearch *>(opaque);
    if (!entry->verified || !search.lev.empty() ||
        std::strcmp(entry->manifest.version, search.revision) ||
        (search.uuid && *search.uuid && std::strcmp(entry->manifest.uuid, search.uuid))) return;
    std::string lev, vrm;
    for (unsigned int i = 0; i < entry->manifest.count; i++)
    {
        const auto &f = entry->manifest.files[i];
        if (!std::strcmp(f.role, "lev") && !std::strcmp(f.sha256, search.levHash) && f.bytes == search.levBytes)
            lev = f.path;
        if (!std::strcmp(f.role, "vrm") && !std::strcmp(f.sha256, search.vrmHash) && f.bytes == search.vrmBytes)
            vrm = f.path;
    }
    if (!lev.empty() && !vrm.empty())
    {
        search.lev = search.directory + "/" + entry->pin + "/" + lev;
        search.vrm = search.directory + "/" + entry->pin + "/" + vrm;
        search.matchedUuid = entry->manifest.uuid;
    }
}
}

/* Keep the store's pin order for duplicates. The index never owns payloads
   or grants admission, even when a file changes during the scan. */
struct CustomPackageIndex
{
    std::string directory;
    std::vector<std::string> revisions;
    std::map<std::string, std::vector<std::string>> byLev;
    std::map<std::string, CustomContentVerification> queued;
    using Stamp = std::array<uint64_t, 7>;
    std::vector<Stamp> stamps;
    std::atomic<bool> cancelled{false};
    std::future<bool> task;
};

extern "C" CustomPackageIndex *CustomPackage_IndexStore(const char *assets)
{
    if (!assets || !*assets || std::strlen(assets) > 31000) return nullptr;
    try
    {
        auto index = std::make_unique<CustomPackageIndex>();
        index->directory = std::string(assets) + "/tracks/packages";
        Directory store(index->directory);
        const auto prefix = index->directory + "/";
        index->revisions = store.revisions();
        for (const auto &pin : index->revisions)
        {
            const auto m = store_manifest(prefix, pin);
            if (!m) continue;
            for (unsigned int i = 0; i < m->count; ++i)
                if (!std::strcmp(m->files[i].role, "lev"))
                    index->byLev[m->files[i].sha256].push_back(pin);
        }
        return index.release();
    }
    catch (const std::exception &) { return nullptr; }
}

extern "C" void CustomPackage_FreeIndex(CustomPackageIndex *index)
{
    if (index && index->task.valid())
    {
        index->cancelled.store(true);
        index->task.wait(); // process shutdown only, superseded jobs are polled
    }
    delete index;
}

// Cap both lanes at 3 MiB of declared files each. Acquisition holds two
// copies plus verifier scratch and optional bounded local audio. Bigger
// revisions, fallback candidates and loose files stay on the serial path.
extern "C" int CustomPackage_QueuePair(CustomPackageIndex *index, const char *revision, const char *preferredUuid,
    const char *levSha256, unsigned long levBytes, const char *vrmSha256, unsigned long vrmBytes)
try
{
    if (!index || !revision || !levSha256 || !vrmSha256) return 0;
    auto candidates = index->byLev.find(levSha256);
    if (candidates == index->byLev.end()) return 0;
    const auto prefix = index->directory + "/";
    for (const auto &pin : candidates->second)
    {
        const auto m = store_manifest(prefix, pin);
        if (!m || !pinned_pair(*m, revision, preferredUuid, levSha256, levBytes, vrmSha256, vrmBytes)) continue;
        size_t bytes = 0;
        for (unsigned int i = 0; i < m->count; ++i) bytes += m->files[i].bytes;
        if (bytes > 3u * 1024u * 1024u) return 0;
        return index->queued.try_emplace(pin).second;
    }
    return 0;
}
catch (const std::exception &) { return 0; }

#ifdef CTR_PACKAGE_TESTING
static thread_local bool simulateThreadFailure;
extern "C" void CustomPackage_TestThreadFailure(int fail) { simulateThreadFailure = fail != 0; }
extern "C" void CustomPackage_TestAwait(CustomPackageIndex *index)
{
    if (index && index->task.valid()) index->task.wait();
}
#endif

static int verify_queued(CustomPackageIndex *index, bool parallel)
try
{
    if (!index || index->queued.empty() || (parallel && index->queued.size() < 2)) return 0;
    // Prepare all allocations and disjoint output slots before launch. The
    // worker has no access to the game, resolver cache, library or publisher.
    struct Job { std::string path; const char *pin; CustomContentVerification *out; };
    std::vector<Job> jobs;
    jobs.reserve(index->queued.size());
    for (auto &row : index->queued)
    {
        row.second = {};
        jobs.push_back({index->directory + "/" + row.first, row.first.c_str(), &row.second});
    }
    std::atomic<size_t> next{0};
    auto verify = [&jobs, &next, index]() noexcept {
        for (;;)
        {
            const auto i = next.fetch_add(1, std::memory_order_relaxed);
            if (i >= jobs.size() || index->cancelled.load()) return;
            const auto &job = jobs[i];
            CustomPackageOwned *package = nullptr;
            char error[256];
            if (!CustomPackage_AcquireDirectory(job.path.c_str(), job.pin, &package, error, sizeof error))
                continue; // Failed reads, including allocation failures, retry serially.
            CustomPackage_GetPairReport(package, job.out);
            CustomPackage_Free(&package);
        }
    };
#ifdef CTR_PACKAGE_TESTING
    if (simulateThreadFailure) throw std::bad_alloc();
#endif
    std::future<void> worker;
    if (parallel) worker = std::async(std::launch::async, verify);
    verify();
    if (worker.valid()) worker.get();
    return (int)std::count_if(jobs.begin(), jobs.end(), [](const Job &job) { return job.out->loadable; });
}
catch (const std::exception &)
{
    if (index) index->queued.clear();
    return 0;
}

extern "C" int CustomPackage_VerifyQueued(CustomPackageIndex *index)
{
    return verify_queued(index, true);
}

// Metadata only rejects stale work. Admission still requires the worker's full
// acquisition, and the loader verifies the actual bytes again at race entry.
static CustomPackageIndex::Stamp preflight_stamp(Directory &dir, const std::string &path)
{
#ifdef _WIN32
    std::vector<Handle> directories;
    auto file = dir.open_input(path, directories);
    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(file.value, &info)) throw std::runtime_error("Package changed");
    return {info.dwVolumeSerialNumber, info.nFileIndexHigh, info.nFileIndexLow, info.nFileSizeHigh,
            info.nFileSizeLow, info.ftLastWriteTime.dwHighDateTime, info.ftLastWriteTime.dwLowDateTime};
#else
    auto file = dir.open_input(path);
    struct stat s;
    if (fstat(file.value, &s) || !S_ISREG(s.st_mode)) throw std::runtime_error("Package changed");
    return {(uint64_t)s.st_dev, (uint64_t)s.st_ino, (uint64_t)s.st_size, (uint64_t)s.st_mtim.tv_sec,
            (uint64_t)s.st_mtim.tv_nsec, (uint64_t)s.st_ctim.tv_sec, (uint64_t)s.st_ctim.tv_nsec};
#endif
}

static std::vector<CustomPackageIndex::Stamp> preflight_stamps(const CustomPackageIndex &index)
{
    std::vector<CustomPackageIndex::Stamp> stamps;
    const auto prefix = index.directory + "/";
    for (const auto &row : index.queued)
    {
        if (index.cancelled.load()) return {};
        auto manifest = store_manifest(prefix, row.first);
        if (!manifest) throw std::runtime_error("Missing manifest");
        Directory dir(prefix + row.first);
        stamps.push_back(preflight_stamp(dir, "manifest.json"));
        for (unsigned i = 0; i < manifest->count; ++i)
            stamps.push_back(preflight_stamp(dir, manifest->files[i].path));
    }
    return stamps;
}

extern "C" int CustomPackage_StartQueued(CustomPackageIndex *index)
try
{
    if (!index || index->task.valid() || index->queued.empty()) return 0;
#ifdef CTR_PACKAGE_TESTING
    if (simulateThreadFailure) throw std::bad_alloc();
#endif
    index->task = std::async(std::launch::async, [index]() {
        index->stamps = preflight_stamps(*index);
        return !index->cancelled.load() && verify_queued(index, false) > 0;
    });
    return 1;
}
catch (const std::exception &) { return 0; }

extern "C" void CustomPackage_CancelQueued(CustomPackageIndex *index)
{
    if (index) index->cancelled.store(true);
}

extern "C" int CustomPackage_PollQueued(CustomPackageIndex *index, const char *assets)
try
{
    if (!index || !index->task.valid()) return -1;
    if (index->task.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return 0;
    if (!index->task.get() || index->cancelled.load() || !assets ||
        index->directory != std::string(assets) + "/tracks/packages" ||
        Directory(index->directory).revisions() != index->revisions ||
        preflight_stamps(*index) != index->stamps) return -1;
    return 1;
}
catch (const std::exception &) { return -1; }

static int resolve_pinned_files(const char *assets, const char *revision, const char *uuid,
    const char *levSha256, unsigned long levBytes, const char *vrmSha256, unsigned long vrmBytes,
    char *levPath, size_t levCapacity, char *vrmPath, size_t vrmCapacity, char *outUuid,
    CustomPackageIndex *index = nullptr, CustomContentVerification *report = nullptr)
{
    if (!assets || !revision || !levSha256 || !vrmSha256 || !levPath || !vrmPath ||
        !levCapacity || !vrmCapacity) return 0;
    PinnedSearch search{revision, uuid, levSha256, vrmSha256, levBytes, vrmBytes,
                        std::string(assets) + "/tracks/packages", {}, {}, {}};
    char error[256];
    CustomContentVerification measured = {};
    if (index)
    {
        if (index->directory != search.directory) return 0;
        const auto candidates = index->byLev.find(levSha256);
        if (candidates == index->byLev.end()) return 0;
        const auto prefix = search.directory + "/";
        for (const auto &pin : candidates->second)
        {
            const auto manifest = store_manifest(prefix, pin);
            if (!want_pinned(pin.c_str(), manifest.get(), &search)) continue;
            // Preflight only needs the fully verified manifest and paths.
            // Skip computing the library's title, credits and media hints.
            CustomPackageStoreEntry entry = {};
            auto prepared = index->queued.find(pin);
            if (prepared != index->queued.end() && prepared->second.loadable)
            {
                measured = prepared->second;
                index->queued.erase(prepared);
                entry.manifest = *manifest;
                entry.verified = 1;
            }
            else
            {
                CustomPackageOwned *package = nullptr;
                if (!CustomPackage_AcquireDirectory((prefix + pin).c_str(), pin.c_str(), &package, error, sizeof error))
                    continue;
                entry.verified = CustomPackage_GetManifest(package, &entry.manifest) &&
                                 CustomPackage_GetPairReport(package, &measured) && measured.loadable;
                CustomPackage_Free(&package);
            }
            std::memcpy(entry.pin, pin.c_str(), sizeof entry.pin);
            find_pinned(&entry, &search);
            if (!search.lev.empty()) break;
        }
    }
    else if (!CustomPackage_ScanStoreMatching(search.directory.c_str(), want_pinned, find_pinned,
                                              &search, error, sizeof error)) return 0;
    if (search.lev.empty() || search.lev.size() >= levCapacity || search.vrm.size() >= vrmCapacity) return 0;
    std::memcpy(levPath, search.lev.c_str(), search.lev.size() + 1);
    std::memcpy(vrmPath, search.vrm.c_str(), search.vrm.size() + 1);
    if (outUuid)
        std::memcpy(outUuid, search.matchedUuid.c_str(), search.matchedUuid.size() + 1);
    if (report) *report = measured;
    return 1;
}

extern "C" int CustomPackage_FindPinnedFiles(const char *assets, const char *revision, const char *uuid,
    const char *levSha256, unsigned long levBytes, const char *vrmSha256, unsigned long vrmBytes,
    char *levPath, size_t levCapacity, char *vrmPath, size_t vrmCapacity)
{
    return resolve_pinned_files(assets, revision, uuid, levSha256, levBytes, vrmSha256, vrmBytes,
                               levPath, levCapacity, vrmPath, vrmCapacity, nullptr);
}

extern "C" int CustomPackage_FindPinnedFilesWithIdentity(const char *assets, const char *revision, const char *preferredUuid,
    const char *levSha256, unsigned long levBytes, const char *vrmSha256, unsigned long vrmBytes,
    char *levPath, size_t levCapacity, char *vrmPath, size_t vrmCapacity, char outUuid[37])
{
    return CustomPackage_FindIndexedFiles(nullptr, assets, revision, preferredUuid,
        levSha256, levBytes, vrmSha256, vrmBytes, levPath, levCapacity, vrmPath, vrmCapacity, outUuid, nullptr);
}

extern "C" int CustomPackage_FindIndexedFiles(CustomPackageIndex *index, const char *assets,
    const char *revision, const char *preferredUuid,
    const char *levSha256, unsigned long levBytes, const char *vrmSha256, unsigned long vrmBytes,
    char *levPath, size_t levCapacity, char *vrmPath, size_t vrmCapacity, char outUuid[37],
    CustomContentVerification *report)
try
{
    if (report) *report = {};
    if (!outUuid) return 0;
    outUuid[0] = '\0';
    if (preferredUuid && *preferredUuid &&
        resolve_pinned_files(assets, revision, preferredUuid, levSha256, levBytes, vrmSha256, vrmBytes,
                             levPath, levCapacity, vrmPath, vrmCapacity, outUuid, index, report))
        return 1;
    return resolve_pinned_files(assets, revision, nullptr, levSha256, levBytes, vrmSha256, vrmBytes,
                               levPath, levCapacity, vrmPath, vrmCapacity, outUuid, index, report);
}
catch (const std::exception &) { return 0; }

namespace {
struct MusicSearch
{
    const char *revision, *uuid, *levHash, *vrmHash;
    unsigned long levBytes, vrmBytes;
    std::string directory, sca, scaSha;
    unsigned long scaBytes;
    int best;
    bool exactUuid;
    const char *refusal;
};
int music_rank(const MusicSearch &search, const CustomPackageManifest &manifest, bool embedded)
{
    return (embedded ? 2 : 0) + (search.uuid && *search.uuid && !std::strcmp(manifest.uuid, search.uuid));
}
/* Prefer a manifest-pinned SCA to a local repair for the same seed pair.
   A repair remains available if no matching manifest pins audio. */
int want_pinned_music(const char *pin, const CustomPackageManifest *manifest, void *opaque)
{
    const auto &search = *static_cast<const MusicSearch *>(opaque);
    if (!manifest || !pinned_pair(*manifest, search.revision, search.exactUuid ? search.uuid : nullptr,
        search.levHash, search.levBytes, search.vrmHash, search.vrmBytes)) return 0;
    const bool embedded = manifest_has_music(*manifest);
    if (music_rank(search, *manifest, embedded) <= search.best) return 0;
    if (embedded) return 1;
    try
    {
        Directory music(search.directory + "/" + pin + "/" + musicDirectory);
        return music.exists("source.json");
    }
    catch (const std::exception &) {}
    return 0;
}
void find_pinned_music(const CustomPackageStoreEntry *entry, void *opaque)
{
    auto &search = *static_cast<MusicSearch *>(opaque);
    if (!entry->verified)
    {
        search.refusal = "a matching music package failed verification";
        return;
    }
    if (std::strcmp(entry->manifest.version, search.revision) ||
        (search.exactUuid && search.uuid && *search.uuid && std::strcmp(entry->manifest.uuid, search.uuid))) return;
    bool lev = false, vrm = false;
    const CustomPackageFile *sca = nullptr;
    for (unsigned int i = 0; i < entry->manifest.count; i++)
    {
        const auto &f = entry->manifest.files[i];
        if (!std::strcmp(f.role, "lev") && !std::strcmp(f.sha256, search.levHash) && f.bytes == search.levBytes) lev = true;
        if (!std::strcmp(f.role, "vrm") && !std::strcmp(f.sha256, search.vrmHash) && f.bytes == search.vrmBytes) vrm = true;
        if (!std::strcmp(f.role, "sca") && f.bytes) sca = &f;
    }
    if (!lev || !vrm) return;
    const int rank = music_rank(search, entry->manifest, sca != nullptr);
    if (rank <= search.best) return;
    const auto path = search.directory + "/" + entry->pin;
    if (sca)
    {
        search.sca = path + "/" + sca->path;
        search.scaSha = sca->sha256;
        search.scaBytes = sca->bytes;
        search.best = rank;
        return;
    }
    try
    {
        Directory directory(path);
        auto audio = read_local_music(directory, entry->pin, &search.scaSha);
        if (!audio.empty())
        {
            search.sca = path + "/" + musicDirectory + "/" + search.scaSha + ".sca";
            search.scaBytes = audio.size();
            search.best = rank;
            return;
        }
    }
    catch (const std::exception &) {}
    search.refusal = "restored music failed verification";
}
}

extern "C" int CustomPackage_FindPinnedMusicWithStatus(const char *assets, const char *revision, const char *uuid, int exactUuid,
    const char *levSha256, unsigned long levBytes, const char *vrmSha256, unsigned long vrmBytes,
    char *scaPath, size_t scaCapacity, char scaSha256[65], unsigned long *scaBytes, const char **refusal)
{
    if (refusal) *refusal = nullptr;
    if (!assets || !revision || !levSha256 || !vrmSha256 || !scaPath || !scaCapacity || !scaSha256 || !scaBytes) return 0;
    MusicSearch search{revision, uuid, levSha256, vrmSha256, levBytes, vrmBytes,
                       std::string(assets) + "/tracks/packages", {}, {}, 0, -1, exactUuid != 0, nullptr};
    char error[256];
    if (!CustomPackage_ScanStoreMatching(search.directory.c_str(), want_pinned_music, find_pinned_music, &search, error, sizeof error))
        return 0;
    if (search.sca.empty() || search.sca.size() >= scaCapacity || search.scaSha.size() != 64)
    {
        if (refusal) *refusal = search.sca.empty() ? search.refusal : "invalid verified music path or digest";
        return 0;
    }
    std::memcpy(scaPath, search.sca.c_str(), search.sca.size() + 1);
    std::memcpy(scaSha256, search.scaSha.c_str(), 65);
    *scaBytes = search.scaBytes;
    return 1;
}

extern "C" int CustomPackage_FindPinnedMusic(const char *assets, const char *revision, const char *uuid, int exactUuid,
    const char *levSha256, unsigned long levBytes, const char *vrmSha256, unsigned long vrmBytes,
    char *scaPath, size_t scaCapacity, char scaSha256[65], unsigned long *scaBytes)
{
    return CustomPackage_FindPinnedMusicWithStatus(assets, revision, uuid, exactUuid, levSha256, levBytes,
        vrmSha256, vrmBytes, scaPath, scaCapacity, scaSha256, scaBytes, nullptr);
}

namespace {
bool descriptor_key(const std::string &key)
{
    if (key.empty() || key.size() > 64 || key.front() == '-' || key.back() == '-') return false;
    bool dash = false;
    for (unsigned char c : key)
    {
        if (c == '-') { if (dash) return false; dash = true; }
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) dash = false;
        else return false;
    }
    return true;
}
std::string descriptor_title_key(const char *title)
{
    char folded[641];
    if (!CustomPackage_AsciiFold(title, std::strlen(title), folded, sizeof folded)) return {};
    std::string key;
    bool dash = false;
    for (const unsigned char *p = reinterpret_cast<const unsigned char *>(folded); *p; p++)
    {
        unsigned char c = *p;
        if (c >= 'A' && c <= 'Z') c += 32;
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
        {
            if (dash && !key.empty()) key += '-';
            key += c;
            dash = false;
        }
        else dash = true;
    }
    if (key.size() > 48) key.resize(48);
    while (!key.empty() && key.back() == '-') key.pop_back();
    return key.empty() ? "track" : key;
}
std::string bounded_label(std::string value)
{
    if (value.size() > 128)
    {
        value.resize(128);
        while (!value.empty() && (static_cast<unsigned char>(value.back()) & 0xc0) == 0x80) value.pop_back();
        if (!value.empty() && static_cast<unsigned char>(value.back()) >= 0xc0) value.pop_back();
    }
    return value;
}
}

extern "C" int CustomPackage_StoreDescriptor(const char *assets, const char *pin, const char *key,
    char *contentId, size_t contentIdSize, char *revision, size_t revisionSize,
    char *json, size_t jsonSize, char *error, size_t errorSize)
{
    CustomPackageOwned *owned = nullptr;
    if (error && errorSize) error[0] = 0;
    try
    {
        if (!assets || !pin || !revision_name(pin) || !contentId || !revision || !json ||
            !contentIdSize || !revisionSize || !jsonSize)
            throw std::runtime_error("Invalid installed revision request");
        const std::string path = std::string(assets) + "/tracks/packages/" + pin;
        if (!CustomPackage_AcquireDirectory(path.c_str(), pin, &owned, error, errorSize)) return 0;
        CustomPackageManifest manifest;
        CustomContentVerification report;
        if (!CustomPackage_GetManifest(owned, &manifest) || !CustomPackage_GetPairReport(owned, &report) || !report.loadable)
            throw std::runtime_error("Installed revision has no verified track pair");
        CustomPackageStoreEntry entry = {};
        entry.manifest = manifest;
        const bool generatedTitle = package_capabilities(owned, entry);
        resolve_display_title(owned, entry, generatedTitle);
        std::string trackKey = key && *key ? key : descriptor_title_key(manifest.title);
        for (unsigned int i = 0; i < manifest.count && (!key || !*key); i++)
        {
            const auto &f = manifest.files[i];
            if (std::strcmp(f.role, "presentation") || f.bytes > 4096 ||
                (std::strcmp(f.path, "metadata/xdelta-source.json") &&
                 std::strcmp(f.path, "metadata/seed-source.json"))) continue;
            std::string bytes(f.bytes, '\0');
            if (!CustomPackage_CopyFile(owned, "presentation", bytes.data(), bytes.size(), nullptr)) continue;
            auto source = nlohmann::json::parse(bytes, nullptr, false);
            if (source.is_object() && source.contains("provider") && source["provider"].is_string() &&
                (source["provider"] == "xdelta" || source["provider"] == "ctr-seed") &&
                source.contains("track_key") && source["track_key"].is_string())
            {
                trackKey = source["track_key"].get<std::string>();
                // Older seed installs used the folder, sometimes <key>-<version>.
                // Repair only invalid metadata; explicit registry keys stay exact.
                if (!descriptor_key(trackKey))
                {
                    const std::string suffix = std::string("-") + manifest.version;
                    if (source["provider"] == "ctr-seed" && trackKey.size() > suffix.size() &&
                        trackKey.compare(trackKey.size() - suffix.size(), suffix.size(), suffix) == 0)
                        trackKey.resize(trackKey.size() - suffix.size());
                    if (!descriptor_key(trackKey)) trackKey = descriptor_title_key(trackKey.c_str());
                    if (!descriptor_key(trackKey)) trackKey = descriptor_title_key(manifest.title);
                }
            }
        }
        const std::string id = "package/" + trackKey + "/" + manifest.version;
        if (!descriptor_key(trackKey) || id.size() > 64 || ("custom/" + trackKey + "/" + manifest.version).size() > 64)
            throw std::runtime_error("Installed track key and revision do not fit a seed descriptor");
        const CustomPackageFile *lev = nullptr, *vrm = nullptr;
        for (unsigned int i = 0; i < manifest.count; i++)
        {
            if (!std::strcmp(manifest.files[i].role, "lev")) lev = &manifest.files[i];
            if (!std::strcmp(manifest.files[i].role, "vrm")) vrm = &manifest.files[i];
        }
        if (!lev || !vrm) throw std::runtime_error("Installed revision has no track file pins");
        unsigned int laps = 0;
        const bool needsLaps = !CustomPackage_GetRaceLaps(owned, &laps, nullptr, 0) || laps < 1 || laps > 7;
        const auto &m = report.measured;
        const bool wumpa = m.fruitCrates <= 1000000ul && m.looseWumpa <= 1000000ul &&
                           m.fruitCrates * 5 + m.looseWumpa >= 10;
        nlohmann::json caps = {{"time_trial", CustomContentVerify_TimeTrialReason(&report, nullptr, 0) != 0},
            {"arcade", CustomContentVerify_ArcadeRaceReason(&report, nullptr, 0) != 0},
            {"relic", !needsLaps && entry.local.relic != 0}, {"ctr_tokens", entry.local.ctrChallenge != 0},
            {"wumpa", wumpa}, {"super_turbo_pads", m.superTurboPads > 0},
            {"weapon_crates", m.weaponCrates}, {"fruit_crates", m.fruitCrates}, {"loose_fruit", m.looseWumpa}, {"ai_nav", m.navPaths > 0}};
        if (m.checkpoints >= 1 && m.checkpoints <= 255) caps["checkpoints"] = m.checkpoints;
        nlohmann::json files = nlohmann::json::array({
            {{"role", "lev"}, {"sha256", lev->sha256}, {"bytes", lev->bytes}, {"format", "ctr-lev"}, {"format_version", 1}},
            {{"role", "vrm"}, {"sha256", vrm->sha256}, {"bytes", vrm->bytes}, {"format", "ctr-vrm"}, {"format_version", 1}}});
        nlohmann::json descriptor = {{"id", id}, {"content_id", trackKey}, {"uuid", manifest.uuid},
            {"revision", manifest.version},
            {"display_name", bounded_label(entry.displayTitle[0] ? entry.displayTitle : manifest.title)},
            {"author", entry.local.author[0] ? entry.local.author : "Unknown"},
            {"capabilities", caps}, {"files", files}, {"evidence", nlohmann::json::array()}};
        if (entry.local.xdelta && entry.local.bigfileIndex <= 4095)
        {
            descriptor["locator"] = {{"kind", "xdelta"}, {"patch_sha256", entry.local.patchSha256},
                                     {"bigfile_index", entry.local.bigfileIndex}};
            if (entry.local.sourceUrl[0]) descriptor["locator"]["source_url"] = entry.local.sourceUrl;
        }
        if (!needsLaps) descriptor["laps"] = laps;
        CustomPackageRelicTargets targets = {};
        if (!needsLaps && entry.local.relic && CustomPackage_GetRelicTargets(owned, &targets, nullptr, 0) &&
            targets.ticks[0] > targets.ticks[1] && targets.ticks[1] > targets.ticks[2] && targets.ticks[2] > 0)
            descriptor["relic_targets"] = {{"sapphire", targets.ticks[0]}, {"gold", targets.ticks[1]}, {"platinum", targets.ticks[2]}};
        else caps["relic"] = false;
        descriptor["capabilities"] = caps;
        std::string serialized = descriptor.dump();
        if (trackKey.size() >= contentIdSize || std::strlen(manifest.version) >= revisionSize || serialized.size() >= jsonSize)
            throw std::runtime_error("Installed descriptor output is too small");
        std::memcpy(contentId, trackKey.c_str(), trackKey.size() + 1);
        std::memcpy(revision, manifest.version, std::strlen(manifest.version) + 1);
        std::memcpy(json, serialized.c_str(), serialized.size() + 1);
        CustomPackage_Free(&owned);
        return needsLaps ? 2 : 1;
    }
    catch (const std::exception &e)
    {
        if (error && errorSize) std::snprintf(error, errorSize, "%s", e.what());
        CustomPackage_Free(&owned);
        return 0;
    }
}
