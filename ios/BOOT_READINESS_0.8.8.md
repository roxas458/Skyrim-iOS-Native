# 0.8.8 — Authentication Compatibility & Engine Boot Preparation

## Physical device baseline

The 0.8.7 diagnostic report records 261 non-Steam IAT bindings, two successful read-only system calls, six resource headers, a prepared entry stack, and five unchanged Steam import slots. This is self-reported device preflight evidence, not proof of original game execution. The original entry point has not been called.

Run `python3 ios/validate_entry_resource_report.py EntryResourceDiagnostics.json` offline to validate the preparation report. No credentials or game files are required. The report never authorizes launching. Run `python3 ios/validate_entry_resource_report.py --self-test` for regression tests.

## Authentication compatibility

The existing host bridge targets the desktop Steam API library and running Steam client. Valve documents the client dependency of SteamAPI_Init and the publisher-scoped ownership verification options:

- https://partner.steamgames.com/doc/api/steam_api
- https://partner.steamgames.com/doc/features/auth
- https://partner.steamgames.com/doc/store/application/platforms

No supported iOS provider for the exact imported Skyrim executable has been established. A Steam mobile login or a successful generic account login is not equivalent to the game's Steamworks session. Preserve the selected build's protection and require an authorized platform-compatible integration or a legitimately supplied compatible build from the rights holder. Do not manufacture success responses, patch ownership checks, or substitute a diagnostic report for authentication.

## First real boot milestone

The original entry invocation remains disabled. Before a private game boot attempt, establish the supported authentication path and verify its actual runtime operation, then test the required runtime APIs and original entry execution with crash diagnostics. Six file headers and two read-only API calls are not complete runtime compatibility. The 0.8.8 changes are offline preflight tooling and a compatibility audit, not a new game IPA. Do not spend another macOS build solely to change the diagnostic version number.
