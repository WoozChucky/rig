// run.cpp: the compile-time world (issue #115, spec 7.8), which runs #run's
// code while the program is being compiled, and bakes what it gives into
// the tree.
//
// The world. One per compilation: a compile-time module of its own, the
// on-demand lowering that fills it (lower.cpp's ir_lowering_new), and the
// interpreter that runs it (interp.h). Every #run shares them: its globals
// are one copy, made the first time a run's code uses them, from their
// written values, and what one run leaves there the next one sees. The
// program's own module is lowered afresh, after checking, so its globals
// start from their written values whatever the runs did. The parts are made
// by the first run, not with the world: every check() has a world, and few
// programs have a #run. The interpreter calls the #compiler procedures
// (spec 7.9) through the hook the compilation gives the world
// (compile_time_set_compiler): the Compiler module's, compiler_module.h.
//
// When a run happens. The checker runs an expression #run where it first
// needs its value (check_run.cpp's check_run), once everything the run
// reaches has checked with no errors: a constant's #run in the declaration
// pass, a body's when the body is checked. A run's code may hold another
// #run, already run then: its value is baked, and lowered as any constant.
// The top-level #runs run later, for their effect, once the whole program
// has checked with no errors, and only in rig build and interpret mode
// (compile_time_run_top_level): each sees what the expression runs, and the
// top-level runs before it, left in the globals.
//
// A #modify block (spec 7.12) runs in the same world, as a #run does: the
// checker runs it once for each new set of bindings its generic's uses
// give (check_generic.cpp's modify_bindings, compile_time_modify), given
// them in a bindings block, a slot each, which it may change, and its bool,
// its message and the slots are read back. What it leaves in the globals,
// later runs and blocks see, and its time is the runs' time. Its failures
// are said as a #run's are, in its words: "#modify failed: ...", the
// outermost frame "    in #modify (PATH:L:C)".
//
// A failure. Anything the interpreter fails at (a runtime check's panic, the
// stack running out, a call it can't make, a C function found nowhere, a
// #compiler procedure's call the compiler refuses, spec 7.9) is an error at
// the #run: "#run failed: runtime error: MESSAGE", then, after its source
// line and caret, the calls that led there, innermost first, one a line,
// "    in NAME (PATH:L:C)" (Diagnostic.lines), the outermost
// "    in #run (PATH:L:C)", the run's own procedure; of a deep recursion's
// thousands, the innermost and outermost few (report_failure). The #run
// then has no value, and what needs it says nothing more (has_failed_run).
//
// Baking. A result is made into nodes of the tree, as if it were written
// there: a number an Ast_Int, an Ast_Float or an Ast_Bool, folded
// (is_constant), a procedure value a name bound to the procedure, a null
// pointer null; a string a string literal, a struct or an array a literal of
// constant data holding its parts, a union a literal of its bytes
// (Ast_Literal.bytes), a tagged union a literal of its tag and the value of
// the member the tag names (bake_tagged), and a view the array literal of
// its elements (bake_value). So the one reading of constant data (#113:
// constant_data, procedure_address, literal_address, folding, and
// lowering's constant_global and constant_bytes) takes a baked value as it
// takes a written one, and the program never sees the compile-time module.
// A baked value is a copy, made when its run ends: what its view or string
// pointed at may change in a later run, and it stays as it was. The
// interpreter's values are canonical (interp.h): a type's bits
// zero-extended from its width, a float32's in the low 32 bits.
// Ast.constant wants a signed integer sign-extended from its width, and
// every float as the bits of the double holding its value: baking
// converts. An aggregate result is read from the memory the run copied it
// into, which is laid out as the target's, as all of the interpreter's
// memory is.
//
// What can't be baked. A non-null pointer anywhere in the result but in a
// union's bytes refers to the compiler's own memory: "#run's result holds a
// pointer, which can't be baked, for now". A view or a string whose count
// is below zero has no elements: "#run failed: its result holds a view with
// a negative count" (a string's says string). One whose data is null though
// its count is above zero has none to copy either: "#run failed: its
// result holds a view with a count but no data" (a string's says string);
// a view of elements of no size reads none, and isn't refused. A resizable
// array anywhere in it but in a union's bytes, whatever it holds, is
// "#run's result holds a resizable array, which can't be baked, for now"
// (spec 3.17). A tagged union whose tag names no member, as C may write
// one, is "#run failed: its result holds a tagged union whose tag names no
// member" (spec 3.20). A union's bytes are baked as they are, whatever its
// members hold (spec 7.8). Baking stops at the first part refused, and that
// is said at the #run, once, after it (Baking); nothing of the value is
// kept, and the #run has no value, as after a failure. A #modify block's
// results are baked the same way, their refusals saying #modify where
// these say #run.

