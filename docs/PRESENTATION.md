# Proposed optional ABI 1 (implemented by companion patches; consumer not connected to native probe)
Each provider exports C functions returning uint32_t, no STL or engine pointers across DLLs:
- csPresentationAbi(): 1
- csPresentationCapabilities(): 1 for Day Counter layout, 2 for JavaChat closed-HUD suppression
- csPresentationAcquire(uint32_t margin): provider-generated nonzero token or 0. Day Counter margin is integer percent 0–20; JavaChat uses 0.
- csPresentationRenew(uint32_t token): 1 if current and unexpired, otherwise 0.
- csPresentationRelease(uint32_t token): 1 if matched, otherwise 0.

One active lease per provider. 1500 ms expiry, consumer should renew at most every 500 ms while active, abort on renew failure, release in reverse order. Expired tokens cannot renew. Provider resets on world transition and disable. No persisted settings. Idle draw check one atomic load; active check uses monotonic clock. Token sequence exhausts rather than reusing after 16,777,215 acquisitions per provider load. The clock's 32-bit wrap is handled for normal short leases; disable/reset on unload/world change remains required. Long suspend/reboot or unsupported unload ordering needs native testing.

Before using the exports, a native consumer must validate the loaded mod identity and version, hold a Windows module reference for the lifetime of each function pointer, check ABI/capabilities, avoid discovering modules in render hot paths and release before provider unload. Provider enablement is not proof of render eligibility: verify day visibility, world identity, native HUD coverage and camera ownership before activation. The transaction class is portable only; actual DLL discovery and lifetime management are not implemented. No companion can force-enable a disabled user setting.
