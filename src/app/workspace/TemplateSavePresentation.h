#pragma once

#include <optional>
#include <string>
#include <vector>
#include <magic_enum/magic_enum.hpp>

namespace rs::app { class Localization; }

namespace rs::app::workspace {

enum class TemplateSaveTarget { LayingSet, Formation, Scenery };
inline constexpr std::size_t kTemplateSaveTargetCount = magic_enum::enum_count<TemplateSaveTarget>();

struct TemplateSaveSource {
    std::string initialName_;
    // 保存先にある名前(拡張子なし)。同名の判定は大文字小文字を区別しない(ファイルシステムの規則)。
    std::vector<std::string> existingNames_;
};

struct TemplateSaveRequest {
    TemplateSaveTarget target_;
    std::string targetId_;
    std::string name_;
};

class TemplateSavePresentation {
public:
    void Begin(TemplateSaveTarget target, const std::string& targetId, TemplateSaveSource source = {});
    std::optional<TemplateSaveRequest> Commit();
    std::optional<TemplateSaveRequest> ConfirmOverwrite();
    bool Cancel();
    bool IsEditing() const;
    bool IsEditing(TemplateSaveTarget target, const std::string& targetId) const;
    std::optional<TemplateSaveTarget> Target() const;
    std::string TargetId() const;
    std::string Draft() const;
    void SetDraft(std::string draft);
    bool IsOverwritePending() const;
    std::string OverwriteMessage(const Localization& localization) const;

private:
    struct Editing {
        TemplateSaveTarget target_;
        std::string targetId_;
        std::string draft_;
        std::vector<std::string> existingNames_;
        bool overwritePending_ = false;
    };
    std::optional<Editing> editing_;
};
} // namespace rs::app::workspace
