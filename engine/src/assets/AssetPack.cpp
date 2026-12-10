#include "hyko/AssetPack.h"

#include "hyko/Log.h"

#include <zlib.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <mutex>
#include <unordered_map>

namespace hyko {
namespace {

constexpr char kMagic[4] = {'H', 'P', 'A', 'K'};
constexpr std::uint32_t kVersion = 1;

std::mutex g_IoMutex;
std::unique_ptr<AssetPack> g_Pack;
std::unordered_map<std::string, std::vector<std::uint8_t>> g_Preload;

void WriteU16(std::ostream& out, std::uint16_t value) {
    const unsigned char bytes[2] = {
        static_cast<unsigned char>(value & 0xffu),
        static_cast<unsigned char>((value >> 8) & 0xffu),
    };
    out.write(reinterpret_cast<const char*>(bytes), 2);
}

void WriteU32(std::ostream& out, std::uint32_t value) {
    const unsigned char bytes[4] = {
        static_cast<unsigned char>(value & 0xffu),
        static_cast<unsigned char>((value >> 8) & 0xffu),
        static_cast<unsigned char>((value >> 16) & 0xffu),
        static_cast<unsigned char>((value >> 24) & 0xffu),
    };
    out.write(reinterpret_cast<const char*>(bytes), 4);
}

void WriteU64(std::ostream& out, std::uint64_t value) {
    for (int shift = 0; shift < 8; ++shift) {
        const unsigned char byte = static_cast<unsigned char>((value >> (shift * 8)) & 0xffu);
        out.write(reinterpret_cast<const char*>(&byte), 1);
    }
}

bool ReadExact(std::istream& in, void* data, std::size_t size) {
    in.read(reinterpret_cast<char*>(data), static_cast<std::streamsize>(size));
    return static_cast<std::size_t>(in.gcount()) == size;
}

std::uint16_t ReadU16(std::istream& in, bool& ok) {
    unsigned char bytes[2] = {};
    ok = ok && ReadExact(in, bytes, 2);
    return static_cast<std::uint16_t>(bytes[0] | (bytes[1] << 8));
}

std::uint32_t ReadU32(std::istream& in, bool& ok) {
    unsigned char bytes[4] = {};
    ok = ok && ReadExact(in, bytes, 4);
    return static_cast<std::uint32_t>(bytes[0]) | (static_cast<std::uint32_t>(bytes[1]) << 8) |
        (static_cast<std::uint32_t>(bytes[2]) << 16) | (static_cast<std::uint32_t>(bytes[3]) << 24);
}

std::uint64_t ReadU64(std::istream& in, bool& ok) {
    unsigned char bytes[8] = {};
    ok = ok && ReadExact(in, bytes, 8);
    std::uint64_t value = 0;
    for (int index = 0; index < 8; ++index) {
        value |= static_cast<std::uint64_t>(bytes[index]) << (index * 8);
    }
    return value;
}

std::uint64_t Tell(std::ostream& out) {
    const std::streamoff offset = static_cast<std::streamoff>(out.tellp());
    return offset > 0 ? static_cast<std::uint64_t>(offset) : 0;
}

std::string NormalizeKey(std::string_view key) {
    std::string out(key);
    for (char& character : out) {
        if (character == '\\') {
            character = '/';
        }
    }
    while (!out.empty() && out.front() == '/') {
        out.erase(out.begin());
    }
    return out;
}

bool EndsWithKey(std::string_view path, std::string_view key) {
    if (key.empty() || path.size() < key.size()) {
        return false;
    }
    if (path.size() == key.size()) {
        return path == key;
    }
    return path.ends_with(key) && path[path.size() - key.size() - 1] == '/';
}

bool ReadDisk(const std::filesystem::path& path, std::vector<std::uint8_t>& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    if (size < 0) {
        return false;
    }
    in.seekg(0, std::ios::beg);
    out.resize(static_cast<std::size_t>(size));
    if (size == 0) {
        return true;
    }
    in.read(reinterpret_cast<char*>(out.data()), size);
    return static_cast<std::streamoff>(in.gcount()) == size;
}

const std::vector<std::uint8_t>* FindPreload(std::string_view generic) {
    if (const auto exact = g_Preload.find(std::string(generic)); exact != g_Preload.end()) {
        return &exact->second;
    }
    const std::string key = NormalizeKey(generic);
    if (const auto exact = g_Preload.find(key); exact != g_Preload.end()) {
        return &exact->second;
    }
    for (const auto& [stored, bytes] : g_Preload) {
        if (EndsWithKey(generic, stored) || EndsWithKey(key, stored)) {
            return &bytes;
        }
    }
    return nullptr;
}

}  // namespace

bool AssetPack::Write(const std::filesystem::path& destination, const std::vector<PackFile>& files, std::string& error) {
    std::ofstream out(destination, std::ios::binary | std::ios::trunc);
    if (!out) {
        error = "Could not write " + destination.generic_string();
        return false;
    }
    out.write(kMagic, 4);
    WriteU32(out, kVersion);
    WriteU32(out, static_cast<std::uint32_t>(files.size()));
    WriteU32(out, 0);
    if (!out) {
        error = "Could not write " + destination.generic_string();
        return false;
    }

    struct Written {
        std::string key;
        std::uint64_t offset = 0;
        std::uint64_t compressed = 0;
        std::uint64_t raw = 0;
        std::uint32_t method = 0;
    };
    std::vector<Written> written;
    written.reserve(files.size());

    for (const PackFile& file : files) {
        const std::string key = NormalizeKey(file.key);
        if (key.empty() || key.size() > 65535) {
            error = "Asset pack path is empty or too long: " + file.key;
            return false;
        }
        std::vector<std::uint8_t> raw;
        if (!ReadDisk(file.source, raw)) {
            error = "Could not read " + file.source.generic_string();
            return false;
        }
        std::vector<std::uint8_t> payload = raw;
        std::uint32_t method = 0;
        if (!raw.empty()) {
            uLongf bound = compressBound(static_cast<uLong>(raw.size()));
            std::vector<std::uint8_t> compressed(bound);
            const int result = compress2(compressed.data(), &bound, raw.data(), static_cast<uLong>(raw.size()), Z_BEST_SPEED);
            if (result == Z_OK && bound < raw.size()) {
                compressed.resize(bound);
                payload = std::move(compressed);
                method = 1;
            }
        }
        Written item;
        item.key = key;
        item.offset = Tell(out);
        item.compressed = payload.size();
        item.raw = raw.size();
        item.method = method;
        if (!payload.empty()) {
            out.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
        }
        if (!out) {
            error = "Could not write " + destination.generic_string();
            return false;
        }
        written.push_back(std::move(item));
    }

    const auto indexOffset = static_cast<std::uint32_t>(Tell(out));
    for (const Written& item : written) {
        WriteU16(out, static_cast<std::uint16_t>(item.key.size()));
        out.write(item.key.data(), static_cast<std::streamsize>(item.key.size()));
        WriteU64(out, item.offset);
        WriteU64(out, item.compressed);
        WriteU64(out, item.raw);
        WriteU32(out, item.method);
    }
    out.seekp(12);
    WriteU32(out, indexOffset);
    if (!out) {
        error = "Could not write " + destination.generic_string();
        return false;
    }
    return true;
}

bool AssetPack::Open(const std::filesystem::path& path) {
    Close();
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    char magic[4] = {};
    if (!ReadExact(in, magic, 4) || std::memcmp(magic, kMagic, 4) != 0) {
        return false;
    }
    bool ok = true;
    const std::uint32_t version = ReadU32(in, ok);
    const std::uint32_t count = ReadU32(in, ok);
    const std::uint32_t indexOffset = ReadU32(in, ok);
    if (!ok || version != kVersion) {
        return false;
    }
    in.seekg(indexOffset);
    if (!in) {
        return false;
    }
    std::vector<Entry> entries;
    entries.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        const std::uint16_t length = ReadU16(in, ok);
        std::string key(length, '\0');
        if (length > 0) {
            ok = ok && ReadExact(in, key.data(), length);
        }
        Entry entry;
        entry.key = NormalizeKey(key);
        entry.offset = ReadU64(in, ok);
        entry.compressedSize = ReadU64(in, ok);
        entry.uncompressedSize = ReadU64(in, ok);
        entry.method = ReadU32(in, ok);
        if (!ok) {
            return false;
        }
        entries.push_back(std::move(entry));
    }
    m_Path = path;
    m_Entries = std::move(entries);
    m_Open = true;
    return true;
}

