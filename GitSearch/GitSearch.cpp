
// GitSearch.cpp : Defines the class behaviors for the application.
//

#include "pch.h"
#include "framework.h"
#include "GitSearch.h"
#include "GitSearchDlg.h"
#include "Core.h"
#include "Engine.h"
#include "Secrets.h"

#include <shlobj.h>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

// ---------------------------------------------------------------- CLI mode

namespace {

void AttachConsoleOutput()
{
	HANDLE out = ::GetStdHandle(STD_OUTPUT_HANDLE);
	const DWORD type = (out != nullptr && out != INVALID_HANDLE_VALUE) ? ::GetFileType(out) : FILE_TYPE_UNKNOWN;
	if (type == FILE_TYPE_DISK || type == FILE_TYPE_PIPE)
		return; // stdout is redirected, keep the inherited handle

	if (!::AttachConsole(ATTACH_PARENT_PROCESS))
		::AllocConsole();
	::SetConsoleOutputCP(CP_UTF8);
	FILE* f = nullptr;
	freopen_s(&f, "CONOUT$", "w", stdout);
	freopen_s(&f, "CONOUT$", "w", stderr);
}

void Print(const std::wstring& text)
{
	std::string utf8 = gs::ToUtf8(text) + "\n";
	fwrite(utf8.data(), 1, utf8.size(), stdout);
	fflush(stdout);
}

std::wstring DefaultOutputDir()
{
	wchar_t docs[MAX_PATH] = {};
	if (FAILED(::SHGetFolderPathW(nullptr, CSIDL_MYDOCUMENTS, nullptr, 0, docs)) || docs[0] == 0)
	{
		docs[0] = 0;
		::GetTempPathW(MAX_PATH, docs);
	}
	std::wstring base = docs;
	while (!base.empty() && (base.back() == L'\\' || base.back() == L'/'))
		base.pop_back();
	SYSTEMTIME st;
	::GetLocalTime(&st);
	return gs::FormatW(L"%s\\GitSearch\\scan-%04d%02d%02d-%02d%02d%02d", base.c_str(),
					   st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
}

void PrintUsage()
{
	Print(L"GitSearch - searches the newest GitHub repositories, extracts their commit");
	Print(L"history and reports leaked credentials / personal access tokens.");
	Print(L"");
	Print(L"Usage: GitSearch.exe --cli [options]");
	Print(L"");
	Print(L"  --query <q>      GitHub search query (default: pushed:>=<date> archived:false)");
	Print(L"  --max <n>        number of repositories to scan (default 100)");
	Print(L"  --days <n>       only repositories created in the last n days (default 7)");
	Print(L"  --token <pat>    GitHub token for search + token validation (optional)");
	Print(L"  --out <dir>      output folder (default: Documents\\GitSearch\\scan-<time>)");
	Print(L"  --max-size <mb>  skip repositories larger than this (default 60)");
	Print(L"  --shallow        shallow clone (--depth) instead of full history");
	Print(L"  --depth <n>      depth used with --shallow (default 1)");
	Print(L"  --keep           keep cloned repositories on disk");
	Print(L"  --no-validate    do not verify GitHub tokens against the API");
	Print(L"  --selftest       run the detection rules against a built-in sample and exit");
	Print(L"  --help           show this help");
	Print(L"");
	Print(L"Without --cli the graphical interface is started.");
}

int RunSelfTest()
{
	AttachConsoleOutput();

	static const char kSample[] =
		"\x01" "0123456789abcdef0123456789abcdef01234567\x1f" "Alice\x1f" "alice@example.com\x1f"
		"2026-12-01 10:00:00 +0000\x1e"
		"diff --git a/.env b/.env\n"
		"--- a/.env\n"
		"+++ b/.env\n"
		"@@ -0,0 +1,8 @@\n"
		"+GITHUB_TOKEN=ghp_R7tK2mQ9xLpZ4vNbYc8WdHs3JfG6TaEu0Bk1\n"
		"+FINE=github_pat_11ZQXW7VK2mQ9xLpZ4vNbYc8WdHs3JfG6TaEu0Bk1R7tK2mQ9xLpZ4vNbYc8WdHs3JfG6TaEu0Bk1\n"
		"+AWS=AKIAZ7Q2XWPLMNBVCXZ9\n"
		"+AWS_SECRET_ACCESS_KEY=wJalrXUtnFEMI/K7MDENG/bPxRfiCYzQ7vNbYc8WdHs3Jf\n"
		"+URL=https://bob:hunter2@github.com/bob/repo.git\n"
		"+SLACK=xoxb-2468013579-R7tK2mQ9xLpZ4vNbYc8WdHs3\n"
		"+NPM=npm_aB3dE5fG7hI9jK1lM3nO5pQ7rS9tU1vW3xY5\n"
		"+PLACEHOLDER=ghp_xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n";

	gs::RepoInfo repo;
	repo.fullName = L"selftest/sample";
	repo.htmlUrl = L"https://github.com/selftest/sample";

	int hits = 0;
	gs::SecretScanner scanner([&](const gs::Finding& f) {
		++hits;
		Print(gs::FormatW(L"HIT\t%s\t%s\t%s:%d\t%s", f.severity.c_str(), f.rule.c_str(), f.file.c_str(),
						  f.line, gs::ToWide(f.secret).c_str()));
	});
	scanner.SetRepo(repo);
	scanner.Feed(kSample, sizeof(kSample) - 1);
	scanner.Flush();

	Print(gs::FormatW(L"%d hit(s) from the built-in sample.", hits));
	return hits >= 7 ? 0 : 1;
}

int RunCli()
{
	gs::ScanOptions opt;
	opt.outDir = DefaultOutputDir();
	opt.maxRepos = 100;
	opt.daysBack = 7;

	for (int i = 2; i < __argc; ++i)
	{
		std::wstring arg = __targv[i];
		const bool hasValue = (i + 1) < __argc;

		if (arg == L"--help" || arg == L"-h" || arg == L"/?")
		{
			PrintUsage();
			return 0;
		}
		else if (arg == L"--selftest")
		{
			return RunSelfTest();
		}
		else if (arg == L"--token" && hasValue) opt.token = __targv[++i];
		else if (arg == L"--query" && hasValue) opt.query = __targv[++i];
		else if (arg == L"--out" && hasValue) opt.outDir = __targv[++i];
		else if (arg == L"--max" && hasValue) opt.maxRepos = _wtoi(__targv[++i]);
		else if (arg == L"--days" && hasValue) opt.daysBack = _wtoi(__targv[++i]);
		else if (arg == L"--max-size" && hasValue) opt.maxSizeMb = _wtoi(__targv[++i]);
		else if (arg == L"--depth" && hasValue) opt.depth = _wtoi(__targv[++i]);
		else if (arg == L"--shallow") opt.shallow = true;
		else if (arg == L"--keep") opt.keepClones = true;
		else if (arg == L"--no-validate") opt.validate = false;
		else Print(L"Unknown option: " + arg);
	}

	if (opt.maxRepos <= 0)
		opt.maxRepos = 100;
	if (opt.daysBack <= 0)
		opt.daysBack = 7;

	Print(L"Output folder: " + opt.outDir);

	// The engine already logs "[i/n] repo" lines, so progress messages are skipped here.
	gs::Engine engine(
		[](const std::wstring& text) { Print(text); },
		[](int, int, const std::wstring&) {},
		[](const gs::Finding& f)
		{
			Print(gs::FormatW(L"FINDING\t%s\t%s\t%s\t%s:%d\t%s\t%s", f.severity.c_str(), f.rule.c_str(),
							  f.repo.c_str(), f.file.c_str(), f.line, gs::ToWide(f.secret).c_str(),
							  f.validity.c_str()));
		});

	std::wstring error;
	const bool ok = engine.Run(opt, &error);
	if (!ok)
	{
		Print(L"FAILED: " + error);
		return 1;
	}

	const std::wstring csv = opt.outDir + L"\\findings.csv";
	const std::wstring json = opt.outDir + L"\\findings.json";
	std::wstring exportError;
	if (!gs::Engine::ExportCsv(csv, engine.Findings(), &exportError))
		Print(L"CSV export failed: " + exportError);
	if (!gs::Engine::ExportJson(json, engine.Findings(), engine.Repos(), &exportError))
		Print(L"JSON export failed: " + exportError);

	Print(gs::FormatW(L"Done. %zu finding(s) in %zu repositories.", engine.Findings().size(),
					  engine.Repos().size()));
	Print(L"CSV : " + csv);
	Print(L"JSON: " + json);
	return 0;
}

} // namespace


// CGitSearchApp

BEGIN_MESSAGE_MAP(CGitSearchApp, CWinApp)
	ON_COMMAND(ID_HELP, &CWinApp::OnHelp)
END_MESSAGE_MAP()


// CGitSearchApp construction

CGitSearchApp::CGitSearchApp()
{
	// support Restart Manager
	m_dwRestartManagerSupportFlags = AFX_RESTART_MANAGER_SUPPORT_RESTART;

	// TODO: add construction code here,
	// Place all significant initialization in InitInstance
}


// The one and only CGitSearchApp object

CGitSearchApp theApp;


// CGitSearchApp initialization

BOOL CGitSearchApp::InitInstance()
{
	if (__argc > 1 && CString(__targv[1]).CompareNoCase(_T("--cli")) == 0)
	{
		RunCli();
		return FALSE;
	}

	// InitCommonControlsEx() is required on Windows XP if an application
	// manifest specifies use of ComCtl32.dll version 6 or later to enable
	// visual styles.  Otherwise, any window creation will fail.
	INITCOMMONCONTROLSEX InitCtrls;
	InitCtrls.dwSize = sizeof(InitCtrls);
	// Set this to include all the common control classes you want to use
	// in your application.
	InitCtrls.dwICC = ICC_WIN95_CLASSES;
	InitCommonControlsEx(&InitCtrls);

	CWinApp::InitInstance();


	AfxEnableControlContainer();

	// Create the shell manager, in case the dialog contains
	// any shell tree view or shell list view controls.
	CShellManager *pShellManager = new CShellManager;

	// Activate "Windows Native" visual manager for enabling themes in MFC controls
	CMFCVisualManager::SetDefaultManager(RUNTIME_CLASS(CMFCVisualManagerWindows));

	// Standard initialization
	// If you are not using these features and wish to reduce the size
	// of your final executable, you should remove from the following
	// the specific initialization routines you do not need
	// Change the registry key under which our settings are stored
	// TODO: You should modify this string to be something appropriate
	// such as the name of your company or organization
	SetRegistryKey(_T("Local AppWizard-Generated Applications"));

	CGitSearchDlg dlg;
	m_pMainWnd = &dlg;
	INT_PTR nResponse = dlg.DoModal();
	if (nResponse == IDOK)
	{
		// TODO: Place code here to handle when the dialog is
		//  dismissed with OK
	}
	else if (nResponse == IDCANCEL)
	{
		// TODO: Place code here to handle when the dialog is
		//  dismissed with Cancel
	}
	else if (nResponse == -1)
	{
		TRACE(traceAppMsg, 0, "Warning: dialog creation failed, so application is terminating unexpectedly.\n");
		TRACE(traceAppMsg, 0, "Warning: if you are using MFC controls on the dialog, you cannot #define _AFX_NO_MFC_CONTROLS_IN_DIALOGS.\n");
	}

	// Delete the shell manager created above.
	if (pShellManager != nullptr)
	{
		delete pShellManager;
	}

#if !defined(_AFXDLL) && !defined(_AFX_NO_MFC_CONTROLS_IN_DIALOGS)
	ControlBarCleanUp();
#endif

	// Since the dialog has been closed, return FALSE so that we exit the
	//  application, rather than start the application's message pump.
	return FALSE;
}

