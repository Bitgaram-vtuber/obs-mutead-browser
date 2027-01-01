// SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later
// MuteAd common utilities (UTF conversions, paths, small JSON helpers, logging).

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <knownfolders.h>
#include <objbase.h>
#include <shlobj.h>

#include <obs-module.h>

#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

namespace mutead {

inline void Log(int level, const char *format, ...)
{
	char buffer[2048];
	va_list args;
	va_start(args, format);
	vsnprintf(buffer, sizeof(buffer), format, args);
	va_end(args);
	blog(level, "[MuteAd] %s", buffer);
}

inline void LogUtf8(int level, const std::string &message)
{
	blog(level, "[MuteAd] %s", message.c_str());
}

inline std::string HrString(HRESULT hr)
{
	char buffer[32];
	snprintf(buffer, sizeof(buffer), "0x%08X", static_cast<unsigned int>(hr));
	return buffer;
}

inline std::string WideToUtf8(const wchar_t *text, int length)
{
	if (!text || length == 0)
		return {};
	int needed = WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr);
	if (needed <= 0)
		return {};
	std::string out(static_cast<size_t>(needed), '\0');
	WideCharToMultiByte(CP_UTF8, 0, text, length, out.data(), needed, nullptr, nullptr);
	return out;
}

inline std::string WideToUtf8(const std::wstring &text)
{
	return WideToUtf8(text.c_str(), static_cast<int>(text.size()));
}

inline std::string WideToUtf8(const wchar_t *text)
{
	if (!text)
		return {};
	return WideToUtf8(text, static_cast<int>(wcslen(text)));
}

inline std::wstring Utf8ToWide(const char *text, int length)
{
	if (!text || length == 0)
		return {};
	int needed = MultiByteToWideChar(CP_UTF8, 0, text, length, nullptr, 0);
	if (needed <= 0)
		return {};
	std::wstring out(static_cast<size_t>(needed), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, text, length, out.data(), needed);
	return out;
}

inline std::wstring Utf8ToWide(const std::string &text)
{
	return Utf8ToWide(text.c_str(), static_cast<int>(text.size()));
}

inline bool EnsureDirectory(const std::wstring &path)
{
	int result = SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
	return result == ERROR_SUCCESS || result == ERROR_ALREADY_EXISTS || result == ERROR_FILE_EXISTS;
}

// Returns `%LOCALAPPDATA%\MuteAd\<sub>` (sub must not start with a backslash).
inline std::wstring LocalAppDataMuteAd(const wchar_t *sub)
{
	PWSTR base = nullptr;
	std::wstring out;
	if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base)) && base) {
		out = base;
		out += L"\\MuteAd";
		if (sub && *sub) {
			out += L"\\";
			out += sub;
		}
	}
	if (base)
		CoTaskMemFree(base);
	return out;
}

inline bool ReadTextFile(const std::wstring &path, std::string &out, size_t max_bytes)
{
	HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
				  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return false;
	LARGE_INTEGER size{};
	if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 ||
	    static_cast<uint64_t>(size.QuadPart) > max_bytes) {
		CloseHandle(file);
		out.clear();
		return false;
	}
	const size_t expected_size = static_cast<size_t>(size.QuadPart);
	out.resize(expected_size);
	size_t offset = 0;
	bool read_ok = true;
	while (offset < out.size()) {
		DWORD chunk = 0;
		DWORD want = static_cast<DWORD>(std::min<size_t>(out.size() - offset, 1u << 20));
		if (!ReadFile(file, out.data() + offset, want, &chunk, nullptr) || chunk == 0) {
			read_ok = false;
			break;
		}
		offset += chunk;
	}
	CloseHandle(file);
	if (!read_ok || offset != expected_size) {
		out.clear();
		return false;
	}
	out.resize(offset);
	return true;
}

