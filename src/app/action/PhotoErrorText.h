#pragma once

#include <iterator>
#include <format>
#include <magic_enum/magic_enum.hpp>

#include "ErrorDetail.h"
#include "../gpu/BackBufferCaptureResult.h"
#include "../workspace/CameraFinder.h"
#include "../workspace/CatalogCheck.h"

namespace rs::app {

inline ErrorDetail PngWriteErrorDetail(const std::string& path, std::uint32_t code) {
    // DirectXTex が Factory を取得できないときは E_NOINTERFACE を返す。
    constexpr std::pair<std::uint32_t, const char*> kOperations[] = {{0x80004002U, "error.operation.wic"}};
    const char* operation = "error.operation.png";
    for (const auto& [value, key] : kOperations) {
        if (code == value) operation = key;
    }
    return {operation, path, code, {}, {}};
}

inline ErrorDetail PhotoFinderErrorDetail(workspace::CameraFinderFailure failure,
                                         const workspace::CameraPhotoRequest& request,
                                         std::uint32_t width = 0, std::uint32_t height = 0) {
    using workspace::CameraFinderFailure;
    struct FailureRow { CameraFinderFailure failure; const char* key; };
    constexpr FailureRow kFailures[] = {
        {CameraFinderFailure::None, ""}, {CameraFinderFailure::Unavailable, "error.photo.finder_unavailable"},
        {CameraFinderFailure::EmptyFinder, "error.photo.finder_empty"}, {CameraFinderFailure::InvalidScreen, "error.photo.screen_size"},
        {CameraFinderFailure::InvalidCrop, "error.photo.crop_invalid"}, {CameraFinderFailure::EmptyCrop, "error.photo.crop_empty"},
        {CameraFinderFailure::ZeroWidth, "error.photo.crop_width"}, {CameraFinderFailure::ZeroHeight, "error.photo.crop_height"}};
    static_assert(std::size(kFailures) == magic_enum::enum_count<CameraFinderFailure>());
    static_assert(workspace::IsCatalogInEnumOrder(kFailures, &FailureRow::failure));
    const workspace::CameraFinderRect& frame = request.original;
    const workspace::CameraFinderRect& normalized = request.finder;
    return {{}, {}, 0, std::format("frame=({},{},{},{}), screen={}x{}, normalized=({},{},{},{}), image={}x{}",
        frame.left_, frame.top_, frame.width_, frame.height_, request.screenWidth, request.screenHeight,
        normalized.left_, normalized.top_, normalized.width_, normalized.height_, width, height),
        kFailures[static_cast<std::size_t>(failure)].key};
}

inline ErrorDetail PhotoReadbackErrorDetail(const BackBufferCaptureResult& result) {
    using Status = BackBufferCaptureStatus;
    struct StatusRow { Status status; const char* operation; const char* inspection; };
    constexpr StatusRow kStatuses[] = {
        {Status::NotRecorded, "", "error.photo.copy_not_recorded"},
        {Status::CreateFailed, "error.operation.readback_create", ""},
        {Status::MapFailed, "error.operation.readback_map", ""}, {Status::Ready, "", ""}};
    static_assert(std::size(kStatuses) == magic_enum::enum_count<Status>());
    static_assert(workspace::IsCatalogInEnumOrder(kStatuses, &StatusRow::status));
    const StatusRow& row = kStatuses[static_cast<std::size_t>(result.status)];
    return {row.operation, "bytes=" + std::to_string(result.bytes), static_cast<std::uint32_t>(result.code),
        std::format("width={}, height={}, rowPitch={}", result.width, result.height, result.rowPitch), row.inspection};
}

inline ErrorDetail ValidatePhotoReadback(std::uint32_t width, std::uint32_t height,
                                        std::uint32_t rowPitch, std::size_t bytes) {
    const std::size_t required = static_cast<std::size_t>(rowPitch) * height;
    const std::string context = std::format("width={}, height={}, rowPitch={}, bytes={}, required={}",
                                            width, height, rowPitch, bytes, required);
    if (width == 0 || height == 0) return {{}, {}, 0, context, "error.photo.readback_size"};
    if (rowPitch < static_cast<std::size_t>(width) * 4) return {{}, {}, 0, context, "error.photo.readback_row"};
    if (bytes < required) return {{}, {}, 0, context, "error.photo.readback_data"};
    return {};
}

}  // namespace rs::app
