#include "TemplateCardInfoWorker.h"
#include "TemplateProfileCatalog.h"

#include <utility>
#include <unordered_map>

#include "../plugin_session/TemplateSaver.h"
#include "../../platform/text/Encoding.h"

namespace rs::app::plugin_browser {

namespace {
constexpr int kCardInfoPriority = 0; // 優先度は使い分けない(受付の順に処理する)
constexpr std::size_t kDrainAll = static_cast<std::size_t>(-1);

} // namespace

struct TemplateCardInfoWorker::ListRequest {
    std::uint64_t round = 0;
    std::string root;
    BrowserProfile profile = BrowserProfile::None;
};

struct TemplateCardInfoWorker::ListResult {
    std::uint64_t round = 0;
    std::vector<std::pair<std::size_t, std::string>> names;
};

TemplateCardInfoWorker::TemplateCardInfoWorker(TemplateParseFunc parse)
    : parse_(parse ? std::move(parse) : TemplateParseFunc(ParseTrainGroupTemplateFile)),
      worker_([this](const TemplateCardInfoRequest& request, std::stop_token) { return Process(request); }) {}

TemplateCardInfoWorker::~TemplateCardInfoWorker() = default;

std::uint64_t TemplateCardInfoWorker::Begin() {
    worker_.ClearPending();
    return ++round_;
}

void TemplateCardInfoWorker::Post(std::uint64_t round, std::size_t row, const TemplateImageSource& source,
                                  std::uint64_t generation) {
    worker_.Post(TemplateCardInfoRequest{round, row, generation, source}, kCardInfoPriority);
}

std::vector<TemplateCardInfoResult> TemplateCardInfoWorker::Drain(std::uint64_t generation) {
    std::vector<TemplateCardInfoResult> results = worker_.Drain(kDrainAll);
    std::erase_if(results, [this, generation](const TemplateCardInfoResult& result) {
        return result.round != round_ || result.generation != generation;
    });
    return results;
}

TemplateCardInfoResult TemplateCardInfoWorker::Process(const TemplateCardInfoRequest& request) const {
    TemplateCardInfoResult result;
    result.round = request.round;
    result.row = request.row;
    result.generation = request.generation;
    const TemplateCardInfoCacheKey key = MakeTemplateCardInfoCacheKey(request.source, request.generation);
    // 情景は複数ルートの依存定義の更新も拾うため、一覧を読み直すときにキーを作り直す。
    const std::optional<TemplateCardInfo> hit = request.source.kind == TemplateImageKind::Scenery
        ? std::nullopt : cache_.Find(key);
    if (hit) {
        result.info = *hit;
        return result;
    }
    result.info = ComputeTemplateCardInfo(request.source, parse_);
    cache_.Store(key, result.info);
    return result;
}

void TemplateCardInfoWorker::Tick(BrowserProfile profile, const std::vector<std::string>& roots,
                                   std::uint64_t generation) {
    const std::string root = roots.empty() ? std::string() : roots.front();
    const bool changed = profile != profile_ || roots != roots_;
    if (changed) {
        cards_.clear();
        ++revision_;
    }
    if (changed || reload_ || generation != generation_) {
        profile_ = profile;
        root_ = root;
        roots_ = roots;
        generation_ = generation;
        StartList();
        reload_ = false;
    }
    PollList();
    PollInfo();
}

void TemplateCardInfoWorker::StartList() {
    ++listRound_;
    pending_ = false;
    if (listWorker_) listWorker_->ClearPending();
    Begin();
    if (root_.empty()) return;
    if (!listWorker_) {
        listWorker_ = std::make_unique<rs::platform_thread::WorkerThread<ListRequest, ListResult>>(
            [](const ListRequest& request, std::stop_token) {
                ListResult result;
                result.round = request.round;
                for (std::size_t i = 0; i < std::size(kTemplateProfiles); ++i) {
                    const TemplateProfileTraits& traits = kTemplateProfiles[i];
                    if (traits.profile != request.profile) continue;
                    for (const std::string& name : ListTemplateNames(request.root, traits.kind))
                        result.names.emplace_back(i, name);
                }
                return result;
            });
    }
    listWorker_->Post({listRound_, root_, profile_}, 0);
    pending_ = true;
}

void TemplateCardInfoWorker::PollList() {
    if (!listWorker_ || !pending_) return;
    for (const ListResult& result : listWorker_->Drain(8)) {
        if (result.round != listRound_) continue;
        pending_ = false;
        const std::vector<BrowserTemplateCard> previous = std::move(cards_);
        std::unordered_map<std::string, const BrowserTemplateCard*> previousCards;
        for (const BrowserTemplateCard& card : previous) previousCards.emplace(card.entry.relativeKey, &card);
        cards_.clear();
        const std::uint64_t infoRound = Begin();
        for (const auto& [profileIndex, name] : result.names) {
            const TemplateProfileTraits& traits = kTemplateProfiles[profileIndex];
            BrowserTemplateCard card;
            card.entry.kind = traits.browserKind;
            card.entry.name = name;
            card.entry.relativeKey = std::string(traits.folder) + "/" + name;
            card.source.kind = traits.imageKind;
            card.source.pathUtf8 = rs::platform_text::WideToUtf8(TemplateSavePath(root_, traits.kind, name).wstring());
            card.source.rootUtf8 = root_;
            card.source.pluginRoots = roots_;
            const auto old = previousCards.find(card.entry.relativeKey);
            if (old != previousCards.end()) card.info = old->second->info;
            Post(infoRound, cards_.size(), card.source, generation_);
            cards_.push_back(std::move(card));
        }
        ++revision_;
    }
}

void TemplateCardInfoWorker::PollInfo() {
    if (pending_) return;
    const std::vector<TemplateCardInfoResult> results = Drain(generation_);
    for (const TemplateCardInfoResult& result : results) {
        if (result.row < cards_.size()) cards_[result.row].info = result.info;
    }
    if (!results.empty()) ++revision_;
}

} // namespace rs::app::plugin_browser
