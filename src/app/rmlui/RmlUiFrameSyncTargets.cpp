#include "RmlUiFrameSyncTargets.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>

namespace rs::app::rmlui {

namespace {

constexpr const char* kSegmentedClass = "segmented";
constexpr const char* kSelectTag = "select";

// GetElementsByClassName/TagName と同じく、DOMの子だけをたどる(非DOMの子は含めない)。
void Collect(Rml::Element& element, FrameSyncTargets& targets) {
    const int childCount = element.GetNumChildren();
    for (int i = 0; i < childCount; ++i) {
        Rml::Element* const child = element.GetChild(i);
        const Rml::String& tag = child->GetTagName();
        if (tag == kWindowHandleTag) targets.windowHandles.push_back(child);
        else if (tag == kSelectTag) targets.selects.push_back(child);
        if (child->IsClassSet(kSegmentedClass)) targets.segmentedGroups.push_back(child);
        Collect(*child, targets);
    }
}

} // namespace

FrameSyncTargets CollectFrameSyncTargets(Rml::ElementDocument& document) {
    FrameSyncTargets targets;
    Collect(document, targets);
    return targets;
}

} // namespace rs::app::rmlui
