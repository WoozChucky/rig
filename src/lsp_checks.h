// lsp_checks.h: when rig lsp checks each program (issue #311): the
// scheduler, which only decides, and leaves the doing to the server
// (lsp.cpp), which starts and stops the children it says to. It knows
// programs by their ids and time by the milliseconds it's given, so the
// unit tests drive it by hand, with no child and no clock.
//
// A check is asked for (checks_request) with the time it may start, its
// `due`, and a rank: 0 for the program the editor answers from (the edited
// document's first program), 1 for any other. A program is idle, waiting
// or running:
// - Idle, a request makes it wait until its due.
// - Waiting, a request moves its due to the request's, the newest request
//   deciding (an edit pushes the pause back), and keeps the lower rank.
// - Running, a request stops the check that runs, since it reads a text
//   that's no longer the editor's, or has a setting that isn't (a
//   CHECK_STOP action, not sent again while the program is marked to wait
//   again), and marks the program to wait again, from the request's due,
//   once that check has ended.
// A poll (checks_poll) starts the waiting programs whose due has come, while
// fewer than `limit` run, in this order: the lower rank; then the one
// checked longest ago, a program never checked first (so a program whose
// pause other edits keep pushing back isn't always the last); then the
// earlier due; then the lower id. Each start is a new generation of the
// program's check, which a CHECK_START action names. A program runs once
// at a time, so each start has its finish (checks_finished), which frees
// the slot. A program that's gone from the workspace is forgotten
// (checks_forget): at once when it doesn't run; when it does, its check is
// stopped, and it's dropped at that check's finish, whose answer is then
// dropped too.

#pragma once

#include "base.h"

enum Check_State {
    CHECK_IDLE,     // nothing asked for: checked already, or never asked
    CHECK_WAITING,  // asked for, waiting for its due and a free slot
    CHECK_RUNNING,  // its child runs (or is being stopped)
};

// One program's checks.
struct Program_Check {
    s64 program;  // the program's id (Lsp_Program.id)
    Check_State state;
    s64 due;     // waiting: when it may start
    s32 rank;    // waiting: 0 first, then 1
    s64 generation;   // its latest start's, from 1; 0 before the first
    s64 finished_at;  // when its latest check ended; -1 for never
    // Running: a request came, so its check was stopped and it waits again
    // from again_due, with again_rank, once that check ends.
    bool again;
    s64 again_due;
    s32 again_rank;
    bool forgotten;  // running: it's gone, and is dropped at its finish
};

enum Check_Action_Kind {
    CHECK_START,  // start the program's check, this generation
    CHECK_STOP,   // stop the program's check of this generation, which runs
};

struct Check_Action {
    Check_Action_Kind kind;
    s64 program;
    s64 generation;
};

// The scheduler. `limit` is how many checks may run at once (at least 1:
// min(processors, 4) in rig lsp). The caller carries out `actions`, in
// order, and empties them.
struct Checks {
    Array<Program_Check> programs;
    s32 limit;
    s32 running;
    Array<Check_Action> actions;
};

// Asks for a check of `program`, which may start at `due`, with `rank`.
void checks_request(Checks *c, s64 program, s64 due, s32 rank);

// `program` is gone: its check is stopped if it runs, and it's dropped (at
// that check's finish when it runs, else at once).
void checks_forget(Checks *c, s64 program);

// Nothing is to be checked any more (the check setting turned off): every
// waiting program is idle again, and a running one, its check stopped by a
// request, doesn't wait again once that check has ended. A check that runs
// runs on.
void checks_cancel_waiting(Checks *c);

// Starts the waiting programs whose due has come by `now`, while a slot is
// free, in the order above.
void checks_poll(Checks *c, s64 now);

// The check of `program`'s `generation`, the one that runs, ended at `now`:
// its slot freed, and the program waiting again when a request came
// meanwhile. False when the program was forgotten, whose answer is
// dropped; true otherwise.
bool checks_finished(Checks *c, s64 program, s64 generation, s64 now);

// When a poll may next start a check: the earliest due of a waiting program
// while a slot is free; -1 when nothing waits or no slot is free (a finish
// then comes first).
s64 checks_next_wake(const Checks *c);

// Whether no check runs or waits.
bool checks_idle(const Checks *c);

// `program`'s state: CHECK_IDLE for one the scheduler doesn't know (never
// asked for, or forgotten and dropped; one forgotten while its check runs
// stays CHECK_RUNNING until that check's finish). Rename (issue #315) waits until each program
// that reads its file is idle: no check of it is on its way.
Check_State checks_state(const Checks *c, s64 program);

void checks_free(Checks *c);
