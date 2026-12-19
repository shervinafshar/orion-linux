#pragma once

#include <string>

namespace orion {

// Escapes text for use as HTML element content or as a double quoted attribute value.
// Line breaks are written as character references so that every item stays on one line.
// The result is reversed exactly by html_unescape().
inline std::string
html_escape(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\n': out += "&#10;"; break;
        case '\r': out += "&#13;"; break;
        default: out += c; break;
        }
    }
    return out;
}

// Decodes the entities written by html_escape() and by Firefox and Chrome
// (&amp; &lt; &gt; &quot; and numeric references such as &#39; and &#x27;).
// Everything else, including a bare "&", is kept as is.
// Decoding happens in one pass, so "&amp;lt;" becomes "&lt;" and not "<".
inline std::string
html_unescape(const std::string& text)
{
    struct Entity {
        const char* name;
        char value;
    };
    static const Entity entities[] = {
        { "&amp;", '&' },
        { "&lt;", '<' },
        { "&gt;", '>' },
        { "&quot;", '"' },
    };

    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size();) {
        bool matched = false;
        if (text[i] == '&') {
            for (const auto& e : entities) {
                const std::string name = e.name;
                if (text.compare(i, name.size(), name) == 0) {
                    out += e.value;
                    i += name.size();
                    matched = true;
                    break;
                }
            }
            if (!matched && i + 2 < text.size() && text[i + 1] == '#') {
                // numeric character reference: &#10; or &#xA;
                size_t pos = i + 2;
                const bool hex = text[pos] == 'x' || text[pos] == 'X';
                if (hex) {
                    pos++;
                }
                unsigned long cp = 0;
                size_t digits = 0;
                for (; pos < text.size() && digits < 8; pos++, digits++) {
                    const char d = text[pos];
                    int v;
                    if (d >= '0' && d <= '9') {
                        v = d - '0';
                    } else if (hex && d >= 'a' && d <= 'f') {
                        v = d - 'a' + 10;
                    } else if (hex && d >= 'A' && d <= 'F') {
                        v = d - 'A' + 10;
                    } else {
                        break;
                    }
                    cp = cp * (hex ? 16 : 10) + static_cast<unsigned long>(v);
                }
                const bool valid = digits > 0 && pos < text.size() && text[pos] == ';'
                    && cp > 0 && cp <= 0x10FFFF && !(cp >= 0xD800 && cp <= 0xDFFF);
                if (valid) {
                    // append as UTF-8
                    if (cp < 0x80) {
                        out += static_cast<char>(cp);
                    } else if (cp < 0x800) {
                        out += static_cast<char>(0xC0 | (cp >> 6));
                        out += static_cast<char>(0x80 | (cp & 0x3F));
                    } else if (cp < 0x10000) {
                        out += static_cast<char>(0xE0 | (cp >> 12));
                        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                        out += static_cast<char>(0x80 | (cp & 0x3F));
                    } else {
                        out += static_cast<char>(0xF0 | (cp >> 18));
                        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
                        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                        out += static_cast<char>(0x80 | (cp & 0x3F));
                    }
                    i = pos + 1;
                    matched = true;
                }
            }
        }
        if (!matched) {
            out += text[i++];
        }
    }
    return out;
}

} // namespace orion
