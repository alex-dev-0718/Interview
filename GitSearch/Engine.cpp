#include "pch.h"
#include "Engine.h"
#include "Http.h"
#include "Json.h"
#include "Proc.h"
#include "Secrets.h"

#include <fstream>
#include <set>
#include <algorithm>

namespace gs {

namespace {

constexpr DWORD kCloneTimeoutMs = 600000;
constexpr DWORD kLogTimeoutMs = 900000;
constexpr size_t kMaxDiffBytes = 200ull * 1024 * 1024;
constexpr int kMaxValidations = 40;

HeaderList ApiHeaders(const std::wstring& token)
{
	HeaderList headers;
	headers.emplace_back(L"Accept", L"application/vnd.github+json");
	headers.emplace_back(L"X-GitHub-Api-Version", L"2022-11-28");
	headers.emplace_back(L"User-Agent", L"GitSearch/1.0");
	if (!token.empty())
		headers.emplace_back(L"Authorization", L"Bearer " + token);
	return headers;
}

void RemoveTree(const std::wstring& path)
{
	if (path.empty())
		return;
	std::wstring cmd = L"cmd.exe /c rmdir /s /q " + QuoteArg(path);
	ProcResult r;
	RunProcess(cmd, L"", 120000, r, nullptr, nullptr);
}

bool EnsureDir(const std::wstring& path)
{
	return EnsureDirectory(path);
}

std::wstring JoinPath(const std::wstring& a, const std::wstring& b)
{
	if (a.empty())
		return b;
	if (a.back() == L'\\' || a.back() == L'/')
		return a + b;
	return a + L"\\" + b;
}

std::string ReadFileUtf8(const std::wstring& path, size_t maxBytes = 512 * 1024)
{
	std::ifstream in(path, std::ios::binary);
	if (!in)
		return std::string();
	std::string data;
	data.resize(maxBytes);
	in.read(&data[0], (std::streamsize)maxBytes);
	data.resize((size_t)in.gcount());
	return data;
}

bool WriteFileUtf8(const std::wstring& path, const std::string& data)
{
	std::ofstream out(path, std::ios::binary | std::ios::trunc);
	if (!out)
		return false;
	out.write(data.data(), (std::streamsize)data.size());
	return out.good();
}

std::wstring SeverityRank(const std::wstring& severity)
{
	if (severity == L"CRITICAL") return L"0";
	if (severity == L"HIGH") return L"1";
	if (severity == L"MEDIUM") return L"2";
	return L"3";
}

} // namespace

Engine::Engine(LogFn log, ProgressFn progress, FindingFn finding)
	: m_log(std::move(log)), m_progress(std::move(progress)), m_finding(std::move(finding))
{
	::SetEnvironmentVariableW(L"GIT_TERMINAL_PROMPT", L"0");
	::SetEnvironmentVariableW(L"GIT_LFS_SKIP_SMUDGE", L"1");
	::SetEnvironmentVariableW(L"GCM_INTERACTIVE", L"never");
}

Engine::~Engine() = default;

void Engine::AddFinding(const Finding& finding)
{
	m_findings.push_back(finding);
	if (m_finding)
		m_finding(finding);
}

bool Engine::Run(const ScanOptions& options, std::wstring* error)
{
	m_token = options.token;
	m_query = options.query;
	m_maxRepos = options.maxRepos > 0 ? options.maxRepos : 100;
	m_daysBack = options.daysBack;
	m_maxSizeMb = options.maxSizeMb > 0 ? options.maxSizeMb : 60;
	m_shallow = options.shallow;
	m_keepClones = options.keepClones;
	m_validate = options.validate;
	m_depth = options.depth;
	m_outDir = options.outDir;

	if (!EnsureDir(m_outDir) || !EnsureDir(JoinPath(m_outDir, L"repos")) || !EnsureDir(JoinPath(m_outDir, L"history")))
	{
		if (error)
		{
			const DWORD code = ::GetLastError();
			*error = L"Cannot create output folder: " + m_outDir;
			if (code != ERROR_SUCCESS)
				*error += FormatW(L" (error %lu: %s)", code, ToWide(SysErrorMessage(code)).c_str());
		}
		return false;
	}

	ProcResult gitCheck;
	if (!RunProcess(L"git --version", L"", 20000, gitCheck, nullptr, nullptr) || gitCheck.exitCode != 0)
	{
		if (error)
			*error = L"git.exe was not found on PATH.";
		return false;
	}
	Log(L"git: " + ToWide(Trim(gitCheck.out)));

	if (!Search(error))
		return false;

	if (m_repos.empty())
	{
		if (error)
			*error = L"The search returned no repositories.";
		return false;
	}

	Log(FormatW(L"Search returned %zu repositories.", m_repos.size()));

	int total = (int)m_repos.size();
	int index = 0;
	for (RepoInfo& repo : m_repos)
	{
		if (m_stop)
			break;
		++index;
		ProcessRepo(repo, index, total);
	}

	if (m_validate && !m_stop)
		ValidateTokens();

	std::sort(m_findings.begin(), m_findings.end(), [](const Finding& a, const Finding& b) {
		if (a.severity != b.severity)
			return SeverityRank(a.severity) < SeverityRank(b.severity);
		return a.repo < b.repo;
	});

	Log(FormatW(L"Done. %d repositories processed, %zu findings.", index, m_findings.size()));
	Progress(index, total, L"Finished");
	return true;
}

bool Engine::Search(std::wstring* error)
{
	std::wstring query = m_query;
	if (query.empty())
		query = L"created:>" + ToWide(IsoDateUtc(m_daysBack));

	const int perPage = 100;
	int pages = (m_maxRepos + perPage - 1) / perPage;
	if (pages < 1)
		pages = 1;
	if (pages > 10)
		pages = 10;

	HeaderList headers = ApiHeaders(m_token);

	for (int page = 1; page <= pages; ++page)
	{
		if (m_stop)
			break;

		std::wstring url = L"https://api.github.com/search/repositories?q=" + ToWide(UrlEncode(query)) +
						   L"&sort=created&order=desc&per_page=" + std::to_wstring(perPage) +
						   L"&page=" + std::to_wstring(page);

		Log(FormatW(L"GET search page %d", page));
		HttpResponse response;
		std::wstring httpError;
		if (!HttpGet(url, headers, response, &httpError, 45000))
		{
			if (error)
				*error = L"Search request failed: " + httpError;
			return false;
		}

		if (response.status != 200)
		{
			std::wstring message = ToWide(response.body.substr(0, 400));
			if (response.status == 403 || response.status == 429)
				message += L"\n\nRate limit hit. Supply a token or wait and retry.";
			if (error)
				*error = FormatW(L"GitHub search returned HTTP %lu: %s", response.status, message.c_str());
			return false;
		}

		json::Value root;
		std::string parseError;
		if (!json::Parse(response.body, root, &parseError))
		{
			if (error)
				*error = L"Cannot parse search response: " + ToWide(parseError);
			return false;
		}

		const json::Value* items = root.Get("items");
		if (!items || items->type != json::Type::Array)
			break;

		for (const json::Value& item : items->items)
		{
			RepoInfo repo;
			repo.fullName = ToWide(item.GetString("full_name"));
			if (repo.fullName.empty())
				continue;
			repo.cloneUrl = ToWide(item.GetString("clone_url"));
			repo.htmlUrl = ToWide(item.GetString("html_url"));
			repo.createdAt = ToWide(item.GetString("created_at"));
			repo.language = ToWide(item.GetString("language"));
			repo.defaultBranch = ToWide(item.GetString("default_branch"));
			repo.sizeKb = (long long)item.GetNumber("size", 0);
			repo.stars = (int)item.GetNumber("stargazers_count", 0);
			repo.fork = item.GetBool("fork", false);
			m_repos.push_back(std::move(repo));
		}

		if ((int)items->items.size() < perPage)
			break;
	}

	std::sort(m_repos.begin(), m_repos.end(), [](const RepoInfo& a, const RepoInfo& b) {
		return a.createdAt > b.createdAt;
	});
	if ((int)m_repos.size() > m_maxRepos)
		m_repos.resize((size_t)m_maxRepos);
	return true;
}

bool Engine::ProcessRepo(RepoInfo& repo, int index, int total)
{
	Progress(index, total, repo.fullName);

	if (repo.sizeKb > (long long)m_maxSizeMb * 1024)
	{
		repo.skipped = true;
		repo.skipReason = FormatW(L"too large (%lld KB)", repo.sizeKb);
		Log(FormatW(L"[%d/%d] skip %s - %s", index, total, repo.fullName.c_str(), repo.skipReason.c_str()));
		return false;
	}

	Log(FormatW(L"[%d/%d] %s (created %s, %lld KB)", index, total, repo.fullName.c_str(),
				repo.createdAt.c_str(), repo.sizeKb));

	std::wstring dir = JoinPath(JoinPath(m_outDir, L"repos"), ToWide(SanitizeFileName(repo.fullName)));
	RemoveTree(dir);

	std::wstring cloneCmd = L"git clone --quiet --no-single-branch --config core.longpaths=true";
	if (m_shallow)
		cloneCmd += L" --depth " + std::to_wstring(m_depth > 0 ? m_depth : 1);
	cloneCmd += L" " + QuoteArg(repo.cloneUrl) + L" " + QuoteArg(dir);

	ProcResult clone;
	if (!RunProcess(cloneCmd, m_outDir, kCloneTimeoutMs, clone, nullptr, &m_stop))
	{
		repo.skipped = true;
		repo.skipReason = L"clone could not start";
		Log(L"  clone failed to start");
		return false;
	}
	if (clone.exitCode != 0)
	{
		repo.skipped = true;
		repo.skipReason = clone.timedOut ? L"clone timed out" : L"clone failed";
		Log(L"  " + repo.skipReason + L": " + ToWide(Trim(clone.err)).substr(0, 300));
		RemoveTree(dir);
		return false;
	}

	// ---- commit history -------------------------------------------------
	std::wstring historyCmd = L"git -C " + QuoteArg(dir) +
		L" -c core.quotepath=false log --all --date=iso-strict --pretty=format:%H%x1f%an%x1f%ae%x1f%ad%x1f%s%x1e";
	ProcResult history;
	RunProcess(historyCmd, L"", kLogTimeoutMs, history, nullptr, &m_stop);

	std::string historyText;
	size_t start = 0;
	while (start < history.out.size())
	{
		size_t sep = history.out.find('\x1e', start);
		std::string record = history.out.substr(start, sep == std::string::npos ? std::string::npos : sep - start);
		start = sep == std::string::npos ? history.out.size() : sep + 1;
		while (!record.empty() && (record.front() == '\n' || record.front() == '\r'))
			record.erase(record.begin());
		if (record.empty())
			continue;
		std::string line;
		for (char c : record)
			line += (c == '\x1f') ? '\t' : c;
		historyText += line + "\r\n";
		++repo.commits;
	}

	if (!historyText.empty())
	{
		std::wstring historyFile = JoinPath(JoinPath(m_outDir, L"history"),
											ToWide(SanitizeFileName(repo.fullName)) + L".tsv");
		WriteFileUtf8(historyFile, historyText);
	}
	Log(FormatW(L"  %d commits", repo.commits));

	// ---- secret scan over the whole history ------------------------------
	SecretScanner scanner([this](const Finding& f) { AddFinding(f); });
	scanner.SetRepo(repo);

	std::wstring scanCmd = L"git -C " + QuoteArg(dir) +
		L" -c core.quotepath=false log --all -p --unified=0 --no-color --no-ext-diff --no-renames"
		L" --pretty=format:%x01%H%x1f%an%x1f%ae%x1f%ad%x1e";

	std::atomic<bool> abortScan{ false };
	size_t scanned = 0;
	ProcResult scan;
	RunProcess(scanCmd, L"", kLogTimeoutMs, scan,
			   [&](const char* data, size_t len) {
				   if (abortScan.load())
					   return;
				   scanned += len;
				   if (scanned > kMaxDiffBytes)
				   {
					   abortScan = true;
					   return;
				   }
				   scanner.Feed(data, len);
			   },
			   &m_stop);
	scanner.Flush();

	if (abortScan.load())
		Log(L"  diff output truncated at 200 MB");

	ScanRepoConfig(repo, dir);

	if (scanner.Hits() > 0)
		Log(FormatW(L"  %zu findings", scanner.Hits()));

	if (!m_keepClones)
		RemoveTree(dir);
	return true;
}

bool Engine::ScanRepoConfig(const RepoInfo& repo, const std::wstring& dir)
{
	std::vector<std::pair<std::wstring, std::string>> sources;
	sources.emplace_back(L".git/config", ReadFileUtf8(JoinPath(JoinPath(dir, L".git"), L"config")));
	sources.emplace_back(L".git-credentials", ReadFileUtf8(JoinPath(dir, L".git-credentials")));
	sources.emplace_back(L".netrc", ReadFileUtf8(JoinPath(dir, L".netrc")));

	static const std::regex credRe(R"(https://[^:\s/]+:[^@\s/]+@[A-Za-z0-9.\-]+)",
								   std::regex::ECMAScript | std::regex::optimize);

	bool any = false;
	for (const auto& source : sources)
	{
		if (source.second.empty())
			continue;
		std::smatch match;
		std::string::const_iterator begin = source.second.cbegin();
		while (std::regex_search(begin, source.second.cend(), match, credRe))
		{
			Finding f;
			f.repo = repo.fullName;
			f.repoUrl = repo.htmlUrl;
			f.rule = L"git-config-credential";
			f.severity = L"HIGH";
			f.secret = match[0].str();
			f.preview = Redact(f.secret);
			f.file = source.first;
			f.date = ToWide(IsoNowUtc());
			f.detail = L"embedded in repository config";
			AddFinding(f);
			any = true;
			begin = match[0].second;
			if (begin == source.second.cend())
				break;
		}
	}
	return any;
}

void Engine::ValidateTokens()
{
	std::set<std::string> unique;
	for (const Finding& f : m_findings)
	{
		if (f.rule == L"github-pat-classic" || f.rule == L"github-pat-finegrained" || f.rule == L"github-token")
			unique.insert(f.secret);
	}
	if (unique.empty())
		return;

	Log(FormatW(L"Validating %zu GitHub token(s)...", unique.size()));

	int done = 0;
	for (const std::string& token : unique)
	{
		if (m_stop || done >= kMaxValidations)
			break;
		++done;

		HeaderList headers = ApiHeaders(ToWide(token));
		HttpResponse response;
		std::wstring httpError;
		std::wstring validity = L"UNKNOWN";
		std::wstring detail;

		if (HttpGet(L"https://api.github.com/user", headers, response, &httpError, 20000))
		{
			if (response.status == 200)
			{
				json::Value root;
				if (json::Parse(response.body, root, nullptr))
					detail = L"login=" + ToWide(root.GetString("login"));
				std::wstring scopes = response.Header(L"x-oauth-scopes");
				if (!scopes.empty())
					detail += L" scopes=" + scopes;
				validity = L"VALID";
			}
			else if (response.status == 401)
			{
				validity = L"INVALID";
			}
			else
			{
				detail = FormatW(L"HTTP %lu", response.status);
			}
		}
		else
		{
			detail = httpError;
		}

		for (Finding& f : m_findings)
		{
			if (f.secret == token)
			{
				f.validity = validity;
				f.detail = detail;
			}
		}
		Log(FormatW(L"  %s -> %s", ToWide(Redact(token)).c_str(), validity.c_str()));
	}
}

bool Engine::ExportCsv(const std::wstring& path, const std::vector<Finding>& findings, std::wstring* error)
{
	std::string out = "severity,rule,repo,repo_url,secret,commit,author,email,date,file,line,validity,detail\r\n";
	for (const Finding& f : findings)
	{
		out += CsvEscape(ToUtf8(f.severity)) + ",";
		out += CsvEscape(ToUtf8(f.rule)) + ",";
		out += CsvEscape(ToUtf8(f.repo)) + ",";
		out += CsvEscape(ToUtf8(f.repoUrl)) + ",";
		out += CsvEscape(f.secret) + ",";
		out += CsvEscape(ToUtf8(f.commit)) + ",";
		out += CsvEscape(ToUtf8(f.author)) + ",";
		out += CsvEscape(ToUtf8(f.email)) + ",";
		out += CsvEscape(ToUtf8(f.date)) + ",";
		out += CsvEscape(ToUtf8(f.file)) + ",";
		out += std::to_string(f.line) + ",";
		out += CsvEscape(ToUtf8(f.validity)) + ",";
		out += CsvEscape(ToUtf8(f.detail)) + "\r\n";
	}
	if (!WriteFileUtf8(path, out))
	{
		if (error)
			*error = L"Cannot write " + path;
		return false;
	}
	return true;
}

bool Engine::ExportJson(const std::wstring& path, const std::vector<Finding>& findings,
						const std::vector<RepoInfo>& repos, std::wstring* error)
{
	std::string out = "{\r\n  \"generated\": \"" + JsonEscape(IsoNowUtc()) + "\",\r\n";
	out += "  \"repositories\": [\r\n";
	for (size_t i = 0; i < repos.size(); ++i)
	{
		const RepoInfo& r = repos[i];
		out += "    {\"name\": \"" + JsonEscape(ToUtf8(r.fullName)) + "\", \"url\": \"" + JsonEscape(ToUtf8(r.htmlUrl)) +
			   "\", \"created\": \"" + JsonEscape(ToUtf8(r.createdAt)) + "\", \"commits\": " + std::to_string(r.commits) +
			   ", \"skipped\": " + (r.skipped ? "true" : "false") + ", \"reason\": \"" + JsonEscape(ToUtf8(r.skipReason)) + "\"}";
		out += (i + 1 < repos.size()) ? ",\r\n" : "\r\n";
	}
	out += "  ],\r\n  \"findings\": [\r\n";
	for (size_t i = 0; i < findings.size(); ++i)
	{
		const Finding& f = findings[i];
		out += "    {\"severity\": \"" + JsonEscape(ToUtf8(f.severity)) + "\", \"rule\": \"" + JsonEscape(ToUtf8(f.rule)) +
			   "\", \"repo\": \"" + JsonEscape(ToUtf8(f.repo)) + "\", \"repo_url\": \"" + JsonEscape(ToUtf8(f.repoUrl)) +
			   "\", \"secret\": \"" + JsonEscape(f.secret) + "\", \"commit\": \"" + JsonEscape(ToUtf8(f.commit)) +
			   "\", \"author\": \"" + JsonEscape(ToUtf8(f.author)) + "\", \"email\": \"" + JsonEscape(ToUtf8(f.email)) +
			   "\", \"date\": \"" + JsonEscape(ToUtf8(f.date)) + "\", \"file\": \"" + JsonEscape(ToUtf8(f.file)) +
			   "\", \"line\": " + std::to_string(f.line) + ", \"validity\": \"" + JsonEscape(ToUtf8(f.validity)) +
			   "\", \"detail\": \"" + JsonEscape(ToUtf8(f.detail)) + "\"}";
		out += (i + 1 < findings.size()) ? ",\r\n" : "\r\n";
	}
	out += "  ]\r\n}\r\n";
	if (!WriteFileUtf8(path, out))
	{
		if (error)
			*error = L"Cannot write " + path;
		return false;
	}
	return true;
}

} // namespace gs
