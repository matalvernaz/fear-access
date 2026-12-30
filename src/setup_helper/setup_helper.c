// setup_helper.c is a small program the setup wizard (installer/fear_access.iss) carries and runs from its temporary folder. It is built as fear_access_wizard_helper.exe: Windows takes any program with "setup", "install", "update" or "patch" in its file name for an installer and won't start it without an administrator's rights, and this one must also start for the tests, which have none. It does the three things the wizard's own script can't do well:
//
//   inspect <setup exe> <report file>
//     Says what a file is that claims to be GOG's setup of the game: whether Windows finds its signature good and who signed it, the product and company names written in it, the data files beside it (name-1.bin, name-2.bin and so on) with their sizes, and which of them are cloud files that aren't on this computer yet (virtual0=1 for the setup file itself, virtualN=1 for data file N). It only reads. Nothing is run.
//
//   fetch /STATUS=<file> /STOP=<file> [/PARENT=<process id>] [/HASH=1] [/PACE=<milliseconds>] <file> ...
//     Reads the files from start to end, which makes a cloud folder's program bring them onto this computer, and keeps the status file saying how far it is. With /HASH=1 it works out each file's SHA-256 as it reads, and its last status has them (sha256_1 for the first file given, and so on), so the wizard can tell a damaged data file before anything is installed. /PACE is for the tests only: it waits that long after each megabyte, so that a test with small files has time to watch the reading and to stop it.
//
//   run /STATUS=<file> /STOP=<file> [/PARENT=<process id>] [/WATCH=<folder>] [/EXPECT=<bytes>] [/LOG=<file>] -- <command line>
//     Runs the command line with no window, with every process it starts held in one job. It keeps the status file saying whether the program still runs, how many bytes are in the watched folder, whether one of its processes has put a window on the screen (and what the window says), whether its log says the install itself is over (/LOG names the log the program writes), and how it ended. When the stop file appears, or the process that started this one is gone, it ends every process of the job and removes the temporary folders they left behind.
//
// A status file is text, UTF-8 with a byte order mark, one "key=value" line for each thing. It is replaced whole each time, so whoever reads it never sees half of one.
//
// Exit codes: 0 done (for run: the program ran and ended, whatever its own exit code, which is in the status file), 2 wrong arguments, 3 couldn't start or couldn't read, 4 stopped because the stop file appeared, 5 stopped because the parent was gone.

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <wintrust.h>
#include <softpub.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define TEXT_CAPACITY 8192
#define VALUE_CAPACITY 2048
#define PATH_CAPACITY 1024
#define MOST_PARTS 99
#define MOST_PROCESSES 256
#define MOST_TEMPORARY_FOLDERS 8
#define MOST_FETCH_FILES 110

// A cloud folder's file that isn't on this computer yet carries one of these (the last two are newer than some headers).
#ifndef FILE_ATTRIBUTE_RECALL_ON_OPEN
#define FILE_ATTRIBUTE_RECALL_ON_OPEN 0x00040000
#endif
#ifndef FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS
#define FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS 0x00400000
#endif
#define NOT_HERE_YET (FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_OPEN | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS)

enum { EXIT_DONE = 0, EXIT_USAGE = 2, EXIT_FAILED = 3, EXIT_STOPPED = 4, EXIT_PARENT_GONE = 5 };

typedef struct {
	wchar_t text[TEXT_CAPACITY];
	size_t length;
} Report;

static void report_add(Report* report, const wchar_t* key, const wchar_t* format, ...)
{
	wchar_t value[VALUE_CAPACITY];
	va_list arguments;
	va_start(arguments, format);
	_vsnwprintf(value, VALUE_CAPACITY - 1, format, arguments);
	va_end(arguments);
	value[VALUE_CAPACITY - 1] = 0;

	// One line for each key: a line break inside a value would start another.
	for (wchar_t* at = value; *at; at++)
		if (*at == L'\r' || *at == L'\n')
			*at = L' ';
	size_t needed = wcslen(key) + 1 + wcslen(value) + 2;
	if (report->length + needed >= TEXT_CAPACITY)
		return;
	report->length += (size_t)_snwprintf(report->text + report->length, TEXT_CAPACITY - report->length, L"%ls=%ls\r\n", key, value);
	report->text[report->length] = 0;
}

// Replaces the file whole: written beside it under another name, then moved over it. If someone is reading the file at that moment the move fails, and the next write tries again.
static int report_write(const Report* report, const wchar_t* path)
{
	static char bytes[TEXT_CAPACITY * 3 + 4];
	wchar_t beside[PATH_CAPACITY];
	bytes[0] = (char)0xEF;
	bytes[1] = (char)0xBB;
	bytes[2] = (char)0xBF;
	int size = WideCharToMultiByte(CP_UTF8, 0, report->text, (int)report->length, bytes + 3, (int)sizeof bytes - 3, NULL, NULL);
	if (size < 0 || wcslen(path) + 5 >= PATH_CAPACITY)
		return 0;
	_snwprintf(beside, PATH_CAPACITY, L"%ls.new", path);
	beside[PATH_CAPACITY - 1] = 0;
	HANDLE file = CreateFileW(beside, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE)
		return 0;
	DWORD written = 0;
	BOOL whole = WriteFile(file, bytes, (DWORD)size + 3, &written, NULL) && written == (DWORD)size + 3;
	CloseHandle(file);
	if (!whole)
		return 0;
	return MoveFileExW(beside, path, MOVEFILE_REPLACE_EXISTING) != 0;
}

