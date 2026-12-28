// Proc.h : child process runner with streamed stdout and timeout/stop support.
#pragma once

#include <string>
#include <functional>
#include <atomic>

namespace gs {

struct ProcResult
{
	DWORD exitCode = (DWORD)-1;
	std::string out;
	std::string err;
	bool timedOut = false;
	bool started = false;
};

using ChunkFn = std::function<void(const char* data, size_t len)>;

bool RunProcess(const std::wstring& commandLine, const std::wstring& workDir, DWORD timeoutMs,
				ProcResult& result, const ChunkFn& onStdout, const std::atomic<bool>* stop);

} // namespace gs
