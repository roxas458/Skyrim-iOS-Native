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
