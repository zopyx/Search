# AI, coding agents and scripting on Linux (parity and limits)

This note records what of the macOS AI / AgentControl / scripting side is
ported to the Linux browser, where it lives, and what is deliberately not
ported. For the consolidated status of AppleScript and the other macOS-only
services, see [`macos-services.md`](macos-services.md).

## 1. Local llama.cpp engine ("Run on this device")

macOS (`Sources/Search/AIEngine.swift`) downloads a signed engine binary from
its feed and pairs it with a pinned model (`Qwen3 1.7B`, GGUF, SHA-256
`b139…1897`, 1 107 409 472 bytes), spawns it on a JSON-lines protocol
(`Engine/search-ai-engine.cpp`) and passes the model on descriptor 3.

Linux ports the same engine source and protocol:

| Part | Linux |
|---|---|
| Engine binary | `Engine/search-ai-engine.cpp`, same pinned llama.cpp `v0.5.0` / `7fe450e…`, built by `./engine.sh linux` (add `--install` to put it in `$XDG_DATA_HOME/search-linux/AI/Engine/1/search-ai-engine`), CPU only |
| Model pin | same URL, size and SHA-256 (`linux/src/ai_engine.c`); downloaded on demand to `$XDG_DATA_HOME/search-linux/AI/Models/<sha>.gguf` through libsoup, checked while arriving, then re-checked on the open descriptor the engine receives before every start |
| Running it | `src/ai_engine.c` spawns the engine with empty environment, stdin/stdout pipes and the model on fd 3, streams pieces to the AI panel (same callbacks as the HTTP client), stops it after 5 idle minutes (`AI_ENGINE_IDLE_SECONDS`, tests can shorten it) |
| Settings | Settings › AI › **Run on this device (llama.cpp)**: switch, state/progress line, Download Model / Remove; `ai-local-engine=true` in `settings.ini` |
| Tests | `tests/test_ai_engine.c` (+ `fake_ai_engine.py`) for the protocol, cancel, engine crash/restart, bad hash, idle stop and removal; `tests/test_ai_engine_http.py` for the download (size/SHA-256, bad hash, HTTP 404); `tests/ui_ai_local_xvfb.sh` for the panel and Settings UI |

Limits (Linux has no counterpart):

- No signed engine feed: the engine is built locally; there is no code
  signature and no App Sandbox check. The model pin is still enforced.
- CPU only (no Metal; llama.cpp GPU backends are optional local builds).
- The engine is not installed by the app; `./engine.sh linux --install` puts
  it in place. A missing engine is reported in Settings › AI before anything
  is downloaded.

## 2. Coding agents in the open browser (`AgentControl`, `agent.sock`)

macOS (`Sources/Search/AgentControl.swift`, `search-mcp`) lets a coding agent
use the open browser after a consent question in the window.

Linux ports the core:

- **Setting**: Settings › Developer › **Let coding agents use Search**
  (`agent-enabled=true`, off by default). There is no Automation permission
  prompt on Linux; switching this on is the grant.
- **Socket**: `$XDG_CONFIG_HOME/search-linux/Agent/agent.sock`, folder 0700,
  socket 0600, same-uid peers only (SO_PEERCRED), never the network.
- **Protocol**: one JSON object per line, same shape as macOS
  `search-mcp` (`{"n":1,"do":"hello","client":"claude-code"}`). Before
  `hello` is answered nothing else is looked at; only one question is up at a
  time, the next waits its turn.
- **Question**: the window shows "<client> wants to use Search" with
  **Allow**, **Don't Allow** and **Let it see my open tabs**; a mouse click
  answers. While allowed the bar shows the agent's pill with **Stop**.
- **Own tabs**: opened at the end of the current space, never selected,
  never saved in the session, never unloaded for sleeping, never shown to the
  scripting API or to another agent. When the session ends (Stop, `bye`,
  disconnect, setting off, idle) its tabs are closed.
- **The person's tabs**: listed and readable only when "Let it see my open
  tabs" was ticked; never navigated or closed. Private tabs are never seen.
- **Ported verbs**: `hello`, `status`, `tabs`, `open`, `go`, `back`,
  `forward`, `close`, `read`, `bye`. Addresses are http/https only, without
  userinfo, never `search://`, `file://` or extensions. `read` uses the same
  page reader as the AI panel (`data/ai-page.js`, isolated world): visible
  text only, no input/textarea values, no hidden or screen-reader-only text.
- **MCP client**: `linux/search-mcp` adds `browser_status`, `list_tabs`,
  `open_tab`, `read_page`, `navigate`, `back`, `forward`, `close_tab` and
  `disconnect` next to the AI tools. `open_tab` waits for the load by
  polling `tabs`.

Not ported (refused with `{"error":{"code":"not_ported",…}}`, never guessed):

- Computer-use verbs: `outline`, `check`, `click`, `type`, `text`, `press`,
  `scroll`, `wait_for`, `shot` (real mouse/key events, element handles,
  secret blackout in screenshots, `run` step runner).
- Code-signature "Always allow" trust store (`AgentTrust`), parent-process
  identity and the "Don't Allow All" answer; Linux has no equivalent signed
  launcher identity.
- Per-request pacing is not enforced (requests are already one at a time per
  connection); multiple agents are supported with a question queue, each in
  its own tabs.
- Spellings/screenshots of passwords and cards in pages: `read` uses the AI
  page reader, which never reads input values at all (a password field's
  value therefore never leaves the page either).

Tests: `tests/test_agent.c` (rules, address validation, consent state
machine, question queue, held requests, async replies, refusals, Stop, idle,
restart) and `tests/ui_agent_xvfb.sh` (consent question in the window,
allow via the test seam, `open_tab` / `read_page` / `list_tabs` through
`search-mcp`, person's tab read-only, agent tab never selected).

## 3. Scripting API (counterpart of `Scripting.swift` / `Search.sdef`)

AppleScript does not exist on Linux. The same read-only model is a JSON
API on a user-only Unix socket:

- **Setting**: Settings › Developer › **Scripting API**
  (`scripting-enabled=true`, off by default — the counterpart of macOS's
  Automation permission).
- **Socket**: `$XDG_CONFIG_HOME/search-linux/Script/script.sock` (folder
  0700, socket 0600, same-uid check).
- **Requests** (`{"n":1,"do":"…"}` per line, `{"n":1,…}` answers):
  `windows` (front window first: `id`, `tabs` of its space without private
  or agent tabs, `current_tab`, `space`, `profile`), `tabs` (optional
  `window`), `profiles`, `current-profile`, `set-current-profile`
  (`{"profile":"Name or id"}` — opens/brings forward that profile's window,
  like File › Profile), `version`.
- **Privacy rules** mirror `Scripting.swift`: private tabs are never listed;
  a window whose tab in front is private reports no current tab, space or
  profile; tab URLs never carry userinfo; agent-owned tabs are never shown.
- **Client**: `linux/search-script` (`windows`, `tabs [--window ID]`,
  `current-tab`, `space`, `profile`, `profiles`, `current-profile`,
  `set-current-profile NAME`, `--json`, `--socket PATH`).

Tests: `tests/test_scripting.c` (protocol, URL cleaning, socket permissions,
multi-request connections, error codes) and `tests/ui_scripting_xvfb.sh`
(real app: socket mode, windows/tabs, private tab hidden and reported as
missing value, switching the profile in front).

The macOS AppleScript automation-permission tests in `Tests/` stay marked
`macos-only` in `linux/tests/TEST_PARITY.tsv`; the Linux counterparts are the
tests named above.
