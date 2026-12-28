// Http.h : minimal WinHTTP GET client (TLS, redirects, timeouts).
#pragma once

#include <string>
#include <vector>
#include <utility>

namespace gs {

struct HttpResponse
{
	DWORD status = 0;
	std::string body;
	std::vector<std::pair<std::wstring, std::wstring>> headers;

	std::wstring Header(const wchar_t* name) const;
};

using HeaderList = std::vector<std::pair<std::wstring, std::wstring>>;

bool HttpGet(const std::wstring& url, const HeaderList& headers, HttpResponse& response,
			 std::wstring* error, int timeoutMs = 30000);

} // namespace gs
