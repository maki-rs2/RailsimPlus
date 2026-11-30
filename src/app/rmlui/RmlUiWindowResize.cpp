#include "RmlUiWindowResize.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>

#include <RmlUi/Core/Box.h>
#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/Property.h>

#include "RmlUiAnchoredArea.h"
#include "RmlUiWindowClamp.h"

namespace rs::app::rmlui {

namespace {

constexpr const char* kReadyAttribute = "data-resize-ready";
constexpr const char* kFittedAttribute = "data-resize-fitted";
constexpr const char* kDirectionAttribute = "data-resize-dir";
constexpr const char* kEdgeClass = "window-resize-edge";
constexpr const char* kResizedClass = "is-resized";
constexpr const char* kMovableClass = "is-movable";
constexpr const char* kMinimizedClass = "is-minimized";

// つまみの向き。縁の名前(n・s・e・w)の組み合わせで書く。
constexpr const char* kDirections[] = {"n", "s", "e", "w", "ne", "nw", "se", "sw"};

struct DragState {
    Rml::Element* window = nullptr;
    Rml::Vector2f startMouse;
    Rml::Vector2f startSize;
    float startLeft = 0.f;
    float startTop = 0.f;
    Rml::Vector2f minSize;
    Rml::Vector2f maxSize;
    bool west = false;
    bool east = false;
    bool north = false;
    bool south = false;
};

// つまみのドラッグ(dragstart・drag・dragend)を受けて、ウィンドウの大きさと位置を変える。
// ドラッグは同時に1つだけなので、状態は1つ持つ。
class ResizeListener final : public Rml::EventListener {
public:
    void ProcessEvent(Rml::Event& event) override {
        Rml::Element* const edge = event.GetCurrentElement();
        if (edge == nullptr) return;
        switch (event.GetId()) {
        case Rml::EventId::Dragstart: Begin(*edge, event); break;
        case Rml::EventId::Drag: Update(event); break;
        case Rml::EventId::Dragend: state_.window = nullptr; break;
        default: break;
        }
    }

private:
    void Begin(Rml::Element& edge, Rml::Event& event) {
        Rml::Element* const window = edge.GetParentNode();
        if (window == nullptr) return;
        const Rml::String direction = edge.GetAttribute<Rml::String>(kDirectionAttribute, "");
        state_ = DragState{};
        state_.window = window;
        state_.north = direction.find('n') != Rml::String::npos;
        state_.south = direction.find('s') != Rml::String::npos;
        state_.east = direction.find('e') != Rml::String::npos;
        state_.west = direction.find('w') != Rml::String::npos;
        state_.startMouse = {event.GetParameter<float>("mouse_x", 0.f), event.GetParameter<float>("mouse_y", 0.f)};

        const Rml::ComputedValues& computed = window->GetComputedValues();
        const Rml::Box& box = window->GetBox();
        state_.startSize = box.GetSize(computed.box_sizing() == Rml::Style::BoxSizing::BorderBox ? Rml::BoxArea::Border
                                                                                                 : Rml::BoxArea::Content);
        state_.startLeft = WindowPositionProperty(*window, Rml::BoxEdge::Left);
        state_.startTop = WindowPositionProperty(*window, Rml::BoxEdge::Top);
        const Rml::Vector2f block = window->GetContainingBlock();
        state_.minSize = {Rml::ResolveValue(computed.min_width(), block.x), Rml::ResolveValue(computed.min_height(), block.y)};
        // 幅の上限は、決めてあれば最大値、なければアプリのウィンドウの大きさ。高さは、アプリのウィンドウの大きさまで広げられる。
        state_.maxSize = {Rml::ResolveValueOr(computed.max_width(), block.x, FLT_MAX), FLT_MAX};
        if (const Rml::Context* const context = window->GetContext()) {
            const Rml::Vector2i view = context->GetDimensions();
            state_.maxSize.x = std::min(state_.maxSize.x, static_cast<float>(view.x));
            state_.maxSize.y = std::min(state_.maxSize.y, static_cast<float>(view.y));
        }
        // 右・下を基準に置いたウィンドウも、左・上の縁の操作で位置を動かせるよう、左・上基準へ置き換える
        // (見た目の位置は変わらない)。
        window->SetProperty(Rml::PropertyId::Left, Rml::Property(state_.startLeft, Rml::Unit::PX));
        window->SetProperty(Rml::PropertyId::Top, Rml::Property(state_.startTop, Rml::Unit::PX));
        window->SetProperty("right", "auto");
        window->SetProperty("bottom", "auto");
        // 手で変えたウィンドウの印。中身が縁より大きいときは切り、本体の部分だけがスクロールする(workspace.rcss)。
        window->SetClass(kResizedClass, true);
        // 開いたときに付けた高さの上限は、手で大きさを変え始めたら外す(アプリのウィンドウの大きさまで広げられる)。
        window->RemoveProperty(Rml::PropertyId::MaxHeight);
    }

