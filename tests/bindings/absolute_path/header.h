// A header given by its absolute path, and an options file by a path with
// its directory, from another directory: the bindings name each by its
// file name alone, the same bytes as from here.
typedef struct Point {
    int x, y;
} Point;
int distance(Point a, Point b);
#define ORIGIN_X 0
