#pragma once

#include <array>
#include <string>
#include <string_view>

#include <magic_enum/magic_enum.hpp>

#include "UserSettings.h"
#include "../workspace/CatalogCheck.h"
#include "../../platform/text/Encoding.h"

namespace rs::app {

enum class SaveDirectoryKind { Layout, Photo };

struct SaveDirectorySetting {
    SaveDirectoryKind kind;
    const char* key;
    const char* labelKey;
    const char* pickerTitleKey;
    std::string UserSettingsData::*member;
    std::filesystem::path (*defaultDirectory)();
};

inline constexpr SaveDirectorySetting kSaveDirectories[] = {
    {SaveDirectoryKind::Layout, "layout", "game_settings.layout_save_directory", "game_settings.layout_save_picker_title",
     &UserSettingsData::layoutSaveDirectory, UserSettings::DefaultLayoutSaveDirectory},
    {SaveDirectoryKind::Photo, "photo", "game_settings.photo_save_directory", "game_settings.photo_save_directory",
     &UserSettingsData::photoSaveDirectory, UserSettings::DefaultPhotoSaveDirectory},
};
static_assert(std::size(kSaveDirectories) == magic_enum::enum_count<SaveDirectoryKind>());
static_assert(workspace::IsCatalogInEnumOrder(kSaveDirectories, &SaveDirectorySetting::kind));

using SaveDirectoryValues = std::array<std::string, std::size(kSaveDirectories)>;

constexpr const SaveDirectorySetting& GetSaveDirectorySetting(SaveDirectoryKind kind) {
    return kSaveDirectories[workspace::EnumIndex(kind)];
}

constexpr const SaveDirectorySetting* FindSaveDirectorySetting(std::string_view key) {
    for (const SaveDirectorySetting& setting : kSaveDirectories) {
        if (key == setting.key) return &setting;
    }
    return nullptr;
}

inline std::filesystem::path ResolveSaveDirectory(const UserSettingsData& data, SaveDirectoryKind kind) {
    const SaveDirectorySetting& setting = GetSaveDirectorySetting(kind);
    const std::string& directory = data.*setting.member;
    return directory.empty() ? setting.defaultDirectory()
                             : std::filesystem::path(rs::platform_text::Utf8ToWide(directory));
}

} // namespace rs::app
