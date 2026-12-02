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
// run of one byte about a thousand to one, so a few kilobytes could
// otherwise unpack to more than the memory there is.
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
//   it unpacks to more than 1 GiB, which rig doesn't unpack
//
// and a few about the header (another compression method, a reserved flag,
// a header CRC that doesn't match), or bytes after the last member that
// aren't another one.
bool gzip_unpack(Arena *a, String bytes, u64 limit, String *out, String *why);

// A number of bytes as a message gives a limit: in the largest of GiB, MiB
// and KiB that holds it whole ("1 GiB"), else in bytes ("1025 bytes",
// "1 byte").
String archive_size_text(Arena *a, u64 bytes);
