#pragma once
// Reader for Starfield BA2 archives: BTDX version 2, GNRL (32-byte header, 36-byte records, zlib).
// The record table and name table are read once per archive and cached.
// Not thread-safe: use one Archive map from one thread only (the plugin's worker thread).

#include <zlib.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace ba2
{
    inline std::string Normalize(std::string s)
    {
        for (auto& c : s) {
            if (c == '\\') c = '/';
            else if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        return s;
    }

    class Archive
    {
    public:
        bool Open(const std::filesystem::path& a_path)
        {
            _path = a_path;
            _entries.clear();
            std::error_code ec;
            _size = std::filesystem::file_size(a_path, ec);
            if (ec || _size < kHeaderSize) return false;

            std::ifstream in(a_path, std::ios::binary);
            char header[kHeaderSize]{};
            if (!in.read(header, kHeaderSize)) return false;
            if (std::memcmp(header, "BTDX", 4) != 0 || std::memcmp(header + 8, "GNRL", 4) != 0) return false;
            if (Get<std::uint32_t>(header + 4) != 2) return false;

            const auto count = Get<std::uint32_t>(header + 12);
            const auto nameTable = Get<std::uint64_t>(header + 16);
            if (count > (_size - kHeaderSize) / kRecordSize || nameTable >= _size) return false;

            std::vector<char> records(static_cast<std::size_t>(count) * kRecordSize);
            if (!in.read(records.data(), static_cast<std::streamsize>(records.size()))) return false;

            if (!in.seekg(static_cast<std::streamoff>(nameTable))) return false;
            _entries.reserve(count);
            std::string name;
            for (std::uint32_t i = 0; i < count; ++i) {
                std::uint16_t len = 0;
                if (!in.read(reinterpret_cast<char*>(&len), sizeof(len))) return false;
                name.resize(len);
                if (!in.read(name.data(), len)) return false;
                const char* rec = records.data() + static_cast<std::size_t>(i) * kRecordSize;
                _entries.emplace(Normalize(name), Entry{
                    Get<std::uint64_t>(rec + 16),
                    Get<std::uint32_t>(rec + 24),
                    Get<std::uint32_t>(rec + 28) });
            }
            return true;
        }

        [[nodiscard]] std::optional<std::vector<std::uint8_t>> Read(const std::string& a_name) const
        {
            const auto it = _entries.find(Normalize(a_name));
            if (it == _entries.end()) return std::nullopt;
            return ReadEntry(it->second);
        }

        // Fallback: find an entry whose normalized name ends with the given suffix (e.g. "12345.wem").
        [[nodiscard]] std::optional<std::vector<std::uint8_t>> ReadBySuffix(const std::string& a_suffix) const
        {
            const auto needle = Normalize(a_suffix);
            for (const auto& [name, entry] : _entries) {
                if (name.size() >= needle.size() && name.compare(name.size() - needle.size(), needle.size(), needle) == 0) {
                    return ReadEntry(entry);
                }
            }
            return std::nullopt;
        }

    private:
        struct Entry
        {
            std::uint64_t offset;
            std::uint32_t packed;
            std::uint32_t unpacked;
        };

        [[nodiscard]] std::optional<std::vector<std::uint8_t>> ReadEntry(const Entry& e) const
        {
            const std::uint64_t stored = e.packed ? e.packed : e.unpacked;
            if (e.unpacked == 0 || e.unpacked > kMaxFile || e.offset > _size || stored > _size - e.offset) return std::nullopt;

            std::ifstream in(_path, std::ios::binary);
            if (!in.seekg(static_cast<std::streamoff>(e.offset))) return std::nullopt;
            std::vector<std::uint8_t> raw(static_cast<std::size_t>(stored));
            if (!in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(stored))) return std::nullopt;
            if (e.packed == 0) return raw;

            std::vector<std::uint8_t> out(e.unpacked);
            uLongf outLen = static_cast<uLongf>(out.size());
            if (uncompress(out.data(), &outLen, raw.data(), static_cast<uLong>(raw.size())) != Z_OK || outLen != out.size()) return std::nullopt;
            return out;
        }

        static constexpr std::size_t   kHeaderSize = 32;
        static constexpr std::size_t   kRecordSize = 36;
        static constexpr std::uint32_t kMaxFile = 64u * 1024u * 1024u;

        template <class T>
        static T Get(const char* a_from)
        {
            T value{};
            std::memcpy(&value, a_from, sizeof(T));
            return value;
        }

        std::filesystem::path                  _path;
        std::uintmax_t                         _size{ 0 };
        std::unordered_map<std::string, Entry> _entries;
    };
}