static void error_text(DWORD code, wchar_t* text, DWORD capacity)
{
	wchar_t message[512];
	DWORD length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, code, 0, message, 512, NULL);
	while (length > 0 && (message[length - 1] == L'\r' || message[length - 1] == L'\n' || message[length - 1] == L' '))
		message[--length] = 0;
	if (length == 0)
		_snwprintf(text, capacity, L"Windows error %lu", (unsigned long)code);
	else
		_snwprintf(text, capacity, L"Windows error %lu: %ls", (unsigned long)code, message);
	text[capacity - 1] = 0;
}

static int file_size(const wchar_t* path, ULONGLONG* size, DWORD* attributes)
{
	WIN32_FILE_ATTRIBUTE_DATA data;
	if (!GetFileAttributesExW(path, GetFileExInfoStandard, &data))
		return 0;
	if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
		return 0;
	*size = ((ULONGLONG)data.nFileSizeHigh << 32) | data.nFileSizeLow;
	*attributes = data.dwFileAttributes;
	return 1;
}

// ---- inspect ----

// Windows' own judgement of the file's signature (0 means good and trusted) and the name on the certificate that signed it. No window is shown, and whether a certificate was withdrawn is not looked up, so this never waits on a network for that.
static LONG signature_of(const wchar_t* path, wchar_t* signer, DWORD capacity)
{
	WINTRUST_FILE_INFO file;
	WINTRUST_DATA data;
	GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
	memset(&file, 0, sizeof file);
	memset(&data, 0, sizeof data);
	file.cbStruct = sizeof file;
	file.pcwszFilePath = path;
	data.cbStruct = sizeof data;
	data.dwUIChoice = WTD_UI_NONE;
	data.fdwRevocationChecks = WTD_REVOKE_NONE;
	data.dwUnionChoice = WTD_CHOICE_FILE;
	data.pFile = &file;
	data.dwStateAction = WTD_STATEACTION_VERIFY;
	data.dwProvFlags = WTD_REVOCATION_CHECK_NONE;
	signer[0] = 0;
	LONG status = WinVerifyTrust((HWND)INVALID_HANDLE_VALUE, &action, &data);
	if (data.hWVTStateData) {
		CRYPT_PROVIDER_DATA* provider = WTHelperProvDataFromStateData(data.hWVTStateData);
		CRYPT_PROVIDER_SGNR* provider_signer = provider ? WTHelperGetProvSignerFromChain(provider, 0, FALSE, 0) : NULL;
		CRYPT_PROVIDER_CERT* certificate = provider_signer ? WTHelperGetProvCertFromChain(provider_signer, 0) : NULL;
		if (certificate && certificate->pCert)
			CertGetNameStringW(certificate->pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, NULL, signer, capacity);
	}
	data.dwStateAction = WTD_STATEACTION_CLOSE;
	WinVerifyTrust((HWND)INVALID_HANDLE_VALUE, &action, &data);
	return status;
}

// The names a program's maker wrote into it.
static void names_in(const wchar_t* path, wchar_t* product, wchar_t* company, wchar_t* version, DWORD capacity)
{
	static const wchar_t* const names[3] = { L"ProductName", L"CompanyName", L"FileVersion" };
	wchar_t* targets[3] = { product, company, version };
	DWORD ignored = 0;
	product[0] = company[0] = version[0] = 0;
	DWORD size = GetFileVersionInfoSizeW(path, &ignored);
	if (size == 0 || size > (1u << 20))
		return;
	void* block = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size);
	if (!block)
		return;
	if (GetFileVersionInfoW(path, 0, size, block)) {
		WORD* translation = NULL;
		UINT length = 0;
		if (VerQueryValueW(block, L"\\VarFileInfo\\Translation", (void**)&translation, &length) && translation && length >= 4) {
			for (int index = 0; index < 3; index++) {
				wchar_t query[96];
				wchar_t* value = NULL;
				UINT value_length = 0;
				_snwprintf(query, 96, L"\\StringFileInfo\\%04x%04x\\%ls", translation[0], translation[1], names[index]);
				query[95] = 0;
				if (VerQueryValueW(block, query, (void**)&value, &value_length) && value && value_length > 0) {
					lstrcpynW(targets[index], value, (int)capacity);

					// GOG's setup pads these names with spaces.
					size_t end = wcslen(targets[index]);
					while (end > 0 && targets[index][end - 1] == L' ')
						targets[index][--end] = 0;
				}
			}
		}
	}
	HeapFree(GetProcessHeap(), 0, block);
}

