# Basic: reading standard input

## Why

Basic writes to standard output and standard error, reads and writes
files, and captures a command's output, but a program can't read its own
standard input. Three kinds of program need it:

- **Piped input**, the main one: `cat data.txt | prog`, `prog < data.txt`.
  The input may be large, and its bytes must arrive as they were sent.
- **Prompts**: `print("Name: ")`, then read the line typed.
- **CLI tools**: reading a file named on the command line or, with none,
  standard input; and telling whether a person is typing, so a tool run
  with nothing piped in can say so instead of waiting in silence.

## Goals

- Read all of standard input, a line at a time, or a buffer of raw bytes.
- Tell whether standard input is a terminal.
- The same results on Windows and Linux, compiled and interpreted.
- Text typed at a Windows console arrives as UTF-8, as every other string
  Basic gives does (paths, arguments, a command's output).
- A prompt printed without a line feed shows before the program waits.

## Non-goals

- A stream API: one reader type over files, standard input, sockets and
  memory. Rig should have one; it is its own design, later. The names here
  must not get in its way.
- Reading a file a line at a time.
- Parsing (a `scanf`), non-blocking or timed reads, reading without echo
  (passwords).

## Approaches

1. **Procedures that read standard input only** (chosen). Four
   procedures over one buffer Basic keeps for standard input. Smallest;
   covers all three uses; a CLI that takes a file or standard input calls
   `read_entire_file(path)` or `read_all_input()`, both giving a string.
   Lines can't be read from a file this way: that waits for the stream API.
2. **Standard input as a `File`, and a line reader over any `File`.** More
   general, but `file_read` would have to know the Windows console, and
   `file_close` and `file_size` on standard input would each need a rule.
   The stream API is the better home for this generality.
3. **C's stdio (`fgets`, `fread` on `stdin`)**, dropped: on Windows console
   input comes in the console's code page, not UTF-8, so `café` typed in
   would arrive wrong.

The user picked 1.

## Design

A new file, `modules/Basic/input.rig`, loaded by `module.rig`:

- `read_all_input(allocator := context.allocator, loc := #caller_location) -> string, bool`:
  everything left on standard input, up to its end, in memory from
  `allocator` that the caller frees. `true` with `""` for empty input;
  `false` with the zeroed string when a read fails or memory runs out.
- `read_line(allocator := context.allocator, loc := #caller_location) -> string, bool`:
  the next line, without its `\n` or `\r\n`, in memory from `allocator`.
  A last line with no line feed is a line. `false` with the zeroed string
  at the end of input with nothing read, or on failure. An empty line is
  `""` and `true`.
- `read_input(buffer: []u8) -> int`: waits for at least a byte and reads up
  to `buffer.count`: how many; 0 at the end, on failure, or for an empty
  buffer, as `file_read`.
- `input_is_terminal() -> bool`: whether standard input is a console or
  terminal, not a pipe or a file.

The three readers share one buffer Basic keeps for standard input
(module scope), so mixing them loses nothing: a `read_line` then a
`read_all_input` gives the rest after the line.

Before each read from the system, Basic flushes C's output streams
(`c_fflush(null)`), so a prompt `print` wrote shows first.

**Windows.** When standard input is a console (`GetConsoleMode`
succeeds), it is read with `ReadConsoleW` and converted from UTF-16 to
UTF-8, keeping half a surrogate pair for the next read. Ctrl+Z at a line's
start is the end of input, as the console has it. Otherwise (a pipe, a
file) it is read with `ReadFile`, its bytes as they are; a pipe whose
writer has closed (`ERROR_BROKEN_PIPE`) is the end, not a failure.

**Linux.** `read(0, ...)`, its bytes as they are, again after an
interrupted call (`EINTR`). `input_is_terminal` is `isatty(0)`.

Basic doesn't read through C's `stdin`, so a program that reads with both
Basic and C's own calls (`scanf`) may see each take input the other was
meant to have. The README says so.

## Left to the builder

- The buffer's size, and how `read_all_input` grows its result.
- Whether `read_all_input` uses `file_size`-like hints for a redirected
  file, or simply reads to the end.
- Tests: the runner can already give a program standard input
  (`os_run_with_input`); end-to-end tests for piped input, an empty input,
  a last line without a line feed, `\r\n`, mixed readers, a prompt's
  flush, and `input_is_terminal` false under a pipe, compiled and
  interpreted. The Windows console path (`ReadConsoleW`, UTF-8, Ctrl+Z)
  needs a real console; if it can't be automated, it is checked by hand
  and the PR says how.
- What a `#run` that reads standard input does at compile time (it would
  read rig's own standard input): refuse it, or document it.
- The README section, and the spec wherever it lists Basic's procedures.
