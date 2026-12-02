/* SPDX-License-Identifier: MIT */
#ifndef MAINLINE_KEYBOARD_ROWS_H
#define MAINLINE_KEYBOARD_ROWS_H
#include <stdbool.h>

static inline void keyboard_layout_rows(const char *rows[4], bool symbols, bool ukrainian, bool full_symbols) {
    rows[0] = "1234567890";
    if (symbols) {
        rows[1] = full_symbols ? "[]{}<>_+-=~`" : "[]{}<>_+-=";
        rows[2] = "!@#$%^&*()";
        rows[3] = "\\|/:;\"',.?";
    } else if (ukrainian) {
        rows[1] = "йцукенгшщзхї";
        rows[2] = "фівапролджє";
        rows[3] = "ячсмитьбюґ";
    } else {
        rows[1] = "qwertyuiop";
        rows[2] = "asdfghjkl";
        rows[3] = "zxcvbnm";
    }
}
#endif
