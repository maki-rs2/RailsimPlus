#include "TrackPluginSetText.h"
#include "../locale/Localization.h"
#include "../plugin_browser/TemplateProfileCatalog.h"

namespace rs::app {

std::string TrackPluginSetErrorText(const TrackPluginSetResult& result, const Localization& localization) {
    switch (result.status) {
    case TrackPluginSetStatus::Ok: return {};
    case TrackPluginSetStatus::LoadFailed: return result.detail;
    case TrackPluginSetStatus::RejectedMaterialized:
        return localization.Text("laying.set.materialized");
    case TrackPluginSetStatus::TemplateLoadFailed:
        return localization.Text(plugin_browser::GetTemplateProfile(plugin_browser::BrowserKind::Rail)->failureToast);
    }
    return {};
}

} // namespace rs::app
