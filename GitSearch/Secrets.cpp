#include "pch.h"
#include "Secrets.h"

namespace gs {

namespace {

const std::vector<Rule> kRules = {
	// id                        severity   needles                       pattern                                                                                  grp  ph     ent   minE
	{ "github-pat-classic",      "CRITICAL", "ghp_",                       R"(\bghp_[A-Za-z0-9]{36}\b)",                                                             0, true,  false, 0 },
	{ "github-pat-finegrained",  "CRITICAL", "github_pat_",                R"(\bgithub_pat_[A-Za-z0-9_]{22,255}\b)",                                                 0, true,  false, 0 },
	{ "github-token",            "HIGH",     "gho_|ghu_|ghs_|ghr_",        R"(\bgh[ousr]_[A-Za-z0-9]{36}\b)",                                                        0, true,  false, 0 },
	{ "gitlab-pat",              "HIGH",     "glpat-",                     R"(\bglpat-[A-Za-z0-9_\-]{20,}\b)",                                                       0, true,  false, 0 },
	{ "aws-access-key-id",       "HIGH",     "akia|asia",                  R"(\b(?:AKIA|ASIA)[0-9A-Z]{16}\b)",                                                       0, true,  false, 0 },
	{ "aws-secret-key",          "HIGH",     "aws_secret|aws-secret",      R"(aws_?secret_?access_?key\s*[:=]\s*["']?([A-Za-z0-9/+=]{40}))",                         1, true,  false, 0 },
	{ "slack-token",             "HIGH",     "xox",                        R"(\bxox[baprs]-[A-Za-z0-9\-]{10,}\b)",                                                   0, true,  false, 0 },
	{ "google-api-key",          "MEDIUM",   "aiza",                       R"(\bAIza[0-9A-Za-z_\-]{35}\b)",                                                          0, true,  false, 0 },
	{ "stripe-live-key",         "HIGH",     "sk_live_",                   R"(\bsk_live_[0-9a-zA-Z]{20,}\b)",                                                        0, true,  false, 0 },
	{ "private-key-block",       "HIGH",     "private key-----",           R"(-----BEGIN (?:[A-Z]+ )?PRIVATE KEY-----)",                                             0, false, false, 0 },
	{ "jwt",                     "LOW",      "eyj",                        R"(\beyJ[A-Za-z0-9_\-]{8,}\.[A-Za-z0-9_\-]{8,}\.[A-Za-z0-9_\-]{8,}\b)",                   0, true,  false, 0 },
	{ "url-basic-auth",          "LOW",      "://",                        R"(\b[a-z][a-z0-9+.\-]{1,15}://[^/\s:@]{1,64}:[^/\s@]{1,128}@[A-Za-z0-9.\-]+)",           0, false, false, 0 },
	{ "git-credentials-github",  "HIGH",     "@github.com",                R"(https://[^:\s]+:[^@\s]+@github\.com)",                                                  0, false, false, 0 },
	{ "npm-token",               "HIGH",     "npm_",                       R"(\bnpm_[A-Za-z0-9]{36}\b)",                                                             0, true,  false, 0 },
	{ "sendgrid-key",            "HIGH",     "sg.",                        R"(\bSG\.[A-Za-z0-9_\-]{16,32}\.[A-Za-z0-9_\-]{32,64}\b)",                                0, true,  false, 0 },
	{ "openai-key",              "HIGH",     "sk-",                        R"(\bsk-(?:proj-)?[A-Za-z0-9_\-]{20,}\b)",                                                0, true,  false, 0 },
	{ "anthropic-key",           "HIGH",     "sk-ant-",                    R"(\bsk-ant-[A-Za-z0-9_\-]{20,}\b)",                                                      0, true,  false, 0 },
	{ "discord-webhook",         "MEDIUM",   "discord",                    R"(https://(?:ptb\.|canary\.)?discord(?:app)?\.com/api/webhooks/[0-9]+/[A-Za-z0-9_\-]+)",  0, false, false, 0 },
	{ "telegram-bot-token",      "MEDIUM",   "aa",                         R"(\b[0-9]{8,10}:AA[A-Za-z0-9_\-]{33}\b)",                                                0, true,  false, 0 },
	{ "twilio-key",              "LOW",      "sk",                         R"(\bSK[0-9a-f]{32}\b)",                                                                  0, true,  false, 0 },
	{ "generic-secret",          "LOW",      "",                           R"(\b(?:api[_-]?key|apikey|secret|token|passwd|password|pwd|access[_-]?key|client[_-]?secret|auth[_-]?token)\b\s*[:=]\s*["']?([A-Za-z0-9_\-\.\+/=]{12,80})["']?)", 1, true, true, 3.0 },
};

const char* const kPlaceholders[] = {
	"your", "example", "changeme", "change_me", "placeholder", "xxxx", "dummy", "sample",
	"todo", "null", "none", "undefined", "localhost", "insert", "replace", "here",
	"process.env", "getenv", "os.environ", "abcdef", "123456", "000000", "aaaa", "default",
	"string", "true", "false", "secret", "password", "apikey", "api_key", "token", "value",
	"redacted", "hidden", "masked", "notset", "unset", "empty", "test", "demo", "foo", "bar",
};

constexpr size_t kMaxScanLine = 4000;

} // namespace

bool HasPlaceholderWord(const std::string& value)
{
	std::string lower = ToLower(value);
	for (const char* p : kPlaceholders)
		if (lower.find(p) != std::string::npos)
			return true;
	return false;
}

bool IsPlaceholder(const std::string& value)
{
	if (HasPlaceholderWord(value))
		return true;
	if (value.size() < 12)
		return true;
	bool hasDigit = false, hasAlpha = false;
	for (char c : value)
	{
		if (c >= '0' && c <= '9')
			hasDigit = true;
		else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
			hasAlpha = true;
	}
	return !(hasDigit && hasAlpha);
}

const std::vector<Rule>& Rules()
{
	return kRules;
}

SecretScanner::SecretScanner(HitFn onHit) : m_onHit(std::move(onHit))
{
	m_compiled.reserve(kRules.size());
	for (const Rule& rule : kRules)
	{
		try
		{
			m_compiled.emplace_back(&rule, std::regex(rule.pattern, std::regex::ECMAScript | std::regex::optimize | std::regex::icase));
		}
		catch (const std::regex_error&)
		{
			// A broken rule is skipped rather than aborting the whole scan.
		}
	}
}

void SecretScanner::SetRepo(const RepoInfo& repo)
{
	m_repo = repo;
	m_seen.clear();
	m_partial.clear();
	m_sha.clear();
	m_author.clear();
	m_email.clear();
	m_date.clear();
	m_file.clear();
	m_line = 0;
}

void SecretScanner::Feed(const char* data, size_t len)
{
	m_partial.append(data, len);
	size_t start = 0;
	for (;;)
	{
		size_t nl = m_partial.find('\n', start);
		if (nl == std::string::npos)
			break;
		std::string line = m_partial.substr(start, nl - start);
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		ProcessLine(line);
		start = nl + 1;
	}
	m_partial.erase(0, start);
	if (m_partial.size() > 1024 * 1024)
	{
		ProcessLine(m_partial);
		m_partial.clear();
	}
}

void SecretScanner::Flush()
{
	if (!m_partial.empty())
	{
		ProcessLine(m_partial);
		m_partial.clear();
	}
}

void SecretScanner::BeginCommit(const std::string& header)
{
	// header: \x01<sha>\x1f<author>\x1f<email>\x1f<date>\x1e
	std::vector<std::string> parts;
	size_t start = 1;
	for (;;)
	{
		size_t sep = header.find('\x1f', start);
		if (sep == std::string::npos)
		{
			parts.push_back(header.substr(start));
			break;
		}
		parts.push_back(header.substr(start, sep - start));
		start = sep + 1;
	}
	m_sha = parts.size() > 0 ? ToWide(parts[0]) : std::wstring();
	m_author = parts.size() > 1 ? ToWide(parts[1]) : std::wstring();
	m_email = parts.size() > 2 ? ToWide(parts[2]) : std::wstring();
	m_date = parts.size() > 3 ? ToWide(parts[3]) : std::wstring();
	if (!m_date.empty() && m_date.back() == L'\x1e')
		m_date.pop_back();
	m_file.clear();
	m_line = 0;
}

void SecretScanner::ProcessLine(const std::string& line)
{
	if (!line.empty() && line[0] == '\x01')
	{
		BeginCommit(line);
		return;
	}
	if (StartsWith(line, "+++ "))
	{
		std::string path = line.substr(4);
		size_t tab = path.find('\t');
		if (tab != std::string::npos)
			path.resize(tab);
		if (StartsWith(path, "b/"))
			path = path.substr(2);
		m_file = ToWide(path);
		m_line = 0;
		return;
	}
	if (StartsWith(line, "@@ "))
	{
		size_t plus = line.find(" +");
		if (plus != std::string::npos)
		{
			size_t i = plus + 2;
			int value = 0;
			while (i < line.size() && line[i] >= '0' && line[i] <= '9')
			{
				value = value * 10 + (line[i] - '0');
				++i;
			}
			m_line = value;
		}
		return;
	}
	if (StartsWith(line, "diff --git"))
	{
		m_file.clear();
		m_line = 0;
		return;
	}
	if (line.empty())
		return;

	if (line[0] == '+')
	{
		ScanContent(line.size() > 1 ? line.substr(1) : std::string());
		++m_line;
	}
	else if (line[0] == ' ')
	{
		++m_line;
	}
}

void SecretScanner::ScanContent(const std::string& raw)
{
	if (raw.empty())
		return;
	std::string content = raw.size() > kMaxScanLine ? raw.substr(0, kMaxScanLine) : raw;
	const std::string lower = ToLower(content);

	for (const auto& entry : m_compiled)
	{
		const Rule& rule = *entry.first;
		if (rule.needles[0] != '\0')
		{
			bool found = false;
			const char* p = rule.needles;
			while (*p)
			{
				const char* bar = ::strchr(p, '|');
				size_t n = bar ? (size_t)(bar - p) : ::strlen(p);
				if (lower.find(std::string(p, n)) != std::string::npos)
				{
					found = true;
					break;
				}
				if (!bar)
					break;
				p = bar + 1;
			}
			if (!found)
				continue;
		}

		std::smatch match;
		std::string::const_iterator begin = content.cbegin();
		while (std::regex_search(begin, content.cend(), match, entry.second))
		{
			std::string secret = match[rule.group].str();
			if (!secret.empty())
			{
				if (rule.placeholderCheck && HasPlaceholderWord(secret))
				{
					begin = match[0].second;
					continue;
				}
				if (rule.entropyCheck)
				{
					if (IsPlaceholder(secret) || ShannonEntropy(secret) < rule.minEntropy)
					{
						begin = match[0].second;
						continue;
					}
				}
				Emit(rule, secret);
			}
			begin = match[0].second;
			if (begin == content.cend())
				break;
		}
	}
}

void SecretScanner::Emit(const Rule& rule, const std::string& secret)
{
	for (const auto& seen : m_seen)
		if (seen.first == rule.id && seen.second == secret)
			return;
	m_seen.emplace_back(rule.id, secret);

	Finding f;
	f.repo = m_repo.fullName;
	f.repoUrl = m_repo.htmlUrl;
	f.rule = ToWide(rule.id);
	f.severity = ToWide(rule.severity);
	f.secret = secret;
	f.preview = Redact(secret);
	f.commit = m_sha;
	f.author = m_author;
	f.email = m_email;
	f.date = m_date;
	f.file = m_file;
	f.line = m_line;
	++m_hits;
	if (m_onHit)
		m_onHit(f);
}

} // namespace gs
