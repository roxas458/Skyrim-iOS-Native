# Native Skyrim Runtime Integration — 0.2.0

The 0.1.0 run 48256481946 succeeded: 35/36 source units compiled for iPhone OS, and the standalone UIKit surface IPA linked. It was not executed on a device.

0.2.0 replaces the surface probe as the default CI artifact with an explicitly synthetic full host link. It uses MacBeth's actual CPU ABI, dispatcher, import tables, Win32 implementations, guest heap, native DirectSound PCM mixer, D3D9 COM and original direct Metal renderer. The camera module selects iOS vm_read_overwrite instead of the unavailable desktop mach_vm_read_overwrite API. The inventory gate now requires all selected units to compile.

The device probe checks native guest dispatch, Win32 process ID/last-error, guest allocation and PCM output, then issues 60 real D3D9 Clear/Present pairs and requires 60 completed Metal submissions with drawables. No gameplay, shader-intensive scene, or audible device output is implied. The fixture table is authored test code, not recompiled TESV.exe. The in-tree renderer is used instead of the desktop mtld3d binary; frame generation is off. Optional external codecs and interpreter are not linked. Build/physical-device results must be checked before declaring success. The original game is not loaded by the fixture. The app ID differs from the earlier surface probe and iOS 18 is the baseline. Original GPL and upstream notices remain unchanged.


# 0.3.0 — Native Engine Recompilation

The 0.2.0 workflow 48257166067 completed successfully; physical-device execution remains unverified. In 0.3.0 the manually written dispatch entry is removed and replaced with C and the table emitted by the existing MacBeth P-code translator. CI executes 1024 arithmetic/stack trials on macOS ARM64, and the same generated fixture is linked into the real iPhone host. The fixture P-code is authored, not Ghidra-exported. It is not a full x86 differential or game test.

Use the read-only review on Windows (Python 3.11+):

```bat
py -3 ios/recompile_engine.py review --exe C:\SkyrimImport\TESV.exe
```

The report contains identity/format, known protection indicators, and explicit blockers. Absence of known indicators does not establish authorization, exact-build compatibility or authentication. A known wrapped or unsupported input stops generation. Do not send the executable or game-derived outputs. An independently reviewed authorized compatible file can be analyzed locally on a trusted POSIX Ghidra host using the generate subcommand, with an independently reviewed expected SHA-256, fresh output outside both trees and the installed analyzeHeadless path. No installer or protection-removal step is included. This is generic Ghidra analysis and C emission, not full coverage validation; the full MacBeth analysis audit (including CRT edge review), private native game compilation, compatible authentication, codecs, and device execution remain pending. Generated game code is not an input to public CI and no game IPA is published.


# 0.3.1 — Original Engine Compatibility Validation

Run 48257768717 passed the 1024 native ARM64 translation tests, but failed before iOS linking: the diagnostic print tried to express temporary generated source paths relative to the repository. This is corrected without moving the generated sources inside Git.

The local review now validates bounded PE sections and data directories, inventories static import DLL names, and reads VS_FIXEDFILEINFO version metadata. A match with the 1.9.32.0 fixed numeric version is only a family check against the upstream Skyrim 1.9.32.0.8 target, not proof of exact binary identity. Missing/mismatching/malformed metadata, non-executable entry sections and detected unsupported Steam authentication imports block generation. Detection is not exhaustive; absence of an indicator is not proof of authorization or compatibility. The existing known protected-section rejection is retained. The reported original .bind executable remains blocked, regardless of version. No original executable or derived source is uploaded, no auth result is synthesized, and the PE parser never executes the input.

The public workflow tests independently authored synthetic metadata and generated synthetic arithmetic, then links the full host probe. Device execution and the original game remain unverified. A compatible authorized authentication route and exact executable/build identity are required before proceeding to real game generation.


# 0.4.0 — Native iOS Gameplay Environment

The 0.3.1 workflow 48286905795 completed successfully. 0.4.0 adds a UIKit data import interface, local Documents/Skyrim/Data staging, base resource presence checks and DLC-master inventory. A user selects their own Data folder; copying checks storage, rejects symlinks/special files, stages before moving, and refuses to replace an existing Data directory. It does not import TESV.exe or validate content authenticity. Files sharing is enabled for local resource management. Save and INI directories under Documents/UserDocuments/My Games/Skyrim are mapped via existing MacBeth environment variables.

