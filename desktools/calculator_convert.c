#include "calculator.h"

#include <math.h>

struct unit {
    const char *name, *symbol;
    double scale;
};

struct category {
    const char *name;
    const struct unit *units;
    unsigned count;
};

static const struct unit length[] = {
    {"Meters", "m", 1}, {"Millimeters", "mm", .001}, {"Centimeters", "cm", .01},
    {"Kilometers", "km", 1000}, {"Inches", "in", .0254}, {"Feet", "ft", .3048},
    {"Yards", "yd", .9144}, {"Miles", "mi", 1609.344}, {"Nautical miles", "nmi", 1852},
};
static const struct unit area[] = {
    {"Square meters", "m²", 1}, {"Square centimeters", "cm²", .0001}, {"Square kilometers", "km²", 1e6},
    {"Square inches", "in²", .00064516}, {"Square feet", "ft²", .09290304},
    {"Hectares", "ha", 1e4}, {"Acres", "ac", 4046.8564224},
};
static const struct unit volume[] = {
    {"Liters", "L", 1}, {"Milliliters", "mL", .001}, {"Cubic meters", "m³", 1000},
    {"US fluid ounces", "fl oz", .0295735295625}, {"US cups", "cup", .2365882365},
    {"US gallons", "gal", 3.785411784}, {"Imperial gallons", "imp gal", 4.54609},
};
static const struct unit mass[] = {
    {"Kilograms", "kg", 1}, {"Grams", "g", .001}, {"Milligrams", "mg", 1e-6},
    {"Metric tons", "t", 1000}, {"Ounces", "oz", .028349523125}, {"Pounds", "lb", .45359237},
};
static const struct unit temperature[] = {
    {"Celsius", "°C", 1}, {"Fahrenheit", "°F", 1}, {"Kelvin", "K", 1},
};
static const struct unit speed[] = {
    {"Meters per second", "m/s", 1}, {"Kilometers per hour", "km/h", 1.0/3.6},
    {"Miles per hour", "mph", .44704}, {"Knots", "kn", 1852.0/3600},
    {"Feet per second", "ft/s", .3048},
};
static const struct unit duration[] = {
    {"Seconds", "s", 1}, {"Milliseconds", "ms", .001}, {"Minutes", "min", 60},
    {"Hours", "h", 3600}, {"Days", "d", 86400}, {"Weeks", "wk", 604800},
};
static const struct unit angles[] = {
    {"Degrees", "°", 1}, {"Radians", "rad", 180/3.14159265358979323846},
    {"Gradians", "grad", .9}, {"Turns", "turn", 360},
};
static const struct unit pressure[] = {
    {"Pascals", "Pa", 1}, {"Kilopascals", "kPa", 1000}, {"Bar", "bar", 100000},
    {"Atmospheres", "atm", 101325}, {"Pounds per square inch", "psi", 6894.757293168},
    {"Torr", "Torr", 101325.0/760},
};
static const struct unit energy[] = {
    {"Joules", "J", 1}, {"Kilojoules", "kJ", 1000}, {"Calories", "cal", 4.184},
    {"Kilocalories", "kcal", 4184}, {"Watt-hours", "Wh", 3600},
    {"Kilowatt-hours", "kWh", 3600000}, {"British thermal units", "BTU", 1055.05585262},
};
static const struct unit power[] = {
    {"Watts", "W", 1}, {"Kilowatts", "kW", 1000}, {"Megawatts", "MW", 1e6},
    {"Mechanical horsepower", "hp", 745.6998715822702},
};
static const struct unit data[] = {
    {"Bytes", "B", 1}, {"Bits", "bit", .125}, {"Kilobytes", "kB", 1e3}, {"Megabytes", "MB", 1e6},
    {"Gigabytes", "GB", 1e9}, {"Terabytes", "TB", 1e12}, {"Kibibytes", "KiB", 1024},
    {"Mebibytes", "MiB", 1048576}, {"Gibibytes", "GiB", 1073741824}, {"Tebibytes", "TiB", 1099511627776.0},
};

#define CATEGORY(name, list) { name, list, sizeof(list) / sizeof(list[0]) }
static const struct category categories[] = {
    CATEGORY("Length", length), CATEGORY("Area", area), CATEGORY("Volume", volume), CATEGORY("Mass", mass),
    CATEGORY("Temperature", temperature), CATEGORY("Speed", speed), CATEGORY("Time", duration),
    CATEGORY("Angle", angles), CATEGORY("Pressure", pressure), CATEGORY("Energy", energy),
    CATEGORY("Power", power), CATEGORY("Data size", data),
};
#undef CATEGORY

unsigned desk_conversion_categories(void) {
    return sizeof(categories) / sizeof(categories[0]);
}

const char *desk_conversion_category(unsigned category) {
    return categories[category].name;
}

unsigned desk_conversion_units(unsigned category) {
    return categories[category].count;
}

const char *desk_conversion_unit(unsigned category, unsigned unit) {
    return categories[category].units[unit].name;
}

const char *desk_conversion_symbol(unsigned category, unsigned unit) {
    return categories[category].units[unit].symbol;
}

static double convert_temperature(double input, unsigned from, unsigned to) {
    if (from == 1) input = (input - 32) * (5.0 / 9);
    if (from == 2) input -= 273.15;
    if (to == 1) return input * (9.0 / 5) + 32;
    if (to == 2) return input + 273.15;
    return input;
}

const char *desk_calculate_convert(double input, struct calc_conversion conversion, double *result) {
    if (conversion.category >= desk_conversion_categories()) return "Unknown unit category.";
    const struct category *category = &categories[conversion.category];
    if (conversion.from >= category->count || conversion.to >= category->count) return "Unknown unit.";
    double value = input;
    if (conversion.from != conversion.to) {
        if (category->units == temperature) value = convert_temperature(input, conversion.from, conversion.to);
        else value = input * (category->units[conversion.from].scale / category->units[conversion.to].scale);
    }
    if (!isfinite(value)) return "The result is outside the supported range.";
    *result = value;
    return 0;
}
