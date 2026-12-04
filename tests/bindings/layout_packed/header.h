// A struct clang packs, #pragma pack(1): its int at byte 1 and its size 5,
// which Rig, whose fields are each at their type's alignment, can't lay out
// (spec 10.10). The check says its size, its first difference, and nothing
// is written.
#pragma pack(push, 1)
struct Packed {
    char c;
    int i;
};
#pragma pack(pop)

void use(struct Packed *packed);