static int inspect(const wchar_t* given, const wchar_t* report_path)
{
	static Report report;
	wchar_t path[PATH_CAPACITY], part[PATH_CAPACITY], signer[256], product[256], company[256], version[256], key[32];
	ULONGLONG size = 0, part_size = 0, part_bytes = 0, not_here_bytes = 0;
	DWORD attributes = 0;
	int parts = 0, not_here = 0;

	DWORD length = GetFullPathNameW(given, PATH_CAPACITY, path, NULL);
	if (length == 0 || length >= PATH_CAPACITY - 16)
		return EXIT_USAGE;
	report_add(&report, L"file", L"%ls", path);
	if (!file_size(path, &size, &attributes)) {
		report_add(&report, L"exists", L"0");
		report_add(&report, L"done", L"1");
		return report_write(&report, report_path) ? EXIT_DONE : EXIT_FAILED;
	}
	report_add(&report, L"exists", L"1");
	report_add(&report, L"size", L"%I64u", size);
	if (attributes & NOT_HERE_YET) {
		not_here = 1;
		not_here_bytes += size;
		report_add(&report, L"virtual0", L"1");
	}

	// The data files are counted before the file itself is read: reading it brings it in from a cloud folder, and that part of the answer should describe things as they were found.
	size_t stem = wcslen(path);
	if (stem > 4 && _wcsicmp(path + stem - 4, L".exe") == 0)
		stem -= 4;
	for (int number = 1; number <= MOST_PARTS; number++) {
		_snwprintf(part, PATH_CAPACITY, L"%.*ls-%d.bin", (int)stem, path, number);
		part[PATH_CAPACITY - 1] = 0;
		if (!file_size(part, &part_size, &attributes))
			break;
		parts = number;
		part_bytes += part_size;
		_snwprintf(key, 32, L"part%d", number);
		report_add(&report, key, L"%I64u", part_size);
		if (attributes & NOT_HERE_YET) {
			not_here = 1;
			not_here_bytes += part_size;
			_snwprintf(key, 32, L"virtual%d", number);
			report_add(&report, key, L"1");
		}
	}
	report_add(&report, L"parts", L"%d", parts);
	report_add(&report, L"part_bytes", L"%I64u", part_bytes);
	report_add(&report, L"virtual", L"%d", not_here);
	report_add(&report, L"virtual_bytes", L"%I64u", not_here_bytes);

	LONG status = signature_of(path, signer, 256);
	if (status == 0)
		report_add(&report, L"signature", L"valid");
	else if ((DWORD)status == (DWORD)TRUST_E_NOSIGNATURE)
		report_add(&report, L"signature", L"none");
	else
		report_add(&report, L"signature", L"invalid:%08lX", (unsigned long)status);
	report_add(&report, L"signer", L"%ls", signer);
	names_in(path, product, company, version, 256);
	report_add(&report, L"product", L"%ls", product);
	report_add(&report, L"company", L"%ls", company);
	report_add(&report, L"fileversion", L"%ls", version);
	report_add(&report, L"done", L"1");
	return report_write(&report, report_path) ? EXIT_DONE : EXIT_FAILED;
}

// ---- what fetch and run share ----

typedef struct {
	const wchar_t* status;
	const wchar_t* stop;
	const wchar_t* watch;
	const wchar_t* log;
	ULONGLONG expect;
	DWORD parent;
	DWORD pace;
	int hash;
} Options;

// Reads "/NAME=value" arguments from index First on. Returns the index of the first argument that isn't one ("--" is skipped), or -1 for an option it doesn't know.
static int options_read(int count, wchar_t** arguments, int first, Options* options)
{
	int index = first;
	memset(options, 0, sizeof *options);
	for (; index < count; index++) {
		const wchar_t* argument = arguments[index];
		if (wcscmp(argument, L"--") == 0)
			return index + 1;
		if (argument[0] != L'/')
			return index;
		if (_wcsnicmp(argument, L"/STATUS=", 8) == 0)
			options->status = argument + 8;
		else if (_wcsnicmp(argument, L"/STOP=", 6) == 0)
			options->stop = argument + 6;
		else if (_wcsnicmp(argument, L"/WATCH=", 7) == 0)
			options->watch = argument + 7;
		else if (_wcsnicmp(argument, L"/LOG=", 5) == 0)
			options->log = argument + 5;
		else if (_wcsnicmp(argument, L"/EXPECT=", 8) == 0)
			options->expect = _wcstoui64(argument + 8, NULL, 10);
		else if (_wcsnicmp(argument, L"/PARENT=", 8) == 0)
			options->parent = wcstoul(argument + 8, NULL, 10);
		else if (_wcsicmp(argument, L"/HASH=1") == 0)
			options->hash = 1;
		else if (_wcsnicmp(argument, L"/PACE=", 6) == 0)
			options->pace = wcstoul(argument + 6, NULL, 10);
		else
			return -1;
	}
	return index;
}

static int stop_asked(const Options* options)
{
	return options->stop && GetFileAttributesW(options->stop) != INVALID_FILE_ATTRIBUTES;
}

static HANDLE parent_open(const Options* options)
{
	return options->parent ? OpenProcess(SYNCHRONIZE, FALSE, options->parent) : NULL;
}

static int parent_gone(HANDLE parent)
{
	return parent && WaitForSingleObject(parent, 0) == WAIT_OBJECT_0;
}

// ---- fetch ----

