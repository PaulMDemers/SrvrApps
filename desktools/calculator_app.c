#include "app.h"

#include <srvros/desk_log.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum calc_panel {
    PANEL_MAIN, PANEL_HISTORY, PANEL_TOOLS, PANEL_FUNCTIONS, PANEL_OPERATORS,
    PANEL_BASE, PANEL_WIDTH, PANEL_BITS, PANEL_CATEGORY, PANEL_FROM, PANEL_TO
};

enum { CALC_SIN = CALC_BIT_FIRST + 64, CALC_COS };

struct calc_key { const char *label, *token; };

static const struct calc_key keys[] = {
    {"(", "("}, {")", ")"}, {"Delete", NULL}, {"Ans", NULL},
    {"7", "7"}, {"8", "8"}, {"9", "9"}, {"÷", "/"},
    {"4", "4"}, {"5", "5"}, {"6", "6"}, {"×", "*"},
    {"1", "1"}, {"2", "2"}, {"3", "3"}, {"−", "-"},
    {"0", "0"}, {".", "."}, {"±", NULL}, {"+", "+"},
};

static const struct calc_key functions[] = {
    {"Square root", "sqrt("}, {"Nth root", "root("}, {"Power", "^"},
    {"Square", "sqr("}, {"Reciprocal", "inv("}, {"Absolute value", "abs("},
    {"Factorial", "!"}, {"Modulo", " mod "}, {"Pi", "pi"}, {"Euler’s number", "e"},
    {"Logarithm (base 10)", "log("}, {"Natural logarithm", "ln("}, {"Exponential", "exp("},
    {"Sine", "sin("}, {"Cosine", "cos("}, {"Tangent", "tan("},
    {"Inverse sine", "asin("}, {"Inverse cosine", "acos("}, {"Inverse tangent", "atan("},
};

static const struct calc_key operators[] = {
    {"AND", " AND "}, {"OR", " OR "}, {"XOR", " XOR "}, {"NOT", "~"},
    {"Shift left", " << "}, {"Shift right", " >> "}, {"Remainder", " mod "},
};

static const struct { unsigned action; const char *label, *description; } basic_tools[] = {
    {CALC_PERCENT, "%", "Percent"}, {CALC_SQUARE, "x²", "Square"},
    {CALC_SQRT, "Root", "Square root"}, {CALC_RECIPROCAL, "1/x", "Reciprocal"},
    {CALC_MEM_CLEAR, "MC", "Clear memory"}, {CALC_MEM_RECALL, "MR", "Recall memory"},
    {CALC_MEM_STORE, "MS", "Store in memory"}, {CALC_MEM_ADD, "M+", "Add to memory"},
    {CALC_MEM_SUBTRACT, "M−", "Subtract from memory"},
};

static const unsigned bases[] = {2, 8, 10, 16};
static const char *const base_names[] = {"Binary", "Octal", "Decimal", "Hexadecimal"};
static const char *const base_short[] = {"BIN", "OCT", "DEC", "HEX"};
static const unsigned widths[] = {8, 16, 32, 64};
static const char *const width_names[] = {"8-bit", "16-bit", "32-bit", "64-bit"};

static unsigned base_index(unsigned base) {
    if (base == 2) return 0;
    if (base == 8) return 1;
    if (base == 10) return 2;
    return 3;
}

static unsigned width_index(unsigned width) {
    if (width == 8) return 0;
    if (width == 16) return 1;
    if (width == 32) return 2;
    return 3;
}

static unsigned draft_index(enum calc_mode mode) {
    if (mode == CALC_PROGRAMMER) return 1;
    if (mode == CALC_CONVERT) return 2;
    return 0;
}

static void rows(struct tool *t) {
    for (int i = 0; i < t->calc_count; i++) {
        const struct calc_entry *entry = &t->calc_entries[i];
        t->calc_rows[i] = (struct desk_table_row){ .id=entry->id, .cells={entry->expression, entry->result} };
    }
    desk_table_rows(&t->calc_history, t->calc_rows, t->calc_count);
}

static int insert(struct tool *t, const char *text, int replace) {
    size_t anchor = t->body_text.anchor, caret = t->body_text.caret;
    if (replace) desk_text_buffer_select(&t->body_text, 0, t->body_text.length);
    if (desk_text_buffer_insert(&t->body_text, text, strlen(text)) < 0) {
        desk_text_buffer_select(&t->body_text, anchor, caret);
        tool_status(t, "The expression is too long.");
        return 0;
    }
    t->calc_just_evaluated = 0;
    desk_edit_reveal(&t->body);
    tool_status(t, "Enter evaluates the expression.");
    return 1;
}

static void exact_real(char *text, double value) {
    snprintf(text, CALC_RESULT_BYTES, "%.12g", value);
    if (strtod(text, NULL) != value) snprintf(text, CALC_RESULT_BYTES, "%.17g", value);
}

static void exact_result(const struct tool *t, char *text) {
    if (t->calc_settings.mode == CALC_PROGRAMMER) {
        struct calc_program_options options = t->calc_settings.program;
        options.base = 16;
        desk_calculate_format_integer(text, t->calc_value.integer, options);
    } else exact_real(text, t->calc_value.real);
}

static void format_result(struct tool *t) {
    if (!t->calc_value.valid) t->calc_result[0] = 0;
    else if (t->calc_settings.mode == CALC_PROGRAMMER)
        desk_calculate_format_integer(t->calc_result, t->calc_value.integer, t->calc_settings.program);
    else snprintf(t->calc_result, sizeof(t->calc_result), "%.12g", t->calc_value.real);
}

static int same_settings(struct calc_settings left, struct calc_settings right) {
    if (left.mode != right.mode) return 0;
    if (left.mode == CALC_PROGRAMMER)
        return left.program.base == right.program.base && left.program.width == right.program.width &&
            left.program.signed_values == right.program.signed_values;
    if (left.mode == CALC_CONVERT)
        return left.conversion.category == right.conversion.category && left.conversion.from == right.conversion.from &&
            left.conversion.to == right.conversion.to && left.degrees == right.degrees;
    return left.degrees == right.degrees;
}

