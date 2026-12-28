// Secrets.h : credential/secret detection rules and a streaming git-log scanner.
#pragma once

#include "Core.h"

#include <regex>

namespace gs {

struct Rule
{
	const char* id;
	const char* severity;
	const char* needles;   // '|' separated cheap pre-filters (lower case), empty = always run
	const char* pattern;
	int group;             // capture group holding the secret, 0 = whole match
	bool placeholderCheck; // drop values that look like documentation placeholders
	bool entropyCheck;
	double minEntropy;
};

const std::vector<Rule>& Rules();

class SecretScanner
{
public:
	using HitFn = std::function<void(const Finding&)>;

	explicit SecretScanner(HitFn onHit);

	void SetRepo(const RepoInfo& repo);
	void Feed(const char* data, size_t len);
	void Flush();

	size_t Hits() const { return m_hits; }

private:
	void ProcessLine(const std::string& line);
	void ScanContent(const std::string& content);
	void BeginCommit(const std::string& header);
	void Emit(const Rule& rule, const std::string& secret);

	HitFn m_onHit;
	std::string m_partial;
	RepoInfo m_repo;
	std::wstring m_sha, m_author, m_email, m_date, m_file;
	int m_line = 0;
	size_t m_hits = 0;
	std::vector<std::pair<std::string, std::string>> m_seen;
	std::vector<std::pair<const Rule*, std::regex>> m_compiled;
};

bool IsPlaceholder(const std::string& value);

} // namespace gs
