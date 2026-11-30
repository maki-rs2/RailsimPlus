#include "Rs1PluginConvert.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>

#include "../../platform/text/AsciiCase.h"

namespace rs::legacy_pi {
namespace {

constexpr std::array kSupportedTypes = {
    PluginType::Train, PluginType::Struct, PluginType::Surface, PluginType::Station
};

bool ReadStationPoint(std::istream& input, std::array<double, 3>& point) {
    char open = 0, comma1 = 0, comma2 = 0, close = 0;
    return static_cast<bool>(input >> open >> point[0] >> comma1 >> point[1] >> comma2 >> point[2] >> close) &&
           open == '(' && comma1 == ',' && comma2 == ',' && close == ')';
}

bool ConvertStation(std::istream& input, double oldscale, std::ostream& output, Diagnostics& diagnostics) {
    int count = 0;
    if (!(input >> count) || count < 0) {
        diagnostics.Error(0, 0, "初代プラグインの番線数を読めません");
        return false;
    }
    int pointCount = 0;
    for (int row = 0; row < count; ++row) {
        std::array<double, 3> first{}, second{};
        char comma = 0;
        if (!ReadStationPoint(input, first) || !(input >> comma) || comma != ',' || !ReadStationPoint(input, second)) {
            diagnostics.Error(0, 0, "初代プラグインの番線座標を読めません");
            return false;
        }
        if (pointCount == 0) output << "Platform {\n";
        const bool same = first == second;
        for (const std::array<double, 3>& point : {first, second}) {
            output << "Coord = (" << -point[0] * oldscale << ", " << point[1] * oldscale
                   << ", " << -point[2] * oldscale << ");\n";
            ++pointCount;
            if (same) break;
        }
        if (!same) {
            output << "}\n";
            pointCount = 0;
        }
    }
    if (pointCount != 0) {
        output << "}\n";
        if (pointCount < 2) {
            diagnostics.Error(0, 0, "番線には制御点が2つ以上必要です");
            return false;
        }
    }
    return true;
}

bool ConvertTrain(std::istream& input, double oldscale, std::ostream& output, Diagnostics& diagnostics) {
    double interval = 0.0, length = 0.0, speed = 0.0;
    if (!(input >> interval >> length >> speed)) {
        diagnostics.Error(0, 0, "初代プラグインの車両情報を読めません");
        return false;
    }
    // RailSim II の CTrainPlugin::LoadOldForm と同じ寸法・性能・接続規則。
    const double halfInterval = interval * oldscale * 0.5;
    const double frontLimit = length * oldscale * 0.5 + 0.3;
    output << "TrainInfo { FrontLimit = " << frontLimit << "; TailLimit = " << -frontLimit
           << "; MaxVelocity = " << std::max(0.0, speed * 10.0) << "; MaxAcceleration = 3.0;"
           << " MaxDeceleration = 4.0; TiltSpeed = 1.0; DoorClosingTime = 0; }\nPrimaryAssembly {\n";
    for (int index = 0; index < 2; ++index) {
        const double coord = index == 0 ? halfInterval : -halfInterval;
        output << "Axle \"Wheel" << index + 1 << "\" { ModelFileName = \"\"; ModelScale = 1;"
               << " Diameter = 1; Symmetric = 1; WheelSound = no; Coord = (" << coord << ", 0); }\n";
    }
    output << "Body \"MainBody\" { ModelFileName = \"Model.x\"; ModelScale = " << oldscale << "; Turn = yes;\n";
    for (int index = 0; index < 2; ++index) {
        const double localCoord = index == 0 ? -halfInterval : halfInterval;
        output << "JointZY \"Wheel" << index + 1 << "\" { AttachCoord = (0, 0); LocalCoord = ("
               << localCoord << ", 0); }\n";
    }
    output << "}\n";
    for (const bool front : {true, false}) {
        output << (front ? "FrontCabin" : "TailCabin") << " { Joint3D \"MainBody\" { AttachCoord = (0, 2.5, "
               << (front ? -frontLimit : frontLimit) << "); LocalCoord = (0, 0, 0); AttachDir = (0, 0, "
               << (front ? -1 : 1) << "); AttachUp = (0, 1, 0); } }\n";
    }
    output << "}\n";
    return true;
}

} // namespace

PluginType Rs1PluginTypeFromPath(const std::string& pathUtf8) {
    const std::string fileName = pathUtf8.substr(pathUtf8.find_last_of("/\\") + 1);
    for (const PluginType type : kSupportedTypes) {
        if (rs::platform_text::EqualsIgnoreAsciiCase(fileName, std::string(PluginTypeName(type)) + ".txt")) return type;
    }
    return PluginType::Unknown;
}

std::string ConvertRs1Plugin(const std::string& textUtf8, PluginType type, Diagnostics& diagnostics) {
    if (std::find(kSupportedTypes.begin(), kSupportedTypes.end(), type) == kSupportedTypes.end()) {
        diagnostics.Error(0, 0, "初代プラグインの種別が対象外です");
        return {};
    }
    std::istringstream input(textUtf8);
    input.imbue(std::locale::classic());
    std::string name, author;
    double scale = 0.0;
    if (!(input >> name >> author >> scale) || !std::isfinite(scale) || scale == 0.0) {
        diagnostics.Error(0, 0, "初代プラグインの名前・作者・縮尺を読めません");
        return {};
    }
    // RailSim II の旧形式では、縮尺の分子を2としてモデルと寸法に共用する。
    const double oldscale = 2.0 / scale;
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(std::numeric_limits<double>::max_digits10);
    output << "PluginHeader { RailSimVersion = 1.41; PluginType = " << PluginTypeName(type)
           << "; PluginName = " << std::quoted(name) << "; PluginAuthor = " << std::quoted(author)
           << "; Description = \"* RailSim I 用プラグイン\"; }\n";
    if (type == PluginType::Train) {
        if (!ConvertTrain(input, oldscale, output, diagnostics)) return {};
    } else {
        if (type == PluginType::Surface) {
            double sizeX = 0.0, sizeZ = 0.0;
            if (!(input >> sizeX >> sizeZ)) {
                diagnostics.Error(0, 0, "初代プラグインの地形寸法を読めません");
                return {};
            }
            output << "SurfaceInfo { SizeX = " << sizeX * oldscale << "; SizeZ = " << sizeZ * oldscale << "; }\n";
        }
        if (type == PluginType::Station && !ConvertStation(input, oldscale, output, diagnostics)) return {};
        output << "PrimaryAssembly { Object3D \"MainObject\" { ModelFileName = \"Model.x\"; ModelScale = "
               << oldscale << "; } }\n";
    }
    return output.str();
}

} // namespace rs::legacy_pi
