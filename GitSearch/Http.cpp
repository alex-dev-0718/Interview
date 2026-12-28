#include "pch.h"
#include "Http.h"
#include "Core.h"

#include <winhttp.h>

#pragma comment(lib, "winhttp.lib")

namespace gs {

std::wstring HttpResponse::Header(const wchar_t* name) const
{
	for (const auto& kv : headers)
		if (_wcsicmp(kv.first.c_str(), name) == 0)
			return kv.second;
	return std::wstring();
}

namespace {

struct Handle
{
	HINTERNET h = nullptr;
	~Handle() { if (h) ::WinHttpCloseHandle(h); }
};

bool ReadAllHeaders(HINTERNET request, HttpResponse& response)
{
	DWORD size = 0;
	if (!::WinHttpQueryHeaders(request, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
							   WINHTTP_NO_OUTPUT_BUFFER, &size, WINHTTP_NO_HEADER_INDEX))
	{
		if (::GetLastError() != ERROR_INSUFFICIENT_BUFFER)
			return false;
	}
	if (size == 0)
		return true;

	std::wstring raw(size / sizeof(wchar_t) + 1, L'\0');
	if (!::WinHttpQueryHeaders(request, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
							   &raw[0], &size, WINHTTP_NO_HEADER_INDEX))
		return false;
	raw.resize(size / sizeof(wchar_t));

	size_t pos = 0;
	while (pos < raw.size())
	{
		size_t end = raw.find(L"\r\n", pos);
		if (end == std::wstring::npos)
			break;
		std::wstring line = raw.substr(pos, end - pos);
		pos = end + 2;
		size_t colon = line.find(L':');
		if (colon == std::wstring::npos)
			continue;
		std::wstring key = line.substr(0, colon);
		std::wstring value = line.substr(colon + 1);
		while (!value.empty() && (value[0] == L' ' || value[0] == L'\t'))
			value.erase(value.begin());
		response.headers.emplace_back(key, value);
	}
	return true;
}

bool ReadBody(HINTERNET request, std::string& body)
{
	for (;;)
	{
		DWORD available = 0;
		if (!::WinHttpQueryDataAvailable(request, &available))
			return false;
		if (available == 0)
			return true;
		std::string chunk(available, '\0');
		DWORD read = 0;
		if (!::WinHttpReadData(request, &chunk[0], available, &read))
			return false;
		chunk.resize(read);
		body += chunk;
		if (body.size() > 64u * 1024u * 1024u)
			return true;
	}
}

bool RequestOnce(const std::wstring& url, const HeaderList& headers, HttpResponse& response,
				 std::wstring* error, int timeoutMs, std::wstring& redirectTo)
{
	URL_COMPONENTS uc = {};
	uc.dwStructSize = sizeof(uc);
	wchar_t host[256] = { 0 };
	wchar_t path[4096] = { 0 };
	wchar_t extra[4096] = { 0 };
	uc.lpszHostName = host;
	uc.dwHostNameLength = _countof(host);
	uc.lpszUrlPath = path;
	uc.dwUrlPathLength = _countof(path);
	uc.lpszExtraInfo = extra;
	uc.dwExtraInfoLength = _countof(extra);

	if (!::WinHttpCrackUrl(url.c_str(), (DWORD)url.size(), 0, &uc))
	{
		if (error)
			*error = L"Cannot parse URL: " + url;
		return false;
	}

	Handle session;
	session.h = ::WinHttpOpen(L"GitSearch/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
							  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (!session.h)
	{
		session.h = ::WinHttpOpen(L"GitSearch/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
								  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	}
	if (!session.h)
	{
		if (error)
			*error = FormatW(L"WinHttpOpen failed (%lu)", ::GetLastError());
		return false;
	}
	::WinHttpSetTimeouts(session.h, timeoutMs, timeoutMs, timeoutMs, timeoutMs);

	Handle connection;
	connection.h = ::WinHttpConnect(session.h, host, uc.nPort, 0);
	if (!connection.h)
	{
		if (error)
			*error = FormatW(L"WinHttpConnect failed (%lu)", ::GetLastError());
		return false;
	}

	const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
	std::wstring target = std::wstring(path) + extra;

	Handle request;
	request.h = ::WinHttpOpenRequest(connection.h, L"GET", target.c_str(), nullptr,
									 WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
	if (!request.h)
	{
		if (error)
			*error = FormatW(L"WinHttpOpenRequest failed (%lu)", ::GetLastError());
		return false;
	}

	std::wstring headerBlock;
	for (const auto& kv : headers)
		headerBlock += kv.first + L": " + kv.second + L"\r\n";

	if (!::WinHttpSendRequest(request.h, headerBlock.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headerBlock.c_str(),
							  headerBlock.empty() ? 0 : (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0))
	{
		if (error)
			*error = FormatW(L"WinHttpSendRequest failed (%lu)", ::GetLastError());
		return false;
	}
	if (!::WinHttpReceiveResponse(request.h, nullptr))
	{
		if (error)
			*error = FormatW(L"WinHttpReceiveResponse failed (%lu)", ::GetLastError());
		return false;
	}

	DWORD status = 0;
	DWORD statusSize = sizeof(status);
	if (!::WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
							   WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX))
	{
		if (error)
			*error = FormatW(L"Cannot read status (%lu)", ::GetLastError());
		return false;
	}
	response.status = status;

	ReadAllHeaders(request.h, response);

	if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308)
	{
		std::wstring location = response.Header(L"Location");
		if (!location.empty())
		{
			if (location.compare(0, 2, L"//") == 0)
				location = L"https:" + location;
			else if (location[0] == L'/')
				location = std::wstring(uc.nScheme == INTERNET_SCHEME_HTTPS ? L"https://" : L"http://") + host + location;
			redirectTo = location;
			return true;
		}
	}

	if (!ReadBody(request.h, response.body))
	{
		if (error)
			*error = FormatW(L"Read failed (%lu)", ::GetLastError());
		return false;
	}
	return true;
}

} // namespace

bool HttpGet(const std::wstring& url, const HeaderList& headers, HttpResponse& response,
			 std::wstring* error, int timeoutMs)
{
	std::wstring current = url;
	for (int hop = 0; hop < 6; ++hop)
	{
		response = HttpResponse();
		std::wstring redirect;
		if (!RequestOnce(current, headers, response, error, timeoutMs, redirect))
			return false;
		if (redirect.empty())
			return true;
		current = redirect;
	}
	if (error)
		*error = L"Too many redirects";
	return false;
}

} // namespace gs