static int fetch(int count, wchar_t** arguments)
{
	static Report report;
	static char block[1 << 20];
	static wchar_t hashes[MOST_FETCH_FILES][65];
	Options options;
	ULONGLONG sizes[MOST_FETCH_FILES], total = 0, done = 0;
	DWORD attributes = 0;
	wchar_t problem[600];
	int first = options_read(count, arguments, 2, &options);
	int files = count - first;
	if (first < 0 || !options.status || files < 1 || files > MOST_FETCH_FILES)
		return EXIT_USAGE;

	problem[0] = 0;
	for (int index = 0; index < files; index++) {
		if (!file_size(arguments[first + index], &sizes[index], &attributes)) {
			report.length = 0;
			report_add(&report, L"state", L"failed");
			report_add(&report, L"file", L"%ls", arguments[first + index]);
			report_add(&report, L"error", L"The file is not there.");
			report_write(&report, options.status);
			return EXIT_FAILED;
		}
		total += sizes[index];
	}

	HANDLE parent = parent_open(&options);
	ULONGLONG last_write = 0, beat = 0;
	int result = EXIT_DONE;
	const wchar_t* state = L"done";
	const wchar_t* current = arguments[first];
	BCRYPT_ALG_HANDLE algorithm = NULL;
	if (options.hash && BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0) != 0) {
		wcscpy(problem, L"Windows couldn't start working out SHA-256.");
		result = EXIT_FAILED;
		state = L"failed";
	}
	for (int index = 0; index < files && result == EXIT_DONE; index++) {
		current = arguments[first + index];
		hashes[index][0] = 0;
		HANDLE file = CreateFileW(current, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
		if (file == INVALID_HANDLE_VALUE) {
			error_text(GetLastError(), problem, 600);
			result = EXIT_FAILED;
			state = L"failed";
			break;
		}
		BCRYPT_HASH_HANDLE hash = NULL;
		if (algorithm && BCryptCreateHash(algorithm, &hash, NULL, 0, NULL, 0, 0) != 0) {
			wcscpy(problem, L"Windows couldn't start working out SHA-256.");
			result = EXIT_FAILED;
			state = L"failed";
			CloseHandle(file);
			break;
		}
		for (;;) {
			DWORD got = 0;
			if (!ReadFile(file, block, sizeof block, &got, NULL)) {
				error_text(GetLastError(), problem, 600);
				result = EXIT_FAILED;
				state = L"failed";
				break;
			}
			if (got == 0) {
				// The whole file went through, so its SHA-256 can be said.
				UCHAR digest[32];
				if (hash && BCryptFinishHash(hash, digest, 32, 0) == 0) {
					for (int byte = 0; byte < 32; byte++)
						_snwprintf(hashes[index] + byte * 2, 3, L"%02x", digest[byte]);
					hashes[index][64] = 0;
				}
				break;
			}
			if (hash)
				BCryptHashData(hash, (PUCHAR)block, got, 0);
			done += got;
			if (options.pace)
				Sleep(options.pace);
			ULONGLONG now = GetTickCount64();
			if (now - last_write >= 250) {
				last_write = now;
				if (stop_asked(&options)) {
					result = EXIT_STOPPED;
					state = L"stopped";
					break;
				}
				if (parent_gone(parent)) {
					result = EXIT_PARENT_GONE;
					state = L"parent_gone";
					break;
				}
				report.length = 0;
				report_add(&report, L"state", L"running");
				report_add(&report, L"beat", L"%I64u", ++beat);
				report_add(&report, L"bytes", L"%I64u", done);
				report_add(&report, L"total", L"%I64u", total);
				report_add(&report, L"file", L"%ls", current);
				report_write(&report, options.status);
			}
		}
		if (hash)
			BCryptDestroyHash(hash);
		CloseHandle(file);
	}
	if (algorithm)
		BCryptCloseAlgorithmProvider(algorithm, 0);
	if (parent)
		CloseHandle(parent);

	// The last word must land: whoever reads the status waits for it.
	for (int attempt = 0; attempt < 40; attempt++) {
		report.length = 0;
		report_add(&report, L"state", L"%ls", state);
		report_add(&report, L"beat", L"%I64u", ++beat);
		report_add(&report, L"bytes", L"%I64u", done);
		report_add(&report, L"total", L"%I64u", total);
		report_add(&report, L"file", L"%ls", current);
		report_add(&report, L"error", L"%ls", problem);
		for (int index = 0; index < files && result == EXIT_DONE; index++) {
			wchar_t key[32];
			if (hashes[index][0]) {
				_snwprintf(key, 32, L"sha256_%d", index + 1);
				report_add(&report, key, L"%ls", hashes[index]);
			}
		}
		if (report_write(&report, options.status))
			break;
		Sleep(50);
	}
	return result;
}

// ---- run ----

typedef struct {
	wchar_t paths[MOST_TEMPORARY_FOLDERS][PATH_CAPACITY];
	int count;
} Folders;

static void folders_add(Folders* folders, const wchar_t* path)
{
	for (int index = 0; index < folders->count; index++)
		if (_wcsicmp(folders->paths[index], path) == 0)
			return;
	if (folders->count < MOST_TEMPORARY_FOLDERS && wcslen(path) < PATH_CAPACITY)
		wcscpy(folders->paths[folders->count++], path);
}

// Whether Name looks like a temporary folder of Inno Setup, the tool GOG's setup is made with: "is-" and some letters, then ".tmp".
static int inno_folder_name(const wchar_t* name, size_t length)
{
	return length > 7 && _wcsnicmp(name, L"is-", 3) == 0 && _wcsnicmp(name + length - 4, L".tmp", 4) == 0;
}

