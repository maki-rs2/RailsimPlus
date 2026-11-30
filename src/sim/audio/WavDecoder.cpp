#include "WavDecoder.h"

#include <cstddef>

#include <spdlog/spdlog.h>

#include "../../platform/text/Encoding.h"

#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

namespace rs::sim {
namespace {

bool ReadDecodedPcm(ma_decoder& decoder, ma_result initResult, const std::string& label, DecodedSound& decoded) {
    if (initResult == MA_DOES_NOT_EXIST) {
        // プラグインが存在しないファイルを指している(元データ側の誤り)。こちらの不具合ではない。
        spdlog::warn("[audio] サウンドファイルが見つかりません: path={}", label);
        return false;
    }
    if (initResult != MA_SUCCESS) {
        spdlog::error("[audio] サウンドのデコード初期化に失敗しました: path={}, error={}",
                      label, static_cast<int>(initResult));
        return false;
    }

    decoded.sampleRate = decoder.outputSampleRate;
    decoded.channels = decoder.outputChannels;
    if (decoded.sampleRate == 0 || decoded.channels == 0) {
        spdlog::error("[audio] デコード結果の音声形式が不正です: path={}", label);
        ma_decoder_uninit(&decoder);
        return false;
    }

    constexpr ma_uint64 kFramesPerRead = 4096;
    std::vector<ma_int16> frames(static_cast<size_t>(kFramesPerRead * decoded.channels));
    for (;;) {
        ma_uint64 framesRead = 0;
        const ma_result readResult = ma_decoder_read_pcm_frames(&decoder, frames.data(),
                                                                 kFramesPerRead, &framesRead);
        if (readResult != MA_SUCCESS && readResult != MA_AT_END) {
            spdlog::error("[audio] PCMデコード中に失敗しました: path={}, error={}", label,
                          static_cast<int>(readResult));
            ma_decoder_uninit(&decoder);
            decoded = {};
            return false;
        }
        const size_t samplesRead = static_cast<size_t>(framesRead * decoded.channels);
        decoded.pcm.insert(decoded.pcm.end(), frames.begin(), frames.begin() + samplesRead);
        if (framesRead == 0 || readResult == MA_AT_END) break;
    }

    ma_decoder_uninit(&decoder);
    if (decoded.pcm.empty()) {
        spdlog::error("[audio] PCMデータを取得できませんでした: path={}", label);
        return false;
    }
    return true;
}

} // namespace

bool WavDecoder::Decode(const std::wstring& path, DecodedSound& decoded) const {
    decoded = {};
    if (path.empty()) {
        spdlog::error("[audio] 空のファイルパスはデコードできません");
        return false;
    }
    // ANSIコードページによる非ASCIIパスの誤解釈を避けるため、ワイド文字版で開く。
    const std::string pathUtf8 = rs::platform_text::WideToUtf8(path);
    const ma_decoder_config config = ma_decoder_config_init(ma_format_s16, 0, 0);
    ma_decoder decoder{};
    const ma_result initResult = ma_decoder_init_file_w(path.c_str(), &config, &decoder);
    return ReadDecodedPcm(decoder, initResult, pathUtf8, decoded);
}

bool WavDecoder::Decode(std::span<const std::uint8_t> bytes, const std::string& label, DecodedSound& decoded) const {
    decoded = {};
    const ma_decoder_config config = ma_decoder_config_init(ma_format_s16, 0, 0);
    ma_decoder decoder{};
    const ma_result initResult = ma_decoder_init_memory(bytes.data(), bytes.size(), &config, &decoder);
    return ReadDecodedPcm(decoder, initResult, label, decoded);
}

} // namespace rs::sim
