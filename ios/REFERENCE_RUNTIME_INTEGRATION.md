# SKYgame reference integration

Reference: https://github.com/Arefaris/skyrim-ios/tree/207bb638d6d00cc0b32b3b51733abe1130c2b810

The reference reports real gameplay using the same general static x86-to-C-to-ARM64 architecture, with a dedicated UIKit game host and native D3D9/Metal. Its public README describes results on A16 devices; these results do not establish compatibility with this project's iPhone 13 or executable.

## Compatibility boundaries

- The reference build script defaults to a translation cache named translate-d97eb0cc0cee; this project uses the verified local executable SHA-256 d43f3de477ee751caf36c26ee0a20a06225c29c08dfd13c827b537b9ac56cbf2. Do not mix translated functions, executable-derived symbol tables, or prebuilt archives across these inputs.
- The reference upstream/LICENSE identifies an MIT-licensed upstream component. Do not assume the entire reference application or all dependencies are covered by that file; verify permissions and retain notices before importing code.
- Keep existing private compilation artifacts and user data separate from public source. Do not import SteamStub unpacking, substitute Steam authentication, or collect Steam credentials.
- A successful hardware probe is not successful gameplay. Keep launch readiness false until the actual authorized game path has been verified.

## Adapted in this change

- Expand the existing host's console, locale, current-directory and processor-feature query coverage without importing third-party application code.
- Keep the bounded startup policy, check guest buffer bounds, and record the entire static import inventory outside that policy in EngineRuntimeDiagnostics.json.
- Preserve the prior FLS callback and menu resource fixes.
- Use the existing regression-only workflow mode before further device builds where practical.

## Integration direction

The reference separates the full-game host from the hardware probe. A future full-game target needs a compatible authorized executable and matching translation, genuine supported authentication, then verified host entry, file and thread lifecycles, rendering, input and audio. Review each subsystem against the existing implementation rather than importing a mismatched generated runtime. This commit is not a full-game target and makes no claim of a verified launch.