static void remember(struct tool *t) {
    const struct calc_entry *last = &t->calc_entries[0];
    if (t->calc_count && same_settings(last->settings, t->calc_settings) &&
        !strcmp(last->expression, t->body_text.data)) return;
    int count = t->calc_count < CALC_HISTORY_LIMIT ? t->calc_count : CALC_HISTORY_LIMIT - 1;
    memmove(t->calc_entries + 1, t->calc_entries, (size_t)count * sizeof(t->calc_entries[0]));
    struct calc_entry *entry = &t->calc_entries[0];
    entry->settings = t->calc_settings;
    entry->value = t->calc_value;
    entry->id = ++t->calc_next_id;
    strcpy(entry->expression, t->body_text.data);
    if (entry->settings.mode == CALC_CONVERT) {
        struct calc_conversion c = entry->settings.conversion;
        snprintf(entry->result, sizeof(entry->result), "%.12g %s", entry->value.real, desk_conversion_symbol(c.category, c.to));
    } else strcpy(entry->result, t->calc_result);
    t->calc_count = count + 1;
    rows(t);
}

static void evaluate(struct tool *t) {
    struct calc_value value = { .valid=1 };
    const char *error;
    if (t->calc_settings.mode == CALC_PROGRAMMER) {
        error = desk_calculate_program(t->body_text.data, t->calc_settings.program, &value.integer);
    } else {
        error = desk_calculate_angle(t->body_text.data, t->calc_settings.degrees, &value.real);
        if (!error && t->calc_settings.mode == CALC_CONVERT)
            error = desk_calculate_convert(value.real, t->calc_settings.conversion, &value.real);
    }
    if (error) {
        tool_status(t, error);
        t->calc_just_evaluated = 0;
        desk_log("desktools: calculator error=%s\n", error);
        return;
    }
    t->calc_value = value;
    t->calc_just_evaluated = 1;
    format_result(t);
    remember(t);
    desk_text_buffer_select(&t->body_text, 0, t->body_text.length);
    desk_edit_reveal(&t->body);
    tool_calculator_layout(t);
    desk_ui_focus(&t->ui, TOOL_BODY);
    tool_status(t, "Result ready.");
    desk_log("desktools: calculator result=%s history=%d\n", t->calc_result, t->calc_count);
}

static int full_selection(const struct desk_text_buffer *text) {
    return text->caret != text->anchor &&
        (text->caret == 0 || text->anchor == 0) &&
        (text->caret == text->length || text->anchor == text->length);
}

static int starts_with_result(const char *text) {
    return (text[0] && !text[1] && strchr("+-*/%^!&|<>", text[0])) ||
        !strncmp(text, "−", strlen("−")) || !strncmp(text, "×", strlen("×")) ||
        !strncmp(text, "÷", strlen("÷")) || (text[0] == ' ' && text[1]);
}

static void token(struct tool *t, const char *text) {
    if (t->calc_just_evaluated && full_selection(&t->body_text) && starts_with_result(text)) {
        char answer[CALC_RESULT_BYTES], expression[CALC_RESULT_BYTES + 24];
        exact_result(t, answer);
        snprintf(expression, sizeof(expression), "(%s)%s", answer, text);
        insert(t, expression, 1);
    } else insert(t, text, 0);
}

static void set_mode(struct tool *t, enum calc_mode mode) {
    unsigned from = draft_index(t->calc_settings.mode), to = draft_index(mode);
    if (from != to) {
        struct calc_draft *draft = &t->calc_drafts[from];
        strcpy(draft->expression, t->body_text.data);
        draft->value = t->calc_value;
        draft->just_evaluated = t->calc_just_evaluated;
        draft = &t->calc_drafts[to];
        insert(t, draft->expression, 1);
        t->calc_value = draft->value;
        t->calc_just_evaluated = draft->just_evaluated;
        if (t->calc_just_evaluated) desk_text_buffer_select(&t->body_text, 0, t->body_text.length);
    }
    t->calc_settings.mode = mode;
    t->calc_panel = PANEL_MAIN;
    desk_tabs_select(&t->calc_tabs, mode + 1);
    format_result(t);
    tool_calculator_layout(t);
    desk_ui_focus(&t->ui, TOOL_BODY);
    desk_log("desktools: calculator mode=%u\n", (unsigned)mode);
}

void tool_calculator_init(struct tool *t) {
    t->calc_settings = (struct calc_settings){ .mode=CALC_BASIC, .degrees=1,
        .program={ .base=10, .width=64 }, .conversion={.to=1} };
    desk_table_init(&t->calc_history);
    static const struct desk_table_column columns[] = {{"Expression",0,0,0}, {"Result",0,1,0}};
    desk_table_columns(&t->calc_history, columns, 2);
    desk_tabs_init(&t->calc_tabs);
    desk_list_init(&t->calc_choices);
    desk_ui_add(&t->ui, TOOL_BODY, DESK_CONTROL_EDIT, &t->body, NULL);
    desk_ui_add(&t->ui, CALC_TABS, DESK_CONTROL_TABS, &t->calc_tabs, NULL);
    const unsigned actions[] = {CALC_EVALUATE, CALC_CLEAR, CALC_USE, CALC_COPY};
    const char *labels[] = {"=", "Clear", "Use", "Copy"};
    for (unsigned i = 0; i < 4; i++) {
        desk_ui_add(&t->ui, actions[i], DESK_CONTROL_BUTTON, &t->buttons[i], labels[i]);
        desk_button_centered(&t->buttons[i], 1);
    }
    for (unsigned i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        desk_ui_add(&t->ui, CALC_KEY_FIRST + i, DESK_CONTROL_BUTTON, &t->buttons[i + 4], keys[i].label);
        desk_button_centered(&t->buttons[i + 4], 1);
    }
    desk_ui_add(&t->ui, CALC_PANEL_BUTTON, DESK_CONTROL_BUTTON, &t->calc_panel_button, t->calc_panel_label);
    desk_button_centered(&t->calc_panel_button, 1);
    for (unsigned i = 0; i < CALC_AUX_LIMIT; i++) {
        desk_ui_add(&t->ui, CALC_AUX_FIRST + i, DESK_CONTROL_BUTTON, &t->calc_aux[i], t->calc_aux_labels[i]);
        desk_button_centered(&t->calc_aux[i], 1);
    }
    desk_ui_add(&t->ui, CALC_HISTORY, DESK_CONTROL_TABLE, &t->calc_history, NULL);
    desk_ui_add(&t->ui, CALC_CHOICE, DESK_CONTROL_LIST, &t->calc_choices, NULL);
    tool_status(t, "Enter an expression or use the keypad.");
}

