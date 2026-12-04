// A header and an options file given by their absolute paths, from
// another directory: the bindings name each by its file name alone, the
// same bytes as from here, and so do the skip reasons that say where a
// record with no name is.
typedef struct Point {
    int x, y;
} Point;
int distance(Point a, Point b);
#define ORIGIN_X 0
struct Holder {
    _Atomic struct {
        int x;
    } value;
};
