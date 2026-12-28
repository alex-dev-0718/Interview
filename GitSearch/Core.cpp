#include "pch.h"
#include "Core.h"

#include <cmath>
#include <ctime>

namespace gs {

std::string ToUtf8(const std::wstring& s)
{
	if (s.empty())
		return std::string();
	int need = ::WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
	if (need <= 0)
		return std::string();
	std::string out((size_t)need, '\0');
	::WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), &out[0], need, nullptr, nullptr);
	return out;
}

std::wstring ToWide(const std::string& s)
{
	if (s.empty())
		return std::wstring();
	int need = ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
	if (need <= 0)
		return std::wstring();
	std::wstring out((size_t)need, L'\0');
	::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &out[0], need);
	return out;
}

std::string Trim(const std::string& s)
{
	size_t b = 0, e = s.size();
	while (b < e && (unsigned char)s[b] <= ' ')
		++b;
	while (e > b && (unsigned char)s[e - 1] <= ' ')
		--e;
	return s.substr(b, e - b);
}

std::string ToLower(std::string s)
{
	for (char& c : s)
		if (c >= 'A' && c <= 'Z')
			c = (char)(c - 'A' + 'a');
	return s;
}

bool StartsWith(const std::string& s, const char* prefix)
{
	size_t n = ::strlen(prefix);
	return s.size() >= n && ::memcmp(s.c_str(), prefix, n) == 0;
}

bool Contains(const std::string& s, const char* needle)
{
	return s.find(needle) != std::string::npos;
}

std::string ReplaceAll(std::string s, const std::string& from, const std::string& to)
{
	if (from.empty())
		return s;
	size_t pos = 0;
	while ((pos = s.find(from, pos)) != std::string::npos)
	{
		s.replace(pos, from.size(), to);
		pos += to.size();
	}
	return s;
}

std::string FormatTimeUtc(const SYSTEMTIME& st)
{
	char buf[40] = { 0 };
	::sprintf_s(buf, "%04u-%02u-%02uT%02u:%02u:%02uZ", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
	return buf;
}

std::string IsoNowUtc()
{
	SYSTEMTIME st;
	::GetSystemTime(&st);
	return FormatTimeUtc(st);
}

std::string IsoDateUtc(int daysAgo)
{
	FILETIME ft;
	::GetSystemTimeAsFileTime(&ft);
	ULARGE_INTEGER u;
	u.LowPart = ft.dwLowDateTime;
	u.HighPart = ft.dwHighDateTime;
	const ULONGLONG day = 864000000000ULL;
	u.QuadPart -= (ULONGLONG)(daysAgo < 0 ? 0 : daysAgo) * day;
	ft.dwLowDateTime = u.LowPart;
	ft.dwHighDateTime = u.HighPart;
	SYSTEMTIME st;
	::FileTimeToSystemTime(&ft, &st);
	char buf[16] = { 0 };
	::sprintf_s(buf, "%04u-%02u-%02u", st.wYear, st.wMonth, st.wDay);
	return buf;
}

double ShannonEntropy(const std::string& s)
{
	if (s.empty())
		return 0.0;
	int counts[256] = { 0 };
	for (unsigned char c : s)
		counts[c]++;
	double e = 0.0;
	const double n = (double)s.size();
	for (int i = 0; i < 256; ++i)
	{
		if (!counts[i])
			continue;
		double p = counts[i] / n;
		e -= p * std::log2(p);
	}
	return e;
}

std::string Redact(const std::string& secret)
{
	if (secret.size() <= 12)
		return secret;
	return secret.substr(0, 6) + "..." + secret.substr(secret.size() - 4);
}

std::string SanitizeFileName(const std::wstring& s)
{
	std::string u = ToUtf8(s);
	for (char& c : u)
	{
		if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
			c = '_';
	}
	if (u.size() > 120)
		u.resize(120);
	return u;
}

std::string CsvEscape(const std::string& s)
{
	bool need = false;
	for (char c : s)
	{
		if (c == ',' || c == '"' || c == '\r' || c == '\n')
		{
			need = true;
			break;
		}
	}
	if (!need)
		return s;
	std::string out = "\"";
	for (char c : s)
	{
		if (c == '"')
			out += "\"\"";
		else
			out += c;
	}
	out += "\"";
	return out;
}

std::string JsonEscape(const std::string& s)
{
	std::string out;
	out.reserve(s.size() + 8);
	for (unsigned char c : s)
	{
		switch (c)
		{
		case '"':  out += "\\\""; break;
		case '\\': out += "\\\\"; break;
		case '\b': out += "\\b"; break;
		case '\f': out += "\\f"; break;
		case '\n': out += "\\n"; break;
		case '\r': out += "\\r"; break;
		case '\t': out += "\\t"; break;
		default:
			if (c < 0x20)
			{
				char buf[8];
				::sprintf_s(buf, "\\u%04x", c);
				out += buf;
			}
			else
			{
				out += (char)c;
			}
		}
	}
	return out;
}

std::wstring FormatW(const wchar_t* fmt, ...)
{
	wchar_t stackBuf[1024];
	va_list args;
	va_start(args, fmt);
	int n = _vsnwprintf_s(stackBuf, _countof(stackBuf), _TRUNCATE, fmt, args);
	va_end(args);
	if (n >= 0)
		return std::wstring(stackBuf, (size_t)n);

	std::vector<wchar_t> big(4096);
	va_start(args, fmt);
	n = _vsnwprintf_s(big.data(), big.size(), _TRUNCATE, fmt, args);
	va_end(args);
	if (n < 0)
		return std::wstring(fmt);
	return std::wstring(big.data(), (size_t)n);
}

std::string UrlEncode(const std::wstring& s)
{
	std::string u = ToUtf8(s);
	std::string out;
	out.reserve(u.size() * 3);
	for (unsigned char c : u)
	{
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
			c == '-' || c == '_' || c == '.' || c == '~')
		{
			out += (char)c;
		}
		else
		{
			char buf[4];
			::sprintf_s(buf, "%%%02X", c);
			out += buf;
		}
	}
	return out;
}

