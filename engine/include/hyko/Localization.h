#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace hyko {

class Localization {
public:
    static constexpr int kVersion = 1;

    bool Load(const std::filesystem::path& path);
    void Clear();

    bool SetLanguage(std::string_view language);
    const std::string& Language() const { return m_Language; }
    const std::string& DefaultLanguage() const { return m_DefaultLanguage; }
    const std::vector<std::string>& Languages() const { return m_Languages; }

    bool Has(std::string_view id) const;
    std::string Get(std::string_view id, std::string_view fallback = {}) const;

    bool SavePreference(const std::filesystem::path& path) const;
    bool LoadPreference(const std::filesystem::path& path);

private:
    bool LoadJson(const std::filesystem::path& path);
    bool LoadCsv(const std::filesystem::path& path);

    std::string m_DefaultLanguage = "en";
    std::string m_Language = "en";
    std::vector<std::string> m_Languages;
    // id -> language -> text
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> m_Strings;
};

}  // namespace hyko
