# Dev5 engineering status
- Retained confirmed sleep observer in setupCamera. Portable sleep controller has no fixed duration and releases immediately on local wake.
- Early camera frame hook is based on the supplied source's verified API signatures and component field names. No late matrix override; final view checks the renderer's returned position. Scope only changes current camera components, not the player or network. Restore live fields still matching the applied values; a changed world/player is never written to.
- Sleep screen names are interruption hints, not a trigger. Known menus are blocked; unknown names are permitted only while local sleep is true in this opt-in camera-only experiment, with vanilla controls retained.
- No fixed runtime approval gate in Actions. Build identity and source/DLL checks distinguish experimental code from the old diagnostic.
- Remaining: Windows compilation and actual dispatch order; native camera components may be overwritten by vanilla before the view uses them; terrain culling and collision, other camera mods, exact restoration, multiplayer and full HUD/day counter integration need live validation. No full release claim.
