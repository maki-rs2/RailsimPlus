// GpuContext のD3D12デバイス作成(アダプタ選択と描画要件の確認)
#include "GpuContext.h"

#include <spdlog/spdlog.h>

#include <format>
#include <optional>
#include <string>

#include "../../platform/text/Encoding.h"

namespace rs::app {

namespace {

// 問い合わせる Shader Model の候補(新しい順)。値は D3D_SHADER_MODEL の 0xMm 表記。
constexpr int kShaderModelCandidates[] = {0x69, 0x68, 0x67, 0x66, 0x65, 0x64, 0x63, 0x62, 0x61, 0x60};

// 1つのアダプタを調べた結果。ログの1行と、合否の判定に使う。
struct AdapterReport {
    std::string driverVersion = "不明";
    HRESULT createHr = S_OK;
    std::string featureLevel = "不明";
    int shaderModel = 0; // 0xMm。問い合わせに失敗したら 0
    HRESULT shaderModelHr = S_OK;
    int bindingTier = 0;
    HRESULT bindingTierHr = S_OK;
};

std::string DriverVersionOf(IDXGIAdapter1& adapter) {
    LARGE_INTEGER umdVersion = {};
    if (adapter.CheckInterfaceSupport(__uuidof(IDXGIDevice), &umdVersion) != S_OK) return "不明";
    return std::format("{}.{}.{}.{}", HIWORD(umdVersion.HighPart), LOWORD(umdVersion.HighPart),
                       HIWORD(umdVersion.LowPart), LOWORD(umdVersion.LowPart));
}

std::string MaxFeatureLevelOf(ID3D12Device& device) {
    constexpr D3D_FEATURE_LEVEL kLevels[] = {D3D_FEATURE_LEVEL_12_2, D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_0,
                                            D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    D3D12_FEATURE_DATA_FEATURE_LEVELS data = {};
    data.NumFeatureLevels = static_cast<UINT>(std::size(kLevels));
    data.pFeatureLevelsRequested = kLevels;
    if (FAILED(device.CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &data, sizeof(data)))) return "不明";
    const unsigned level = static_cast<unsigned>(data.MaxSupportedFeatureLevel);
    return std::format("{}_{}", level >> 12, (level >> 8) & 0xF);
}

// 対応する最高の Shader Model を返す(0xMm)。どれも問い合わせに通らなければ 0 を返し、hr に最後の結果を入れる。
int HighestShaderModelOf(ID3D12Device& device, HRESULT& hr) {
    hr = E_FAIL;
    for (const int candidate : kShaderModelCandidates) {
        D3D12_FEATURE_DATA_SHADER_MODEL data = {static_cast<D3D_SHADER_MODEL>(candidate)};
        hr = device.CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &data, sizeof(data));
        if (SUCCEEDED(hr)) return static_cast<int>(data.HighestShaderModel);
    }
    return 0;
}

// 作ったデバイスについて、描画に要る機能(SM 6.0・Resource Binding Tier 3)を調べる。
void InspectDevice(ID3D12Device& device, AdapterReport& report) {
    report.featureLevel = MaxFeatureLevelOf(device);
    report.shaderModel = HighestShaderModelOf(device, report.shaderModelHr);
    D3D12_FEATURE_DATA_D3D12_OPTIONS options = {};
    report.bindingTierHr = device.CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options));
    report.bindingTier = SUCCEEDED(report.bindingTierHr) ? static_cast<int>(options.ResourceBindingTier) : 0;
}

// 要件を満たさないときの理由を返す。満たすなら None の失敗を返す。
GpuInitFailure RequirementFailureOf(const AdapterReport& report, const std::string& adapterName) {
    GpuInitFailure failure;
    failure.adapterName = adapterName;
    if (report.shaderModel < D3D_SHADER_MODEL_6_0) {
        failure.kind = GpuInitFailure::Kind::ShaderModel;
        failure.shaderModelMajor = (report.shaderModel >> 4) & 0xF;
        failure.shaderModelMinor = report.shaderModel & 0xF;
        failure.hr = report.shaderModelHr;
    } else if (report.bindingTier < D3D12_RESOURCE_BINDING_TIER_3) {
        failure.kind = GpuInitFailure::Kind::ResourceBindingTier;
        failure.resourceBindingTier = static_cast<unsigned>(report.bindingTier);
        failure.hr = report.bindingTierHr;
    }
    return failure;
}