Two virtual sticks and basic buttons feed the actual XInput shim; physical extended gamepads take precedence. The overlay clears input when inactive. The synthetic runtime test now checks the actual path mapper and writes/reads/removes an isolated marker in the saves directory, then polls XInput during 360 D3D9/Metal frames; color changes respond to left-stick horizontal, right-stick vertical, and button input. These are not gameplay, real saves, or proof of full controls compatibility. Test memory uses the existing 4 MiB per-frame upload ring; no production memory improvement is claimed. No game executable is launched, no original code is generated or distributed, and the original .bind executable/authentication blocker remains. Build and device results remain to be verified.


# 0.5.0 — Native Audio & Engine Integration

The 0.4.0 workflow 48287936814 completed successfully; physical iPhone execution was not established. The new build selects a strict iOS audio clock and a native AVAudioSession/AVAudioEngine source node. The real render callback measures total and non-silent stereo frames using atomic counters. The app forwards foreground/background state to the media adapter. Session interruptions and route changes are handled, including pausing when headphones are removed. A failed master-voice start, unsupported format, or failed buffer submission is no longer silently reported as success on the strict iOS path. PCM buffer sizes are bounded and queue arithmetic is checked.

The public probe creates the real XAudio2 COM engine and mastering/source voices, submits a quiet half-second synthetic stereo tone, waits for actual callback consumption and nonzero frames, then releases the voices and stops output. Native macOS ARM64 regression tests exercise the same queue and strict clock without hardware. The test does not verify audible sound or device routing; these require a physical iPhone. The earlier DirectSound mixer test is retained. The xWMA/ADPCM FFmpeg decoder, Vorbis, Bink assets and full game audio compatibility are not enabled/validated by this update; unsupported compressed XAudio2 formats return an error rather than fake playback. No original Skyrim data or generated game code is shipped. The original executable/authentication blocker is unchanged.


# 0.6.0 — Original Game Boot preparation

The 0.5.0 run 48290047680 passed compilation/link and ARM64 mixer regression. This release adds a strictly synthetic boot path to the existing host: a compile-time independent PE32 image containing the already tested arithmetic fixture and one kernel32 import. The existing byte mapper and import binder map this image into guest memory; the runtime checks the mapped sentinel, calls the bound IAT thunk and dispatches the generated native entry. This path cannot accept an external executable. It is not a hardened untrusted executable loader or an original game boot. Stages are persisted atomically in Documents/BootDiagnostics.json, including the last attempted stage and the final diagnostic result.

On Windows, optionally review your own authorized installed copy (never execute an unknown download):

```bat
py -3 ios/recompile_engine.py review --exe C:\SkyrimTest\TESV.exe
py -3 ios/boot_preflight.py --exe C:\SkyrimTest\TESV.exe --data C:\SkyrimImport\Data
```

The optional resource preflight checks presence and minimal TES4/BSA headers for a subset of base assets and DLC masters; it is not content verification or full archive validation. Exact original build identity, compatible authorized authentication and actual game linking remain explicit blockers even when static metadata passes. No original executable or derived sources are included in CI or the IPA. Device boot diagnostics and original game gameplay remain unverified.


# 0.6.1 — Original Engine Validation

0.6.0 workflow 48291456490 completed successfully. The Windows preflight now inventories the imported game-local Bink, D3DX, X3DAudio and Steam libraries, checks PE32/x86 and the DLL header flag, records available fixed version metadata and SHA-256, and distinguishes missing and invalid files. It does not load any library or assert that all exports are supported.

```bat
py -3 ios/boot_preflight.py --exe C:\SkyrimImport\TESV.exe --data C:\SkyrimImport\Data
```

An optional `--reference` points to a separate original installation verified through its legitimate distributor; it compares file bytes without executing or changing either copy. A match is not a publisher signature or an iOS authentication result. Never use an unknown downloaded EXE/DLL as a trusted reference. The tool does not approve generation, bypass authentication, or link original game code. Current public IPA remains a synthetic runtime probe; no original game was run on an iPhone. The native authentication and original-link blockers remain explicit even when all local metadata checks succeed.


# 0.7.0 — Native Engine Recompilation preparation

Adds an emitter inventory audit (entry presence, address ordering and uniqueness, symbol/address pairing, skipped functions, fallback stubs, source hashes). Private generation, if separately authorized and accepted by the existing input gate, records this audit. Static inventory success is not behavioral verification. The existing game generation gate is unchanged.

