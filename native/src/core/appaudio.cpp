#include "appaudio.h"

#include "util.h"

#include <windows.h>

#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <format>
#include <vector>

#pragma comment(lib, "mmdevapi.lib")
#pragma comment(lib, "avrt.lib")
#pragma comment(lib, "ole32.lib")

namespace mr {

uint32_t program_root_pid(const std::wstring &exe)
{
	const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snap == INVALID_HANDLE_VALUE)
		return 0;
	std::vector<std::pair<DWORD, DWORD>> found; // pid, parent
	PROCESSENTRY32W entry{};
	entry.dwSize = sizeof(entry);
	for (BOOL ok = Process32FirstW(snap, &entry); ok; ok = Process32NextW(snap, &entry))
		if (_wcsicmp(entry.szExeFile, exe.c_str()) == 0)
			found.emplace_back(entry.th32ProcessID, entry.th32ParentProcessID);
	CloseHandle(snap);
	for (auto &[pid, parent] : found)
		if (std::none_of(found.begin(), found.end(), [&](auto &other) { return other.first == parent; }))
			return pid;
	return 0;
}

namespace {

template<class T> struct Com {
	T *p = nullptr;
	~Com()
	{
		if (p)
			p->Release();
	}
	T *operator->() const { return p; }
};

// Windows calls this from a thread of its own, so it has to be agile.
struct Activated final : IActivateAudioInterfaceCompletionHandler, IAgileObject {
	LONG refs = 1;
	HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	~Activated() { CloseHandle(done); }

	STDMETHODIMP QueryInterface(REFIID iid, void **out) override
	{
		if (iid == __uuidof(IUnknown) || iid == __uuidof(IActivateAudioInterfaceCompletionHandler))
			*out = static_cast<IActivateAudioInterfaceCompletionHandler *>(this);
		else if (iid == __uuidof(IAgileObject))
			*out = static_cast<IAgileObject *>(this);
		else
			return *out = nullptr, E_NOINTERFACE;
		AddRef();
		return S_OK;
	}
	STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs); }
	STDMETHODIMP_(ULONG) Release() override
	{
		const ULONG left = InterlockedDecrement(&refs);
		if (!left)
			delete this;
		return left;
	}
	STDMETHODIMP ActivateCompleted(IActivateAudioInterfaceAsyncOperation *) override
	{
		SetEvent(done);
		return S_OK;
	}
};

std::string failed(const char *what, HRESULT hr)
{
	return std::format("{} failed (0x{:08X})", what, static_cast<uint32_t>(hr));
}

} // namespace

AppAudio::AppAudio(std::wstring exe, bool except, uint32_t rate, Sink sink)
	: exe_(std::move(exe)), except_(except), rate_(rate), sink_(std::move(sink)), stop_(CreateEventW(nullptr, TRUE, FALSE, nullptr))
{
	thread_ = std::thread([this] { run(); });
}

AppAudio::~AppAudio()
{
	SetEvent(stop_);
	thread_.join();
	CloseHandle(stop_);
}

void AppAudio::say(std::string text)
{
	if (text != said_)
		logf("Audio ({} {}): {}", except_ ? "all but" : "only", narrow(exe_), said_ = std::move(text));
}

void AppAudio::run()
{
	const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
	DWORD task = 0;
	const HANDLE priority = AvSetMmThreadCharacteristicsW(L"Audio", &task);
	while (WaitForSingleObject(stop_, 0) != WAIT_OBJECT_0) {
		const uint32_t program = exe_.empty() ? 0 : program_root_pid(exe_);
		if (!program && !except_) {
			say("the program is not running, waiting for it");
			WaitForSingleObject(stop_, 1000);
			continue;
		}

		// "Everything but" needs a process to leave out: while the program is not running it is this one.
		const std::string error = capture(program ? program : GetCurrentProcessId(), program);
		if (!error.empty()) {
			say(error);
			WaitForSingleObject(stop_, 2000);
		}
	}

	if (priority)
		AvRevertMmThreadCharacteristics(priority);
	if (com)
		CoUninitialize();
}

