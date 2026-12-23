# Encoding

Base64 and hex, written in Rig alone over Basic's bytes: no C file, no table but the alphabets. Encoding turns bytes into text and decoding turns text back into bytes; the text is always a copy in memory, given and given back like Basic's copying strings. It ships with rig, so a program imports it by its name (spec 2.14), beside Basic, with `#import "Encoding";`, and it works in a `#run` too.

## What it gives

- `base64_encode(data: []u8, allocator: Allocator = context.allocator, ...) -> string` — the bytes as base64, with its `=` padding: every 3 bytes become 4 characters, and the last group is padded so the text's count is a multiple of 4. Data of no bytes gives the empty string.
- `base64_decode(text: string, allocator: Allocator = context.allocator, ...) -> []u8, bool` — the bytes the base64 stands for, and whether the text was well formed. Well formed is strict, as RFC 4648's base64 is: a count that is a multiple of 4, characters of the alphabet — a `-` or a `_` is not one — no more than two `=` at the end and nothing after them, and leftover bits that are zero. Text that isn't gives no bytes and false, not a guess.
- `base64url_encode(data: []u8, ...) -> string` — the same over the URL-safe alphabet, `-` and `_` in place of `+` and `/`, with no padding, as RFC 4648's section 5 has it.
- `base64url_decode(text: string, ...) -> []u8, bool` — the bytes the URL-safe base64 stands for, and whether it was well formed: no padding, so no count of 1 mod 4, no `+`, `/` or `=`, and leftover bits that are zero.
- `hex_encode(data: []u8, ...) -> string` — the bytes as hex, in lowercase: every byte becomes two digits, its high nibble then its low.
- `hex_decode(text: string, ...) -> []u8, bool` — the bytes the hex stands for, and whether it was well formed: an even count of digits, each a hex digit of either case.

Every procedure that gives text or bytes gives a copy in memory from the allocator it is given, the context's unless another is, and the caller gives it back with `free(text.data, allocator)` — the same contract Basic's `join`, `repeat` and the string builder keep. A decoder that gives false gives no bytes, and has freed whatever it allocated on the way. An allocator that has no memory to give stops the program with a null pointer dereference, as it does the string builder.

## Using it

A Rig `string` is a view of bytes, so a string goes straight to an encoder with a cast, and the bytes a decoder gives come back to a string the same way:

```rig
#import "Basic";
#import "Encoding";

main :: () {
    text := "foobar";
    encoded := base64_encode(cast([]u8) text);
    print("{}\n", encoded);                      // Zm9vYmFy

    decoded, ok := base64_decode(encoded);
    if ok { print("{}\n", cast(string) decoded); } // foobar

    free(encoded.data);
    free(decoded.data);
}
```

Bytes that are not text — a key, a hash, a packet's payload — go as a `[]u8` of their own, and what comes back out of a decoder is bytes until the program says otherwise: base64 and hex know nothing of UTF-8, and a decoder never splits a character, it moves bytes.

URL-safe base64 is the one to reach for in a URL, a file name or a JWT, where `+`, `/` and `=` would need escaping of their own:

```rig
token := base64url_encode(cast([]u8) payload);   // no padding, no + or /
```

## Strictness

The decoders turn away text that isn't well formed instead of guessing, so a decoder's false is a fact about the text, not a maybe:

- `base64_decode("Zm9v=")` is false — a count of 5 is no base64's.
- `base64_decode("Zm9-")` is false — `-` is of the URL-safe alphabet, not of base64's; each decoder turns away the other's two characters.
- `base64_decode("Zh==")` is false — the four bits the `=` stands for aren't zero; `Zg==` and `Zh==` could stand for the same byte, and only one of them is the text base64 writes.
- `base64url_decode("Z")` is false — a last group of one character stands for no bytes.

The encoders are exact the other way: every byte sequence they take gives text their decoders read back to the same bytes, at every length, which is what the module's round-trip tests check.

## Testing

`rig test tests/encoding/base64.rig` and `rig test tests/encoding/hex.rig`, from the repository's root, run the module's tests, under the Testing module's memory debugger: the RFC 4648 test vectors both ways, a round trip of bytes of every length from 0 to 20 through each of the three encodings, and a decoder turning away each kind of text that isn't well formed. `bin/run-tests` runs them on both systems.
