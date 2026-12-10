#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hyko {

// One loose file stored in a pack. `key` uses forward slashes and is relative to the project root.
struct PackFile {
    std::string key;
    std::filesystem::path source;
};

// Little-endian archive of project files. zlib-compressed when that shrinks the payload.
class AssetPack {
public:
    static bool Write(const std::filesystem::path& destination, const std::vector<PackFile>& files, std::string& error);

    bool Open(const std::filesystem::path& path);
    void Close();
    bool IsOpen() const { return m_Open; }
    bool Contains(std::string_view key) const;
    bool Read(std::string_view key, std::vector<std::uint8_t>& out) const;

private:
    struct Entry {
        std::string key;
        std::uint64_t offset = 0;
        std::uint64_t compressedSize = 0;
        std::uint64_t uncompressedSize = 0;
        std::uint32_t method = 0;
    };

    bool m_Open = false;
    std::filesystem::path m_Path;
    std::vector<Entry> m_Entries;
};

// Mounts `game.pak` for ReadFileBytes. A later mount replaces the previous one.
bool MountAssetPack(const std::filesystem::path& path);
void UnmountAssetPack();

// Pack entry, then a preloaded byte cache, then the real filesystem.
bool ReadFileBytes(const std::filesystem::path& path, std::vector<std::uint8_t>& out);
bool FileExists(const std::filesystem::path& path);

// Bytes the background scene loader already read. Keys are generic paths.
void PreloadFileBytes(std::string key, std::vector<std::uint8_t> bytes);
void ClearPreloadFiles();

}  // namespace hyko