// Writes atomically: data goes to "<path>.tmp" first and is then replaced with
// MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH). On any failure the
// temporary file is removed and the previous destination file is left untouched.
inline bool WriteTextFile(const std::wstring &path, const std::string &data)
{
	if (path.empty())
		return false;
	const std::wstring temp_path = path + L".tmp";
	HANDLE file = CreateFileW(temp_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
				  FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return false;
	size_t offset = 0;
	bool ok = true;
	while (offset < data.size()) {
		DWORD written = 0;
		DWORD want = static_cast<DWORD>(std::min<size_t>(data.size() - offset, 1u << 20));
		if (!WriteFile(file, data.data() + offset, want, &written, nullptr) || written == 0) {
			ok = false;
			break;
		}
		offset += written;
	}
	CloseHandle(file);
	if (!ok) {
		DeleteFileW(temp_path.c_str());
		return false;
	}
	if (!MoveFileExW(temp_path.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
		DeleteFileW(temp_path.c_str());
		return false;
	}
	return true;
}

inline uint64_t Fnv1a64(const std::string &text)
{
	uint64_t hash = 14695981039346656037ull;
	for (unsigned char c : text) {
		hash ^= c;
		hash *= 1099511628211ull;
	}
	return hash;
}

inline std::string Fnv1aHex(const std::string &text)
{
	char buffer[32];
	snprintf(buffer, sizeof(buffer), "%016llx", static_cast<unsigned long long>(Fnv1a64(text)));
	return buffer;
}

// Generates a random 128-bit profile id (32 lowercase hex characters) used to name an
// isolated audio profile folder.
inline std::string NewProfileId()
{
	GUID guid{};
	if (FAILED(CoCreateGuid(&guid))) {
		char fallback[48];
		snprintf(fallback, sizeof(fallback), "%08lx%08lx", GetCurrentProcessId(), GetTickCount());
		return fallback;
	}
	char buffer[40];
	snprintf(buffer, sizeof(buffer), "%08lx%04x%04x%02x%02x%02x%02x%02x%02x%02x%02x",
		 static_cast<unsigned long>(guid.Data1), guid.Data2, guid.Data3, guid.Data4[0], guid.Data4[1],
		 guid.Data4[2], guid.Data4[3], guid.Data4[4], guid.Data4[5], guid.Data4[6], guid.Data4[7]);
	return buffer;
}

inline std::string NowDateString()
{
	SYSTEMTIME st{};
	GetLocalTime(&st);
	char buffer[16];
	snprintf(buffer, sizeof(buffer), "%04u-%02u-%02u", st.wYear, st.wMonth, st.wDay);
	return buffer;
}

inline std::string NowTimestamp()
{
	SYSTEMTIME st{};
	GetLocalTime(&st);
	char buffer[40];
	snprintf(buffer, sizeof(buffer), "%04u-%02u-%02u %02u:%02u:%02u", st.wYear, st.wMonth, st.wDay,
		 st.wHour, st.wMinute, st.wSecond);
	return buffer;
}

inline std::string TrimCopy(const std::string &text)
{
	size_t begin = 0;
	size_t end = text.size();
	while (begin < end && static_cast<unsigned char>(text[begin]) <= 0x20)
		++begin;
	while (end > begin && static_cast<unsigned char>(text[end - 1]) <= 0x20)
		--end;
	return text.substr(begin, end - begin);
}

inline std::wstring TrimCopy(const std::wstring &text)
{
	size_t begin = 0;
	size_t end = text.size();
	while (begin < end && text[begin] <= 0x20)
		++begin;
	while (end > begin && text[end - 1] <= 0x20)
		--end;
	return text.substr(begin, end - begin);
}

inline std::vector<std::string> SplitLines(const std::string &text)
{
	std::vector<std::string> lines;
	size_t start = 0;
	while (start <= text.size()) {
		size_t end = text.find('\n', start);
		std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		line = TrimCopy(line);
		if (!line.empty())
			lines.push_back(line);
		if (end == std::string::npos)
			break;
		start = end + 1;
	}
	return lines;
}

inline std::vector<std::string> SplitNonEmptyLinesRaw(const std::string &text)
{
	// Splits on '\n' but keeps inner content untouched except a trailing '\r'.
	std::vector<std::string> lines;
	size_t start = 0;
	while (start <= text.size()) {
		size_t end = text.find('\n', start);
		std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		lines.push_back(line);
		if (end == std::string::npos)
			break;
		start = end + 1;
	}
	return lines;
}

inline std::string JoinLines(const std::vector<std::string> &lines)
{
	std::string out;
	for (const auto &line : lines) {
		if (line.empty())
			continue;
		out += line;
		out += '\n';
	}
	return out;
}

inline std::string JsonEscape(const std::string &text)
{
	std::string out;
	out.reserve(text.size() + 16);
	for (unsigned char c : text) {
		switch (c) {
		case '"':
			out += "\\\"";
			break;
		case '\\':
			out += "\\\\";
			break;
		case '\b':
			out += "\\b";
			break;
		case '\f':
			out += "\\f";
			break;
		case '\n':
			out += "\\n";
			break;
		case '\r':
			out += "\\r";
			break;
		case '\t':
			out += "\\t";
			break;
		default:
			if (c < 0x20) {
				char buffer[8];
				snprintf(buffer, sizeof(buffer), "\\u%04x", c);
				out += buffer;
			} else {
				out += static_cast<char>(c);
			}
		}
	}
	return out;
}

inline std::wstring JsonEscapeWide(const std::wstring &text)
{
	std::wstring out;
	out.reserve(text.size() + 16);
	for (wchar_t wc : text) {
		unsigned int c = static_cast<unsigned int>(wc);
		switch (c) {
		case '"':
			out += L"\\\"";
			break;
		case '\\':
			out += L"\\\\";
			break;
		case '\b':
			out += L"\\b";
			break;
		case '\f':
			out += L"\\f";
			break;
		case '\n':
			out += L"\\n";
			break;
		case '\r':
			out += L"\\r";
			break;
		case '\t':
			out += L"\\t";
			break;
		default:
			if (c < 0x20) {
				wchar_t buffer[8];
				swprintf(buffer, 8, L"\\u%04x", c);
				out += buffer;
			} else {
				out += wc;
			}
		}
	}
	return out;
}

// Minimal JSON string field extractor for flat objects produced by our own FFI/protocol.
inline bool ExtractJsonStringField(const std::string &json, const std::string &field, std::string &out)
{
	std::string needle = "\"" + field + "\"";
	size_t pos = json.find(needle);
	if (pos == std::string::npos)
		return false;
	pos += needle.size();
	while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\n' || json[pos] == '\r'))
		++pos;
	if (pos >= json.size() || json[pos] != ':')
		return false;
	++pos;
	while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\n' || json[pos] == '\r'))
		++pos;
	if (pos >= json.size() || json[pos] != '"')
		return false;
	++pos;
	std::string value;
	while (pos < json.size()) {
		char c = json[pos++];
		if (c == '"')
			break;
		if (c == '\\' && pos < json.size()) {
			char e = json[pos++];
			switch (e) {
			case 'n':
				value += '\n';
				break;
			case 'r':
				value += '\r';
				break;
			case 't':
				value += '\t';
				break;
			case 'b':
				value += '\b';
				break;
			case 'f':
				value += '\f';
				break;
			case 'u': {
				if (pos + 4 <= json.size()) {
					unsigned int code = 0;
					bool ok = true;
					for (int i = 0; i < 4; ++i) {
						char h = json[pos + i];
						code <<= 4;
						if (h >= '0' && h <= '9')
							code |= static_cast<unsigned int>(h - '0');
						else if (h >= 'a' && h <= 'f')
							code |= static_cast<unsigned int>(h - 'a' + 10);
						else if (h >= 'A' && h <= 'F')
							code |= static_cast<unsigned int>(h - 'A' + 10);
						else
							ok = false;
					}
					if (ok && code < 0x80) {
						value += static_cast<char>(code);
					}
					pos += 4;
				}
				break;
			}
			default:
				value += e;
				break;
			}
		} else {
			value += c;
		}
	}
	out = value;
	return true;
}

// Extracts an integer field from a flat JSON object. Returns false when absent or not an integer.
inline bool ExtractJsonIntField(const std::string &json, const std::string &field, int &out)
{
	std::string needle = "\"" + field + "\"";
	size_t pos = json.find(needle);
	if (pos == std::string::npos)
		return false;
	pos += needle.size();
	while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\n' || json[pos] == '\r'))
		++pos;
	if (pos >= json.size() || json[pos] != ':')
		return false;
	++pos;
	while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\n' || json[pos] == '\r'))
		++pos;
	bool negative = false;
	if (pos < json.size() && json[pos] == '-') {
		negative = true;
		++pos;
	}
	if (pos >= json.size() || json[pos] < '0' || json[pos] > '9')
		return false;
	long long value = 0;
	while (pos < json.size() && json[pos] >= '0' && json[pos] <= '9') {
		value = value * 10 + (json[pos] - '0');
		if (value > 1000000000LL)
			value = 1000000000LL;
		++pos;
	}
	out = static_cast<int>(negative ? -value : value);
	return true;
}

// Parses the typed page -> host message `{"type":"mutead:realtime","ws":N,"es":N}`.
// Returns false for any other message so unknown input is ignored.
inline bool ParseRealtimeMessage(const std::string &message, int &ws, int &es)
{
	std::string type;
	if (!ExtractJsonStringField(message, "type", type) || type != "mutead:realtime")
		return false;
	int ws_value = 0;
	int es_value = 0;
	if (!ExtractJsonIntField(message, "ws", ws_value) || !ExtractJsonIntField(message, "es", es_value))
		return false;
	ws = std::max(0, std::min(ws_value, 4096));
	es = std::max(0, std::min(es_value, 4096));
	return true;
}

// RAII for CoTaskMemAlloc-allocated wide strings returned by WebView2.
struct CoTaskString {
	LPWSTR value = nullptr;
	CoTaskString() = default;
	CoTaskString(const CoTaskString &) = delete;
	CoTaskString &operator=(const CoTaskString &) = delete;
	~CoTaskString()
	{
		if (value)
			CoTaskMemFree(value);
	}
	std::wstring str() const { return value ? std::wstring(value) : std::wstring(); }
};

} // namespace mutead
