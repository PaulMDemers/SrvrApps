#ifndef DESKTOOLS_CALCULATOR_H
#define DESKTOOLS_CALCULATOR_H

#include <stdint.h>

enum calc_mode { CALC_BASIC, CALC_SCIENTIFIC, CALC_PROGRAMMER, CALC_CONVERT, CALC_MODE_COUNT };

struct calc_program_options {
    unsigned base, width;
    int signed_values;
};

struct calc_conversion {
    unsigned category, from, to;
};

/* Return NULL on success and leave the output untouched on failure. */
const char *desk_calculate(const char *expression, double *result);
const char *desk_calculate_angle(const char *expression, int degrees, double *result);
const char *desk_calculate_program(const char *expression, struct calc_program_options options, uint64_t *result);
void desk_calculate_format_integer(char *out, uint64_t value, struct calc_program_options options);
unsigned desk_conversion_categories(void);
const char *desk_conversion_category(unsigned category);
unsigned desk_conversion_units(unsigned category);
const char *desk_conversion_unit(unsigned category, unsigned unit);
const char *desk_conversion_symbol(unsigned category, unsigned unit);
const char *desk_calculate_convert(double input, struct calc_conversion conversion, double *result);

#endif