void AssetPack::Close() {
    m_Open = false;
    m_Path.clear();
    m_Entries.clear();
}

bool AssetPack::Contains(std::string_view key) const {
    const std::string wanted = NormalizeKey(key);
    for (const Entry& entry : m_Entries) {
        if (entry.key == wanted) {
            return true;
        }
    }
    return false;
}

bool AssetPack::Read(std::string_view key, std::vector<std::uint8_t>& out) const {
    if (!m_Open) {
        return false;
    }
    const std::string generic(key);
    const std::string wanted = NormalizeKey(key);
    const Entry* found = nullptr;
    for (const Entry& entry : m_Entries) {
        if (entry.key == wanted) {
            found = &entry;
            break;
        }
    }
    if (found == nullptr) {
        for (const Entry& entry : m_Entries) {
            if (EndsWithKey(generic, entry.key) || EndsWithKey(wanted, entry.key)) {
                found = &entry;
                break;
            }
        }
    }
    if (found == nullptr) {
        return false;
    }
    std::ifstream in(m_Path, std::ios::binary);
    if (!in) {
        return false;
    }
    in.seekg(static_cast<std::streamoff>(found->offset));
    std::vector<std::uint8_t> compressed(static_cast<std::size_t>(found->compressedSize));
    if (!compressed.empty() && !ReadExact(in, compressed.data(), compressed.size())) {
        return false;
    }
    if (found->method == 0) {
        out = std::move(compressed);
        return out.size() == found->uncompressedSize;
    }
    out.resize(static_cast<std::size_t>(found->uncompressedSize));
    uLongf destSize = static_cast<uLongf>(out.size());
    const int result = uncompress(
        out.data(),
        &destSize,
        compressed.empty() ? nullptr : compressed.data(),
        static_cast<uLong>(compressed.size()));
    return result == Z_OK && destSize == out.size();
}

