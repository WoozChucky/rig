# Threads

Threads is Rig's real threads, the system's own, written in Rig alone: no C file, no trampoline. On Windows they are kernel32's `CreateThread`, which every program links; on Linux they are glibc's pthreads, which glibc 2.34 and later keep in libc; on macOS they are libSystem's pthreads. The API is the same on every system — the same types and signatures below, so the same program builds and runs on each, and a thread's body is written once. It ships with rig, so a program imports it by its name (spec 2.14), beside Basic, with `#import "Threads";`.

## What it gives

- `Thread_Body :: (arg: *void) -> *void #c_call;` — the type of a thread's body, the signature the systems' start routines have on 64 bits, so a body is a top-level `#c_call` procedure of the program's that the system runs as it is. What a body gives is what `thread_join` gives to the one who joins, its low 32 bits on every system, since Windows keeps no more of it as the thread's exit code. A result that must come out whole travels through the body's argument, and a body that gives nothing gives `null`.
- `Thread :: struct { value: u64; }` — a thread: kernel32's handle on Windows, a `pthread_t` on Linux and macOS, a number here, empty (0) when the thread didn't start. The value is the system's; spawn, join and detach with the procedures below.
- `thread_spawn(body: Thread_Body, arg: *void) -> Thread` — starts a thread running `body(arg)` and gives the thread; an empty `Thread` on failure. The thread's stack is the system's usual size, 1 MB on Windows and 8 MB on Linux; on macOS, whose own is 512 KB, it is 8 MB too.
- `thread_join(t: *Thread) -> u32` — waits for the thread to end and gives the low 32 bits of what the body gave, on every system, and leaves `t` empty, so joining it again does nothing and gives 0; an empty `Thread` is joined by doing nothing, giving 0.
- `thread_detach(t: *Thread)` — lets the system reclaim the thread when it ends and leaves `t` empty, so a later join does nothing: a detached thread is waited for by other means, a flag it sets or a condition it signals. On Windows detaching is closing the thread's handle while it runs; the thread goes on running.
- `thread_current_id() -> u64` — the current thread's id, unique among the process's running threads; the system may give an id to another thread once its first thread has ended, so compare ids only while the threads are running.
- `Mutex :: struct { ... }` and `mutex_init(m: *Mutex)`, `mutex_lock(m: *Mutex)`, `mutex_unlock(m: *Mutex)`, `mutex_free(m: *Mutex)` — a mutex, kernel32's slim lock (`SRWLOCK`) on Windows and a `pthread_mutex_t` on Linux and macOS. It is not recursive, on any system: a thread that takes a mutex it already holds waits for ever. Initialize it before use and take it down when no thread uses it any more.
- `Condition :: struct { ... }` and `condition_init(c: *Condition)`, `condition_wait(c: *Condition, m: *Mutex)`, `condition_wait_for(c: *Condition, m: *Mutex, milliseconds: int) -> bool`, `condition_signal(c: *Condition)`, `condition_broadcast(c: *Condition)`, `condition_free(c: *Condition)` — a condition variable, kernel32's on Windows and a `pthread_cond_t` on Linux and macOS. A wait is made with a mutex held: it gives the mutex back while it waits and takes it again before it returns. `condition_wait` waits until signalled; `condition_wait_for` waits at most `milliseconds`, none when they are below 0, and gives whether the wait ended before its time, false on a timeout, and setting the system's clock meanwhile makes the wait no longer or shorter; `condition_signal` wakes one waiting thread, `condition_broadcast` wakes them all.
- `thread_context_setup(ctx: *Context, storage: *Temporary_Storage, data: *u8, size: int)` — sets up a thread's own temporary storage and a context over it, for a body that takes temporary memory to push as its own: the storage's first block is `data`, `size` bytes, and what does not fit in it is asked of the heap, a page at a time, which is thread-safe, until the body gives it back with `reset_temporary_storage`; the context takes its memory from the heap and gives temporary memory from the storage. `data` may be at any address: the storage starts at its first multiple of 8, so up to 7 of its bytes go unused. It is a `#c_call` procedure, so a body may call it before it has pushed anything. The places must outlive the push and be this thread's alone.
- `TLS_Key :: struct { ... }` and `tls_key_create(k: *TLS_Key) -> bool`, `tls_set(k: *TLS_Key, value: *void)`, `tls_get(k: *TLS_Key) -> *void`, `tls_free(k: *TLS_Key)` — a thread-local storage key, kernel32's TLS index on Windows and a `pthread_key_t` on Linux and macOS. Each thread has its own slot for a key: `tls_set` gives the calling thread's slot a value, and `tls_get` gives the calling thread's slot's value — null when this thread has set none, whatever the other threads have set. Make a key before any thread uses it and take it down with `tls_free` when no thread uses it any more.

## Using it

Rig has no closures, so a body takes its work through the one `*void` the spawn gave it: the spawner makes a job, passes its address, and the body casts it back. The result may travel the same way, through the job, or through the body's return, of which `thread_join` gives the low 32 bits to the one who joins, so a result that must come out whole travels through the job.