#include "check.h"
#include "interp.h"

struct Compile_Time {
    Diagnostics *diag;   // the program's files, whose paths a failure's frames name
    Interp_Compiler_Call *compiler;  // compile_time_set_compiler's, handed to the interpreter when it's made
    void *compiler_context;
    // Made by the first run (make_parts); null until then.
    Ir_Module *module;   // the code the runs reach, lowered on demand
    Lowering *lowering;  // lowering into it, as long as the world
    Interp *interp;      // running it: the compile-time globals, every run's
    Arena arena;         // the module's nodes, what lowering puts in them, and the bytes of
                         // the strings given #modify blocks (write_constant)
    s64 run_time;        // nanoseconds, the runs' (compile_time_nanoseconds)
    s32 running;         // how many runs are under way: a guard, as none nests today
};

Compile_Time *compile_time_new(Diagnostics *d) {
    Compile_Time *ct = (Compile_Time *)heap_realloc(nullptr, sizeof(Compile_Time));
    *ct = {};
    ct->diag = d;
    return ct;
}

void compile_time_free(Compile_Time *ct) {
    if (ct->module) {
        interp_free(ct->interp);
        ir_lowering_free(ct->lowering);
        arena_free(&ct->arena);
    }
    free(ct);
}

void compile_time_set_compiler(Compile_Time *ct, Interp_Compiler_Call *call, void *context) {
    RIG_ASSERT(!ct->module);  // before the first run, which makes the interpreter
    ct->compiler = call;
    ct->compiler_context = context;
}

// The module, its lowering and the interpreter, made the first time a run
// needs them; the interpreter gets the world's hook for #compiler calls.
// The lowering takes the context from `file`, the checked tree (spec
// 7.10): each run's procedure calls __runtime_init first, which sets up
// the world's own default_context at the first run and does nothing after,
// so every run starts with it, and they share its temporary storage.
static void make_parts(Compile_Time *ct, Ast_File *file) {
    ct->arena = arena_make();
    ct->module = arena_new<Ir_Module>(&ct->arena);
    ct->lowering = ir_lowering_new(ct->module, ct->diag, &ct->arena, file);
    ct->interp = interp_new(ct->module);
    interp_set_compiler(ct->interp, ct->compiler, ct->compiler_context);
}

// One result being baked: what ran, and why it can't be, once a part of
// it is refused. A refusal isn't said while the value is baked: it is said
// at the #run once baking has stopped (compile_time_run), and the value is
// kept only when there's none. (An array type too big for a view's
// elements is said by check_array_type as it's made.) A #modify block's
// results are baked as a #run's are (spec 7.12, compile_time_modify): its
// message and its constants, said at the #modify, in its words.
struct Baking {
    Compile_Time *ct;
    Checker *c;
    Position at;      // the #run, or the #modify
    const char *who;  // what ran, as its messages say it: "#run" or "#modify"
    String refusal;   // the message, in the checker's arena; empty for none
};

// A new node of the baked value, of type t: at the #run or the #modify
// (Baking.at), as every node of it is, so a message about the value points
// there.
template<typename T>
static T *baked_node(Baking *b, Ast_Kind kind, Type *t) {
    T *node = ast_new<T>(b->c->arena, kind, b->at);
    node->type = t;
    return node;
}

// A part of the value refused for `message`, whose %s is what ran (b->who):
// null, the node it gives, and the message kept for compile_time_run to
// say. A pointer is "#run's result holds a pointer, which can't be baked,
// for now": an address means something only while compiling, in the
// compiler's memory, and following it into the data it points at is for
// later.
static Ast *refuse(Baking *b, const char *message) {
    b->refusal = string_printf(b->c->arena, message, b->who);
    return nullptr;
}

static Ast *refuse_pointer(Baking *b) {
    return refuse(b, "%s's result holds a pointer, which can't be baked, for now");
}

