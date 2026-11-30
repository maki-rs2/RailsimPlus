#pragma once

#include "../gpu/CameraMath.h"
#include "EditorViewport.h"

namespace rs::app {
struct ViewportPointer;

void DrawEditorOverlay(const EditorViewportContext& ctx, const ViewProjResult& viewProj,
                       const ViewportPointer& pointer);
void DrawSceneEntityOverlay(const EditorViewportContext& ctx, const ViewProjResult& viewProj);
} // namespace rs::app
