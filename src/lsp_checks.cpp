// lsp_checks.cpp: when rig lsp checks each program (see lsp_checks.h).

#include "lsp_checks.h"

// The index of `program`'s entry, or -1.
static s64 checks_find(const Checks *c, s64 program) {
    for (s64 i = 0; i < c->programs.count; i++) {
        if (c->programs.data[i].program == program) return i;
    }
    return -1;
}

// Drops the entry at `index`, the others kept in their order.
static void checks_drop(Checks *c, s64 index) {
    s64 after = c->programs.count - index - 1;
    if (after > 0) {
        memmove(c->programs.data + index, c->programs.data + index + 1, (size_t)after * sizeof(Program_Check));
    }
    c->programs.count--;
}

static void checks_act(Checks *c, Check_Action_Kind kind, const Program_Check *p) {
    array_add(&c->actions, Check_Action{kind, p->program, p->generation});
}

void checks_request(Checks *c, s64 program, s64 due, s32 rank) {
    s64 i = checks_find(c, program);
    if (i < 0) {
        Program_Check p = {};
        p.program = program;
        p.state = CHECK_IDLE;
        p.finished_at = -1;
        array_add(&c->programs, p);
        i = c->programs.count - 1;
    }
    Program_Check *p = &c->programs[i];
    if (p->forgotten) return;  // it's gone: nothing asks for it any more
    switch (p->state) {
    case CHECK_IDLE:
        p->state = CHECK_WAITING;
        p->due = due;
        p->rank = rank;
        break;
    case CHECK_WAITING:
        p->due = due;
        if (rank < p->rank) p->rank = rank;
        break;
    case CHECK_RUNNING:
        // Its check has old texts, or an old setting: stopped, unless it's
        // marked to wait again already, and the program marked to wait
        // again once that check has ended.
        if (!p->again) {
            checks_act(c, CHECK_STOP, p);
            p->again = true;
            p->again_rank = rank;
        } else if (rank < p->again_rank) {
            p->again_rank = rank;
        }
        p->again_due = due;
        break;
    }
}

void checks_forget(Checks *c, s64 program) {
    s64 i = checks_find(c, program);
    if (i < 0) return;
    Program_Check *p = &c->programs[i];
    if (p->state != CHECK_RUNNING) {
        checks_drop(c, i);
        return;
    }
    // Stopped, unless it's marked to wait again (a request has stopped it
    // already); dropped at its finish, which frees its slot.
    if (!p->again) checks_act(c, CHECK_STOP, p);
    p->again = false;
    p->forgotten = true;
}

void checks_cancel_waiting(Checks *c) {
    for (s64 i = 0; i < c->programs.count; i++) {
        Program_Check *p = &c->programs[i];
        if (p->state == CHECK_WAITING) p->state = CHECK_IDLE;
        p->again = false;  // a running one's check, stopped already, ends it
    }
}

// Whether the waiting `x` starts before the waiting `y` (lsp_checks.h's
// order).
static bool checks_before(const Program_Check *x, const Program_Check *y) {
    if (x->rank != y->rank) return x->rank < y->rank;
    if (x->finished_at != y->finished_at) return x->finished_at < y->finished_at;  // never (-1) first
    if (x->due != y->due) return x->due < y->due;
    return x->program < y->program;
}

void checks_poll(Checks *c, s64 now) {
    while (c->running < c->limit) {
        Program_Check *first = nullptr;
        for (s64 i = 0; i < c->programs.count; i++) {
            Program_Check *p = &c->programs[i];
            if (p->state == CHECK_WAITING && p->due <= now && (!first || checks_before(p, first))) first = p;
        }
        if (!first) break;
        first->state = CHECK_RUNNING;
        first->generation++;
        c->running++;
        checks_act(c, CHECK_START, first);
    }
}

bool checks_finished(Checks *c, s64 program, s64 generation, s64 now) {
    s64 i = checks_find(c, program);
    // Each start has one finish, and a program runs once at a time, so the
    // check that ends is the one that runs.
    RIG_ASSERT(i >= 0 && c->programs[i].state == CHECK_RUNNING && c->programs[i].generation == generation);
    c->running--;
    Program_Check *p = &c->programs[i];
    if (p->forgotten) {
        checks_drop(c, i);
        return false;
    }
    p->finished_at = now;
    if (p->again) {
        p->state = CHECK_WAITING;
        p->due = p->again_due;
        p->rank = p->again_rank;
        p->again = false;
    } else {
        p->state = CHECK_IDLE;
    }
    return true;
}

s64 checks_next_wake(const Checks *c) {
    if (c->running >= c->limit) return -1;
    s64 wake = -1;
    for (s64 i = 0; i < c->programs.count; i++) {
        const Program_Check *p = &c->programs.data[i];
        if (p->state == CHECK_WAITING && (wake < 0 || p->due < wake)) wake = p->due;
    }
    return wake;
}

bool checks_idle(const Checks *c) {
    for (s64 i = 0; i < c->programs.count; i++) {
        if (c->programs.data[i].state != CHECK_IDLE) return false;
    }
    return true;
}

Check_State checks_state(const Checks *c, s64 program) {
    s64 i = checks_find(c, program);
    return i < 0 ? CHECK_IDLE : c->programs.data[i].state;
}

void checks_free(Checks *c) {
    array_free(&c->programs);
    array_free(&c->actions);
    *c = {};
}