// The bits of a value of integer or enum type t, read from its bytes
// (zero-extended), extended to 64 bits as Ast.constant keeps them: by its
// sign.
static u64 extend_bits(Type *t, u64 bits) {
    if (!t->is_signed || t->size >= 8) return bits;
    s32 shift = 64 - 8 * (s32)t->size;
    return (u64)((s64)(bits << shift) >> shift);
}

// The node of a scalar value of type t, from its canonical bits, `bits`
// (interp.h); null after a refusal (refuse). Each kind of scalar:
// - An integer is an Ast_Int, a signed one sign-extended from its width
//   (extend_bits, as a tagged union's tag is: bake_tagged).
//   So is an enum (spec 3.18), as its integer type, the node of the enum's
//   type: a constant of the enum, as a member is, whether or not a member
//   has its value.
// - A bool is an Ast_Bool, 1 or 0.
// - A float is an Ast_Float: a float32's low 32 bits are the float32, whose
//   value the double holds.
// - A pointer is null only: anything else is refused (refuse_pointer).
// - A procedure value is a name bound to the procedure of the source its
//   address stands for: a Rig procedure's in the interpreter's range
//   (interp_proc_at), or a foreign procedure's C function
//   (interp_c_function_at), the one of the run's type should two name the
//   function. Any other address, one made from an integer, or the address
//   of a run's own procedure or of one the compiler makes (no procedure of
//   the source), is refused as a pointer is. 0 is null.
static Ast *bake_scalar(Baking *b, Type *t, u64 bits) {
    Compile_Time *ct = b->ct;
    switch (t->kind) {
    case TYPE_INTEGER:
    case TYPE_ENUM: {
        Ast_Int *number = baked_node<Ast_Int>(b, AST_INT, t);
        bits = extend_bits(t, bits);
        number->value = bits;
        number->is_constant = true;
        number->constant = bits;
        return number;
    }
    case TYPE_BOOL: {
        Ast_Bool *truth = baked_node<Ast_Bool>(b, AST_BOOL, t);
        truth->value = bits != 0;
        truth->is_constant = true;
        truth->constant = truth->value ? 1 : 0;
        return truth;
    }
    case TYPE_FLOAT: {
        Ast_Float *number = baked_node<Ast_Float>(b, AST_FLOAT, t);
        if (t->size == 4) {
            u32 low = (u32)bits;
            f32 single;
            memcpy(&single, &low, sizeof single);
            number->float32_value = single;
            number->value = (f64)single;
        } else {
            memcpy(&number->value, &bits, sizeof number->value);
            number->float32_value = (f32)number->value;
        }
        number->is_constant = true;
        number->constant = f64_bits(number->value);
        return number;
    }
    case TYPE_POINTER:
    case TYPE_PROC: {
        if (bits == 0) {
            Ast *null = baked_node<Ast>(b, AST_NULL, t);
            null->is_constant = true;
            null->constant = 0;
            return null;
        }
        if (t->kind == TYPE_POINTER) return refuse_pointer(b);
        s32 index = interp_proc_at(ct->interp, bits);
        Ast_Proc *proc = index >= 0 ? ir_lowering_source(ct->lowering, index) : nullptr;
        if (index < 0) {
            // Two foreign procedures may name one C function (glibc's index
            // is strchr): the value is the one of the run's type, which a
            // constant may name, or else the first.
            for (s32 k = interp_c_function_at(ct->interp, bits, 0); k >= 0;
                 k = interp_c_function_at(ct->interp, bits, k + 1)) {
                Ast_Proc *source = ir_lowering_source(ct->lowering, k);
                if (!source) continue;
                if (!proc || source->type == t) proc = source;
                if (source->type == t) break;
            }
        }
        if (!proc) return refuse_pointer(b);
        Ast_Name *name = baked_node<Ast_Name>(b, AST_NAME, t);
        name->name = proc->name;
        name->decl = proc;
        return name;
    }
    default: RIG_ASSERT(!"not a scalar"); return nullptr;
    }
}

// `size` bytes at `at`, as they lie in memory: little-endian, as both of
// Rig's targets are, so a scalar's are its canonical bits (interp.h).
static u64 read_bits(const u8 *at, s64 size) {
    u64 bits = 0;
    for (s64 k = 0; k < size; k++) bits |= (u64)at[k] << (8 * k);
    return bits;
}

