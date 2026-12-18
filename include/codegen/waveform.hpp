#pragma once

#include <cstdio>
#include <string>

namespace picker::codegen {

// Escape the contents of a quoted C++ or SystemVerilog string.
inline std::string escape_waveform_path(const std::string &path)
{
    std::string escaped;
    escaped.reserve(path.size());
    for (unsigned char byte : path) {
        if (byte < ' ' || byte >= 0x7f) {
            // A three-digit octal escape preserves the byte in both languages.
            char octal[5];
            std::snprintf(octal, sizeof(octal), "\\%03o", static_cast<unsigned int>(byte));
            escaped += octal;
        } else {
            if (byte == '"' || byte == '\\') escaped += '\\';
            escaped += static_cast<char>(byte);
        }
    }
    return escaped;
}

} // namespace picker::codegen