static struct desk_rect cell(int x, int y, int width, int height, unsigned i, unsigned count) {
    int left = (width + 6) * (int)i / (int)count;
    int right = (width + 6) * (int)(i + 1) / (int)count - 6;
    return (struct desk_rect){x + left, y, right - left, height};
}

static void aux(struct tool *t, unsigned i, unsigned action, const char *label, struct desk_rect frame, int enabled) {
    t->calc_aux_actions[i] = action;
    snprintf(t->calc_aux_labels[i], sizeof(t->calc_aux_labels[i]), "%s", label);
    desk_button_configure(&t->calc_aux[i], frame, enabled);
}

static int tool_enabled(const struct tool *t, unsigned action) {
    if (action == CALC_MEM_CLEAR || action == CALC_MEM_RECALL) return t->calc_memory_valid;
    if (action >= CALC_MEM_STORE && action <= CALC_MEM_SUBTRACT) return t->calc_value.valid;
    return 1;
}

static void configure_tabs(struct tool *t, struct desk_rect frame, int visible) {
    static const struct desk_tab full[] = {{1,"Basic",0}, {2,"Scientific",0}, {3,"Programmer",0}, {4,"Convert",0}};
    static const struct desk_tab integer[] = {{1,"Basic",0}, {2,"Scientific",0}, {3,"Integer",0}, {4,"Convert",0}};
    static const struct desk_tab medium[] = {{1,"Basic",0}, {2,"Sci",0}, {3,"Integer",0}, {4,"Convert",0}};
    static const struct desk_tab shorter[] = {{1,"Basic",0}, {2,"Sci",0}, {3,"Prog",0}, {4,"Units",0}};
    struct desk_theme theme = desk_app_theme(&t->window);
    int available = frame.w / CALC_MODE_COUNT - 16;
    const struct desk_tab *items = shorter;
    if (desk_text_width(theme.body, full[2].label) <= available) items = full;
    else if (desk_text_width(theme.body, integer[1].label) <= available) items = integer;
    else if (desk_text_width(theme.body, medium[3].label) <= available) items = medium;
    if (!t->calc_tabs.count || strcmp(t->calc_tabs.items[1].label, items[1].label) ||
        strcmp(t->calc_tabs.items[2].label, items[2].label)) {
        desk_tabs_items(&t->calc_tabs, items, CALC_MODE_COUNT);
        desk_tabs_select(&t->calc_tabs, t->calc_settings.mode + 1);
    }
    desk_tabs_configure(&t->calc_tabs, visible ? frame : (struct desk_rect){0}, visible);
}

static struct desk_rect grid_cell(struct desk_rect grid, unsigned row, unsigned rows, unsigned col, unsigned cols) {
    int y = (grid.h + 6) * (int)row / (int)rows;
    int end = (grid.h + 6) * (int)(row + 1) / (int)rows;
    return cell(grid.x, grid.y + y, grid.w, end - y - 6, col, cols);
}

static void configure_keys(struct tool *t, struct desk_rect grid) {
    /* Clear, Delete, (, ) lead the grid. Ans and ± sit beside the result actions. */
    static const unsigned positions[] = {
        1, 6, 4, 5, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 0, 23
    };
    t->calc_keys = grid;
    int narrow = grid.w/4 < desk_text_width(&desk_font_16, "Delete")+14;
    for (unsigned i=0; i<t->ui.count; i++) {
        if (t->ui.controls[i].id == CALC_KEY_FIRST+2) t->ui.controls[i].label = narrow ? "Del" : "Delete";
    }
    for (unsigned i = 0; i < 20; i++) {
        int enabled = 1;
        if (t->calc_settings.mode == CALC_PROGRAMMER) {
            if (i == 17) enabled = 0;
            else if (i >= 4 && i <= 16 && i % 4 != 3)
                enabled = (unsigned)(keys[i].token[0] - '0') < t->calc_settings.program.base;
        }
        desk_button_configure(&t->buttons[positions[i]], grid_cell(grid, i/4, 5, i%4, 4), enabled);
    }
}

/* Small windows keep the expression and mode actions even when five rows cannot fit. */
static void compact_layout(struct tool *t, int w, int h) {
    int top = 174, grid_top = 206;
    configure_tabs(t, (struct desk_rect){16,138,w-32,28}, 1);
    desk_edit_configure(&t->body, (struct desk_rect){16,56,w-32,36}, &desk_font_20, 1);
    desk_button_configure(&t->calc_panel_button, (struct desk_rect){16,18,88,28}, 1);
    if (w >= 440) desk_button_configure(&t->buttons[2], (struct desk_rect){w-204,104,96,28}, t->calc_value.valid);
    desk_button_configure(&t->buttons[3], (struct desk_rect){w-100,104,84,28}, t->calc_value.valid);
    if (t->calc_settings.mode == CALC_PROGRAMMER) {
        struct calc_program_options options = t->calc_settings.program;
        const unsigned actions[] = {CALC_BASE, CALC_WIDTH, CALC_SIGN, CALC_OPERATORS, CALC_BITS};
        char width[8];
        snprintf(width, sizeof(width), "%u", options.width);
        const char *labels[] = {base_short[base_index(options.base)], width, options.signed_values ? "S" : "U", "Ops", "Bits"};
        for (unsigned i = 0; i < 5; i++) aux(t, i, actions[i], labels[i], cell(16, top, w - 32, 24, i, 5), 1);
        if (options.base == 16 && h >= 270) {
            for (unsigned i = 0; i < 6; i++) {
                char letter[] = {(char)('A'+i), 0};
                aux(t, 5+i, CALC_HEX_FIRST+i, letter, cell(16,grid_top,w-32,24,i,6), 1);
            }
            grid_top += 30;
        }
    } else if (t->calc_settings.mode == CALC_CONVERT) {
        struct calc_conversion c = t->calc_settings.conversion;
        const unsigned actions[] = {CALC_CATEGORY, CALC_FROM, CALC_TO, CALC_SWAP};
        const char *labels[] = {"Type", desk_conversion_symbol(c.category, c.from), desk_conversion_symbol(c.category, c.to), "Swap"};
        for (unsigned i = 0; i < 4; i++) aux(t, i, actions[i], labels[i], cell(16, top, w - 32, 24, i, 4), 1);
    } else {
        aux(t, 0, CALC_TOOLS, "Tools", cell(16, top, w - 32, 24, 0, 3), 1);
        if (t->calc_settings.mode == CALC_SCIENTIFIC) {
            aux(t, 1, CALC_FUNCTIONS, "Funcs", cell(16, top, w - 32, 24, 1, 3), 1);
            aux(t, 2, CALC_ANGLE, t->calc_settings.degrees ? "Degrees" : "Radians", cell(16, top, w - 32, 24, 2, 3), 1);
        }
    }
    int keypad = h >= grid_top + 168;
    desk_button_configure(&t->buttons[keypad ? 7 : 0], (struct desk_rect){w-158,18,78,28}, !keypad || t->calc_value.valid);
    desk_button_configure(&t->buttons[keypad ? 22 : 1], (struct desk_rect){w-72,18,56,28}, 1);
    if (keypad) configure_keys(t, (struct desk_rect){16,grid_top,w-32,h-grid_top-38});
}

