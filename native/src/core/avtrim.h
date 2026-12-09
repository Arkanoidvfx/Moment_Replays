// Cutting a clip to its last seconds with the FFmpeg libraries OBS itself ships (avformat/avcodec/avutil DLLs in
// OBS's bin folder): a stream copy, as `ffmpeg -sseof -N -c copy -avoid_negative_ts make_zero` does, with no
// ffmpeg.exe needed. The DLLs are found by name, so inside OBS they are the ones OBS already loaded.
#pragma once
#include "util.h"

#include <atomic>
#include <optional>

namespace mr {

enum class AvTrim {
	Done,        // `out` holds the cut clip
	Unavailable, // no FFmpeg of a known version here, or its structures are not the expected ones
	Failed,      // the libraries are there, this clip could not be cut (nothing is left at `out`)
};

// True when OBS's FFmpeg can be used (OBS 30 to 33: avformat 60, 61 or 62).
bool av_trim_available();

// Writes the last `seconds` of `in` to `out` (same container, from the keyframe at or before the cut).
// `cancel` stops it (OBS is closing). A clip already no longer than `seconds` is copied whole.
AvTrim av_trim_last_seconds(const fs::path &in, const fs::path &out, double seconds, const std::atomic<bool> &cancel);

// The clip's real length in seconds read with OBS's FFmpeg (any container); nullopt = no FFmpeg or not readable.
std::optional<double> av_clip_seconds(const fs::path &path);

} // namespace mr
