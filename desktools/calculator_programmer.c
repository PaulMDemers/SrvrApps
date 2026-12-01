#include "calculator.h"

#include <string.h>

struct program_parser {
    const char *next, *error;
    struct calc_program_options options;
    uint64_t mask;
    unsigned depth;
};

enum program_operation {
    OP_OR, OP_XOR, OP_AND, OP_LEFT, OP_RIGHT, OP_ADD, OP_SUBTRACT,
    OP_MULTIPLY, OP_DIVIDE, OP_MODULO, OP_NONE
};

static const unsigned precedence[] = {
    [OP_OR] = 1, [OP_XOR] = 2, [OP_AND] = 3, [OP_LEFT] = 4, [OP_RIGHT] = 4,
    [OP_ADD] = 5, [OP_SUBTRACT] = 5, [OP_MULTIPLY] = 6, [OP_DIVIDE] = 6, [OP_MODULO] = 6,
    [OP_NONE] = 0,
};

static void skip_space(struct program_parser *p) {
    while (*p->next == ' ' || *p->next == '\t') p->next++;
}

static int digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return 16;
}

static int take(struct program_parser *p, const char *token) {
    skip_space(p);
    const char *s = p->next;
    int word = *token >= 'a' && *token <= 'z';
    for (; *token; token++, s++) {
        char c = *s;
        if (word && c >= 'A' && c <= 'Z') c = (char)(c + 'a' - 'A');
        if (c != *token) return 0;
    }
    if (word && ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9')))
        return 0;
    p->next = s;
    return 1;
}

static uint64_t fail(struct program_parser *p, const char *message) {
    if (!p->error) p->error = message;
    return 0;
}

static unsigned prefix(char c) {
    switch (c) {
    case 'x': case 'X': return 16;
    case 'd': case 'D': return 10;
    case 'o': case 'O': return 8;
    case 'b': case 'B': return 2;
    default: return 0;
    }
}

static uint64_t number(struct program_parser *p) {
    unsigned base = p->options.base;
    if (*p->next == '0') {
        unsigned explicit_base = prefix(p->next[1]);
        int prefix_is_digit = digit(p->next[1]) < (int)base;
        if (explicit_base && (!prefix_is_digit || ((p->next[1] == 'b' || p->next[1] == 'd') &&
                                                     digit(p->next[2]) < (int)explicit_base))) {
            base = explicit_base;
            p->next += 2;
        }
    }
    if (digit(*p->next) >= (int)base) return fail(p, "Enter an integer in the selected base.");
    uint64_t value = 0;
    for (int d; (d = digit(*p->next)) < (int)base; p->next++) {
        if (value > (UINT64_MAX - (unsigned)d) / base)
            return fail(p, "The integer exceeds 64 bits.");
        value = value * base + (unsigned)d;
    }
    return value & p->mask;
}

static uint64_t expression(struct program_parser *p, unsigned min_precedence);

static uint64_t unary(struct program_parser *p) {
    if (p->error) return 0;
    if (p->depth == 32) return fail(p, "Expression is too deeply nested.");
    p->depth++;
    uint64_t value;
    if (take(p, "+")) value = unary(p);
    else if (take(p, "-") || take(p, "−")) value = 0 - unary(p);
    else if (take(p, "~") || take(p, "not")) value = ~unary(p);
    else if (take(p, "(")) {
        value = expression(p, 1);
        if (!take(p, ")")) value = fail(p, "A closing parenthesis is missing.");
    } else value = number(p);
    p->depth--;
    return value & p->mask;
}

static enum program_operation operator_at(struct program_parser *p) {
    static const struct { const char *text; enum program_operation op; } operators[] = {
        {"or", OP_OR}, {"|", OP_OR}, {"xor", OP_XOR}, {"^", OP_XOR}, {"and", OP_AND}, {"&", OP_AND},
        {"<<", OP_LEFT}, {">>", OP_RIGHT}, {"+", OP_ADD}, {"-", OP_SUBTRACT}, {"−", OP_SUBTRACT},
        {"*", OP_MULTIPLY}, {"×", OP_MULTIPLY}, {"/", OP_DIVIDE}, {"÷", OP_DIVIDE}, {"%", OP_MODULO},
        {"mod", OP_MODULO},
    };
    for (unsigned i = 0; i < sizeof(operators) / sizeof(operators[0]); i++)
        if (take(p, operators[i].text)) return operators[i].op;
    return OP_NONE;
}

static int negative(uint64_t value, struct calc_program_options options) {
    return options.signed_values && (value >> (options.width - 1));
}

static uint64_t division(struct program_parser *p, uint64_t left, uint64_t right, int modulo) {
    if (!right) return fail(p, "Division by zero.");
    int left_negative = negative(left, p->options), right_negative = negative(right, p->options);
    if (left_negative) left = (0 - left) & p->mask;
    if (right_negative) right = (0 - right) & p->mask;
    uint64_t magnitude = modulo ? left % right : left / right;
    return (modulo ? left_negative : left_negative != right_negative) ? 0 - magnitude : magnitude;
}

static uint64_t shift(struct program_parser *p, uint64_t left, uint64_t distance, int right) {
    if (distance >= p->options.width) return fail(p, "The shift must be smaller than the word size.");
    if (!right) return left << distance;
    uint64_t result = left >> distance;
    if (negative(left, p->options)) result |= p->mask ^ (p->mask >> distance);
    return result;
}

static uint64_t apply(struct program_parser *p, enum program_operation op, uint64_t left, uint64_t right) {
    switch (op) {
    case OP_OR: return left | right;
    case OP_XOR: return left ^ right;
    case OP_AND: return left & right;
    case OP_LEFT: case OP_RIGHT: return shift(p, left, right, op == OP_RIGHT);
    case OP_ADD: return left + right;
    case OP_SUBTRACT: return left - right;
    case OP_MULTIPLY: return left * right;
    case OP_DIVIDE: case OP_MODULO: return division(p, left, right, op == OP_MODULO);
    case OP_NONE: break;
    }
    return left;
}

static uint64_t expression(struct program_parser *p, unsigned min_precedence) {
    uint64_t left = unary(p);
    while (!p->error) {
        const char *next = p->next;
        enum program_operation op = operator_at(p);
        if (precedence[op] < min_precedence) {
            p->next = next;
            break;
        }
        uint64_t right = expression(p, precedence[op] + 1);
        if (!p->error) left = apply(p, op, left, right) & p->mask;
    }
    return left;
}

static uint64_t width_mask(unsigned width) {
    return UINT64_MAX >> (64 - width);
}

const char *desk_calculate_program(const char *input, struct calc_program_options options, uint64_t *result) {
    if ((options.width != 8 && options.width != 16 && options.width != 32 && options.width != 64) ||
        (options.base != 2 && options.base != 8 && options.base != 10 && options.base != 16))
        return "Invalid programmer settings.";
    struct program_parser p = { .next = input, .options = options, .mask = width_mask(options.width) };
    uint64_t value = expression(&p, 1);
    skip_space(&p);
    if (*p.next) fail(&p, "Unexpected character or digit for the selected base.");
    if (!p.error) *result = value;
    return p.error;
}

void desk_calculate_format_integer(char *out, uint64_t value, struct calc_program_options options) {
    uint64_t mask = width_mask(options.width);
    value &= mask;
    if (options.base == 10) {
        if (negative(value, options)) {
            *out++ = '-';
            value = (0 - value) & mask;
        }
    } else {
        *out++ = '0';
        *out++ = options.base == 2 ? 'b' : options.base == 8 ? 'o' : 'x';
    }
    static const char digits[] = "0123456789ABCDEF";
    char reversed[64];
    unsigned count = 0;
    do {
        reversed[count++] = digits[value % options.base];
        value /= options.base;
    } while (value);
    while (count) *out++ = reversed[--count];
    *out = 0;
}
