// speech_helper.cpp is a small 64-bit program that speaks text through the player's screen reader (or a system voice when none is running) for the F.E.A.R. Access plugin, which lives inside the 32-bit game and can't load Prism itself.
//
// The plugin starts it with "--parent <process id>" and writes lines to the named pipe \\.\pipe\fear_access. Each line is "I|text" (speak, interrupting), "Q|text" (speak after what's already queued) or "S|" (stop speaking). The helper quits when the game process ends.
// "--say <text>" speaks once and exits, for testing the speech path without the game.
//
// Adapted from the speech helper of Wandsong (github.com/matalvernaz/wandsong, MIT License), by the same author. The one deliberate change: the screen reader connection is created fresh with prism_registry_create_best, never reused from prism_registry_acquire_best, because a cached handle goes dead when the screen reader restarts.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <share.h>
#include <tlhelp32.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cwchar>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

#include "prism.h"

namespace {

constexpr wchar_t pipe_name[] = L"\\\\.\\pipe\\fear_access";
constexpr wchar_t mutex_name[] = L"Local\\FearAccessSpeech";
constexpr DWORD pipe_buffer_size = 64 * 1024;
constexpr auto backend_refresh_interval = std::chrono::seconds(5);
constexpr auto game_wait_limit = std::chrono::minutes(2);

// The game's executables, used only when no parent process ID was given.
constexpr const wchar_t* game_executables[] = { L"FEAR.exe", L"FEARXP.exe", L"FEARXP2.exe", L"FEARDevSP.exe" };

struct Message {
	enum Kind { Speak, Stop } kind;
	bool interrupt;
	std::string text;
};

std::mutex queue_mutex;
std::condition_variable queue_signal;
std::deque<Message> queue;
std::atomic<bool> quitting{ false };
FILE* log_file = nullptr;

void log(const char* format, ...) {
	if (!log_file) {
		return;
	}
	SYSTEMTIME now;
	GetLocalTime(&now);
	std::fprintf(log_file, "[%02d:%02d:%02d.%03d] ", now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
	va_list arguments;
	va_start(arguments, format);
	std::vfprintf(log_file, format, arguments);
	va_end(arguments);
	std::fputc('\n', log_file);
	std::fflush(log_file);
}

void push(Message message) {
	{
		std::lock_guard<std::mutex> lock(queue_mutex);

		// An interrupting message makes anything still waiting pointless.
		if (message.kind == Message::Stop || message.interrupt) {
			queue.clear();
		}
		queue.push_back(std::move(message));
	}
	queue_signal.notify_one();
}

void handle_line(std::string line) {
	if (!line.empty() && line.back() == '\r') {
		line.pop_back();
	}
	if (line.size() < 2 || line[1] != '|') {
		return;
	}
	char kind = line[0];
	std::string text = line.substr(2);
	if (kind == 'I') {
		push({ Message::Speak, true, text });
	} else if (kind == 'Q') {
		push({ Message::Speak, false, text });
	} else if (kind == 'S') {
		push({ Message::Stop, true, {} });
	}
}

// The speech thread owns the Prism context and backend, because backends aren't thread-safe and screen reader COM objects belong to the thread that made them.
void speech_thread() {
	CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	PrismConfig config = prism_config_init();
	PrismContext* context = prism_init(&config);
	if (!context) {
		log("prism_init failed, so nothing can be spoken");
		CoUninitialize();
		return;
	}
	log("prism %s with %zu backends", prism_version_string(), prism_registry_count(context));

	PrismBackend* backend = nullptr;
	auto last_created = std::chrono::steady_clock::time_point{};

	// A fresh backend every few seconds notices a screen reader started, stopped or restarted mid-game.
	auto refresh_backend = [&](bool force) {
		auto now = std::chrono::steady_clock::now();
		if (backend && !force && now - last_created < backend_refresh_interval) {
			return;
		}
		last_created = now;
		PrismBackend* fresh = prism_registry_create_best(context);
		if (!fresh) {
			log("no speech backend available");
			return;
		}
		std::string fresh_name = prism_backend_name(fresh);
		std::string old_name = backend ? prism_backend_name(backend) : "";
		if (backend) {
			prism_backend_free(backend);
		}
		backend = fresh;
		if (fresh_name != old_name) {
			log("speaking through %s", fresh_name.c_str());
		}
	};

	while (!quitting) {
		Message message;
		{
			std::unique_lock<std::mutex> lock(queue_mutex);
			queue_signal.wait(lock, [] { return quitting || !queue.empty(); });
			if (quitting) {
				break;
			}
			message = std::move(queue.front());
			queue.pop_front();
		}
		refresh_backend(false);
		if (!backend) {
			continue;
		}
		if (message.kind == Message::Stop) {
			(void)prism_backend_stop(backend);
			continue;
		}

		// Output sends speech and braille where the screen reader supports it; plain speech is the fallback, and one retry on a brand-new backend covers a reader that just restarted.
		PrismError result = prism_backend_output(backend, message.text.c_str(), message.interrupt);
		if (result != PRISM_OK) {
			// Output may have spoken the line and failed only on braille, in which case speaking it again says it twice. Logged (once per kind of failure) so a test shows whether that happens.
			static bool logged_output_failure[PRISM_ERROR_COUNT] = {};
			if (result >= 0 && result < PRISM_ERROR_COUNT && !logged_output_failure[result]) {
				logged_output_failure[result] = true;
				log("output failed (%s), so the line was spoken instead; if lines come twice, this is why", prism_error_string(result));
			}
			result = prism_backend_speak(backend, message.text.c_str(), message.interrupt);
		}
		if (result != PRISM_OK) {
			refresh_backend(true);
			if (backend) {
				result = prism_backend_speak(backend, message.text.c_str(), message.interrupt);
			}
		}
		if (result != PRISM_OK) {
			log("speech failed: %s", prism_error_string(result));
		}
	}

	if (backend) {
		prism_backend_free(backend);
	}
	prism_shutdown(context);
	CoUninitialize();
}

void client_thread(HANDLE pipe) {
	std::string pending;
	char buffer[4096];
	DWORD received = 0;
	while (!quitting && ReadFile(pipe, buffer, sizeof(buffer), &received, nullptr) && received > 0) {
		pending.append(buffer, received);
		size_t line_end = pending.find('\n');
		while (line_end != std::string::npos) {
			handle_line(pending.substr(0, line_end));
			pending.erase(0, line_end + 1);
			line_end = pending.find('\n');
		}
	}
	if (!pending.empty()) {
		handle_line(pending);
	}
	DisconnectNamedPipe(pipe);
	CloseHandle(pipe);
	log("plugin disconnected");
}

void pipe_server_thread() {
	while (!quitting) {
		HANDLE pipe = CreateNamedPipeW(pipe_name, PIPE_ACCESS_INBOUND, PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, PIPE_UNLIMITED_INSTANCES, pipe_buffer_size, pipe_buffer_size, 0, nullptr);
		if (pipe == INVALID_HANDLE_VALUE) {
			log("CreateNamedPipe failed with error %lu", GetLastError());
			Sleep(1000);
			continue;
		}
		BOOL connected = ConnectNamedPipe(pipe, nullptr) ? TRUE : (GetLastError() == ERROR_PIPE_CONNECTED);
		if (!connected) {
			CloseHandle(pipe);
			continue;
		}
		log("plugin connected");
		std::thread(client_thread, pipe).detach();
	}
}

bool game_running() {
	HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);

	// If we can't tell, stay alive rather than leave the player without speech.
	if (snapshot == INVALID_HANDLE_VALUE) {
		return true;
	}
	PROCESSENTRY32W process{};
	process.dwSize = sizeof(process);
	bool found = false;
	for (BOOL more = Process32FirstW(snapshot, &process); more && !found; more = Process32NextW(snapshot, &process)) {
		for (const wchar_t* executable : game_executables) {
			if (_wcsicmp(process.szExeFile, executable) == 0) {
				found = true;
				break;
			}
		}
	}
	CloseHandle(snapshot);
	return found;
}

void open_log() {
	wchar_t path[MAX_PATH];
	DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
	if (length == 0 || length >= MAX_PATH) {
		return;
	}
	wchar_t* last_slash = wcsrchr(path, L'\\');
	if (!last_slash) {
		return;
	}
	wcscpy(last_slash + 1, L"fear_access_speech.log");

	// Shared so the log can be read while the helper runs.
	log_file = _wfsopen(path, L"w", _SH_DENYNO);
}

std::string to_utf8(const wchar_t* text) {
	int length = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
	if (length <= 1) {
		return {};
	}
	std::string result(static_cast<size_t>(length - 1), '\0');
	WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), length, nullptr, nullptr);
	return result;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR command_line, int) {
	HANDLE single_instance = CreateMutexW(nullptr, TRUE, mutex_name);
	if (GetLastError() == ERROR_ALREADY_EXISTS) {
		return 0;
	}
	open_log();
	log("F.E.A.R. Access speech helper starting, command line: %s", to_utf8(command_line ? command_line : L"").c_str());

	std::thread speech(speech_thread);
	std::thread(pipe_server_thread).detach();

	// "--say text": speak once, give the voice time to finish, and leave.
	if (command_line && wcsncmp(command_line, L"--say ", 6) == 0) {
		push({ Message::Speak, true, to_utf8(command_line + 6) });
		Sleep(4000);
		quitting = true;
		queue_signal.notify_all();
		speech.join();
		return 0;
	}

	// "--parent <id>": follow that process and leave when it ends.
	HANDLE parent = nullptr;
	if (command_line && wcsncmp(command_line, L"--parent ", 9) == 0) {
		DWORD parent_id = static_cast<DWORD>(wcstoul(command_line + 9, nullptr, 10));
		parent = OpenProcess(SYNCHRONIZE, FALSE, parent_id);
		if (!parent) {
			log("couldn't open the game process %lu (error %lu); falling back to watching by name", parent_id, GetLastError());
		}
	}
	if (parent) {
		WaitForSingleObject(parent, INFINITE);
		CloseHandle(parent);
	} else {
		auto started = std::chrono::steady_clock::now();
		bool seen_game = false;
		while (true) {
			bool running = game_running();
			if (running) {
				seen_game = true;
			}
			if (seen_game && !running) {
				break;
			}
			if (!seen_game && std::chrono::steady_clock::now() - started > game_wait_limit) {
				log("the game never appeared; leaving");
				break;
			}
			Sleep(1000);
		}
	}
	log("game ended; leaving");
	quitting = true;
	queue_signal.notify_all();
	speech.join();
	CloseHandle(single_instance);
	return 0;
}