    void Update(Rml::Event& event) {
        if (state_.window == nullptr) return;
        const float dx = event.GetParameter<float>("mouse_x", 0.f) - state_.startMouse.x;
        const float dy = event.GetParameter<float>("mouse_y", 0.f) - state_.startMouse.y;

        if (state_.east || state_.west) {
            const float wanted = state_.startSize.x + (state_.east ? dx : -dx);
            const float width = std::clamp(wanted, state_.minSize.x, std::max(state_.minSize.x, state_.maxSize.x));
            state_.window->SetProperty(Rml::PropertyId::Width, Rml::Property(width, Rml::Unit::PX));
            // 左の縁は、反対(右)の縁を止めるため、縮んだ分だけ左端を右へ動かす。
            if (state_.west) {
                state_.window->SetProperty(Rml::PropertyId::Left,
                                           Rml::Property(state_.startLeft + (state_.startSize.x - width), Rml::Unit::PX));
            }
        }
        if (state_.south || state_.north) {
            const float wanted = state_.startSize.y + (state_.south ? dy : -dy);
            const float height = std::clamp(wanted, state_.minSize.y, std::max(state_.minSize.y, state_.maxSize.y));
            state_.window->SetProperty(Rml::PropertyId::Height, Rml::Property(height, Rml::Unit::PX));
            if (state_.north) {
                state_.window->SetProperty(Rml::PropertyId::Top,
                                           Rml::Property(state_.startTop + (state_.startSize.y - height), Rml::Unit::PX));
            }
        }
    }

    DragState state_;
};

ResizeListener& Listener() {
    static ResizeListener listener;
    return listener;
}

void AttachHandles(Rml::ElementDocument& document, Rml::Element& window) {
    for (const char* direction : kDirections) {
        Rml::ElementPtr edge = document.CreateElement("div");
        edge->SetClass(kEdgeClass, true);
        edge->SetClass(std::string("window-resize-") + direction, true);
        edge->SetAttribute(kDirectionAttribute, Rml::String(direction));
        edge->AddEventListener(Rml::EventId::Dragstart, &Listener());
        edge->AddEventListener(Rml::EventId::Drag, &Listener());
        edge->AddEventListener(Rml::EventId::Dragend, &Listener());
        window.AppendChild(std::move(edge));
    }
    window.SetClass(kMovableClass, true);
    window.SetAttribute(kReadyAttribute, Rml::String("1"));
}

// 開いた直後のウィンドウを、上のバナー・下のバー・左右のタブに重ならない範囲(MeasureAnchoredArea)へ収める。
// 開いた直後の1回、範囲に収まる高さを高さの上限(max-height)として付ける(上基準なら今の上端から範囲の下端まで、
// 下基準なら今の下端から範囲の上端まで)。開いたまま中身が増えても、上限で止まって中身がスクロールする。
// 閉じて(または作り直されて)から開き直すと、もう一度収める。手で大きさを変えたウィンドウは対象にしない。
void FitWindowOnOpen(Rml::Element& window, const AnchoredArea& area) {
    if (window.IsClassSet(kResizedClass)) return;
    const float height = window.GetBox().GetSize(Rml::BoxArea::Border).y;
    // まだ並べられていない・隠れている間は、開く前の状態として印を外す。
    if (height <= 0.f) {
        window.RemoveAttribute(kFittedAttribute);
        return;
    }
    if (window.HasAttribute(kFittedAttribute)) return;
    window.SetAttribute(kFittedAttribute, Rml::String("1"));

    const Rml::ComputedValues& computed = window.GetComputedValues();
    const Rml::Vector2f offset = window.GetAbsoluteOffset(Rml::BoxArea::Border);
    const bool bottomAnchored = computed.top().type == Rml::Style::Top::Auto && computed.bottom().type != Rml::Style::Bottom::Auto;
    const float limit = bottomAnchored ? static_cast<float>(offset.y + height - area.top)
                                       : static_cast<float>(area.bottom - offset.y);
    const float minHeight = Rml::ResolveValue(computed.min_height(), window.GetContainingBlock().y);
    const float fitted = std::max(limit, minHeight);
    window.SetProperty(Rml::PropertyId::MaxHeight, Rml::Property(fitted, Rml::Unit::PX));
}

} // namespace

void AttachWindowResizeHandles(Rml::ElementDocument& document, const Rml::ElementList& handles) {
    AnchoredArea area;
    bool areaMeasured = false;
    for (Rml::Element* handle : handles) {
        if (!handle->HasAttribute("move_target")) continue;
        // このアプリのウィンドウは move_target="#parent"(タイトルバーの親がウィンドウ本体)で作る。
        Rml::Element* const window = handle->GetParentNode();
        if (window == nullptr) continue;
        if (!window->HasAttribute(kReadyAttribute)) AttachHandles(document, *window);
        if (!areaMeasured && document.GetContext() != nullptr) {
            const Rml::Vector2i view = document.GetContext()->GetDimensions();
            area = MeasureAnchoredArea(&document, view.x, view.y);
            areaMeasured = true;
        }
        if (areaMeasured) FitWindowOnOpen(*window, area);
        // 最小化中は、手で決めた高さを外す(外さないと、畳んでもタイトルバーだけの高さに戻らない)。
        if (window->IsClassSet(kMinimizedClass) && window->GetLocalProperty(Rml::PropertyId::Height) != nullptr) {
            window->RemoveProperty(Rml::PropertyId::Height);
        }
    }
}

} // namespace rs::app::rmlui
