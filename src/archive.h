// archive.h: reading the archive a library comes in (issue #253), a
// .tar.gz: gzip (RFC 1952) around deflate (RFC 1951), around tar. Rig reads
// them itself, with no library: inflate is written here, as md5 and sha256
// are in base.cpp, to be read as much as to be run.
//
// Everything here works on bytes in memory, and touches no file: reading
// the archive's file and writing out what it holds are its callers'. So a
// damaged or hostile archive can only ever be refused here, with a reason,
// before anything of it reaches the disk.

#pragma once

#include "base.h"

// What an archive may unpack to, at most: 1 GiB (spec 9.4). Deflate packs a
// run of one byte about a thousand to one, so an archive of a few dozen
// megabytes could otherwise unpack to more than the memory there is (one of
// a megabyte already unpacks to a gigabyte, the most rig takes).
const u64 ARCHIVE_MAX_BYTES = 1ull << 30;

// Raw deflate `in` (RFC 1951), unpacked and appended to *out, which may
// hold bytes already: they're no part of the stream, and no back-reference
// reaches into them. *out may hold at most `limit` bytes in all, those
// before included. *used is how many bytes of `in` the stream took, to the
// end of its last block's last byte, so whatever follows it (gzip's
// trailer) starts there.
//
// Every stream deflate doesn't define is refused, never read past the end
// of `in` or before the start of the output: false with *why a fixed
// sentence, "a back-reference reaches before the start" and the like
// (archive.cpp has them all). *out then holds what was unpacked before the
// fault, for the caller to free, as on success.
bool inflate(String in, s64 *used, u64 limit, Array<u8> *out, const char **why);

// The bytes the gzip file `bytes` (RFC 1952) unpacks to, in the arena: its
// members one after another, as gzip -d does, each with its CRC-32 and size
// checked, and at most `limit` bytes in all. False with *why a sentence
// that leaves out the file's name, which the caller puts first:
//
//   it isn't gzip-compressed
//   it's cut short
//   its compressed data is damaged: WHY            (WHY: inflate's)
//   its CRC-32 doesn't match what it unpacks to
//   the size it records doesn't match what it unpacks to
//   it unpacks to more than LIMIT, which rig doesn't unpack
//
// (LIMIT `limit` as archive_size_text writes it: 1 GiB for
// ARCHIVE_MAX_BYTES), and a few about the header (another compression
// method, a reserved flag, a header CRC that doesn't match), or bytes after
// the last member that aren't another one.
bool gzip_unpack(Arena *a, String bytes, u64 limit, String *out, String *why);

// A number of bytes as a message gives a limit: in the largest of GiB, MiB
// and KiB that holds it whole ("1 GiB"), else in bytes ("1025 bytes",
// "1 byte").
String archive_size_text(Arena *a, u64 bytes);

// One regular file of an archive. `path` is below the archive's top
// directory, which is removed: '/' between its segments, none of them
// empty, "." or "..", and each one a name every host can hold (tar_files
// has the rules). `data` is the file's bytes.
struct Archive_File {
    String path;
    String data;
};

// The regular files of the tar archive `tar` (POSIX ustar, with pax
// headers, or GNU tar's), appended to *files in the archive's order, the
// top directory removed from their paths. Directories aren't listed, so an
// empty one is lost, as git loses one. Each path is in the arena; each
// file's data is a slice of `tar`, which must outlive them.
//
// An archive is taken only when every file in it can be written as it
// says on every host, so a library that unpacks on one unpacks the same on
// the other. Refused, before anything of it reaches the disk:
//
//   - an entry that isn't a file or a directory: a link, a device, a pipe;
//   - an absolute path, or a ".." segment anywhere;
//   - a file directly in the archive, or entries in two top directories:
//     a tag's archive has all its files in one (git archive's is named for
//     the repository and the tag, so its name isn't checked);
//   - a path twice, or one that is both a file and a directory;
//   - a name Windows can't hold, below the top directory: a backslash,
//     which it takes for a separator, a control character, one of
//     : * ? " < > |, a segment ending in a dot or a space, or a device
//     name (CON, PRN, AUX, NUL, COM1-COM9, LPT1-LPT9, COM and LPT with a
//     superscript 1, 2 or 3, CONIN$, CONOUT$);
//   - a name with the form of a Windows short name (8.3), LONGFI~1.RIG,
//     which Windows may take for another file's, longfilename.rig;
//   - two paths that differ only in case: in any letters' case, by
//     Unicode's simple case folding (case_folding.h), so é and É, σ, ς
//     and Σ, and ı and i. That's more pairs than NTFS takes for one
//     (it keeps ς and σ, and ı and i, apart), but every pair it does take
//     for one is among them, and refusing them all, on every host, keeps
//     the same archives unpacking everywhere, on any file system that
//     ignores case;
//   - a segment below the top directory that isn't UTF-8 or is longer
//     than 255 bytes, a path below it longer than 3072 bytes, which every
//     host can write (archive.cpp says why), or an entry name longer than
//     4096 bytes;
//   - a header whose checksum is wrong, data that ends early, a size field
//     that isn't octal or one past what it holds (GNU's base-256), a pax
//     header whose records aren't LENGTH KEY=VALUE or whose size is past
//     2^62 bytes, and anything that isn't tar.
//
// False with *why a sentence naming the entry as the archive names it,
// "'rig-json-v1/link.rig' is a symbolic link; rig unpacks only files and
// directories", and *files as it was.
bool tar_files(Arena *a, String tar, Array<Archive_File> *files, String *why);

// The files of the .tar.gz `bytes`: gzip_unpack, at most ARCHIVE_MAX_BYTES,
// then tar_files. *why is either one's reason.
bool archive_files(Arena *a, String bytes, Array<Archive_File> *files, String *why);

// The checksum of a tree of files, as rig.lock writes it: "sha256-" and 64
// lowercase hex digits, the SHA-256 of one line for each file, its data's
// SHA-256 in hex, two spaces and its path, then a line break, the lines
// sorted by the paths' bytes. That's what sha256sum prints for the sorted
// files, so a tree's checksum can be checked with tools every host has:
//
//   cd TREE && find . -type f -printf '%P\n' | LC_ALL=C sort |
//       xargs -r -d '\n' sha256sum -- | sha256sum
//
// (-r runs no sha256sum for an empty tree: without it, xargs would run one
// with no files, which hashes its empty input and prints a line of its
// own, "e3b0...  -", so the result would be the hash of that line, not of
// no lines. -- keeps a path starting with '-' from being taken for an
// option.)
//
// It's Go's h1 tree hash (dirhash.Hash1), written in hex rather than
// base64. Only the files' paths and bytes count: not their order in the
// archive, their modes, their times or the directories, so the same tree
// has one checksum however it was packed. The paths must hold no
// character sha256sum escapes, a backslash, a line break or a carriage
// return, which tar_files ensures. `files` itself isn't changed: a copy is
// sorted.
String tree_hash(Arena *a, Array<Archive_File> files);

// One file's line of the tree hash: its path, as an Archive_File's, and
// the SHA-256 of its bytes.
struct Tree_Hash_Line {
    String path;
    u8 digest[32];
};

// The tree hash of the files whose lines are `lines`, which tree_hash
// makes from the files' bytes, and the cache from bytes it reads from the
// disk a part at a time (Sha256), never holding a whole file. `lines`
// itself isn't changed: a copy is sorted.
String tree_hash_lines(Arena *a, Array<Tree_Hash_Line> lines);
