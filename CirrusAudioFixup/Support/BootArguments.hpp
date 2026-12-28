// SPDX-License-Identifier: GPL-2.0-only
#pragma once
// Reads the values of boot arguments that start with a dash. PE_parse_boot_argn treats them as
// switches and always returns 1 for them.

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace cirrus::support {

    /* Copies the value of one argument out of the boot-args line
     * @line All boot arguments, separated by spaces or tabs
     * @name Argument name with its leading dash
     * @text Receives the terminated value, unchanged on failure
     *
     * Like XNU, the last one wins if the argument is given more than once.
     *
     * @return *true* if the argument has a value that fits in *text*
     */
    inline bool findBootArgument(const char* line, const char* name, char* text, size_t size) {
        const auto isSeparator = [](char c) { return c == ' ' || c == '\t'; };
        const size_t nameLength = strlen(name);
        const char* value = nullptr;
        size_t valueLength = 0;
        while (*line) {
            if (isSeparator(*line)) {
                ++line;
                continue;
            }
            size_t length = 0;
            while (line[length] && !isSeparator(line[length])) {
                ++length;
            }
            if (length > nameLength && !strncmp(line, name, nameLength) && line[nameLength] == '=') {
                value = line + nameLength + 1;
                valueLength = length - nameLength - 1;
            }
            line += length;
        }
        if (!valueLength || valueLength >= size) {
            return false;
        }
        memcpy(text, value, valueLength);
        text[valueLength] = '\0';
        return true;
    }

    /* Converts a decimal or 0x hexadecimal number
     * @value Receives the number, in two's complement if it is negative. Unchanged on failure.
     *
     * @return *false* if the text is not a number or needs more than 32 bits
     */
    inline bool parseBootNumber(const char* text, uint32_t& value) {
        const bool negative = *text == '-';
        text += negative;
        const bool hex = text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
        text += hex ? 2 : 0;
        if (!*text) {
            return false;
        }
        const uint64_t limit = negative ? uint64_t(INT32_MAX) + 1 : UINT32_MAX;
        uint64_t number = 0;
        for (; *text; ++text) {
            const char lower = char(*text | 0x20);
            uint32_t digit = 0;
            if (*text >= '0' && *text <= '9') {
                digit = uint32_t(*text - '0');
            } else if (hex && lower >= 'a' && lower <= 'f') {
                digit = uint32_t(lower - 'a') + 10;
            } else {
                return false;
            }
            number = number * (hex ? 16 : 10) + digit;
            if (number > limit) {
                return false;
            }
        }
        value = negative ? uint32_t(0 - number) : uint32_t(number);
        return true;
    }

}
