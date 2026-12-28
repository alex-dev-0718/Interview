// Core.h : shared types and small helpers for the GitSearch engine.
#pragma once

#include <string>
#include <vector>
#include <map>
#include <functional>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdarg>

namespace gs {

// ---------------------------------------------------------------- text utils

std::string ToUtf8(const std::wstring& s);
std::wstring ToWide(const std::string& s);
std::string Trim(const std::string& s);
std::string ToLower(std::string s);
bool StartsWith(const std::string& s, const char* prefix);
bool Contains(const std::string& s, const char* needle);
std::string ReplaceAll(std::string s, const std::string& from, const std::string& to);

std::string IsoDateUtc(int daysAgo);
std::string IsoNowUtc();
std::string FormatTimeUtc(const SYSTEMTIME& st);

double ShannonEntropy(const std::string& s);
std::string Redact(const std::string& secret);
std::string SanitizeFileName(const std::wstring& s);
std::string CsvEscape(const std::string& s);
std::string JsonEscape(const std::string& s);
std::wstring FormatW(const wchar_t* fmt, ...);
std::string UrlEncode(const std::wstring& s);
std::wstring QuoteArg(const std::wstring& s);

// Creates `path` and every missing parent. Returns false on failure.
bool EnsureDirectory(const std::wstring& path);

// Text for a Win32 error code, without the trailing newline.
std::string SysErrorMessage(DWORD code);

// ---------------------------------------------------------------- data types

struct RepoInfo {
	std::wstring fullName;
	std::wstring cloneUrl;
	std::wstring htmlUrl;
	std::wstring createdAt;
	std::wstring language;
	std::wstring defaultBranch;
	long long sizeKb = 0;
	int stars = 0;
	bool fork = false;
	bool skipped = false;
	std::wstring skipReason;
	int commits = 0;
};

struct Finding {
	std::wstring repo;
	std::wstring repoUrl;
	std::wstring rule;
	std::wstring severity;
	std::string secret;
	std::string preview;
	std::wstring commit;
	std::wstring author;
	std::wstring email;
	std::wstring date;
	std::wstring file;
	int line = 0;
	std::wstring validity;   // VALID / INVALID / UNKNOWN / "" (not checked)
	std::wstring detail;     // e.g. token owner / scopes
};

struct ScanOptions {
	std::wstring token;
	std::wstring query;
	int maxRepos = 100;
	int daysBack = 7;
	bool validate = true;
	bool shallow = false;
	bool keepClones = false;
	int maxSizeMb = 60;
	int depth = 0;
	std::wstring outDir;
};

} // namespace gs
