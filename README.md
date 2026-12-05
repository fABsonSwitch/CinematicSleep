# Cinematic Sleep Dev 6 — presentation test (not full release)
Based on the user-tested Dev 5 commit 65b8c422678c47c6c0a310aabf94ecc33e0a3e00. The native orbit, setupCamera refresh, pose math and restoration are retained. The only changes around the frame renderer are a temporary presentation scope and a read-only companion ABI.

## Included
- Scoped alpha suppression for the stock sleep fade (sleep-owner flag and stock RGB tint; no animation keyframes, player/server or shader changes).
- Render-only hiding of recognised gameplay HUD views, while calling the original ScreenView renderer so the UI event bus remains available.
- Optional Day Counter v1.0.4 and JavaChat v1.2.3 compatibility builds on separate branches. The same native render-frame query gates both providers; they hold no persistent presentation state. The Day Counter uses its original cached texture and time path with a temporary bottom-centre draw position.
- Existing settings retained; set presentation=false to get the Dev5 camera with no new presentation overrides. Individually switch suppressSleepFade and hideGameplayHud off if necessary. New options default true when the Dev5 experimentalCamera setting is enabled.

## Installation (test only)
Use only successful matching branch artifacts. Close Minecraft, replace the CinematicSleep DLL and manifest, and preserve existing config. Set enabled and experimentalCamera true. For Day Counter and JavaChat, install only the matching optional compatibility DLL and manifest, leaving settings/fonts/resource packs intact. Do not overwrite other mods. Use a disposable world and test sleep, wake, Escape, all perspectives, F1, H, missing companions, then P2P. Check log lines for presentation active, stock fade suppression, actual HUD view and sleep screen name. Do not interpret successful compilation as game verification.

## Explicit remaining blockers
The exact Ore UI bed scene and its safe input suppression are not established for 1.26.60.05. The Leave Bed button and sleeping status text are intentionally left intact; hiding them without disabling their input could create an invisible clickable control. Native render-field consumption, UI callback ordering, other overlays and actual shader/OBS performance are unverified. The Day Counter retains its existing remote-client absolute-time restriction; no guessed day is displayed. The new companion builds require separate in-game validation. Existing main branches and Dev5 fallback are untouched.
