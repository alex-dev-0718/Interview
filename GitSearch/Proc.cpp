#include "pch.h"
#include "Proc.h"

#include <vector>

namespace gs {

namespace {

void DrainPipe(HANDLE pipe, std::string& sink, const ChunkFn& onData)
{
	for (;;)
	{
		DWORD available = 0;
		if (!::PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr))
			return;
		if (available == 0)
			return;
		char buffer[8192];
		DWORD read = 0;
		DWORD want = available < sizeof(buffer) ? available : (DWORD)sizeof(buffer);
		if (!::ReadFile(pipe, buffer, want, &read, nullptr) || read == 0)
			return;
		if (onData)
			onData(buffer, read);
		else
			sink.append(buffer, read);
	}
}

} // namespace

bool RunProcess(const std::wstring& commandLine, const std::wstring& workDir, DWORD timeoutMs,
				ProcResult& result, const ChunkFn& onStdout, const std::atomic<bool>* stop)
{
	SECURITY_ATTRIBUTES sa = {};
	sa.nLength = sizeof(sa);
	sa.bInheritHandle = TRUE;

	HANDLE outRead = nullptr, outWrite = nullptr, errRead = nullptr, errWrite = nullptr;
	if (!::CreatePipe(&outRead, &outWrite, &sa, 0))
		return false;
	if (!::CreatePipe(&errRead, &errWrite, &sa, 0))
	{
		::CloseHandle(outRead);
		::CloseHandle(outWrite);
		return false;
	}
	::SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
	::SetHandleInformation(errRead, HANDLE_FLAG_INHERIT, 0);

	STARTUPINFOW si = {};
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
	si.wShowWindow = SW_HIDE;
	si.hStdOutput = outWrite;
	si.hStdError = errWrite;
	si.hStdInput = nullptr;

	PROCESS_INFORMATION pi = {};
	std::wstring mutableCmd = commandLine;
	std::vector<wchar_t> cmdBuf(mutableCmd.begin(), mutableCmd.end());
	cmdBuf.push_back(L'\0');

	BOOL ok = ::CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
							   nullptr, workDir.empty() ? nullptr : workDir.c_str(), &si, &pi);
	::CloseHandle(outWrite);
	::CloseHandle(errWrite);

	if (!ok)
	{
		::CloseHandle(outRead);
		::CloseHandle(errRead);
		return false;
	}
	result.started = true;

	const ULONGLONG start = ::GetTickCount64();
	bool killed = false;

	for (;;)
	{
		DrainPipe(outRead, result.out, onStdout);
		DrainPipe(errRead, result.err, nullptr);

		DWORD wait = ::WaitForSingleObject(pi.hProcess, 40);
		if (wait == WAIT_OBJECT_0)
		{
			DrainPipe(outRead, result.out, onStdout);
			DrainPipe(errRead, result.err, nullptr);
			break;
		}

		if (stop && stop->load())
		{
			::TerminateProcess(pi.hProcess, 0xE0000001);
			killed = true;
			::WaitForSingleObject(pi.hProcess, 5000);
			DrainPipe(outRead, result.out, onStdout);
			DrainPipe(errRead, result.err, nullptr);
			break;
		}

		if (timeoutMs != INFINITE && ::GetTickCount64() - start > timeoutMs)
		{
			::TerminateProcess(pi.hProcess, 0xE0000002);
			result.timedOut = true;
			killed = true;
			::WaitForSingleObject(pi.hProcess, 5000);
			DrainPipe(outRead, result.out, onStdout);
			DrainPipe(errRead, result.err, nullptr);
			break;
		}
	}

	DWORD code = (DWORD)-1;
	::GetExitCodeProcess(pi.hProcess, &code);
	result.exitCode = code;
	if (killed && result.exitCode == 0xE0000001)
		result.exitCode = 0xE0000001;

	::CloseHandle(pi.hThread);
	::CloseHandle(pi.hProcess);
	::CloseHandle(outRead);
	::CloseHandle(errRead);
	return true;
}

} // namespace gs