static int panel_header(struct desk_rect panel) {
    return panel.h >= 214 ? 66 : 0;
}

static void mode_layout(struct tool *t, struct desk_rect panel) {
    int header = panel_header(panel);
    panel.y += header;
    panel.h -= header;
    if (t->calc_settings.mode == CALC_PROGRAMMER) {
        struct calc_program_options options = t->calc_settings.program;
        const unsigned actions[] = {CALC_BASE, CALC_WIDTH, CALC_SIGN, CALC_OPERATORS, CALC_BITS};
        const char *labels[] = {base_short[base_index(options.base)], width_names[width_index(options.width)],
            options.signed_values ? "Signed" : "Unsigned", "Ops", "Bits"};
        for (unsigned i = 0; i < 3; i++) aux(t, i, actions[i], labels[i], grid_cell(panel, i+2, 6, 0, 1), 1);
        for (unsigned i = 3; i < 5; i++) aux(t, i, actions[i], labels[i], grid_cell(panel, 5, 6, i-3, 2), 1);
        for (unsigned i = 0; i < 6; i++) {
            char letter[] = {(char)('A'+i), 0};
            aux(t, 5+i, CALC_HEX_FIRST+i, letter, grid_cell(panel, i/3, 6, i%3, 3), options.base == 16);
        }
    } else if (t->calc_settings.mode == CALC_SCIENTIFIC) {
        const unsigned actions[] = {CALC_SIN, CALC_COS, CALC_SQRT, CALC_ANGLE, CALC_FUNCTIONS, CALC_TOOLS};
        const char *labels[] = {"sin", "cos", "sqrt", t->calc_settings.degrees ? "Deg" : "Rad", "Funcs", "Tools"};
        for (unsigned i = 0; i < 6; i++) aux(t, i, actions[i], labels[i], grid_cell(panel, i/2, 3, i%2, 2), 1);
    } else {
        struct calc_conversion c = t->calc_settings.conversion;
        const unsigned actions[] = {CALC_CATEGORY, CALC_FROM, CALC_TO, CALC_SWAP};
        const char *labels[] = {"Type", "From", "To", "Swap"};
        if (!header) {
            labels[0] = desk_conversion_category(c.category);
            labels[1] = desk_conversion_symbol(c.category, c.from);
            labels[2] = desk_conversion_symbol(c.category, c.to);
        }
        for (unsigned i = 0; i < 4; i++) aux(t, i, actions[i], labels[i], grid_cell(panel, i, 4, 0, 1), 1);
    }
}

static struct desk_rect side_panel(struct desk_rect keys, int width) {
    int x = keys.x + keys.w + 8;
    return (struct desk_rect){x, keys.y, width - x - 16, keys.h};
}

static void main_layout(struct tool *t, int w, int h) {
    if (h < 356 || w < 380) {
        compact_layout(t, w, h);
        return;
    }
    int width = w - 32, basic = t->calc_settings.mode == CALC_BASIC;
    configure_tabs(t, (struct desk_rect){16,12,width,30}, 1);
    desk_edit_configure(&t->body, (struct desk_rect){16,48,width,32}, &desk_font_20, 1);
    unsigned count = basic ? 6 : 5;
    desk_button_configure(&t->buttons[7], cell(16,114,width,26,0,count), t->calc_value.valid);
    desk_button_configure(&t->buttons[22], cell(16,114,width,26,1,count), 1);
    if (basic) aux(t, 0, CALC_TOOLS, "Tools", cell(16,114,width,26,2,count), 1);
    desk_button_configure(&t->calc_panel_button, cell(16,114,width,26,count-3,count), 1);
    desk_button_configure(&t->buttons[2], cell(16,114,width,26,count-2,count), t->calc_value.valid);
    desk_button_configure(&t->buttons[3], cell(16,114,width,26,count-1,count), t->calc_value.valid);
    configure_keys(t, (struct desk_rect){16,148,basic ? width : width*65/100,h-186});
    if (!basic) mode_layout(t, side_panel(t->calc_keys, w));
}

static void bits_layout(struct tool *t, int w) {
    uint64_t word = t->calc_value.valid ? t->calc_value.integer : 0;
    for (unsigned i = 0; i < 8; i++) {
        unsigned bit = 7 - i + t->calc_byte * 8;
        aux(t, i, CALC_BIT_FIRST + bit, (word >> bit) & 1 ? "1" : "0", cell(16, 103, w - 32, 28, i, 8), 1);
    }
    aux(t, 8, CALC_PREVIOUS_BYTE, "Lower bits", (struct desk_rect){16,144,103,27}, t->calc_byte > 0);
    aux(t, 9, CALC_NEXT_BYTE, "Higher bits", (struct desk_rect){w-119,144,103,27},
        (t->calc_byte + 1) * 8 < t->calc_settings.program.width);
}