CI emits three independent P-code functions for addition, memory XOR and multiplication, then compiles and executes 6144 synthetic ARM64 trials with address dispatch, stack checks and memory sentinels. These are authored arithmetic tests, not an original x86 differential or game execution. No new game binary, game-derived source or authentication replacement is included. Original TESV.exe generation remains blocked when ordinary Steam authentication has not been validated. The public IPA is still a probe.


## Temporary Intel CI fallback

Push builds use macos-15-intel while ARM64 runner capacity is limited. Manual dispatch offers macos-15 for native ARM64 execution. Intel runs execute regression binaries on x86_64 and separately cross-link ARM64 test binaries without executing them. The iPhone SDK target, final IPA ARM64 and iOS platform verification remain unchanged. Architecture evidence is recorded in architecture.log. This is not device or ARM64 behavioral verification when the host is Intel.


# 0.7.1 — Native Game Linking preparation

The 0.7.0 Intel build 48306704755 completed successfully. The three-entry independent synthetic translation suite is now linked into the actual iPhone Runtime probe, instead of only the standalone test. The synthetic PE image contains corresponding authored x86 instruction sequences at the three entry addresses. The actual MacBeth dispatcher (rt_dispatch.c) is used by the macOS host regression suite as well. iOS device probe checks dispatch inventory, guest-stack restoration, memory XOR and multiplication through host_run_guest, including adjacent memory sentinels. New diagnostic result codes: 20 missing or unexpected entry; 21 memory operation; 22 multiplication. The link gate checks all three generated symbols and dispatch inventory symbols in the iPhone Mach-O.

The Intel runner remains the default; ARM64 test binaries are cross-linked, not executed on Intel. The IPA still contains independent synthetic code only. Original game linking requires approved original engine translation, verified exact build, supported authentication and the remaining native dependencies. No authentication bypass or public game assets have been added. Device execution is not established by CI.


## Private original translation — separate from game launch

The original local Steam-authentication blocker is retained in all reports.
Static C generation is not execution or authentication: it is now available
only when input metadata passes, required DLL headers pass, the supplied hash
matches, and all required local binaries are byte-identical to a separate
original installation verified via its legitimate distributor. Packed inputs,
mismatched references and modified executables remain rejected. The script
does not determine the publisher authenticity of a user-supplied reference.

Install Ghidra from its official distribution with its required JDK.
Windows supports the installed support/analyzeHeadless.bat, and POSIX supports
support/analyzeHeadless. Run `py -3 ios/recompile_engine.py generate --help`.
Supply the actual separately verified original installation folder with
`--reference` and an unused private output directory outside both game
folders and the repository. Do not upload the EXE, DLLs, P-code, or C output.
Only the aggregate translation inventory is relevant to subsequent discussion.

No playable game target or authentication substitute is enabled. Any
successful static output still has game_build_ready=false; linking and
ordinary supported authentication are independent prerequisites.

## 0.7.2 — Automated native engine compilation preparation

Run from Windows CMD after updating the repository:

```bat
wsl bash /mnt/c/Skyrim-iOS-Native/ios/compile_arm64_wsl.sh
```

The wrapper defaults to /mnt/c/SkyrimNativeRecompiled/generated_simd and
/mnt/c/SkyrimImport/TESV.exe. It installs the Ubuntu ARM64 Linux cross
compiler only when required. An optional third positional argument changes
the output location. The default is $HOME/skyrim-native-arm64-linux.
Set SKYRIM_JOBS=1 for low-memory systems (default 2). Existing valid
objects are reused by source hash and toolchain/header configuration.
Local logs may contain derived code; share only the aggregate
compile-report.json, not objects, generated code or raw compiler logs.
The compiler uses -O0 for the first compatibility pass. The final object
is a relocatable ARM64 Linux ELF object; it is not an iOS Mach-O,
not an executable, and does not resolve host API imports or implement
authentication. Original code is never supplied to public CI.

## 0.7.3 — Native iOS engine compilation preparation

The private compiler requires macOS with an authorized Xcode installation
and the iPhoneOS SDK. It compiles generated C directly for
arm64-apple-ios18.0, validates each thin Mach-O object's CPU type, file type,
iOS device platform and minimum OS, caches successful objects and packages
them in a static archive. It does not reuse the ARM64 Linux ELF object.
Use a private authorized machine and keep original/derived files outside
the repository and public CI. The default -O1 avoids the size overhead of
the Linux -O0 diagnostic pass. No fast-math is enabled.

