# UI and Code Standards

Purpose: keep the firmware's existing UI layout and prevent low-quality UI or
unnecessary code from being added. These rules apply to every change under
`arduino/OfflineMapNavigator/` and to the README.

## UI layout (keep the current structure)

1. **Map stays the home screen.** The hamburger opens the paged sidebar, SOS
   opens Emergency directly, and Search, zoom and Locate stay on the map. A new
   feature goes inside an existing page, not as a new top-level control.
2. **No new persistent chrome.** Banners, floating panels and toolbars need a
   removal plan and must not cover the map.
3. **Reuse shared renderers.** New screens use `roundedButton`, the paged-list
   helper and the existing row layout. Do not hand-draw one-off variants.
4. **Touch targets come from one function.** Use `touchTargetSize()` for every
   tappable element so glove mode scales everything consistently.
5. **Every list and Settings page uses the same paging and row size.** No bespoke
   scrolling or custom row heights.
6. **Colors come from the theme set only** (Light, Night, Red). No inline RGB
   literals in render code.
7. **Labels are short and state a value or action.** No filler copy, marketing
   text, or decorative emoji.
8. **Show unavailable states honestly.** "No fix", "stale" and "unavailable" are
   required, not a plausible default.
9. **No decoration that carries no information.** No gradients, shadows, idle
   animation, or extra halos. The existing fixed-size GPS halo is documented as
   decorative; do not add more.
10. **A new screen needs three things:** a README Controls entry, a line in
    `tools/DEVICE_TEST_CHECKLIST.md`, and a check that it works in glove mode.

## Code

11. **No speculative configuration.** Every `CONFIG_*` constant must be read by
    code and documented in `config.h`. Remove the rest.
12. **No dead code.** Delete unused functions, `#define`s and commented-out
    blocks. Do not comment code out and leave it.
13. **Comments explain why, not what.** Keep hardware, protocol and SD-safety
    constraints. Remove comments that restate the next line and decorative
    section banners.
14. **No bare TODO or FIXME.** Each one needs an owner and a tracking reference,
    or it gets removed.
15. **No wrappers or single-use abstractions.** Inline a helper that only wraps
    a single call. Three similar lines beat a premature helper.
16. **One implementation per conversion.** Before adding parsing, coordinate
    formatting or SD staging code, search for the existing helper and reuse it.
17. **No new libraries without a README update.** Prefer the existing TinyGPSPlus
    and TFT_eSPI calls.
18. **Fixed memory in render and parse paths.** No `String` concatenation in
    loops and no heap growth. Buffers stay bounded.
19. **Validate at real boundaries only.** Check SD, serial and I2C results. Do not
    add defensive checks for values that internal code already guarantees.
20. **Verify before claiming.** Render or touch changes need a device check or a
    passing run of `tools/run_host_tests.ps1`. A commit message or README claim
    must match what the code does.

## Documentation

- Each caveat (GPS, battery, compass, terrain) appears once, in the section it
  concerns.
- Write plain factual sentences. Avoid stacked hedges and repeated disclaimers.