void tool_calculator_layout(struct tool *t) {
    int w = t->window.width, h = t->window.height;
    struct desk_rect hidden = {0};
    for (unsigned i = 0; i < CALC_AUX_LIMIT; i++) {
        t->calc_aux_actions[i] = 0;
        desk_button_configure(&t->calc_aux[i], hidden, 0);
    }
    for (unsigned i = 0; i < 4 + sizeof(keys) / sizeof(keys[0]); i++)
        desk_button_configure(&t->buttons[i], hidden, 0);
    t->calc_keys = hidden;
    desk_table_configure(&t->calc_history, hidden, 0);
    desk_list_configure(&t->calc_choices, hidden, 0);
    if (t->calc_panel == PANEL_MAIN) {
        strcpy(t->calc_panel_label, "History");
        main_layout(t, w, h);
    } else {
        configure_tabs(t, hidden, 0);
        desk_edit_configure(&t->body, hidden, &desk_font_20, 0);
        strcpy(t->calc_panel_label, "Back");
        desk_button_configure(&t->calc_panel_button, (struct desk_rect){16,18,88,28}, 1);
        if (t->calc_panel == PANEL_HISTORY) {
            desk_table_configure(&t->calc_history, (struct desk_rect){16,58,w-32,h-102}, 1);
            aux(t, 0, CALC_CLEAR_HISTORY, "Clear history", (struct desk_rect){w-132,18,116,28}, t->calc_count > 0);
        } else if (t->calc_panel == PANEL_BITS) bits_layout(t, w);
        else desk_list_configure(&t->calc_choices, (struct desk_rect){16,82,w-32,h-126}, 1);
    }
    desk_ui_layout_changed(&t->ui);
    t->window.dirty = 1;
}

static const char *panel_title(unsigned panel) {
    switch (panel) {
    case PANEL_TOOLS: return "Basic functions and memory";
    case PANEL_FUNCTIONS: return "Scientific functions";
    case PANEL_OPERATORS: return "Programmer operators";
    case PANEL_BASE: return "Number base";
    case PANEL_WIDTH: return "Word size";
    case PANEL_CATEGORY: return "Unit category";
    case PANEL_FROM: return "Convert from";
    case PANEL_TO: return "Convert to";
    default: return "";
    }
}

static void open_panel(struct tool *t, unsigned panel) {
    t->calc_panel = panel;
    const char *const *names = NULL;
    const struct calc_key *palette = NULL;
    struct calc_conversion c = t->calc_settings.conversion;
    unsigned count = 0;
    int selection = 0;
    switch (panel) {
    case PANEL_TOOLS: count = sizeof(basic_tools) / sizeof(basic_tools[0]); break;
    case PANEL_FUNCTIONS: count = sizeof(functions) / sizeof(functions[0]); palette = functions; break;
    case PANEL_OPERATORS: count = sizeof(operators) / sizeof(operators[0]); palette = operators; break;
    case PANEL_BASE: count = 4; names = base_names; selection = (int)base_index(t->calc_settings.program.base); break;
    case PANEL_WIDTH: count = 4; names = width_names; selection = (int)width_index(t->calc_settings.program.width); break;
    case PANEL_CATEGORY: count = desk_conversion_categories(); selection = (int)c.category; break;
    case PANEL_FROM: case PANEL_TO:
        count = desk_conversion_units(c.category);
        selection = (int)(panel == PANEL_FROM ? c.from : c.to);
        break;
    default: break;
    }
    for (unsigned i = 0; i < count; i++) {
        const char *label;
        if (names) label = names[i];
        else if (palette) label = palette[i].label;
        else if (panel == PANEL_TOOLS) label = basic_tools[i].description;
        else if (panel == PANEL_CATEGORY) label = desk_conversion_category(i);
        else label = desk_conversion_unit(c.category, i);
        t->calc_items[i] = (struct desk_list_item){ .label=label, .id=i+1 };
    }
    if (count) desk_list_set_items(&t->calc_choices, t->calc_items, (int)count);
    tool_calculator_layout(t);
    if (count) {
        desk_list_select(&t->calc_choices, selection);
        desk_ui_focus(&t->ui, CALC_CHOICE);
        tool_status(t, "Press Enter or double-click to choose. Esc goes back.");
    } else if (panel == PANEL_HISTORY) {
        desk_ui_focus(&t->ui, CALC_HISTORY);
        tool_status(t, t->calc_count ? "Select a calculation to recall it." : "No calculations yet.");
    } else if (panel == PANEL_BITS) {
        desk_ui_focus(&t->ui, CALC_AUX_FIRST);
        tool_status(t, "Select a bit to toggle it.");
    } else {
        desk_ui_focus(&t->ui, TOOL_BODY);
        tool_status(t, "Ready.");
    }
}

static void wrap(struct tool *t, const char *name) {
    char answer[CALC_RESULT_BYTES], expression[CALC_EXPRESSION_BYTES];
    const char *input = t->body_text.data;
    if (t->calc_just_evaluated && t->calc_value.valid) {
        exact_result(t, answer);
        input = answer;
    }
    int length = snprintf(expression, sizeof(expression), "%s(%s%s", name, input, *input ? ")" : "");
    if (length >= (int)sizeof(expression)) tool_status(t, "The expression is too long.");
    else insert(t, expression, 1);
}

static void memory_action(struct tool *t, unsigned action) {
    if (!tool_enabled(t, action)) {
        tool_status(t, "Memory needs a stored value or a calculation result.");
        return;
    }
    if (action == CALC_MEM_CLEAR) {
        t->calc_memory_valid = 0;
        t->calc_memory = 0;
        tool_status(t, "Memory cleared.");
    } else if (action == CALC_MEM_RECALL) {
        char value[CALC_RESULT_BYTES];
        exact_real(value, t->calc_memory);
        token(t, value);
    } else {
        double result = t->calc_value.real, stored = t->calc_memory;
        if (action == CALC_MEM_ADD) result = stored + result;
        else if (action == CALC_MEM_SUBTRACT) result = stored - result;
        if (isfinite(result)) {
            t->calc_memory = result;
            t->calc_memory_valid = 1;
            tool_status(t, "Memory updated.");
        } else tool_status(t, "The memory result is outside the supported range.");
    }
    tool_calculator_layout(t);
    desk_ui_focus(&t->ui, TOOL_BODY);
}