// A struct or array literal of type t to hold `count` baked values, made as
// the checker would find a written one of constant data: is_data already,
// with no type written and no names, a struct's values its fields' in
// order, as its caller says (Ast_Literal.fields, literal_field_value), or a
// union's bytes (Ast_Literal.bytes, bake_value); and is_baked, so a
// constant may hold it as a baked view's elements (checker.cpp's
// check_constant_value).
static Ast_Literal *baked_literal(Baking *b, Type *t, s64 count) {
    Ast_Literal *literal = baked_node<Ast_Literal>(b, AST_LITERAL, t);
    literal->is_array = t->kind == TYPE_ARRAY;
    literal->is_data = 1;
    literal->is_baked = true;
    array_reserve(&literal->values, count);
    return literal;
}

static Ast *bake_value(Baking *b, Type *t, const u8 *at);

// A tagged union of type t whose bytes are at `at` (spec 3.20, 7.8): a
// literal of t holding the member its tag names (Ast_Literal.tag, the tag
// read as its type's sign reads it), and, unless that member holds
// nothing, the member's value, baked as any value of its type is, at the
// members' offset. The tag says which member's bytes are live, so they're
// read as that member, where a union's are only bytes (bake_value): a
// string or a view among them is copied, a pointer that isn't null
// refused. A tag no member has, as C may write one, is "#run failed: its
// result holds a tagged union whose tag names no member": nothing says
// whose bytes to bake.
static Ast *bake_tagged(Baking *b, Type *t, const u8 *at) {
    Type *tag_type = t->tag_type;
    s64 tag = (s64)extend_bits(tag_type, read_bits(at, tag_type->size));
    if (tag < 0 || tag >= t->fields.count) {
        return refuse(b, "%s failed: its result holds a tagged union whose tag names no member");
    }
    Type_Field *member = &t->fields[tag];
    RIG_ASSERT(member->type);  // made by the walk (check_run.cpp's walk_type)
    bool holds = member->type != &type_void;
    Ast_Literal *literal = baked_literal(b, t, holds ? 1 : 0);
    literal->tag = (s32)tag;
    if (!holds) return literal;
    Ast *value = bake_value(b, member->type, at + member->offset);
    if (!value) return nullptr;
    array_add(&literal->values, value);
    array_add(&literal->fields, (s32)tag);
    return literal;
}

// The string literal of the `count` bytes at `data`, copied, with a zero
// after them as a written literal's have: is_baked, so a global holding it
// gets bytes of its own (lower.cpp's string_copy_global).
static Ast_String *baked_string(Baking *b, const u8 *data, s64 count) {
    Ast_String *text = baked_node<Ast_String>(b, AST_STRING, &type_string);
    u8 *bytes = (u8 *)arena_alloc(b->c->arena, (u64)count + 1, 1);
    if (count) memcpy(bytes, data, (size_t)count);
    text->value = {bytes, count};
    text->is_baked = true;
    return text;
}

// The elements of an array of type `array`, from its first at `at`: the
// array literal holding them; null once one is refused. Elements of no
// size (an empty struct's, a [0]T's) hold nothing, all of them alike, and a
// view of them may count more than memory holds nodes: the literal gives
// none, as a literal's elements left out are zeros (lower.cpp's
// constant_bytes).
static Ast *bake_elements(Baking *b, Type *array, const u8 *at) {
    Type *element = array->element;
    s64 count = element->size ? array->count : 0;
    Ast_Literal *literal = baked_literal(b, array, count);
    for (s64 i = 0; i < count; i++) {
        Ast *value = bake_value(b, element, at + i * element->size);
        if (!value) return nullptr;
        array_add(&literal->values, value);
    }
    return literal;
}