// Returns when asked to stop or when the program started, ended or restarted ("" = start over), or with what went wrong.
std::string AppAudio::capture(uint32_t target, uint32_t program)
{
	AUDIOCLIENT_ACTIVATION_PARAMS params{};
	params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
	params.ProcessLoopbackParams.TargetProcessId = target;
	params.ProcessLoopbackParams.ProcessLoopbackMode =
		except_ ? PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE : PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
	PROPVARIANT blob{};
	blob.vt = VT_BLOB;
	blob.blob.cbSize = sizeof(params);
	blob.blob.pBlobData = reinterpret_cast<BYTE *>(&params);

	Com<Activated> handler{new Activated};
	Com<IActivateAudioInterfaceAsyncOperation> operation;
	HRESULT hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &blob, handler.p,
						 &operation.p);
	if (FAILED(hr))
		return failed("ActivateAudioInterfaceAsync", hr);
	if (WaitForSingleObject(handler->done, 5000) != WAIT_OBJECT_0)
		return "the audio client did not answer";
	HRESULT activated = E_FAIL;
	Com<IUnknown> unknown;
	hr = operation->GetActivateResult(&activated, &unknown.p);
	if (FAILED(hr) || FAILED(activated))
		return failed("audio client activation", FAILED(hr) ? hr : activated);
	Com<IAudioClient> client;
	if (FAILED(hr = unknown->QueryInterface(__uuidof(IAudioClient), reinterpret_cast<void **>(&client.p))))
		return failed("IAudioClient", hr);

	WAVEFORMATEX format{};
	format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
	format.nChannels = 2;
	format.nSamplesPerSec = rate_;
	format.wBitsPerSample = 32;
	format.nBlockAlign = format.nChannels * format.wBitsPerSample / 8;
	format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
	const REFERENCE_TIME buffer = 5 * 10'000'000LL; // as OBS's own capture asks for
	hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK, buffer, 0,
				&format, nullptr);
	if (FAILED(hr))
		return failed("IAudioClient::Initialize", hr);

	const HANDLE data = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	struct Closer {
		HANDLE h;
		~Closer() { CloseHandle(h); }
	} closer{data};
	Com<IAudioCaptureClient> frames;
	if (FAILED(hr = client->SetEventHandle(data)) ||
	    FAILED(hr = client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void **>(&frames.p))) ||
	    FAILED(hr = client->Start()))
		return failed("audio capture start", hr);
	say(program ? "capturing" : "capturing everything, the program is not running");

	std::vector<float> silence;
	const HANDLE signals[] = {stop_, data};
	ULONGLONG looked = GetTickCount64();
	for (;;) {
		if (WaitForMultipleObjects(2, signals, FALSE, 200) == WAIT_OBJECT_0) {
			client->Stop();
			return {};
		}

		for (;;) {
			UINT32 next = 0;
			if (FAILED(hr = frames->GetNextPacketSize(&next)))
				return failed("audio capture", hr);
			if (!next)
				break;
			BYTE *samples = nullptr;
			UINT32 count = 0;
			DWORD flags = 0;
			if (FAILED(hr = frames->GetBuffer(&samples, &count, &flags, nullptr, nullptr)))
				return failed("audio capture", hr);
			if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
				silence.assign(static_cast<size_t>(count) * 2, 0.0f);
				sink_(silence.data(), count);
			} else {
				sink_(reinterpret_cast<const float *>(samples), count);
			}
			frames->ReleaseBuffer(count);
		}

		// Started, closed or restarted since: the capture is tied to one process tree.
		if (!exe_.empty() && GetTickCount64() - looked >= 1000) {
			looked = GetTickCount64();
			if (program_root_pid(exe_) != program) {
				client->Stop();
				return {};
			}
		}
	}
}

} // namespace mr
