// Engine.h : search -> clone -> history -> secret scan orchestration.
#pragma once

#include "Core.h"

namespace gs {

class Engine
{
public:
	using LogFn = std::function<void(const std::wstring&)>;
	using ProgressFn = std::function<void(int done, int total, const std::wstring& message)>;
	using FindingFn = std::function<void(const Finding&)>;

	Engine(LogFn log, ProgressFn progress, FindingFn finding);
	~Engine();

	bool Run(const ScanOptions& options, std::wstring* error);
	void Stop() { m_stop = true; }
	bool Stopped() const { return m_stop.load(); }

	const std::vector<Finding>& Findings() const { return m_findings; }
	const std::vector<RepoInfo>& Repos() const { return m_repos; }
	const std::wstring& OutputDir() const { return m_outDir; }

	static bool ExportCsv(const std::wstring& path, const std::vector<Finding>& findings, std::wstring* error);
	static bool ExportJson(const std::wstring& path, const std::vector<Finding>& findings,
						   const std::vector<RepoInfo>& repos, std::wstring* error);

private:
	bool Search(std::wstring* error);
	bool ProcessRepo(RepoInfo& repo, int index, int total);
	bool ScanRepoConfig(const RepoInfo& repo, const std::wstring& dir);
	void ValidateTokens();
	void Log(const std::wstring& text) const { if (m_log) m_log(text); }
	void Progress(int done, int total, const std::wstring& message) const { if (m_progress) m_progress(done, total, message); }
	void AddFinding(const Finding& finding);

	LogFn m_log;
	ProgressFn m_progress;
	FindingFn m_finding;
	std::atomic<bool> m_stop{ false };
	std::vector<Finding> m_findings;
	std::vector<RepoInfo> m_repos;
	std::wstring m_outDir;
	std::wstring m_token;
	std::wstring m_query;
	int m_maxRepos = 100;
	int m_daysBack = 7;
	int m_maxSizeMb = 60;
	bool m_shallow = false;
	bool m_keepClones = false;
	bool m_validate = true;
	int m_depth = 0;
};

} // namespace gs