bool MountAssetPack(const std::filesystem::path& path) {
    auto pack = std::make_unique<AssetPack>();
    if (!pack->Open(path)) {
        Error("Could not open asset pack {}", path.generic_string());
        return false;
    }
    std::lock_guard lock(g_IoMutex);
    g_Pack = std::move(pack);
    Info("Mounted asset pack {}", path.generic_string());
    return true;
}

void UnmountAssetPack() {
    std::lock_guard lock(g_IoMutex);
    g_Pack.reset();
}

bool ReadFileBytes(const std::filesystem::path& path, std::vector<std::uint8_t>& out) {
    const std::string generic = path.generic_string();
    {
        std::lock_guard lock(g_IoMutex);
        if (const std::vector<std::uint8_t>* preloaded = FindPreload(generic)) {
            out = *preloaded;
            return true;
        }
        if (g_Pack && g_Pack->Read(generic, out)) {
            return true;
        }
    }
    std::error_code error;
    if (std::filesystem::is_regular_file(path, error) && !error) {
        return ReadDisk(path, out);
    }
    return false;
}

bool FileExists(const std::filesystem::path& path) {
    const std::string generic = path.generic_string();
    {
        std::lock_guard lock(g_IoMutex);
        if (FindPreload(generic) != nullptr) {
            return true;
        }
        if (g_Pack && (g_Pack->Contains(NormalizeKey(generic)) || g_Pack->Contains(generic))) {
            return true;
        }
        if (g_Pack) {
            std::vector<std::uint8_t> ignored;
            if (g_Pack->Read(generic, ignored)) {
                return true;
            }
        }
    }
    std::error_code error;
    return std::filesystem::is_regular_file(path, error) && !error;
}

void PreloadFileBytes(std::string key, std::vector<std::uint8_t> bytes) {
    std::lock_guard lock(g_IoMutex);
    const std::string normalized = NormalizeKey(key);
    if (!normalized.empty() && normalized != key) {
        g_Preload[normalized] = bytes;
    }
    g_Preload[std::move(key)] = std::move(bytes);
}

void ClearPreloadFiles() {
    std::lock_guard lock(g_IoMutex);
    g_Preload.clear();
}

}  // namespace hyko