static void set_program_options(struct tool *t, struct calc_program_options options) {
    int reuse = t->calc_just_evaluated && t->calc_value.valid;
    struct calc_program_options previous = t->calc_settings.program;
    if (previous.signed_values && options.width > previous.width &&
        (t->calc_value.integer >> (previous.width - 1))) {
        t->calc_value.integer |= UINT64_MAX << previous.width;
    }
    t->calc_settings.program = options;
    if (t->calc_byte >= options.width / 8) t->calc_byte = options.width / 8 - 1;
    t->calc_value.integer &= UINT64_MAX >> (64 - options.width);
    if (reuse) {
        char value[CALC_RESULT_BYTES];
        exact_result(t, value);
        insert(t, value, 1);
        desk_text_buffer_select(&t->body_text, 0, t->body_text.length);
        t->calc_just_evaluated = 1;
    }
    format_result(t);
    tool_calculator_layout(t);
    desk_ui_focus(&t->ui, TOOL_BODY);
}

static void conversion_choice(struct tool *t, unsigned panel, unsigned index) {
    struct calc_conversion *c = &t->calc_settings.conversion;
    if (panel == PANEL_CATEGORY) {
        if (c->category == index) return;
        *c = (struct calc_conversion){ .category=index, .to=1 };
    } else {
        unsigned *option = panel == PANEL_FROM ? &c->from : &c->to;
        if (*option == index) return;
        *option = index;
    }
    t->calc_value.valid = 0;
    t->calc_just_evaluated = 0;
    format_result(t);
    tool_calculator_layout(t);
    tool_status(t, "Enter calculates the conversion.");
}

static void choose(struct tool *t) {
    int index = t->calc_choices.selected;
    if (index < 0 || index >= t->calc_choices.count) return;
    unsigned panel = t->calc_panel;
    open_panel(t, PANEL_MAIN);
    if (panel == PANEL_TOOLS) {
        tool_calculator_action(t, (struct desk_action){ .id=basic_tools[index].action, .flags=DESK_WIDGET_ACTIVATED });
    } else if (panel == PANEL_FUNCTIONS) token(t, functions[index].token);
    else if (panel == PANEL_OPERATORS) token(t, operators[index].token);
    else if (panel == PANEL_BASE || panel == PANEL_WIDTH) {
        struct calc_program_options options = t->calc_settings.program;
        if (panel == PANEL_BASE) options.base = bases[index];
        else options.width = widths[index];
        set_program_options(t, options);
    } else conversion_choice(t, panel, (unsigned)index);
}

static void recall(struct tool *t) {
    int index = t->calc_history.body.selected;
    if (index < 0 || index >= t->calc_count) return;
    const struct calc_entry *entry = &t->calc_entries[index];
    set_mode(t, entry->settings.mode);
    t->calc_settings = entry->settings;
    if (t->calc_byte >= t->calc_settings.program.width / 8) t->calc_byte = 0;
    insert(t, entry->expression, 1);
    t->calc_value = entry->value;
    format_result(t);
    tool_calculator_layout(t);
    desk_ui_focus(&t->ui, TOOL_BODY);
    tool_status(t, "Recalled expression. Edit it or press Enter to evaluate.");
    desk_log("desktools: calculator recalled=%llu\n", (unsigned long long)entry->id);
}

static void swap_conversion(struct tool *t) {
    struct calc_conversion *c = &t->calc_settings.conversion;
    unsigned from = c->from;
    c->from = c->to;
    c->to = from;
    if (t->calc_just_evaluated && t->calc_value.valid) {
        char value[CALC_RESULT_BYTES];
        exact_result(t, value);
        insert(t, value, 1);
        evaluate(t);
    } else {
        t->calc_value.valid = 0;
        format_result(t);
        tool_calculator_layout(t);
        desk_ui_focus(&t->ui, TOOL_BODY);
        tool_status(t, "Units swapped. Enter calculates the conversion.");
    }
}

static void toggle_bit(struct tool *t, unsigned bit) {
    if (bit >= t->calc_settings.program.width) return;
    if (!t->calc_value.valid) t->calc_value.integer = 0;
    t->calc_value.integer ^= UINT64_C(1) << bit;
    t->calc_value.valid = 1;
    char value[CALC_RESULT_BYTES];
    exact_result(t, value);
    insert(t, value, 1);
    format_result(t);
    remember(t);
    desk_text_buffer_select(&t->body_text, 0, t->body_text.length);
    t->calc_just_evaluated = 1;
    tool_calculator_layout(t);
    desk_ui_focus(&t->ui, CALC_AUX_FIRST + 7 - bit % 8);
    tool_status(t, "Bit updated.");
    desk_log("desktools: calculator result=%s history=%d\n", t->calc_result, t->calc_count);
}

static void keypad(struct tool *t, unsigned index) {
    if (keys[index].token) token(t, keys[index].token);
    else if (index == 2) {
        desk_text_buffer_erase(&t->body_text, 1);
        t->calc_just_evaluated = 0;
        desk_edit_reveal(&t->body);
        t->window.dirty = 1;
    } else if (index == 3 && t->calc_value.valid) {
        char value[CALC_RESULT_BYTES];
        exact_result(t, value);
        token(t, value);
    } else if (index == 18) {
        if (t->body_text.length) {
            t->calc_just_evaluated = 0;
            wrap(t, "-");
        } else token(t, "-");
    }
    desk_ui_focus(&t->ui, TOOL_BODY);
}

static void copy_result(struct tool *t) {
    if (t->clip.mode) {
        tool_status(t, "The clipboard is still transferring.");
    } else if (desk_clipboard_copy(&t->clip, t->window.server, t->calc_result, strlen(t->calc_result), srv_ticks())) {
        tool_status(t, "The clipboard is unavailable.");
    } else {
        t->clip_action = DESK_EDIT_COPY;
        t->clip_target = CALC_COPY;
        tool_status(t, "Copying result…");
    }
}