// The node of a value of type t whose bytes are at `at`, in the compiler's
// memory, where the run left them; null when it can't be baked (refuse, or
// a message said already). As a written value of constant data would be:
// - A scalar is bake_scalar's, from its bytes.
// - A string is a string literal (Ast_String) of its count of bytes from
//   its data, copied, is_baked. A count below zero is "#run failed: its
//   result holds a string with a negative count", null data with a count
//   above zero "#run failed: its result holds a string with a count but no
//   data".
// - A struct is a literal of its fields' values. Every field's type is
//   made, a late one's too, even for a #run in the declaration pass,
//   before resolve_late_fields: the walk of what the run reaches made them
//   all through the run's type, before it ran (check_run.cpp's walk_type),
//   for every struct held by value through arrays and views, the only
//   ones baking meets (a pointer isn't followed).
// - A union, an anonymous one too, is a literal of its bytes, all of them
//   as the run left them (Ast_Literal.bytes, spec 3.19), not of its
//   members: they all lie over the same bytes, and which one the run wrote
//   last is the program's to know. A pointer, a view, a string, a
//   resizable array or a procedure value among them is baked as bytes, not
//   refused: an address from compile time in them means nothing at run
//   time, the program's business, as reading the wrong member is (spec
//   7.8).
// - A tagged union is a literal of its tag and the value of the member the
//   tag names, if it holds one (bake_tagged, spec 3.20): the tag says which
//   member's bytes are live, so they're baked as that member.
// - An array [N]T is a literal of its N elements.
// - A view []T is the array literal of its elements, a [count]T
//   (check_array_type, which says so when that's too big, and stops the
//   baking), standing where the []T is (lower.cpp's constant_bytes reads
//   an array value in a view's slot so). A []u8's literal holds its bytes
//   as a string literal too (Ast_Literal.text), what a cast of it to a
//   string is. A count below zero is "#run failed: its result holds a view
//   with a negative count"; null data with a count above zero, once the
//   array isn't too big, is "#run failed: its result holds a view with a
//   count but no data", unless its elements take no bytes: none are read
//   then, and it bakes. Other data that isn't memory the compiler may read
//   (not null) is a memory error (spec 8.6), not checked.
// - A resizable array [..]T is refused (refuse), whatever it holds.
// What a view or a string points at is copied as it is now: a later run
// that changes it leaves the baked value as it was.
static Ast *bake_value(Baking *b, Type *t, const u8 *at) {
    switch (t->kind) {
    case TYPE_STRING:
    case TYPE_VIEW: {
        s64 count = (s64)read_bits(at + VIEW_COUNT_OFFSET, 8);
        const u8 *data = (const u8 *)(uintptr_t)read_bits(at + VIEW_DATA_OFFSET, 8);
        if (count < 0) {
            return refuse(b, t->kind == TYPE_STRING ? "%s failed: its result holds a string with a negative count"
                                                    : "%s failed: its result holds a view with a negative count");
        }
        if (t->kind == TYPE_VIEW) {
            Type *array = check_array_type(b->c, t->element, (u64)count, b->at, {});
            if (!array) return nullptr;
            if (count > 0 && !data && t->element->size > 0) {
                return refuse(b, "%s failed: its result holds a view with a count but no data");
            }
            Ast *elements = bake_elements(b, array, data);
            if (elements && t->element == type_from_name(str("u8"))) {
                ((Ast_Literal *)elements)->text = baked_string(b, data, count);
            }
            return elements;
        }
        if (count > 0 && !data) return refuse(b, "%s failed: its result holds a string with a count but no data");
        return baked_string(b, data, count);
    }
    case TYPE_ARRAY: return bake_elements(b, t, at);
    // A resizable array is refused, a zeroed one too (spec 3.17): its
    // memory and its allocator are the compile-time world's, which the
    // program never sees, so the rule is the array, not what it holds now.
    // A view of its elements bakes as any view does.
    case TYPE_RESIZABLE: return refuse(b, "%s's result holds a resizable array, which can't be baked, for now");
    case TYPE_STRUCT: {
        if (t->is_tagged) return bake_tagged(b, t, at);
        if (t->is_union) {
            // Its bytes, all of them, whichever member wrote them (spec 3.19,
            // 7.8): copied into the checker's arena, the literal's only
            // content (Ast_Literal.bytes). Size 0 copies none: the literal
            // gives nothing, all zeros.
            Ast_Literal *literal = baked_literal(b, t, 0);
            if (t->size) {
                u8 *bytes = (u8 *)arena_alloc(b->c->arena, (u64)t->size, 1);
                memcpy(bytes, at, (size_t)t->size);
                literal->bytes = {bytes, t->size};
            }
            return literal;
        }
        Ast_Literal *literal = baked_literal(b, t, t->fields.count);
        for (s64 i = 0; i < t->fields.count; i++) {
            Type_Field *field = &t->fields[i];
            RIG_ASSERT(field->type);  // made by the walk (check_run.cpp's walk_type)
            Ast *value = bake_value(b, field->type, at + field->offset);
            if (!value) return nullptr;
            array_add(&literal->values, value);
            array_add(&literal->fields, (s32)i);
        }
        return literal;
    }
    default: return bake_scalar(b, t, read_bits(at, t->size));
    }
}