Example for a private Mac (replace local paths with your own):

```sh
python3 ios/compile_arm64_ios.py \
  --generated /path/to/generated_simd \
  --exe /path/to/TESV.exe --authorized-inputs \
  --out "$HOME/skyrim-ios-engine" --jobs 2
```

The output is libskyrim-engine-ios.a and a private compile-report.json.
The archive is not an executable or IPA and does not establish runtime
compatibility or authentication. CI uses only independently authored
fixtures, verifies archive membership and cache reuse, then links the
fixture archive into the existing synthetic RuntimeProbe. Do not supply
original game code to the public workflow or the probe. Without access to
an authorized private Mac, the original-engine iOS compilation is blocked;
a successful CI run validates only the synthetic build pipeline.

## 0.7.4 — Native engine linking diagnostic

On the existing Windows/WSL setup, run a read-only aggregate symbol check:

```bat
wsl python3 /mnt/c/Skyrim-iOS-Native/ios/inspect_arm64_linux.py --object /home/whaeyliang/skyrim-native-arm64-linux/engine-arm64-linux.o
```

The Linux object still cannot be linked into an iOS app. On an authorized
private Mac, re-run the 0.7.3 compiler to generate its new archive/source
hash evidence (cached objects can be reused), then run
ios/link_engine_ios.py with --generated, --exe, --authorized-inputs,
--archive, --compile-report and a separate --out directory. The script
checks the compile evidence, force-loads every engine member into a
temporary ARM64 iOS diagnostic dylib with the existing platform host,
requires strict framework resolution and validates every generated guest
symbol plus the original PE entry symbol. The dylib is never executed,
signed, packaged, or retained. Public CI runs this only with independent
synthetic inputs. Reports do not establish guest execution, supported
authentication, original resource loading, or a playable game. The
host uses probe configuration; production boot integration is separate.
Share only aggregate reports, not raw link logs or derived artifacts.

## 0.7.5 — Original game dependency audit

From Windows CMD (local authorized installation):

```bat
py -3 ios/dependency_audit.py --exe C:\SkyrimImport\TESV.exe --data C:\SkyrimImport\Data
```

Reads bounded PE32 regular and delay import tables, including ordinal
imports; compares names against the checked-in non-Steam source
registration tables. Reports missing names, local DLL header states and
base resource headers. A source candidate is not a verified runtime
implementation: conditional compilation, calling conventions, stubs,
COM interfaces and dynamically loaded imports still require testing.
Steam imports are always classified as requiring supported authentication;
no Steam shim is treated as evidence of authentication. No executable or
DLL is executed or modified. The Linux symbol census now lists undefined
native symbol names separately. The iOS build still requires a private
authorized Apple SDK environment and actual original engine compilation.

## 0.8.0 — First Game Boot preparation (not a game boot)

The original Windows static translation and ARM64 Linux object are not
an iPhone build. The new private orchestrator combines the existing
authorized-input/reference check, generated inventory, dependency audit,
resource checks, Apple SDK detection, iOS compilation and strict link
diagnostic in one command. Use --check-only for a Windows preflight.
On a private authorized Mac, omit --check-only; keep the original inputs
and output outside the public repository. Run
`python3 ios/prepare_first_boot.py --help` for parameters.
It produces first-boot-report.json plus the private compilation/link
reports. Successful compile and link do not establish original execution.
The existing probe configuration is not a production game loader.
Supported Steam authentication, production loader, runtime validation
and physical device testing remain blockers. No playable IPA is made,
no original code is uploaded and no authentication is substituted.
Public CI only tests independent fixtures and the readiness logic.

## Private GitHub-hosted macOS environment

The manual workflow .github/workflows/private-macos-sdk.yml runs only in
the private repository roxas458/Skyrim-iOS-Private-Build. Create that
repository separately, copy the workflow, confirm Actions allowance and
billing settings, then manually dispatch it. It is a five-minute capped
SDK smoke test only and never accepts original or generated game inputs.
The public repository cannot execute this job. GitHub-hosted macOS
runners are temporary, not an interactive Mac desktop. Original or
derived game files must not be uploaded unless you have the appropriate
rights and authorization to use them in that environment; a private
repository is not a grant of such rights. No paid resources or
authentication substitutes are configured.