void tool_calculator_action(struct tool *t, struct desk_action a) {
    if (a.id == CALC_TABS && (a.flags & (DESK_WIDGET_CHANGED | DESK_WIDGET_ACTIVATED))) {
        unsigned selected = (unsigned)desk_tabs_selected(&t->calc_tabs);
        if (selected && selected <= CALC_MODE_COUNT && selected != (unsigned)t->calc_settings.mode + 1)
            set_mode(t, (enum calc_mode)(selected - 1));
        return;
    }
    if (a.id == TOOL_BODY && (a.flags & DESK_WIDGET_CHANGED)) {
        t->calc_just_evaluated = 0;
        tool_status(t, "Enter evaluates the expression.");
    }
    if (a.flags & DESK_EDIT_FULL) tool_status(t, "The expression has reached its 255-byte limit.");
    if (a.id == TOOL_BODY && (a.flags & DESK_EDIT_SUBMIT)) {
        evaluate(t);
        return;
    }
    if (!(a.flags & DESK_WIDGET_ACTIVATED)) return;
    if (a.id >= CALC_AUX_FIRST && a.id < CALC_AUX_FIRST + CALC_AUX_LIMIT) {
        unsigned i = a.id - CALC_AUX_FIRST;
        if (!t->calc_aux[i].enabled) return;
        a.id = t->calc_aux_actions[i];
    }
    if (a.id >= CALC_FOR_BASIC && a.id <= CALC_FOR_CONVERT) {
        set_mode(t, (enum calc_mode)(a.id - CALC_FOR_BASIC));
        return;
    }
    if (a.id >= CALC_MEM_CLEAR && a.id <= CALC_MEM_SUBTRACT) {
        if (draft_index(t->calc_settings.mode) == 0 && t->calc_panel == PANEL_MAIN)
            memory_action(t, a.id);
        return;
    }
    if (a.id >= CALC_KEY_FIRST && a.id < CALC_KEY_FIRST + sizeof(keys) / sizeof(keys[0])) {
        if (t->calc_panel == PANEL_MAIN) keypad(t, a.id - CALC_KEY_FIRST);
        return;
    }
    if (a.id >= CALC_HEX_FIRST && a.id < CALC_HEX_FIRST + 6) {
        char text[] = {(char)('A' + a.id - CALC_HEX_FIRST), 0};
        token(t, text);
        desk_ui_focus(&t->ui, TOOL_BODY);
        return;
    }
    if (a.id >= CALC_BIT_FIRST && a.id < CALC_BIT_FIRST + 64) {
        if (t->calc_panel == PANEL_BITS) toggle_bit(t, a.id - CALC_BIT_FIRST);
        return;
    }
    switch (a.id) {
    case CALC_EVALUATE:
        if (t->calc_panel == PANEL_MAIN) evaluate(t);
        break;
    case CALC_CLEAR:
        if (t->calc_panel != PANEL_MAIN) break;
        insert(t, "", 1);
        t->calc_value.valid = 0;
        format_result(t);
        tool_calculator_layout(t);
        desk_ui_focus(&t->ui, TOOL_BODY);
        tool_status(t, "Ready.");
        break;
    case CALC_USE:
        if (t->calc_value.valid && t->calc_panel == PANEL_MAIN) {
            char value[CALC_RESULT_BYTES];
            exact_result(t, value);
            insert(t, value, 1);
            desk_ui_focus(&t->ui, TOOL_BODY);
        }
        break;
    case CALC_COPY:
        if (t->calc_value.valid) copy_result(t);
        break;
    case CALC_HISTORY: recall(t); break;
    case CALC_PANEL_BUTTON: open_panel(t, t->calc_panel == PANEL_MAIN ? PANEL_HISTORY : PANEL_MAIN); break;
    case CALC_CLEAR_HISTORY:
        t->calc_count = 0;
        rows(t);
        tool_calculator_layout(t);
        desk_ui_focus(&t->ui, CALC_PANEL_BUTTON);
        tool_status(t, "History cleared.");
        break;
    case CALC_CHOICE: choose(t); break;
    case CALC_PERCENT: token(t, "%"); desk_ui_focus(&t->ui, TOOL_BODY); break;
    case CALC_SQUARE: wrap(t, "sqr"); desk_ui_focus(&t->ui, TOOL_BODY); break;
    case CALC_SIN: wrap(t, "sin"); desk_ui_focus(&t->ui, TOOL_BODY); break;
    case CALC_COS: wrap(t, "cos"); desk_ui_focus(&t->ui, TOOL_BODY); break;
    case CALC_SQRT: wrap(t, "sqrt"); desk_ui_focus(&t->ui, TOOL_BODY); break;
    case CALC_RECIPROCAL: wrap(t, "inv"); desk_ui_focus(&t->ui, TOOL_BODY); break;
    case CALC_ANGLE:
        t->calc_settings.degrees = !t->calc_settings.degrees;
        tool_calculator_layout(t);
        desk_ui_focus(&t->ui, TOOL_BODY);
        tool_status(t, t->calc_settings.degrees ? "Angles use degrees." : "Angles use radians.");
        break;
    case CALC_FUNCTIONS: open_panel(t, PANEL_FUNCTIONS); break;
    case CALC_BASE: open_panel(t, PANEL_BASE); break;
    case CALC_WIDTH: open_panel(t, PANEL_WIDTH); break;
    case CALC_SIGN: {
        struct calc_program_options options = t->calc_settings.program;
        options.signed_values = !options.signed_values;
        set_program_options(t, options);
        tool_status(t, options.signed_values ? "Signed two’s-complement integers." : "Unsigned integers.");
        break;
    }
    case CALC_OPERATORS: open_panel(t, PANEL_OPERATORS); break;
    case CALC_BITS: open_panel(t, PANEL_BITS); break;
    case CALC_PREVIOUS_BYTE:
        if (t->calc_byte) t->calc_byte--;
        tool_calculator_layout(t);
        break;
    case CALC_NEXT_BYTE:
        if ((t->calc_byte + 1) * 8 < t->calc_settings.program.width) t->calc_byte++;
        tool_calculator_layout(t);
        break;
    case CALC_CATEGORY: open_panel(t, PANEL_CATEGORY); break;
    case CALC_FROM: open_panel(t, PANEL_FROM); break;
    case CALC_TO: open_panel(t, PANEL_TO); break;
    case CALC_SWAP: swap_conversion(t); break;
    case CALC_TOOLS: open_panel(t, PANEL_TOOLS); break;
    default: break;
    }
}

