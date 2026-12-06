// OBS source "moment_app_audio": the sound of one program alone, or of everything except it (core/appaudio).
// Moment Capture's scenes use two: all but Discord for the mix track, only Discord for a track of its own.
#include "appaudio.h"
#include "util.h"

#include <obs-module.h>
#include <util/platform.h>
#include <util/util_uint64.h>

#include <memory>

namespace {

struct Source {
	obs_source_t *source;
	std::unique_ptr<mr::AppAudio> audio;
};

void start(Source *s, obs_data_t *settings)
{
	s->audio.reset(); // the old thread first: two would feed the same source
	obs_audio_info info{};
	const uint32_t rate = obs_get_audio_info(&info) ? info.samples_per_sec : 48000;
	obs_source_t *source = s->source;
	s->audio = std::make_unique<mr::AppAudio>(
		mr::widen(obs_data_get_string(settings, "program")), obs_data_get_bool(settings, "except"), rate,
		[source, rate](const float *samples, uint32_t frames) {
			obs_source_audio out{};
			out.data[0] = reinterpret_cast<const uint8_t *>(samples);
			out.frames = frames;
			out.speakers = SPEAKERS_STEREO;
			out.format = AUDIO_FORMAT_FLOAT;
			out.samples_per_sec = rate;
			out.timestamp = os_gettime_ns() - util_mul_div64(frames, 1000000000ULL, rate); // as OBS's own capture does
			obs_source_output_audio(source, &out);
		});
}

} // namespace

void mr_register_app_audio()
{
	obs_source_info info{};
	info.id = "moment_app_audio";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_AUDIO | OBS_SOURCE_DO_NOT_DUPLICATE;
	info.icon_type = OBS_ICON_TYPE_PROCESS_AUDIO_OUTPUT;
	info.get_name = [](void *) { return "Moment Audio (one program, or all but one)"; };
	info.create = [](obs_data_t *settings, obs_source_t *source) -> void * {
		auto *s = new Source{source, nullptr};
		start(s, settings);
		return s;
	};
	info.destroy = [](void *data) { delete static_cast<Source *>(data); };
	info.update = [](void *data, obs_data_t *settings) { start(static_cast<Source *>(data), settings); };
	info.get_defaults = [](obs_data_t *settings) { obs_data_set_default_string(settings, "program", "Discord.exe"); };
	info.get_properties = [](void *) {
		obs_properties_t *props = obs_properties_create();
		obs_properties_add_text(props, "program", "Program (file name, for example Discord.exe)", OBS_TEXT_DEFAULT);
		obs_properties_add_bool(props, "except", "Everything except this program");
		return props;
	};
	obs_register_source(&info);
}
