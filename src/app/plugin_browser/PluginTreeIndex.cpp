#include "PluginTreeIndex.h"

#include <algorithm>
#include <optional>

#include "../../platform/text/AsciiCase.h"
#include "PluginBrowserState.h"

namespace rs::app::plugin_browser {

BrowserTreeListing PluginTreeIndex::List(const std::set<std::vector<std::string>>& collapsed,
                                         const std::function<bool(EntryId)>& accepts,
                                         const std::function<bool(EntryId, EntryId)>& less) const {
    BrowserTreeListing listing;
    std::vector<std::string> path;
    const auto visit = [&](const auto& self, const Node& node) -> void {
        for (const Node& child : node.children) {
            path.push_back(child.name);
            const bool closed = collapsed.contains(path);
            const std::size_t index = listing.folders.size();
            listing.folders.push_back({child.name, child.count, path, closed});
            listing.items.push_back(FolderItem(index));
            listing.depths.push_back(path.size() - 1);
            if (!closed) self(self, child);
            path.pop_back();
        }
        std::vector<EntryId> entries;
        for (EntryId entry : node.entries) if (accepts(entry)) entries.push_back(entry);
        std::sort(entries.begin(), entries.end(), less);
        for (EntryId entry : entries) {
            listing.items.push_back(entry);
            listing.depths.push_back(path.size());
        }
    };
    visit(visit, root_);
    return listing;
}

void PluginTreeIndex::FillNode(Node& node, const rs::legacy_layout::PluginTreeDir& dir, BrowserKind kind,
                               const PluginCatalog& catalog, std::unordered_set<EntryId>& listed,
                               std::span<const BrowserTemplateCard> templates, bool includePlugins) {
    const char* const folderName = GetBrowserKind(kind).folderName;
    for (const rs::legacy_layout::PluginTreeFile& file : dir.files) {
        // 木にはブラウザの対象でない種別(編成のひな形など)も混ざるので、このタブの種別だけ使う。
        if (!rs::platform_text::EqualsIgnoreAsciiCase(file.kind, folderName)) continue;
        const std::string key = std::string(folderName) + "/" + file.name;
        const std::optional<std::size_t> id = catalog.FindByRelativeKey(key);
        const auto add = [&](EntryId item) {
            if (std::find(node.entries.begin(), node.entries.end(), item) != node.entries.end()) return;
            node.entries.push_back(item);
            listed.insert(item);
        };
        if (includePlugins && id.has_value() && EntryMatchesKind(catalog.Entries()[*id], kind)) add(*id);
        for (std::size_t i = 0; i < templates.size(); ++i) {
            if (templates[i].entry.kind == kind && templates[i].info.has_value() &&
                rs::platform_text::EqualsIgnoreAsciiCase(templates[i].info->leadRelativeKey, key)) add(TemplateItem(i));
        }
    }
    node.count = node.entries.size();

    for (const rs::legacy_layout::PluginTreeDir& childDir : dir.dirs) {
        const bool duplicated = std::any_of(node.children.begin(), node.children.end(),
                                            [&childDir](const Node& c) { return c.name == childDir.name; });
        if (duplicated) continue; // 同名の兄弟は先に出たものを使う
        Node child;
        child.name = childDir.name;
        FillNode(child, childDir, kind, catalog, listed, templates, includePlugins);
        if (child.count == 0) continue;
        node.count += child.count;
        node.children.push_back(std::move(child));
    }
}

void PluginTreeIndex::Build(const rs::legacy_layout::PluginTreeDir* tree, BrowserKind kind,
                            const PluginCatalog& catalog, std::span<const BrowserTemplateCard> templates,
                            bool includePlugins) {
    root_ = Node{};
    hasTree_ = tree != nullptr;
    if (!hasTree_) return;

    std::unordered_set<EntryId> listed;
    FillNode(root_, *tree, kind, catalog, listed, templates, includePlugins);

    // 木に載っていないエントリは最上位の直下に出す。
    const std::vector<PluginCatalogEntry>& entries = catalog.Entries();
    const std::size_t total = entries.size() + templates.size();
    for (std::size_t i = 0; i < total; ++i) {
        const EntryId id = i < entries.size() ? i : TemplateItem(i - entries.size());
        if (i < entries.size() && !includePlugins) continue;
        const PluginCatalogEntry& entry = i < entries.size() ? entries[id] : templates[i - entries.size()].entry;
        if (listed.count(id) != 0 || !EntryMatchesKind(entry, kind)) continue;
        root_.entries.push_back(id);
        ++root_.count;
    }
}

const PluginTreeIndex::Node* PluginTreeIndex::Find(const std::vector<std::string>& path) const {
    if (!hasTree_) return nullptr;
    const Node* node = &root_;
    for (const std::string& name : path) {
        const std::vector<Node>::const_iterator it =
            std::find_if(node->children.begin(), node->children.end(), [&name](const Node& c) { return c.name == name; });
        if (it == node->children.end()) return nullptr;
        node = &*it;
    }
    return node;
}

bool PluginTreeIndex::Contains(const std::vector<std::string>& path) const {
    return Find(path) != nullptr;
}

std::vector<PluginTreeFolder> PluginTreeIndex::FoldersAt(const std::vector<std::string>& path) const {
    std::vector<PluginTreeFolder> folders;
    const Node* node = Find(path);
    if (node == nullptr) return folders;
    for (const Node& child : node->children) folders.push_back({child.name, child.count});
    return folders;
}

std::vector<EntryId> PluginTreeIndex::EntriesAt(const std::vector<std::string>& path) const {
    const Node* node = Find(path);
    return node != nullptr ? node->entries : std::vector<EntryId>{};
}

} // namespace rs::app::plugin_browser
