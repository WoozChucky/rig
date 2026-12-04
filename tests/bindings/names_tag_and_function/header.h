// A tag and a function of one name (spec 10.10), as C's <sys/stat.h> has
// them: two names in C, struct stat and stat, but one in Rig, where both
// would be stat. Nothing is written, and the options file's rename that
// parts them is shown.
struct stat {
    long long st_size;
};

int stat(const char *path, struct stat *buf);
