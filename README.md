# GitSearch

GitSearch finds the newest public GitHub repositories, pulls their full commit history and
reports credentials that were committed to them: GitHub personal access tokens, cloud keys,
private key blocks, database URLs with inline passwords, and generic `secret = "..."` assignments.

It ships as a single native Windows executable with two front ends:

* a graphical MFC dialog (default) with a sortable findings list, live log and CSV/JSON export;
* a `--cli` mode for scripted or headless runs.

## Requirements

* Windows 10/11, x64 or x86.
* `git.exe` on `PATH` (2.30 or newer).
* Outbound HTTPS to `api.github.com` and `github.com`.
* Visual Studio 2026 with the MFC workload to build from source.

## Build

```
msbuild GitSearch.slnx /p:Configuration=Release /p:Platform=x64
```

The binary lands in `Release\GitSearch.exe` (or `x64\Release\`). Debug builds are also supported.

## Usage

Start the GUI by running the executable with no arguments. Enter a search query, pick how many
repositories to scan, optionally paste a GitHub token, adjust the **Output folder** (or use
**Browse...**), then press **Start**. Missing folders in the output path are created
automatically. Findings appear as they are discovered; double-click a row to copy the secret, and
use **Export** to write `findings.csv` / `findings.json` into the output folder.

Headless runs use `--cli`:

```
GitSearch.exe --cli --max 100 --days 7 --out D:\scans\run1
```

| Option | Meaning |
| --- | --- |
| `--query <q>` | GitHub search query (default: repositories pushed in the last `--days` days, not archived) |
| `--max <n>` | number of repositories to scan (default 100) |
| `--days <n>` | only consider repositories created within the last `n` days (default 7) |
| `--token <pat>` | GitHub token, used for search and for validating discovered tokens |
| `--out <dir>` | output folder (default `%USERPROFILE%\Documents\GitSearch\scan-<timestamp>`) |
| `--max-size <mb>` | skip repositories larger than this (default 60) |
| `--shallow` / `--depth <n>` | shallow clone instead of full history |
| `--keep` | keep cloned repositories on disk |
| `--no-validate` | do not verify discovered GitHub tokens against the API |
| `--selftest` | run the detection rules against a built-in sample and exit |
| `--help` | show usage |

Exit code is `0` on success and `1` on a fatal error. Unrecognised options are reported and
ignored rather than aborting the run.

## Output

Each run creates an output folder containing:

* `findings.csv` and `findings.json` — one record per hit with repository, commit, author, date,
  file, line, rule, severity, the matched secret and a masked preview;
* `history\<owner>_<repo>.tsv` — the raw commit history that was scanned.

Progress and error messages go to the console in `--cli` mode and to the log pane in the GUI.

Cloned repositories are deleted after scanning unless `--keep` is given.

## Detection rules

Rules live in `Secrets.cpp` and are matched against the added lines of every commit diff.
Each rule has a severity, a regex, an optional entropy floor and an optional placeholder check
that suppresses documentation values such as `your_token_here` or `xxxxxxxx`.

Covered: GitHub classic and fine-grained PATs, GitHub OAuth/app tokens, AWS access key IDs and
secret keys, Google API keys, Slack tokens and webhooks, Stripe, SendGrid, npm, PyPI, NuGet,
DigitalOcean, OpenAI, Anthropic, Hugging Face, JWT, PEM private key blocks, URLs with inline
credentials, and generic high-entropy secret assignments.

Findings are heuristic. A hit is a candidate, not a proof — always confirm before use.

## Rate limits

Unauthenticated search is limited to 10 requests per minute and 60 per hour, which is enough for
roughly 100 repositories only if the run is paced. Supplying `--token` (or a token in the GUI)
raises the limit to 30 searches per minute and also enables token validation. Cloning itself is
unauthenticated and unaffected.

## Notes

* Diff scanning is capped at 200 MB per repository; larger histories are truncated.
* `GIT_TERMINAL_PROMPT=0` and `GCM_INTERACTIVE=never` are set so a clone never blocks on a prompt.
* Only public repositories are reachable without a token.