// If a program's own path runs through such a folder (GOG's setup starts a copy of itself from one), that folder is noted.
static void folders_from_program(Folders* folders, const wchar_t* program)
{
	wchar_t folder[PATH_CAPACITY];
	const wchar_t* start = program;
	for (const wchar_t* at = program; ; at++) {
		if (*at == L'\\' || *at == 0) {
			if (*at == L'\\' && inno_folder_name(start, (size_t)(at - start)) && (size_t)(at - program) < PATH_CAPACITY) {
				memcpy(folder, program, (size_t)(at - program) * sizeof(wchar_t));
				folder[at - program] = 0;
				folders_add(folders, folder);
			}
			if (*at == 0)
				break;
			start = at + 1;
		}
	}
}

// The program's own log, read from where the last look ended. It names the temporary folder the program makes ("Created temporary directory: ..."), and an Inno Setup says "Installation process succeeded." once its files and registry entries are in and only its closing steps are left; past is set when that line is seen.
static void log_read(Folders* folders, const wchar_t* log, ULONGLONG* offset, int* past)
{
	static char bytes[65536 + 1];
	static const char marker[] = "Created temporary directory: ";
	HANDLE file = CreateFileW(log, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (file == INVALID_HANDLE_VALUE)
		return;
	for (int round = 0; round < 64; round++) {
		LARGE_INTEGER position;
		position.QuadPart = (LONGLONG)*offset;
		DWORD got = 0;
		if (!SetFilePointerEx(file, position, NULL, FILE_BEGIN) || !ReadFile(file, bytes, 65536, &got, NULL) || got == 0)
			break;
		bytes[got] = 0;

		// Only whole lines are taken; the rest is read again next time.
		DWORD whole = got;
		while (whole > 0 && bytes[whole - 1] != '\n')
			whole--;
		if (whole == 0 && got == 65536)
			whole = got;
		for (DWORD at = 0; at < whole; ) {
			DWORD end = at;
			while (end < whole && bytes[end] != '\n' && bytes[end] != '\r')
				end++;
			bytes[end] = 0;
			char* found = strstr(bytes + at, marker);
			if (found) {
				wchar_t path[PATH_CAPACITY];
				if (MultiByteToWideChar(CP_UTF8, 0, found + sizeof marker - 1, -1, path, PATH_CAPACITY) > 0)
					folders_add(folders, path);
			}
			if (strstr(bytes + at, "Installation process succeeded"))
				*past = 1;
			at = end + 1;
		}
		*offset += whole;
		if (got < 65536)
			break;
	}
	CloseHandle(file);
}

// Removes a folder with all that is in it. A link to somewhere else is removed as a link; what it points at is left alone.
static int tree_remove(const wchar_t* folder, int depth)
{
	wchar_t path[PATH_CAPACITY];
	WIN32_FIND_DATAW found;
	if (depth > 40 || wcslen(folder) + 3 >= PATH_CAPACITY)
		return 0;
	_snwprintf(path, PATH_CAPACITY, L"%ls\\*", folder);
	path[PATH_CAPACITY - 1] = 0;
	HANDLE search = FindFirstFileW(path, &found);
	if (search != INVALID_HANDLE_VALUE) {
		do {
			if (wcscmp(found.cFileName, L".") == 0 || wcscmp(found.cFileName, L"..") == 0)
				continue;
			if (wcslen(folder) + 1 + wcslen(found.cFileName) >= PATH_CAPACITY)
				continue;
			_snwprintf(path, PATH_CAPACITY, L"%ls\\%ls", folder, found.cFileName);
			path[PATH_CAPACITY - 1] = 0;
			if (found.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
				SetFileAttributesW(path, found.dwFileAttributes & ~(DWORD)FILE_ATTRIBUTE_READONLY);
			if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
				if (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
					RemoveDirectoryW(path);
				else
					tree_remove(path, depth + 1);
			} else
				DeleteFileW(path);
		} while (FindNextFileW(search, &found));
		FindClose(search);
	}
	return RemoveDirectoryW(folder) != 0;
}

// A folder is only ever removed if it is one of Inno Setup's temporary folders sitting right inside this user's temporary folder. Anything else that got into the list is left alone.
static int removable(const wchar_t* folder)
{
	wchar_t temporary[PATH_CAPACITY], long_temporary[PATH_CAPACITY], long_folder[PATH_CAPACITY];
	DWORD length = GetTempPathW(PATH_CAPACITY, temporary);
	if (length == 0 || length >= PATH_CAPACITY)
		return 0;
	if (GetLongPathNameW(temporary, long_temporary, PATH_CAPACITY) == 0)
		wcscpy(long_temporary, temporary);
	length = GetLongPathNameW(folder, long_folder, PATH_CAPACITY);
	if (length == 0 || length >= PATH_CAPACITY)
		return 0;
	size_t parent_length = wcslen(long_temporary);
	while (parent_length > 0 && long_temporary[parent_length - 1] == L'\\')
		long_temporary[--parent_length] = 0;
	const wchar_t* name = wcsrchr(long_folder, L'\\');
	if (!name || (size_t)(name - long_folder) != parent_length || _wcsnicmp(long_folder, long_temporary, parent_length) != 0)
		return 0;
	return inno_folder_name(name + 1, wcslen(name + 1));
}

// The bytes of every file in a folder and the folders inside it. Each file is opened to ask its size, because the size a folder listing gives for a file that is still being written lags behind.
static ULONGLONG tree_bytes(const wchar_t* folder, int depth)
{
	wchar_t path[PATH_CAPACITY];
	WIN32_FIND_DATAW found;
	ULONGLONG bytes = 0;
	if (depth > 40 || wcslen(folder) + 3 >= PATH_CAPACITY)
		return 0;
	_snwprintf(path, PATH_CAPACITY, L"%ls\\*", folder);
	path[PATH_CAPACITY - 1] = 0;
	HANDLE search = FindFirstFileW(path, &found);
	if (search == INVALID_HANDLE_VALUE)
		return 0;
	do {
		if (wcscmp(found.cFileName, L".") == 0 || wcscmp(found.cFileName, L"..") == 0)
			continue;
		if (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
			continue;
		if (wcslen(folder) + 1 + wcslen(found.cFileName) >= PATH_CAPACITY)
			continue;
		_snwprintf(path, PATH_CAPACITY, L"%ls\\%ls", folder, found.cFileName);
		path[PATH_CAPACITY - 1] = 0;
		if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
			bytes += tree_bytes(path, depth + 1);
			continue;
		}
		ULONGLONG listed = ((ULONGLONG)found.nFileSizeHigh << 32) | found.nFileSizeLow;
		HANDLE file = CreateFileW(path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
		LARGE_INTEGER live;
		if (file != INVALID_HANDLE_VALUE) {
			if (GetFileSizeEx(file, &live) && (ULONGLONG)live.QuadPart > listed)
				listed = (ULONGLONG)live.QuadPart;
			CloseHandle(file);
		}
		bytes += listed;
	} while (FindNextFileW(search, &found));
	FindClose(search);
	return bytes;
}

// The processes in the job, or, where the job couldn't be used, the first process and everything started from it.
typedef struct {
	DWORD ids[MOST_PROCESSES];
	int count;
} Processes;

static void processes_of(HANDLE job, DWORD first, Processes* processes)
{
	processes->count = 0;
	if (job) {
		static struct {
			JOBOBJECT_BASIC_PROCESS_ID_LIST list;
			ULONG_PTR more[MOST_PROCESSES];
		} members;
		if (QueryInformationJobObject(job, JobObjectBasicProcessIdList, &members, sizeof members, NULL)) {
			for (DWORD index = 0; index < members.list.NumberOfProcessIdsInList && processes->count < MOST_PROCESSES; index++)
				processes->ids[processes->count++] = (DWORD)members.list.ProcessIdList[index];
			return;
		}
	}
	processes->ids[processes->count++] = first;
	HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snapshot == INVALID_HANDLE_VALUE)
		return;

	// Children are added until a pass over the list adds none.
	int added = 1;
	while (added) {
		PROCESSENTRY32W entry;
		added = 0;
		entry.dwSize = sizeof entry;
		if (!Process32FirstW(snapshot, &entry))
			break;
		do {
			int known = 0, child = 0;
			for (int index = 0; index < processes->count; index++) {
				if (processes->ids[index] == entry.th32ProcessID)
					known = 1;
				if (processes->ids[index] == entry.th32ParentProcessID)
					child = 1;
			}
			if (child && !known && entry.th32ProcessID != 0 && processes->count < MOST_PROCESSES) {
				processes->ids[processes->count++] = entry.th32ProcessID;
				added = 1;
			}
		} while (Process32NextW(snapshot, &entry));
	}
	CloseHandle(snapshot);
}

static void processes_end(HANDLE job, const Processes* processes)
{
	if (job && TerminateJobObject(job, 1))
		return;
	for (int index = 0; index < processes->count; index++) {
		HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, processes->ids[index]);
		if (process) {
			TerminateProcess(process, 1);
			CloseHandle(process);
		}
	}
}

static int processes_alive(const Processes* processes)
{
	int alive = 0;
	for (int index = 0; index < processes->count; index++) {
		HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, processes->ids[index]);
		if (process) {
			if (WaitForSingleObject(process, 0) == WAIT_TIMEOUT)
				alive++;
			CloseHandle(process);
		}
	}
	return alive;
}

