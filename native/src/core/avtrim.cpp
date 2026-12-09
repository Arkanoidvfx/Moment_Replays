#include "avtrim.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <format>
#include <mutex>

namespace mr {

namespace {

// Only the leading fields that are read here. They are the same in avformat 60, 61 and 62 / avcodec 60-62
// (FFmpeg 6.0 to 8.x: AVStream.av_class came with major 60, stream groups were added after `streams`).
// load() checks the version and every opened file is checked against them before anything is used.
struct Rational {
	int num, den;
};
struct CodecPar {
	int codec_type; // 0 video, 1 audio, 2 data, 3 subtitle, 4 attachment; -1 unknown
	int codec_id;
	uint32_t codec_tag;
};
struct Stream {
	const void *av_class;
	int index, id;
	CodecPar *codecpar;
	void *priv_data;
	Rational time_base;
	int64_t start_time, duration, nb_frames;
	int disposition, discard;
	Rational sample_aspect_ratio;
	void *metadata; // AVDictionary *
};
struct FormatCtx {
	const void *av_class, *iformat, *oformat;
	void *priv_data;
	void *pb; // AVIOContext *
	int ctx_flags;
	unsigned nb_streams;
	Stream **streams;
};
struct Packet {
	void *buf;
	int64_t pts, dts;
	uint8_t *data;
	int size, stream_index, flags;
	void *side_data;
	int side_data_elems;
	int64_t duration, pos;
};

struct DictEntry {
	char *key, *value;
};

constexpr int64_t NOPTS = INT64_MIN;
constexpr int SEEK_BACKWARD = 1, IO_WRITE = 2, EOF_ERROR = -0x20464F45; // AVERROR_EOF = -MKTAG('E','O','F',' ')

struct Av {
	int major = 0;
	unsigned (*avformat_version)();
	int (*avformat_open_input)(FormatCtx **, const char *, const void *, void **);
	int (*avformat_find_stream_info)(FormatCtx *, void **);
	void (*avformat_close_input)(FormatCtx **);
	int (*av_find_best_stream)(FormatCtx *, int, int, int, const void **, int);
	int (*av_seek_frame)(FormatCtx *, int, int64_t, int);
	int (*av_read_frame)(FormatCtx *, Packet *);
	int (*avformat_alloc_output_context2)(FormatCtx **, const void *, const char *, const char *);
	Stream *(*avformat_new_stream)(FormatCtx *, const void *);
	void (*avformat_free_context)(FormatCtx *);
	int (*avformat_write_header)(FormatCtx *, void **);
	int (*av_interleaved_write_frame)(FormatCtx *, Packet *);
	int (*av_write_trailer)(FormatCtx *);
	int (*avio_open)(void **, const char *, int);
	int (*avio_closep)(void **);
	Packet *(*av_packet_alloc)();
	void (*av_packet_free)(Packet **);
	void (*av_packet_unref)(Packet *);
	void (*av_packet_rescale_ts)(Packet *, Rational, Rational);
	int (*avcodec_parameters_copy)(CodecPar *, const CodecPar *);
	int (*av_dict_copy)(void **, const void *, int);
	const DictEntry *(*av_dict_get)(const void *, const char *, const DictEntry *, int);
	int (*av_dict_set)(void **, const char *, const char *, int);
	int (*av_opt_set)(void *, const char *, const char *, int);
	int64_t (*av_rescale_q)(int64_t, Rational, Rational);
	int (*av_strerror)(int, char *, size_t);
};

// The DLL of this name OBS has loaded; else the one next to the running exe (OBS's bin folder).
HMODULE module(const std::wstring &name)
{
	if (HMODULE loaded = GetModuleHandleW(name.c_str()))
		return loaded;
	wchar_t exe[MAX_PATH];
	DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
	if (n == 0 || n >= MAX_PATH)
		return nullptr;
	fs::path path = fs::path(exe).parent_path() / name;
	return LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
}

template<class F> bool resolve(HMODULE lib, const char *name, F &fn)
{
	fn = reinterpret_cast<F>(reinterpret_cast<void *>(GetProcAddress(lib, name)));
	return fn != nullptr;
}

bool load_major(Av &av, int major)
{
	HMODULE f = module(std::format(L"avformat-{}.dll", major)), c = module(std::format(L"avcodec-{}.dll", major)),
		u = module(std::format(L"avutil-{}.dll", major - 2));
	if (!f || !c || !u)
		return false;
	bool ok = resolve(f, "avformat_version", av.avformat_version) && resolve(f, "avformat_open_input", av.avformat_open_input) &&
		  resolve(f, "avformat_find_stream_info", av.avformat_find_stream_info) &&
		  resolve(f, "avformat_close_input", av.avformat_close_input) && resolve(f, "av_find_best_stream", av.av_find_best_stream) &&
		  resolve(f, "av_seek_frame", av.av_seek_frame) && resolve(f, "av_read_frame", av.av_read_frame) &&
		  resolve(f, "avformat_alloc_output_context2", av.avformat_alloc_output_context2) &&
		  resolve(f, "avformat_new_stream", av.avformat_new_stream) && resolve(f, "avformat_free_context", av.avformat_free_context) &&
		  resolve(f, "avformat_write_header", av.avformat_write_header) &&
		  resolve(f, "av_interleaved_write_frame", av.av_interleaved_write_frame) && resolve(f, "av_write_trailer", av.av_write_trailer) &&
		  resolve(f, "avio_open", av.avio_open) && resolve(f, "avio_closep", av.avio_closep) &&
		  resolve(c, "av_packet_alloc", av.av_packet_alloc) && resolve(c, "av_packet_free", av.av_packet_free) &&
		  resolve(c, "av_packet_unref", av.av_packet_unref) && resolve(c, "av_packet_rescale_ts", av.av_packet_rescale_ts) &&
		  resolve(c, "avcodec_parameters_copy", av.avcodec_parameters_copy) && resolve(u, "av_dict_copy", av.av_dict_copy) &&
		  resolve(u, "av_dict_get", av.av_dict_get) && resolve(u, "av_dict_set", av.av_dict_set) &&
		  resolve(u, "av_opt_set", av.av_opt_set) && resolve(u, "av_rescale_q", av.av_rescale_q) &&
		  resolve(u, "av_strerror", av.av_strerror);
	if (!ok || (int)(av.avformat_version() >> 16) != major)
		return false;
	av.major = major;
	return true;
}

const Av *libs()
{
	static Av av;
	static std::once_flag once;
	std::call_once(once, [] {
		for (int major : {62, 61, 60}) // OBS 32-33, 31, 30
			if (load_major(av, major)) {
				logf("Short clips are cut with OBS's own FFmpeg (avformat {}).", major);
				return;
			}
		av.major = 0;
	});
	return av.major ? &av : nullptr;
}

std::string error_text(const Av &av, int code)
{
	char text[128] = {};
	av.av_strerror(code, text, sizeof(text));
	return std::format("{} ({})", text, code);
}

// The structures read here are the ones declared above.
bool looks_right(const FormatCtx *ctx)
{
	if (!ctx || ctx->nb_streams == 0 || ctx->nb_streams > 64 || !ctx->streams)
		return false;
	for (unsigned i = 0; i < ctx->nb_streams; i++) {
		const Stream *s = ctx->streams[i];
		if (!s || s->index != (int)i || !s->codecpar || s->codecpar->codec_type < -1 || s->codecpar->codec_type > 4 ||
		    s->time_base.num <= 0 || s->time_base.den <= 0)
			return false;
	}
	return true;
}

constexpr Rational MICRO{1, 1000000};

// Where the clip ends, in microseconds: the latest stream end; NOPTS = unknown. MKV and fragmented MP4 keep no stream
// lengths: their packets are read once (no decoding), which leaves the reading position at the end (scanned = true).
int64_t clip_end(const Av &av, FormatCtx *in, const std::atomic<bool> &cancel, bool &scanned)
{
	int64_t end = NOPTS;
	for (unsigned i = 0; i < in->nb_streams; i++) {
		const Stream *s = in->streams[i];
		if (s->duration != NOPTS)
			end = std::max(end, av.av_rescale_q((s->start_time != NOPTS ? s->start_time : 0) + s->duration, s->time_base, MICRO));
	}
	scanned = end == NOPTS;
	Packet *packet = scanned ? av.av_packet_alloc() : nullptr;
	if (packet) {
		while (!cancel && av.av_read_frame(in, packet) >= 0) {
			const int64_t ts = packet->pts != NOPTS ? packet->pts : packet->dts;
			if (ts != NOPTS && packet->stream_index >= 0 && packet->stream_index < (int)in->nb_streams)
				end = std::max(end, av.av_rescale_q(ts + std::max<int64_t>(packet->duration, 0),
								     in->streams[packet->stream_index]->time_base, MICRO));
			av.av_packet_unref(packet);
		}
		av.av_packet_free(&packet);
	}
	return end;
}

} // namespace

bool av_trim_available()
{
	return libs() != nullptr;
}

std::optional<double> av_clip_seconds(const fs::path &path)
{
	const Av *lib = libs();
	if (!lib)
		return std::nullopt;
	const Av &av = *lib;
	static const std::atomic<bool> never{false};
	FormatCtx *in = nullptr;
	std::optional<double> seconds;
	if (av.avformat_open_input(&in, path_u8(path).c_str(), nullptr, nullptr) >= 0 && av.avformat_find_stream_info(in, nullptr) >= 0 &&
	    looks_right(in)) {
		bool scanned = false;
		const int64_t end = clip_end(av, in, never, scanned);
		int64_t start = INT64_MAX;
		for (unsigned i = 0; i < in->nb_streams; i++)
			if (in->streams[i]->start_time != NOPTS)
				start = std::min(start, av.av_rescale_q(in->streams[i]->start_time, in->streams[i]->time_base, MICRO));
		if (end != NOPTS)
			seconds = (double)(end - (start == INT64_MAX ? 0 : start)) / 1e6;
	}
	if (in)
		av.avformat_close_input(&in);
	return seconds;
}

AvTrim av_trim_last_seconds(const fs::path &in_path, const fs::path &out_path, double seconds, const std::atomic<bool> &cancel)
{
	const Av *lib = libs();
	if (!lib)
		return AvTrim::Unavailable;
	const Av &av = *lib;

	FormatCtx *in = nullptr, *out = nullptr;
	Packet *packet = nullptr;
	bool opened = false, wrote = false;
	AvTrim result = AvTrim::Failed;
	std::string why;
	auto fail = [&](const char *step, int code) { why = std::format("{}: {}", step, error_text(av, code)); };
	do {
		int code = av.avformat_open_input(&in, path_u8(in_path).c_str(), nullptr, nullptr);
		if (code < 0) {
			fail("open", code);
			break;
		}
		if ((code = av.avformat_find_stream_info(in, nullptr)) < 0) {
			fail("read", code);
			break;
		}
		if (!looks_right(in)) {
			log_line("OBS's FFmpeg is not laid out as expected; the short clip uses ffmpeg.exe if there is one.");
			result = AvTrim::Unavailable;
			break;
		}

		bool scanned = false;
		int64_t end = clip_end(av, in, cancel, scanned);
		if (cancel) {
			why = "OBS is closing";
			break;
		}
		if (end == NOPTS) {
			why = "the clip has no length";
			break;
		}
		int64_t target = end - (int64_t)(seconds * 1e6);
		if (target > 0 || scanned) { // after the scan the reading position is at the end: always seek back
			int video = av.av_find_best_stream(in, 0, -1, -1, nullptr, 0);
			int seek_stream = video >= 0 ? video : 0;
			const Stream *s = in->streams[seek_stream];
			if ((code = av.av_seek_frame(in, seek_stream, av.av_rescale_q(std::max<int64_t>(target, 0), MICRO, s->time_base),
						     SEEK_BACKWARD)) < 0) {
				fail("seek", code);
				break;
			}
		}

		std::string out_u8 = path_u8(out_path);
		if ((code = av.avformat_alloc_output_context2(&out, nullptr, nullptr, out_u8.c_str())) < 0 || !out) {
			fail("output", code);
			break;
		}
		bool streams_ok = true;
		for (unsigned i = 0; i < in->nb_streams && streams_ok; i++) {
			const Stream *from = in->streams[i];
			Stream *to = av.avformat_new_stream(out, nullptr);
			streams_ok = to && av.avcodec_parameters_copy(to->codecpar, from->codecpar) >= 0;
			if (streams_ok) {
				to->codecpar->codec_tag = 0; // the muxer picks its own
				to->time_base = from->time_base;
				to->disposition = from->disposition;
				av.av_dict_copy(&to->metadata, from->metadata, 0);
				// An MP4 track name reads back as "name" but is written from "title" (ffmpeg.exe loses it too).
				const DictEntry *name = av.av_dict_get(from->metadata, "name", nullptr, 0);
				if (name && !av.av_dict_get(from->metadata, "title", nullptr, 0))
					av.av_dict_set(&to->metadata, "title", name->value, 0);
			}
		}
		if (!streams_ok) {
			why = "streams";
			break;
		}
		av.av_opt_set(out, "avoid_negative_ts", "make_zero", 0); // the cut clip starts at 0
		if ((code = av.avio_open(&out->pb, out_u8.c_str(), IO_WRITE)) < 0) {
			fail("create", code);
			break;
		}
		opened = true;
		if ((code = av.avformat_write_header(out, nullptr)) < 0) {
			fail("header", code);
			break;
		}

		packet = av.av_packet_alloc();
		bool copied = packet != nullptr;
		while (copied) {
			if (cancel) {
				why = "OBS is closing";
				copied = false;
				break;
			}
			code = av.av_read_frame(in, packet);
			if (code == EOF_ERROR)
				break;
			if (code < 0) {
				fail("read", code);
				copied = false;
				break;
			}
			if (packet->stream_index >= 0 && packet->stream_index < (int)out->nb_streams) {
				av.av_packet_rescale_ts(packet, in->streams[packet->stream_index]->time_base,
							out->streams[packet->stream_index]->time_base);
				packet->pos = -1;
				if ((code = av.av_interleaved_write_frame(out, packet)) < 0) { // takes the packet's data
					fail("write", code);
					copied = false;
					break;
				}
			}
			av.av_packet_unref(packet);
		}
		if (!copied)
			break;
		if ((code = av.av_write_trailer(out)) < 0) {
			fail("finish", code);
			break;
		}
		wrote = true;
		result = AvTrim::Done;
	} while (false);

	if (packet)
		av.av_packet_free(&packet);
	if (out) {
		if (opened)
			av.avio_closep(&out->pb);
		av.avformat_free_context(out);
	}
	if (in)
		av.avformat_close_input(&in);
	if (!wrote) {
		std::error_code ec;
		fs::remove(out_path, ec);
		if (result == AvTrim::Failed)
			logf("OBS's FFmpeg could not cut the clip ({}).", why);
	}
	return result;
}

} // namespace mr
