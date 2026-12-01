#include "calculator.h"

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define CALC_PI 3.14159265358979323846264338327950288
#define CALC_E 2.71828182845904523536028747135266250
#define CALC_DEPTH 32

struct parser {
    const char *p, *error;
    unsigned depth;
    int degrees;
};

struct value {
    double number;
    int percent;
};

static void spaces(struct parser *s) {
    while (*s->p == ' ' || *s->p == '\t') s->p++;
}

static int take(struct parser *s, const char *token) {
    spaces(s);
    size_t length = strlen(token);
    if (strncmp(s->p, token, length)) return 0;
    s->p += length;
    return 1;
}

static int letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static char lower(char c) {
    return c >= 'A' && c <= 'Z' ? (char)(c + 'a' - 'A') : c;
}

static int word(struct parser *s, const char *token) {
    spaces(s);
    const char *p = s->p;
    while (*token && lower(*p) == *token) {
        p++;
        token++;
    }
    if (*token || letter(*p) || (*p >= '0' && *p <= '9') || *p == '_') return 0;
    s->p = p;
    return 1;
}

static double error(struct parser *s, const char *message) {
    if (!s->error) s->error = message;
    return 0;
}

static double finite_result(struct parser *s, double number) {
    if (!s->error && !isfinite(number)) return error(s, "The result is outside the supported range.");
    return number;
}

static double divide(struct parser *s, double left, double right) {
    if (right == 0) return error(s, "Division by zero.");
    return left / right;
}

static double power_value(struct parser *s, double base, double exponent) {
    if (base == 0 && exponent < 0) return error(s, "Division by zero.");
    if (base < 0 && exponent != trunc(exponent)) return error(s, "The input is outside the function domain.");
    double result = pow(base, exponent);
    if (result == 0 && base != 0) return error(s, "The result is outside the supported range.");
    return result;
}

static double angle(struct parser *s, double input) {
    return s->degrees ? fmod(input, 360) * (CALC_PI / 180) : input;
}

static double inverse_angle(struct parser *s, double result) {
    return s->degrees ? result * (180 / CALC_PI) : result;
}

enum function_id {
    F_SQRT, F_SQUARE, F_INVERSE, F_ABS, F_LOG, F_LN, F_EXP, F_SIN, F_COS, F_TAN,
    F_ASIN, F_ACOS, F_ATAN, F_ROOT, F_FACTORIAL
};

static double factorial(struct parser *s, double x) {
    if (x < 0 || x != trunc(x)) return error(s, "Factorial needs a non-negative integer.");
    if (x > 170) return error(s, "The result is outside the supported range.");
    double result = 1;
    for (unsigned n = 2; n <= (unsigned)x; n++) result *= n;
    return result;
}

static double function(struct parser *s, enum function_id id, double x, double y) {
    switch (id) {
    case F_SQUARE: return x * x;
    case F_INVERSE: return divide(s, 1, x);
    case F_ABS: return fabs(x);
    case F_EXP: {
        double result = exp(x);
        if (result == 0) return error(s, "The result is outside the supported range.");
        return result;
    }
    case F_SIN: return sin(angle(s, x));
    case F_COS: return cos(angle(s, x));
    case F_TAN:
        if (s->degrees ? fabs(fmod(x, 180)) == 90 : fabs(x) == CALC_PI / 2)
            break;
        return tan(angle(s, x));
    case F_ATAN: return inverse_angle(s, atan(x));
    case F_SQRT: if (x >= 0) return sqrt(x); break;
    case F_LN: if (x > 0) return log(x); break;
    case F_LOG: if (x > 0) return log10(x); break;
    case F_ASIN: if (fabs(x) <= 1) return inverse_angle(s, asin(x)); break;
    case F_ACOS: if (fabs(x) <= 1) return inverse_angle(s, acos(x)); break;
    case F_ROOT:
        if (y == 0) break;
        if (x >= 0) return power_value(s, x, 1 / y);
        if (fabs(fmod(y, 2)) == 1) return -power_value(s, -x, 1 / y);
        break;
    case F_FACTORIAL: return factorial(s, x);
    }
    return error(s, "The input is outside the function domain.");
}

static struct value sum(struct parser *s);
static struct value unary(struct parser *s);

