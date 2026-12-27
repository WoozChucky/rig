# Children Start in Their Job

**Goal:** on Windows no child outlives a killed `rig lsp`, `rig test` or test runner, whenever it's killed (issue #348).

## Why

Each of the three starts a child so: `CreateProcessW` with `CREATE_SUSPENDED`, `AssignProcessToJobObject`, `ResumeThread`. The job ends what's in it when its owner ends. An owner killed between the first and the last leaves a child that is suspended, in no job, for good, holding its `rig.exe` locked.

Measured on main (5897d2bc), the owner killed at a moment between 0 and 60 ms after its start:

| Child of | Kills | Children left, none of which ever ran |
|---|---|---|
| `lsp_run_child` (`rig lsp`'s checks) | 945 | 57 |
| `run_process` with a time limit (the tests') | 999 | 71 |

With the change, none in 3526 kills: 1182 and 1221 of these two, and 1123 of `os_run_attached` (`rig test`).

## Decision

- **The child is made in the job**, with `PROC_THREAD_ATTRIBUTE_JOB_LIST` (Windows 10), so there's no moment to be killed in, and no need to start it suspended.
- **One function, `create_child`** (src/os_windows.cpp), for the three, which had the same steps written out.
- **What happens when a child can't be in the job stays:** `lsp_run_child` doesn't start it; the other two start it untied, now when `CreateProcessW` says `ERROR_ACCESS_DENIED`, as `AssignProcessToJobObject` did.
- **Linux and macOS** need nothing: `rig lsp-check` compares its parent with the server's pid once it has asked for its death signal (issue #310).

## The task

- [x] **Test first:** `child_starts_tied_to_its_runner` (tests/unit/test_lsp_os.cpp) kills the owner as soon as its child is there, 8 times for each of the three. Without the change it fails in 5 runs of 6.
- [x] `create_child` and its three callers.
- [ ] Both suites, on Windows and Linux.