std::string DescribeFailure(const GpuInitFailure& failure) {
    switch (failure.kind) {
    case GpuInitFailure::Kind::ShaderModel: return "Shader Model 6.0 に未対応";
    case GpuInitFailure::Kind::ResourceBindingTier: return "Resource Binding Tier 3 に未対応";
    default: return "合格";
    }
}

} // namespace

// ハードウェアGPUを性能順に試し、最初に描画の要件(SM 6.0・Resource Binding Tier 3)を満たしたアダプタでデバイスを
// 作る。使えなければ false を返し、initFailure_ には最初に試したハードウェアアダプタの失敗理由を入れる。
// 候補ごとの結果は1行ずつログへ出す。
bool GpuContext::CreateDevice() {
    ComPtr<IDXGIAdapter1> adapter;
    std::optional<GpuInitFailure> firstFailure;
    for (UINT i = 0;
         SUCCEEDED(factory_->EnumAdapterByGpuPreference(
             i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)));
         ++i) {
        DXGI_ADAPTER_DESC1 desc;
        adapter->GetDesc1(&desc);
        const std::string adapterName = rs::platform_text::WideToUtf8(desc.Description);
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) {
            spdlog::info("[d3d12] adapter[{}] {}: ソフトウェアアダプタのため除外しました", i, adapterName);
            continue;
        }
        AdapterReport report;
        report.driverVersion = DriverVersionOf(*adapter.Get());
        report.createHr = D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_));
        if (FAILED(report.createHr)) {
            spdlog::warn("[d3d12] adapter[{}] {}: ドライバ {}、D3D12デバイス(Feature Level 11_0)を作れませんでした(HRESULT 0x{:08X})",
                         i, adapterName, report.driverVersion, static_cast<unsigned>(report.createHr));
            if (!firstFailure) {
                firstFailure = GpuInitFailure{};
                firstFailure->kind = GpuInitFailure::Kind::NoDevice;
                firstFailure->hr = report.createHr;
            }
            continue;
        }
        InspectDevice(*device_.Get(), report);
        const GpuInitFailure requirement = RequirementFailureOf(report, adapterName);
        const std::string summary = std::format(
            "adapter[{}] {}: ドライバ {}、デバイス作成 成功(HRESULT 0x{:08X})、最大Feature Level {}、"
            "最高Shader Model {}.{}、Resource Binding Tier {}、{}(VRAM {:.0f} MB)",
            i, adapterName, report.driverVersion, static_cast<unsigned>(report.createHr), report.featureLevel,
            (report.shaderModel >> 4) & 0xF, report.shaderModel & 0xF, report.bindingTier,
            DescribeFailure(requirement), static_cast<double>(desc.DedicatedVideoMemory) / (1024.0 * 1024.0));
        if (requirement.kind == GpuInitFailure::Kind::None) {
            spdlog::info("[d3d12] 使用します: {}", summary);
            initFailure_.adapterName = adapterName;
            return true;
        }
        spdlog::warn("[d3d12] {}", summary);
        if (!firstFailure) firstFailure = requirement;
        device_.Reset();
    }
    initFailure_ = firstFailure.value_or(GpuInitFailure{});
    if (initFailure_.kind == GpuInitFailure::Kind::None) initFailure_.kind = GpuInitFailure::Kind::NoDevice;
    spdlog::error("[d3d12] 使えるGPUが見つかりませんでした(Feature Level 11_0・Shader Model 6.0・Resource Binding Tier 3 に対応するハードウェアGPUが必要です)");
    return false;
}

} // namespace rs::app