// How many of a failure's innermost frames are shown, and as many of its
// outermost: a recursion that never ends has a frame a level, tens of
// thousands of them, one line each, and a terminal or an editor's live check
// wants a few.
static const s64 RUN_FRAMES_SHOWN = 10;

// "#run failed: runtime error: MESSAGE", at `at`, the #run, and the frames
// after it, the paths of the program's files naming where each is; a
// #modify block's (spec 7.12) "#modify failed: ...", `who` being what ran.
// Of more than 2 * RUN_FRAMES_SHOWN + 1, only the innermost and the
// outermost RUN_FRAMES_SHOWN, and between them "    ... N more calls": N
// is 2 at least, as one call left out would take the line that says so.
static void report_failure(Compile_Time *ct, Position at, const char *who, Interp_Result *result, Arena *a) {
    Diagnostics *d = ct->diag;
    diag_error(d, at, "%s failed: runtime error: " STR_FMT, who, STR_ARG(result->message));
    Array<Interp_Frame> frames = result->frames;
    if (!frames.count) return;
    Array<String> paths = {};
    for (s64 i = 0; i < d->files.count; i++) array_add(&paths, d->files[i].path);
    if (frames.count <= 2 * RUN_FRAMES_SHOWN + 1) {
        diag_add_lines(d, interp_frames_text(a, frames, paths));
    } else {
        Array<Interp_Frame> inner = {frames.data, RUN_FRAMES_SHOWN, RUN_FRAMES_SHOWN};
        Array<Interp_Frame> outer = {frames.data + frames.count - RUN_FRAMES_SHOWN, RUN_FRAMES_SHOWN,
                                     RUN_FRAMES_SHOWN};
        String inner_text = interp_frames_text(a, inner, paths);
        String outer_text = interp_frames_text(a, outer, paths);
        diag_add_lines(d, string_printf(a, STR_FMT "    ... %lld more calls\n" STR_FMT, STR_ARG(inner_text),
                                        (long long)(frames.count - 2 * RUN_FRAMES_SHOWN), STR_ARG(outer_text)));
    }
    array_free(&paths);
}

// A run's start and end, an expression's, a top-level one's or a #modify
// block's (compile_time_modify): the world's parts are made the first time
// (make_parts), and all of it, from there to the run's end, is the runs'
// time (compile_time_nanoseconds), read on the monotonic clock first and
// last. No run happens inside another today: a #run in a run's code has
// already run, and its value is baked, and a #modify block's run asks the
// checker for nothing once it has started. The depth count is a guard:
// only a run that starts with none under way adds its time, so if one ever
// ran inside another, it wouldn't be counted twice.
static s64 start_run(Compile_Time *ct, Ast_File *file) {
    s64 start = os_nanoseconds();
    ct->running++;
    if (!ct->module) make_parts(ct, file);
    return start;
}

static void end_run(Compile_Time *ct, s64 start) {
    ct->running--;
    if (ct->running == 0) ct->run_time += os_nanoseconds() - start;
}

// What every run of `file`'s does, an expression's or a top-level one's,
// in order:
// 1. Its start (start_run).
// 2. The run's procedure, lowered with everything it reaches.
// 3. What the compiler printed so far is written out first (fflush), so it
//    comes before what the run prints, in order. Then the run, given `args`,
//    its result in *result: its strings in `scratch`, its arrays (results,
//    frames) on the heap, for the caller to free.
// 4. A failure is said, with its frames.
static void run_procedure(Compile_Time *ct, Ast_File *file, Ast_Run *run, Array<u64> args, Arena *scratch,
                          Interp_Result *result) {
    s64 start = start_run(ct, file);
    s32 proc = ir_lower_run(ct->lowering, run);
    fflush(nullptr);
    interp_run(ct->interp, proc, args, scratch, result);
    if (!result->ok) report_failure(ct, run->pos, "#run", result, scratch);
    end_run(ct, start);
}

