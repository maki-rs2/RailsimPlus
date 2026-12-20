#pragma once

namespace rs::platform {

// Returns a pointer to a thread-local UTF-8 copy, or nullptr when unset/disabled.
// The returned pointer remains valid until the next call on the same thread.
const char* ReadEnvironmentVariable(const char* name, bool developmentOnly = true);

// 読込・切り替えの計測(RS_PROFILE_LOAD)が有効か。最初の呼び出しで読んだ値を使い続ける。
bool LoadProfileEnabled();

} // namespace rs::platform