```rig
#import "Basic";
#import "Threads";

Sum_Job :: struct { count: int; result: int; }

sum_worker :: (arg: *void) -> *void #c_call {
    job := cast(*Sum_Job) arg;
    sum := 0;
    for 1..job.count { sum += it; }
    job.result = sum;
    return null;
}

main :: () {
    job : Sum_Job;
    job.count = 100;
    thread := thread_spawn(sum_worker, *job);
    thread_join(*thread);
    print("1..100 sums to {}\n", job.result);
}
```

## What a body may do

A `#c_call` procedure has no context until it pushes one (spec 7.10), so a body that allocates, prints, or calls a procedure that takes the context pushes one around its work:

```rig
work :: (arg: *void) -> *void #c_call {
    push_context default_context {
        // ... work that may allocate, print, or call Rig procedures ...
    }
    return null;
}
```

`default_context`'s allocator is the system's heap's, which is thread-safe, so `alloc` and its friends are safe from many threads at once. Its temporary storage is one shared global, so two threads must not use `talloc` and its friends at once. A body that wants temporary memory gives itself its own: `thread_context_setup` sets up a temporary storage over a block the body owns and a context over it, and the body pushes that instead.

```rig
work :: (arg: *void) -> *void #c_call {
    data : [32768]u8;           // the body's own first block, on its stack
    storage : Temporary_Storage;
    ctx : Context;
    thread_context_setup(*ctx, *storage, cast(*u8) *data, 32768);
    push_context ctx {
        // talloc now gives from this thread's own storage, not the shared
        // one, so other threads can talloc at the same time.
        p := cast(*int) talloc(1000 * 8);
        // ... use p ...
        reset_temporary_storage();  // gives back what the heap was asked for
    }
    return null;
}
```

The storage's first block is the body's — on its stack, usually — and what does not fit in it is asked of the heap, a page at a time, which is thread-safe. Nothing gives those pages back when the thread ends, so the body calls `reset_temporary_storage` before it does, with its context still pushed; a body that leaves them leaks them. The places must outlive the push and be this thread's alone.

Threads are for programs that run: a `#run` can't start one, since C can't call a Rig procedure while compiling, and one that tries fails with that error. The rest of the module works there.

What several threads print may come out mixed, so the usual shape is to do the work in silence and let the thread that joins print the results.

Of the other modules that ship with rig:

- **Basic's standard input** (`read_line`, `read_all_input`, `read_input`) keeps what it has read ahead in one buffer with no lock, so one thread reads it.
- **Network** may be used from many threads at once, each socket by one thread at a time ([its README](../Network/README.md) says more).
- **Testing's** checks and its memory debugger, which is a test's `context.allocator`, are for the thread that runs the test: a body pushes a context of its own, as above, and the test checks what it left once it is joined.

## Using mutexes and conditions

A mutex keeps a shared thing exact: two threads reading a count, adding one to what they read and writing it back, would drop the other's one, so the read-add-write goes under one mutex however the threads interleave. A condition variable lets a thread wait until another has done something: the waiter holds the mutex, checks what it waits for, and waits on the condition if it is not there yet; the doer sets it under the same mutex and signals. The waiter checks in a loop around the wait, for a wait can end when nothing was signalled:

```rig
// The waiter, with the mutex held:
while !shared.ready {
    condition_wait(*shared.c, *shared.mutex);
}

// The doer:
mutex_lock(*shared.mutex);
shared.ready = true;
condition_signal(*shared.c);      // one waiter, or condition_broadcast for all
mutex_unlock(*shared.mutex);
```

`condition_wait_for` is the same wait with an end, and gives whether it ended before its time:

```rig
if !condition_wait_for(*shared.c, *shared.mutex, 100) {
    // nothing signalled it in 100 milliseconds; recheck what you wait for
}
```

`tests/threads/threads.rig` has worked examples: a rendezvous of two threads on one condition, a broadcast waking every waiter, and a shared count that comes out exact however the threads interleave.

## Thread-local storage

A thread-local storage key gives each thread a slot of its own, so a thread can keep a value no other thread sees — a buffer it owns, a count, a pointer to its own temporary storage. Make the key once, before any thread uses it, and take it down when no thread uses it any more:

```rig
key: TLS_Key;
if !tls_key_create(*key) { return; }   // the process is out of keys
// ... threads set and get their own values in the key ...
tls_free(*key);
```

In a body the key reaches it through the job like all work does, and each thread's `tls_set` and `tls_get` touch only that thread's slot:

```rig
tls_worker :: (arg: *void) -> *void #c_call {
    job := cast(*Job) arg;
    push_context default_context {
        tls_set(job.key, cast(*void) job.buffer);
        p := tls_get(job.key);   // this thread's own buffer, not another's
        // ... use p ...
    }
    return null;
}
```

A thread that hasn't set the key gets null back, whatever the other threads have set, and a thread's set is invisible to the thread that made the key and to the others.

## Testing

`rig test tests/threads/threads.rig`, from the repository's root, runs the module's tests, under the Testing module's memory debugger. They are about the threads being real: two of them meeting on a condition at the same time, a broadcast waking every waiter, a mutex keeping a shared count exact however the threads interleave and one its holder can't take again, waits that end on their time, a detached thread that runs to completion, threads taking temporary memory in storages of their own at the same time, and a thread finding its own slot of a thread-local storage key and no other's. A wait that could last for ever has a time, so a broken system fails a test instead of hanging the run. `bin/run-tests` runs them on every system.