int tool_calculator_key(struct tool *t, const struct srv_key_event *k) {
    if (!t->ui.active || !(k->flags & SRV_KEY_DOWN_EVENT)) return 0;
    if ((k->modifiers & (SRV_KEY_CTRL | SRV_KEY_META)) && !(k->modifiers & (SRV_KEY_SHIFT | SRV_KEY_ALT))) {
        if (k->usage >= 0x1e && k->usage <= 0x21) {
            set_mode(t, (enum calc_mode)(k->usage - 0x1e));
            return 1;
        }
        if (k->usage == 0x0b) {
            open_panel(t, t->calc_panel == PANEL_MAIN ? PANEL_HISTORY : PANEL_MAIN);
            return 1;
        }
    }
    if (t->calc_panel != PANEL_MAIN && k->usage == SRV_KEY_ESCAPE) {
        open_panel(t, PANEL_MAIN);
        return 1;
    }
    if (t->calc_panel != PANEL_MAIN || (k->modifiers & (SRV_KEY_CTRL | SRV_KEY_META | SRV_KEY_ALT)) ||
        t->ui.focus < 0 || t->ui.controls[t->ui.focus].id != TOOL_BODY) return 0;
    if (k->codepoint == '=') {
        evaluate(t);
        return 1;
    }
    if (k->codepoint && k->codepoint < 128 && t->calc_just_evaluated) {
        char text[2] = {(char)k->codepoint, 0};
        if (starts_with_result(text)) {
            token(t, text);
            return 1;
        }
    }
    if (k->usage == SRV_KEY_LEFT || k->usage == SRV_KEY_RIGHT || k->usage == SRV_KEY_HOME || k->usage == SRV_KEY_END)
        t->calc_just_evaluated = 0;
    return 0;
}

static void draw_program_values(struct tool *t, struct desk_canvas *c, const struct desk_theme *theme, int x, int y, int w) {
    struct calc_program_options options = t->calc_settings.program;
    for (unsigned i = 0; i < 4; i++) {
        options.base = bases[i];
        char value[CALC_RESULT_BYTES], line[CALC_RESULT_BYTES + 32];
        desk_calculate_format_integer(value, t->calc_value.integer, options);
        const char *prefix = base_short[i];
        if (i == 0 && strlen(value) > 44) {
            snprintf(line, sizeof(line), "%s %.22s\n       %.22s\n       %s", prefix, value, value + 22, value + 44);
        } else if (i == 0 && strlen(value) > 22) {
            snprintf(line, sizeof(line), "%s %.22s\n       %s", prefix, value, value + 22);
        } else snprintf(line, sizeof(line), "%s %s", prefix, value);
        int height = i == 0 ? 68 : 28;
        desk_text_block_draw(c, (struct desk_rect){x,y,w,height}, theme->body, line, theme->text);
        y += height;
    }
}

void tool_calculator_draw(struct tool *t, struct desk_canvas *c) {
    struct desk_theme theme = desk_app_theme(&t->window);
    int w = c->width, h = c->height;
    if (t->calc_panel == PANEL_BITS) {
        char title[64], result[CALC_RESULT_BYTES + 20];
        unsigned bit = t->calc_byte * 8;
        snprintf(title, sizeof(title), "Bits %u–%u of %u", bit + 7, bit, t->calc_settings.program.width);
        desk_label_draw(c, (struct desk_rect){16,58,w-32,28}, theme.heading, title, theme.text);
        struct calc_program_options hex = t->calc_settings.program;
        hex.base = 16;
        char value[CALC_RESULT_BYTES];
        desk_calculate_format_integer(value, t->calc_value.valid ? t->calc_value.integer : 0, hex);
        snprintf(result, sizeof(result), "Word: %s", value);
        desk_label_draw(c, (struct desk_rect){16,174,w-32,25}, theme.body, result, theme.text);
        if (h >= 390 && t->calc_value.valid) draw_program_values(t, c, &theme, 16, 206, w-32);
        return;
    }
    if (t->calc_panel == PANEL_HISTORY) return;
    if (t->calc_panel != PANEL_MAIN) {
        desk_label_draw(c, (struct desk_rect){16,50,w-32,28}, theme.heading, panel_title(t->calc_panel), theme.text);
        return;
    }

    char label[CALC_RESULT_BYTES + 24];
    const char *unit = "";
    if (t->calc_value.valid && t->calc_settings.mode == CALC_CONVERT) {
        struct calc_conversion c = t->calc_settings.conversion;
        unit = desk_conversion_symbol(c.category, c.to);
    }
    snprintf(label, sizeof(label), "%s%s%s", t->calc_value.valid ? t->calc_result : "0", *unit ? " " : "", unit);
    int compact = t->calc_tabs.frame.y > t->body.frame.y;
    int result_width = compact ? w - (w >= 440 ? 228 : 124) : w - 32;
    int y = compact ? 104 : 82;
    desk_label_draw(c, (struct desk_rect){16,y+4,60,24}, theme.body,
        t->calc_value.valid && !t->calc_just_evaluated ? "Last" : "Result", theme.muted);
    desk_label_ellipsis(c, (struct desk_rect){76,y+2,result_width-60,26}, w < 400 ? theme.body : theme.heading, label, theme.text);
    if (compact || t->calc_settings.mode == CALC_BASIC) return;
    struct desk_rect line = side_panel(t->calc_keys, w);
    if (!panel_header(line)) return;
    line.h = 20;
    const char *title;
    char detail[128], extra[128] = "";
    if (t->calc_settings.mode == CALC_PROGRAMMER) {
        struct calc_program_options options = t->calc_settings.program;
        snprintf(label, sizeof(label), "Base %u", options.base);
        title = label;
        snprintf(detail, sizeof(detail), "%u-bit %s", options.width, options.signed_values ? "signed" : "unsigned");
    } else if (t->calc_settings.mode == CALC_SCIENTIFIC) {
        title = "Angle";
        strcpy(detail, t->calc_settings.degrees ? "Degrees" : "Radians");
    } else {
        struct calc_conversion conv = t->calc_settings.conversion;
        title = desk_conversion_category(conv.category);
        snprintf(detail, sizeof(detail), "From: %s", desk_conversion_unit(conv.category, conv.from));
        snprintf(extra, sizeof(extra), "To: %s", desk_conversion_unit(conv.category, conv.to));
    }
    desk_label_ellipsis(c, line, theme.body, title, theme.muted);
    line.y += 20;
    desk_label_ellipsis(c, line, theme.body, detail, theme.text);
    line.y += 20;
    if (*extra) desk_label_ellipsis(c, line, theme.body, extra, theme.text);
}