// The windows on the screen that belong to the processes: for each, its title, what its text controls say, and its buttons, as a person would want them read out ("Setup: Insert the next disk. Buttons: OK, Cancel"). The program is run so that it shows none, so one that appears is most likely a question nobody was meant to see. A window with no title and no text gives a person nothing to answer, so those are only counted, with the class of the first, for the log.
typedef struct {
	const Processes* processes;
	wchar_t text[VALUE_CAPACITY];
	size_t length;
	int readable;
	int blank;
	wchar_t blank_class[64];
} WindowSearch;

// One window's words while they are gathered: first its texts (pass 0), then its buttons (pass 1).
typedef struct {
	wchar_t text[1200];
	size_t length;
	int pass;
	int texts;
	int buttons;
} WindowWords;

static void words_add(WindowWords* words, const wchar_t* lead, const wchar_t* text, int button)
{
	wchar_t clean[600];
	size_t length = 0;
	for (const wchar_t* at = text; *at && length < 599; at++) {
		// On a button a lone "&" only marks the access key and isn't shown; "&&" is shown as "&".
		if (button && *at == L'&') {
			if (at[1] != L'&')
				continue;
			at++;
		}
		clean[length++] = *at;
	}
	clean[length] = 0;
	size_t lead_length = wcslen(lead);
	if (length == 0 || words->length + lead_length + length + 1 >= 1200)
		return;
	wcscpy(words->text + words->length, lead);
	words->length += lead_length;
	wcscpy(words->text + words->length, clean);
	words->length += length;
}

