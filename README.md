# Cinematic Sleep v1.0.0 — dev5 frame camera experiment

This is a camera-only experimental development build, not a verified release. The previous diagnostic DLL successfully observed sleep/wake in all three vanilla perspectives, but did not contain an orbit. The previous experiment used a late view-matrix rewrite; source references warn that it can lose terrain geometry. Dev5 instead scopes changes to the active native camera components over the render frame, restores fields still owned by the mod, and checks the final view without rewriting its matrices. This is not proof of in-game camera output.

## Build and test
Actions runs portable tests and Windows x64 compilation against LeviLamina 26.60.13 with LLVM 22. No intentional release failure. Download only the artifact named CinematicSleep-dev5-FRAME-CAMERA-windows-x64 from a successful run, and check BUILD_ID.txt for the matching commit, build identity and SHA256. On a disposable test instance, replace only the CinematicSleep DLL and manifest. Preserve the existing config; set enabled, probeSleep and experimentalCamera to true. Start a creative test world with other camera mods disabled, set time to night, sleep, wake and check the video/log. Escape cancels the shot; vanilla sleep controls remain available. Test with camera mods and multiplayer only after singleplayer succeeds. A build log cannot prove the view renders.

## What remains
Selective HUD, chat and Leave Bed suppression, Day Counter bottom-centre and remote guest support, collision/culling validation, exact third-party camera restoration, ModMenuBE, shader/OBS performance and live multiplayer are not verified or implemented here. The existing optional companion patches are not installed or modified. Do not use in production until these requirements are met.

Lamium (LGPL-3.0-only) and Playback (AGPL-3.0) provided API names and technical limitations; the camera-frame implementation uses an independent scoped transaction, not Playback's replay system. See NOTICE.txt and license texts. No server modifications or player movement are intended.
