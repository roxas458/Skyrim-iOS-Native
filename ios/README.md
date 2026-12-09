# iOS engine foundation 0.1.0

This is a GPLv3 derivative of MacBeth, not a working Skyrim iOS release. The original source history and license remain in the repository. The native Metal renderer now uses a platform-aware display-sync predicate: the desktop property is not available on iOS. The original desktop pacing behavior is retained; iOS presentation cadence still needs physical-device testing. No frame generation performance claim is made.

The previous separate check found that five files compiled but failed architecture verification due to the order of lipo arguments. The sixth, the renderer, failed on five macOS-only property references. The new CI uses the correct lipo input ordering and checks the actual upstream source files, including audio and other shared host units. Core compile errors are fatal; other source failures are diagnostic inventory. Source compilation is not whole-engine linking.

FNVIOSSurface implements the existing FNVSurface API using a UIKit view with CAMetalLayer, sRGB, active-state synchronization and main-thread UI access. The unsigned SurfaceProbe IPA exercises this surface and submits one native Metal clear on an actual device, when installed and run; it does not call the D3D9 renderer or use any game inputs. CI verifies the executable target, not the physical-device frame.

The chosen iOS baseline is 18.0. No gameplay, original executable recompilation or authentication implementation is included. The MacBeth desktop binary mtld3d is not an iOS library. The in-tree renderer is the initial mobile target. Keep the upstream notices and GPL license. Future steps: resolve inventory compile blockers, link the real upstream D3D probe, then integrate native media/input and authorized private game generation.