static BOOL CALLBACK window_child(HWND window, LPARAM parameter)
{
	WindowWords* words = (WindowWords*)parameter;
	wchar_t class_name[64], text[600];
	DWORD_PTR result = 0;
	if (!IsWindowVisible(window) || GetClassNameW(window, class_name, 64) == 0)
		return TRUE;
	int button = _wcsicmp(class_name, L"Button") == 0 || _wcsnicmp(class_name, L"TNewButton", 10) == 0 || _wcsnicmp(class_name, L"TButton", 7) == 0;
	int words_control = _wcsicmp(class_name, L"Static") == 0 || _wcsnicmp(class_name, L"TNewStaticText", 14) == 0 || _wcsnicmp(class_name, L"TStaticText", 11) == 0;
	if ((words->pass == 0 && !words_control) || (words->pass == 1 && !button))
		return TRUE;
	text[0] = 0;
	if (!SendMessageTimeoutW(window, WM_GETTEXT, 600, (LPARAM)text, SMTO_ABORTIFHUNG, 200, &result) || result == 0)
		return TRUE;
	text[599] = 0;
	size_t before = words->length;
	if (words->pass == 0) {
		words_add(words, words->texts > 0 ? L" " : (words->length > 0 ? L": " : L""), text, 0);
		if (words->length > before)
			words->texts++;
	} else {
		words_add(words, words->buttons > 0 ? L", " : (words->length > 0 ? L" Buttons: " : L"Buttons: "), text, 1);
		if (words->length > before)
			words->buttons++;
	}
	return TRUE;
}

static BOOL CALLBACK window_top(HWND window, LPARAM parameter)
{
	static WindowWords words;
	WindowSearch* search = (WindowSearch*)parameter;
	DWORD process = 0;
	RECT area;
	wchar_t title[300];
	if (!IsWindowVisible(window) || !GetWindowRect(window, &area) || area.right - area.left < 8 || area.bottom - area.top < 8)
		return TRUE;
	GetWindowThreadProcessId(window, &process);
	int theirs = 0;
	for (int index = 0; index < search->processes->count; index++) {
		if (search->processes->ids[index] == process)
			theirs = 1;
	}
	if (!theirs)
		return TRUE;
	memset(&words, 0, sizeof words);
	title[0] = 0;
	GetWindowTextW(window, title, 300);
	words_add(&words, L"", title, 0);
	words.pass = 0;
	EnumChildWindows(window, window_child, (LPARAM)&words);
	words.pass = 1;
	EnumChildWindows(window, window_child, (LPARAM)&words);
	if (words.length > 0) {
		if (search->length + words.length + 4 < VALUE_CAPACITY) {
			if (search->length > 0) {
				wcscpy(search->text + search->length, L" | ");
				search->length += 3;
			}
			wcscpy(search->text + search->length, words.text);
			search->length += words.length;
		}
		search->readable++;
	} else {
		if (search->blank == 0 && GetClassNameW(window, search->blank_class, 64) == 0)
			search->blank_class[0] = 0;
		search->blank++;
	}
	return search->readable < 3;
}

