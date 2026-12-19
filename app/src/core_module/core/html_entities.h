#pragma once

#include <string>

namespace orion {

// Escapes text for use as HTML element content or as a double quoted attribute value.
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
        default: out += c; break;
        }
    }
    return out;
}

// Decodes the entities written by html_escape() and by Firefox and Chrome
// (&amp; &lt; &gt; &quot; &#39;). Everything else, including a bare "&", is kept as is.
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
        { "&#39;", '\'' },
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
        }
        if (!matched) {
            out += text[i++];
        }
    }
    return out;
}

} // namespace orion
