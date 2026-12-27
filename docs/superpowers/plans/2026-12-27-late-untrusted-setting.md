# A late runCompileTimeCode false stops the checks that run

**Issue:** #347

**Goal:** when an editor sends `runCompileTimeCode: false` after `rig lsp` has started checking, the checks that run compile-time code stop, and what they find isn't shown.

**Cause:** the server starts checking once it has found the programs, with the settings of `initializationOptions`. `lsp_did_change_configuration` (src/lsp.cpp) acted only when the setting turned true: turned false, the running checks went on, their results were published, and nothing was checked again.

**Change:** when the setting turns false, each program whose check runs is asked for again, which stops its check as an edit does (`checks_request`), and every program is then checked again, running no compile-time code. With the `check` setting off, at once or before, the checks are stopped all the same and none follows. A check that has ended, but whose end isn't handled yet when the setting comes, can't be stopped: `lsp_checked` counts it as stopped, so nothing it found is kept or shown.

**Left out:** waiting a moment for the settings before the first checks. It would delay every start for editors that send the setting in `initializationOptions`, as the documentation tells them to, and could still come too early.

- [x] `lsp_checks_untrusted`: turned false after a check, the program is checked again, running none. Fails before the change.
- [x] `lsp_checks_untrusted_stops_the_check`: turned false during a check, alone, with `check` turned off by the same message, and with it off already. Fails before the change.
- [x] `lsp_diagnostics_none_once_untrusted`: turned false between a check's end and its handling. Found by the review.
- [x] The session `late_untrusted`: a `#run` that loops for ever, stopped by the setting. Without the change `rig/idle` is never answered.
- [x] The change, and what `site/editors.md` says of a late `false`.
- [ ] Both suites on Windows and Linux, and an independent review.
