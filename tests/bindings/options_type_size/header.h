// A type for a parameter of another size than C's (spec 10.10): u8 for an
// int, which would pass another value. The layout check says it, with the
// options line, and nothing is written.
void f(int x);