static double atom(struct parser *s) {
    if (take(s, "(")) {
        double value = sum(s).number;
        if (!take(s, ")")) return error(s, "A closing parenthesis is missing.");
        return value;
    }
    if (word(s, "pi") || take(s, "π")) return CALC_PI;
    if (word(s, "e")) return CALC_E;
    static const struct { const char *name; enum function_id id; } names[] = {
        {"sqrt", F_SQRT}, {"sqr", F_SQUARE}, {"inv", F_INVERSE}, {"abs", F_ABS},
        {"log", F_LOG}, {"log10", F_LOG}, {"ln", F_LN}, {"exp", F_EXP},
        {"sin", F_SIN}, {"cos", F_COS}, {"tan", F_TAN}, {"asin", F_ASIN},
        {"acos", F_ACOS}, {"atan", F_ATAN}, {"root", F_ROOT}, {"fact", F_FACTORIAL},
    };
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (!word(s, names[i].name)) continue;
        if (!take(s, "(")) return error(s, "Put the function arguments in parentheses.");
        double first = sum(s).number, second = 0;
        if (names[i].id == F_ROOT) {
            if (!take(s, ",")) return error(s, "Separate the value and root with a comma.");
            second = sum(s).number;
        }
        if (!take(s, ")")) return error(s, "A closing parenthesis is missing.");
        return s->error ? 0 : function(s, names[i].id, first, second);
    }
    if ((*s->p < '0' || *s->p > '9') && *s->p != '.')
        return error(s, "Enter a number, a function, or a parenthesized expression.");
    char *end;
    errno = 0;
    double value = strtod(s->p, &end);
    if (errno == ERANGE && (value == 0 || !isfinite(value)))
        return error(s, "The number is outside the supported range.");
    if (end == s->p) return error(s, "Enter a number.");
    s->p = end;
    return value;
}

static struct value power(struct parser *s) {
    struct value value = { .number = finite_result(s, atom(s)) };
    while (!s->error) {
        if (take(s, "%")) {
            value.number /= 100;
            value.percent = 1;
        } else if (take(s, "!")) {
            value.number = factorial(s, value.number);
            value.percent = 0;
        } else break;
    }
    if (!s->error && take(s, "^")) {
        double exponent = unary(s).number;
        if (!s->error) value = (struct value){ .number = finite_result(s, power_value(s, value.number, exponent)) };
    }
    return value;
}

static struct value unary(struct parser *s) {
    if (s->error) return (struct value){0};
    if (s->depth == CALC_DEPTH) {
        error(s, "Expression is too deeply nested.");
        return (struct value){0};
    }
    s->depth++;
    struct value value;
    if (take(s, "+")) {
        value = unary(s);
    } else if (take(s, "-") || take(s, "−")) {
        value = unary(s);
        value.number = -value.number;
    } else value = power(s);
    s->depth--;
    return value;
}

static struct value product(struct parser *s) {
    struct value value = unary(s);
    while (!s->error) {
        char op;
        if (take(s, "*") || take(s, "×")) op = '*';
        else if (take(s, "/") || take(s, "÷")) op = '/';
        else if (word(s, "mod")) op = '%';
        else break;
        double right = unary(s).number;
        if (s->error) break;
        double left = value.number, result;
        if (op == '*') result = left * right;
        else if (right == 0) result = error(s, "Division by zero.");
        else if (op == '/') result = left / right;
        else result = fmod(left, right);
        value = (struct value){ .number = finite_result(s, result) };
    }
    return value;
}

static struct value sum(struct parser *s) {
    struct value value = product(s);
    while (!s->error) {
        int subtract;
        if (take(s, "+")) subtract = 0;
        else if (take(s, "-") || take(s, "−")) subtract = 1;
        else break;
        struct value right = product(s);
        if (s->error) break;
        double amount = right.percent ? value.number * right.number : right.number;
        value = (struct value){ .number = finite_result(s, value.number + (subtract ? -amount : amount)) };
    }
    return value;
}

const char *desk_calculate_angle(const char *expression, int degrees, double *result) {
    struct parser s = { .p = expression, .degrees = degrees };
    double value = sum(&s).number;
    spaces(&s);
    if (*s.p) error(&s, "Unexpected character in the expression.");
    if (!s.error) *result = value;
    return s.error;
}

const char *desk_calculate(const char *expression, double *result) {
    return desk_calculate_angle(expression, 0, result);
}