// In order:
// 1. An aggregate result is copied through a hidden pointer, its procedure's
//    one parameter: memory of its size for it (1 byte at least, as calloc
//    may give null for 0).
// 2. The run (run_procedure), a failure said there.
// 3. Otherwise the result is baked: a scalar from its bits, an aggregate
//    from that memory. A part refused is said, and nothing is kept.
// 4. The memory and the result's arrays are freed: the strings the run gave
//    were copied into the diagnostics, and a baked value into the checker's
//    arena, a string's bytes too.
bool compile_time_run(Compile_Time *ct, Checker *c, Ast_Run *run) {
    Type *t = run->type;
    bool aggregate = type_is_aggregate(t);
    void *memory = nullptr;
    Array<u64> args = {};
    if (aggregate) {
        memory = calloc(1, t->size > 0 ? (size_t)t->size : 1);
        if (!memory) out_of_memory();
        array_add(&args, (u64)(uintptr_t)memory);
    }
    Arena scratch = arena_make();
    Interp_Result result = {};
    run_procedure(ct, c->file, run, args, &scratch, &result);
    Ast *value = nullptr;
    if (result.ok) {
        Baking baking = {ct, c, run->pos, "#run", {}};
        value = aggregate ? bake_value(&baking, t, (const u8 *)memory) : bake_scalar(&baking, t, result.results[0]);
        if (baking.refusal.count) diag_error(c->diag, run->pos, STR_FMT, STR_ARG(baking.refusal));
    }
    if (value) {
        run->value = value;
        run->is_constant = value->is_constant;
        run->constant = value->constant;
    }
    free(memory);
    array_free(&args);
    array_free(&result.results);
    array_free(&result.frames);
    arena_free(&scratch);
    return value != nullptr;
}

// A constant binding's value, `value` of type t (spec 7.12), written into
// its slot as it lies in memory: a number's, a bool's or an enum's
// canonical bits (interp.h), t->size of them, little-endian, as both of
// Rig's targets are, a float32's narrowed from the double Ast.constant
// keeps; a string's count and data, its bytes first copied into `world`,
// memory as long as the world, so the block, which may write through its
// data, never writes into the program's literal, and a global it keeps the
// string in still holds it in every later run.
static void write_constant(Arena *world, Type *t, Ast *value, u8 *slot) {
    if (t->kind == TYPE_STRING) {
        Ast_String *literal = literal_address(value);
        String text = literal ? literal->value : String{};
        u8 *bytes = (u8 *)arena_alloc(world, (u64)text.count + 1, 1);
        if (text.count) memcpy(bytes, text.data, (size_t)text.count);
        s64 count = text.count;
        u64 data = (u64)(uintptr_t)bytes;
        memcpy(slot + VIEW_COUNT_OFFSET, &count, sizeof count);
        memcpy(slot + VIEW_DATA_OFFSET, &data, sizeof data);
        return;
    }
    RIG_ASSERT(value->is_constant && t->size <= 8);
    u64 bits = value->constant;
    if (t->kind == TYPE_FLOAT && t->size == 4) {
        f32 single = (f32)f64_from_bits(bits);
        u32 low;
        memcpy(&low, &single, sizeof low);
        bits = low;
    }
    memcpy(slot, &bits, (size_t)t->size);
}