std::wstring QuoteArg(const std::wstring& s)
{
	if (s.find(L' ') == std::wstring::npos && s.find(L'\t') == std::wstring::npos && !s.empty())
		return s;
	std::wstring out = L"\"";
	for (wchar_t c : s)
	{
		if (c == L'"')
			out += L"\\\"";
		else
			out += c;
	}
	out += L"\"";
	return out;
}

bool EnsureDirectory(const std::wstring& path)
{
	if (path.empty())
		return false;

	// Walk the path and create each component so a missing parent (for example the
	// "GitSearch" folder under Documents) does not make the whole call fail.
	std::wstring current;
	current.reserve(path.size());

	size_t i = 0;
	if (path.size() >= 2 && path[1] == L':')
	{
		current.assign(path, 0, 2);
		i = 2;
	}
	else if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\')
	{
		const size_t server = path.find(L'\\', 2);
		if (server == std::wstring::npos)
			return false;
		const size_t share = path.find(L'\\', server + 1);
		if (share == std::wstring::npos)
		{
			current = path;
			i = path.size();
		}
		else
		{
			current.assign(path, 0, share);
			i = share;
		}
	}

	for (; i <= path.size(); ++i)
	{
		const bool separator = (i == path.size()) || path[i] == L'\\' || path[i] == L'/';
		if (!separator)
		{
			current.push_back(path[i]);
			continue;
		}

		if (!current.empty() && current.back() != L':')
		{
			if (!::CreateDirectoryW(current.c_str(), nullptr) && ::GetLastError() != ERROR_ALREADY_EXISTS)
				return false;
		}
			if (i < path.size())
					current.push_back(path[i]);
			}
			return true;
		}

		std::string SysErrorMessage(DWORD code)
		{
			wchar_t* buffer = nullptr;
			const DWORD length = ::FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
					FORMAT_MESSAGE_IGNORE_INSERTS,
				nullptr, code, 0, reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
			if (length == 0 || buffer == nullptr)
				return "unknown error";

			std::string text = Trim(ToUtf8(buffer));
			::LocalFree(buffer);
			return text;
		}

		} // namespace gs
