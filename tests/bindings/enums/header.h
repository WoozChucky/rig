// Enums (spec 10.10): their type from their values, a fixed type's own, a
// negative member, an enum with no name, its constants alone, a typedef's
// name taken by the enum it names, members whose values are expressions,
// and enums as fields and parameters.
enum Fixed : unsigned char { FIXED_A = 1, FIXED_B = 200 };
enum Neg { NEG_A = -1, NEG_B = 5 };
enum { LONELY = 7, ALSO_LONELY };
typedef enum { SHADE_LIGHT, SHADE_DARK } Shade;
typedef enum Mode { MODE_READ = 1, MODE_WRITE = 2, MODE_BOTH = MODE_READ | MODE_WRITE } Mode;
enum Empty_Enum : int;

typedef struct Style {
    Shade shade;
    enum Neg neg;
    enum Fixed fixed;
} Style;

void set_mode(Mode mode, Shade shade, enum Fixed fixed);