// In order:
// 1. A block that describes types (Ast_Modify.describes) has the types it
//    is given walked for their descriptions first (check_run.cpp's
//    reach_descriptions), each laid out: an error there, said, ends it.
// 2. Its start (start_run), and its procedure, lowered once
//    (ir_lower_modify).
// 3. The bindings block, MODIFY_SLOT_SIZE zeroed bytes a binding, each
//    filled: a type with its handle, its description's address when the
//    block describes types (ir_lowering_type_info, then interp_map maps it,
//    so interp_global gives where it is), its Type * otherwise; a constant
//    as it lies in memory (write_constant). A description that can't be
//    mapped, as a C function it names is nowhere, fails the run, as it
//    would fail a #run's.
// 4. The run, after a fflush as a #run's is, given the hidden pointer to
//    the message's memory and the bindings block's address. A failure is
//    said at the #modify, with its frames.
// 5. Otherwise its results are read back: the bool, the message baked as a
//    string (into the checker's arena), and each slot, a type by its handle
//    (interp_global_at and ir_lowering_described turn an address back into
//    its type), a constant baked as any value of its type is. A part
//    refused, a string with a negative count or with a count but no data,
//    is said at the #modify, and the run has failed.
// 6. The memory is freed, as compile_time_run frees its own: the given
//    strings' bytes stay, in the world's arena (write_constant).
bool compile_time_modify(Compile_Time *ct, Checker *c, Ast_Modify *modify, Array<Generic_Binding> *bindings,
                         bool *accepted, String *message) {
    Array<Generic_Binding> &given = *bindings;
    if (modify->describes) {
        Array<Type *> types = {};
        for (s64 i = 0; i < given.count; i++) {
            if (given[i].is_type) array_add(&types, given[i].type);
        }
        // Laying a struct instance out enters it and leaves it, which sets
        // the chain back to the caller's: the run's own is put back after.
        String context = c->diag->context;
        bool clean = reach_descriptions(c, modify->pos, types);
        c->diag->context = context;
        array_free(&types);
        if (!clean) return false;
    }
    s64 start = start_run(ct, c->file);
    s32 proc = ir_lower_modify(ct->lowering, modify);
    Array<s32> descriptions = {};  // by binding: a type's description's global, -1 for none
    for (s64 i = 0; i < given.count; i++) {
        bool described = modify->describes && given[i].is_type;
        array_add(&descriptions, described ? ir_lowering_type_info(ct->lowering, given[i].type) : -1);
    }
    Arena scratch = arena_make();
    Interp_Result result = {};
    u8 *text = (u8 *)calloc(1, (size_t)type_string.size);
    u8 *block = (u8 *)calloc(given.count ? (size_t)given.count : 1, (size_t)MODIFY_SLOT_SIZE);
    if (!text || !block) out_of_memory();
    if (interp_map(ct->interp, &scratch, &result.message)) {
        for (s64 i = 0; i < given.count; i++) {
            u8 *slot = block + i * MODIFY_SLOT_SIZE;
            if (!given[i].is_type) {
                write_constant(&ct->arena, given[i].type, given[i].value, slot);
                continue;
            }
            u64 handle = descriptions[i] >= 0 ? (u64)(uintptr_t)interp_global(ct->interp, descriptions[i])
                                              : (u64)(uintptr_t)given[i].type;
            memcpy(slot, &handle, sizeof handle);
        }
        Array<u64> args = {};
        array_add(&args, (u64)(uintptr_t)text);
        array_add(&args, (u64)(uintptr_t)block);
        fflush(nullptr);
        interp_run(ct->interp, proc, args, &scratch, &result);
        array_free(&args);
    }
    if (!result.ok) report_failure(ct, modify->pos, "#modify", &result, &scratch);
    end_run(ct, start);
    bool ran = result.ok;
    if (ran) {
        Baking baking = {ct, c, modify->pos, "#modify", {}};
        *accepted = result.results[0] != 0;
        Ast *said = bake_value(&baking, &type_string, text);
        if (said) *message = ((Ast_String *)said)->value;
        for (s64 i = 0; i < given.count && !baking.refusal.count; i++) {
            u8 *slot = block + i * MODIFY_SLOT_SIZE;
            if (!given[i].is_type) {
                Ast *value = bake_value(&baking, given[i].type, slot);
                if (value) given[i].value = value;
                continue;
            }
            u64 handle = read_bits(slot, 8);
            given[i].type = modify->describes
                                ? ir_lowering_described(ct->lowering, interp_global_at(ct->interp, handle))
                                : (Type *)(uintptr_t)handle;
            // Only a Type value is ever assigned a Type variable, and every
            // one is a type's handle.
            RIG_ASSERT(given[i].type);
        }
        if (baking.refusal.count) diag_error(c->diag, modify->pos, STR_FMT, STR_ARG(baking.refusal));
        ran = !baking.refusal.count;
    }
    free(text);
    free(block);
    array_free(&descriptions);
    array_free(&result.results);
    array_free(&result.frames);
    arena_free(&scratch);
    return ran;
}

// Each run as an expression's is run (run_procedure), with no arguments: a
// top-level run's procedure has no result to copy, its expression's value
// or its block's end thrown away (ir_lower_run). Ast_File.runs is in the
// order they run in already: file by file in load order, source order
// within a file, as the loader puts the tree's lists once the top-level
// #ifs are decided (ast_sort_declarations, load.h). A failure is said, and
// the next run starts afresh on an empty stack, with the globals as the
// failed one left them.
void compile_time_run_top_level(Compile_Time *ct, Ast_File *file) {
    for (s64 i = 0; i < file->runs.count; i++) {
        Arena scratch = arena_make();
        Interp_Result result = {};
        run_procedure(ct, file, file->runs[i], {}, &scratch, &result);
        array_free(&result.results);
        array_free(&result.frames);
        arena_free(&scratch);
    }
}

s64 compile_time_nanoseconds(Compile_Time *ct) {
    return ct->run_time;
}