static int run(int count, wchar_t** arguments)
{
	static Report report;
	static Folders folders;
	static Processes processes;
	static WindowSearch windows;
	static wchar_t window_before[VALUE_CAPACITY], window_shown[VALUE_CAPACITY];
	Options options;
	wchar_t problem[600], program[PATH_CAPACITY];
	int past_install = 0;
	if (options_read(count, arguments, 2, &options) < 0 || !options.status)
		return EXIT_USAGE;
	const wchar_t* separator = wcsstr(GetCommandLineW(), L" -- ");
	if (!separator || wcslen(separator + 4) == 0)
		return EXIT_USAGE;

	// CreateProcess may write into the command line it is given, so it gets a copy.
	size_t command_length = wcslen(separator + 4);
	wchar_t* command = HeapAlloc(GetProcessHeap(), 0, (command_length + 1) * sizeof(wchar_t));
	if (!command)
		return EXIT_FAILED;
	wcscpy(command, separator + 4);

	HANDLE job = CreateJobObjectW(NULL, NULL);
	STARTUPINFOW startup;
	PROCESS_INFORMATION started;
	memset(&startup, 0, sizeof startup);
	memset(&started, 0, sizeof started);
	startup.cb = sizeof startup;
	startup.dwFlags = STARTF_USESHOWWINDOW;
	startup.wShowWindow = SW_HIDE;
	problem[0] = 0;
	if (!CreateProcessW(NULL, command, NULL, NULL, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, NULL, NULL, &startup, &started)) {
		error_text(GetLastError(), problem, 600);
		for (int attempt = 0; attempt < 40; attempt++) {
			report.length = 0;
			report_add(&report, L"state", L"failed_to_start");
			report_add(&report, L"error", L"%ls", problem);
			if (report_write(&report, options.status))
				break;
			Sleep(50);
		}
		return EXIT_FAILED;
	}

	// Into the job before its first instruction runs, so nothing it starts can be outside.
	int in_job = job && AssignProcessToJobObject(job, started.hProcess);
	if (!in_job && job) {
		CloseHandle(job);
		job = NULL;
	}
	ResumeThread(started.hThread);
	CloseHandle(started.hThread);

	HANDLE parent = parent_open(&options);
	ULONGLONG start = GetTickCount64(), last_look = 0, last_change = start, bytes = 0, beat = 0, log_offset = 0;
	const wchar_t* state = L"running";
	DWORD exit_code = 0;
	int result = EXIT_DONE;
	windows.text[0] = 0;
	window_before[0] = 0;
	window_shown[0] = 0;
	for (;;) {
		DWORD wait = WaitForSingleObject(started.hProcess, 200);
		ULONGLONG now = GetTickCount64();
		int ended = wait == WAIT_OBJECT_0;
		if (ended) {
			GetExitCodeProcess(started.hProcess, &exit_code);
			state = L"done";
		} else if (stop_asked(&options)) {
			state = L"stopped";
			result = EXIT_STOPPED;
		} else if (parent_gone(parent)) {
			state = L"parent_gone";
			result = EXIT_PARENT_GONE;
		}

		if (ended || result != EXIT_DONE || now - last_look >= 1000) {
			last_look = now;
			processes_of(job, started.dwProcessId, &processes);
			for (int index = 0; index < processes.count; index++) {
				HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processes.ids[index]);
				if (process) {
					DWORD length = PATH_CAPACITY;
					if (QueryFullProcessImageNameW(process, 0, program, &length))
						folders_from_program(&folders, program);
					CloseHandle(process);
				}
			}
			if (options.log)
				log_read(&folders, options.log, &log_offset, &past_install);
			if (options.watch) {
				ULONGLONG measured = tree_bytes(options.watch, 0);
				if (measured != bytes) {
					bytes = measured;
					last_change = now;
				}
			}
			windows.processes = &processes;
			windows.length = 0;
			windows.readable = 0;
			windows.blank = 0;
			windows.blank_class[0] = 0;
			windows.text[0] = 0;
			if (!ended && result == EXIT_DONE)
				EnumWindows(window_top, (LPARAM)&windows);

			// A window is reported once two looks in a row found it saying the same, so one that only flashes by is not.
			if (wcscmp(windows.text, window_before) == 0)
				wcscpy(window_shown, windows.text);
			else if (windows.text[0] == 0)
				window_shown[0] = 0;
			wcscpy(window_before, windows.text);
		}

		if (result != EXIT_DONE) {
			// Everything the program started ends with it, and then the temporary folders can go.
			processes_end(job, &processes);
			for (int attempt = 0; attempt < 100 && processes_alive(&processes) > 0; attempt++)
				Sleep(100);
			WaitForSingleObject(started.hProcess, 2000);
			GetExitCodeProcess(started.hProcess, &exit_code);
		}

		report.length = 0;
		report_add(&report, L"state", L"%ls", state);
		report_add(&report, L"beat", L"%I64u", ++beat);
		report_add(&report, L"pid", L"%lu", (unsigned long)started.dwProcessId);
		report_add(&report, L"job", L"%d", in_job);
		report_add(&report, L"processes", L"%d", processes.count);
		report_add(&report, L"elapsed", L"%I64u", (now - start) / 1000);
		report_add(&report, L"bytes", L"%I64u", bytes);
		report_add(&report, L"expect", L"%I64u", options.expect);
		report_add(&report, L"idle", L"%I64u", (now - last_change) / 1000);
		report_add(&report, L"window", L"%ls", window_shown);
		if (windows.blank > 0)
			report_add(&report, L"blank_windows", L"%d %ls", windows.blank, windows.blank_class);
		report_add(&report, L"past_install", L"%d", past_install);
		if (ended || result != EXIT_DONE)
			report_add(&report, L"exit", L"%lu", (unsigned long)exit_code);

		if (!ended && result == EXIT_DONE) {
			report_write(&report, options.status);
			continue;
		}

		int removed = 0, left = 0;
		if (result != EXIT_DONE) {
			for (int index = 0; index < folders.count; index++) {
				if (!removable(folders.paths[index]))
					continue;
				int gone = 0;
				for (int attempt = 0; attempt < 20 && !gone; attempt++) {
					gone = tree_remove(folders.paths[index], 0) || GetFileAttributesW(folders.paths[index]) == INVALID_FILE_ATTRIBUTES;
					if (!gone)
						Sleep(250);
				}
				if (gone)
					removed++;
				else {
					left++;
					report_add(&report, L"left", L"%ls", folders.paths[index]);
				}
			}
		}
		report_add(&report, L"temporary_removed", L"%d", removed);
		report_add(&report, L"temporary_left", L"%d", left);
		for (int attempt = 0; attempt < 40; attempt++) {
			if (report_write(&report, options.status))
				break;
			Sleep(50);
		}
		break;
	}
	if (parent)
		CloseHandle(parent);
	CloseHandle(started.hProcess);
	if (job)
		CloseHandle(job);
	HeapFree(GetProcessHeap(), 0, command);
	return result;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR command_line, int show)
{
	(void)instance;
	(void)previous;
	(void)command_line;
	(void)show;
	int count = 0;
	wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
	if (!arguments || count < 2)
		return EXIT_USAGE;

	// A missing disk or a broken link must come back as an error, never as a window of Windows' own.
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
	if (_wcsicmp(arguments[1], L"inspect") == 0 && count == 4)
		return inspect(arguments[2], arguments[3]);
	if (_wcsicmp(arguments[1], L"fetch") == 0)
		return fetch(count, arguments);
	if (_wcsicmp(arguments[1], L"run") == 0)
		return run(count, arguments);
	return EXIT_USAGE;
}
