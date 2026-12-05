# Cinematic Sleep v1.0.0 — development revision 2

**Not playable.** No orbit is connected to the game renderer. No full HUD suppression is enabled. Do not install companion patches in your production setup yet. This repository is a GitHub-ready development checkpoint with a read-only Windows sleep probe, an independent orbit controller, and a tested presentation-lease protocol. The original Day Counter and JavaChat remain unchanged.

## GitHub
1. Create a new private repository `CinematicSleep` (not Day Counter or JavaChat).
2. Extract this ZIP and upload the contents, including hidden `.github/workflows/build.yml`. Use GitHub Desktop or git if browser upload misses dot-directories.
3. Open Actions → Cinematic Sleep validation. Portable checks run first; Windows then builds the **read-only** probe using the same LeviLamina 26.60.10 client package pin as the supplied Day Counter and JavaChat projects. Transitive package versions are not locked; CI must establish them. The final release-gate job intentionally fails until the camera/HUD integration is ready. Do not interpret that gate as a C++ compile error.
4. A successful native-probe job may publish `CinematicSleep-DIAGNOSTIC-ONLY-windows-x64`. This is optional for a separate test instance, not a cinematic release. Probe defaults to disabled; after first load set `enabled` true in its own settings.json and restart. Send the Actions build log first; no production installation is required.

## Scope
- Orbit math/lifecycle and presentation acquisition/rollback tests run on Linux. No native Windows build or game test has been performed here.
- Companion patches are separate archives, not dependencies to install now. They implement a lease-based position-only override in the existing Day Counter draw path and draw-only suppression after JavaChat history sync. These are source patches, not binaries.
- Provider ABI is specified in docs/PRESENTATION.md. A real camera adapter must own an active session before acquiring providers; no provider acquisition is wired into the diagnostic. The Day Counter still requires its original gameplay/hud_screen/F1 gates. This intentionally prevents unsupported menu rendering; it is not yet proof the counter is visible while asleep. Its disabled/remote restrictions remain intact.
- No ModMenuBE controls, real camera override, shader transition, native all-HUD suppression or third-party overlay coverage is claimed. See docs/AUDIT.md for blockers and next steps.
