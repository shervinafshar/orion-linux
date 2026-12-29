#include "search_suggestions.h"

#include <glib.h>

#include <cctype>
#include <optional>

#include "util/url_or_search_detector.h"

namespace orion {

namespace {

bool
is_blank(const std::string& text)
{
    for (unsigned char c : text) {
        if (!std::isspace(c)) return false;
    }
    return true;
}

std::string
to_lower_ascii(std::string text)
{
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

// True when `text` starts with a URL scheme (RFC 3986: a letter, then letters, digits, "+", "-" or
// "."), followed by ":". Such input is an address (about:blank, orion://, file:, data:, javascript:,
// view-source:, chrome://, mailto:), not a search. A scheme-looking prefix followed by whitespace
// ("note: buy milk") is ordinary text, except for the browser and script schemes listed below.
bool
has_url_scheme(const std::string& text)
{
    size_t start = 0;
    while (start < text.size() && std::isspace(static_cast<unsigned char>(text[start]))) start++;
    size_t i = start;
    if (i >= text.size() || !std::isalpha(static_cast<unsigned char>(text[i]))) return false;
    while (i < text.size() && (std::isalnum(static_cast<unsigned char>(text[i])) || text[i] == '+' ||
                               text[i] == '-' || text[i] == '.')) {
        i++;
    }
    if (i >= text.size() || text[i] != ':') return false;

    static const char* const kAlwaysAddress[] = {"about", "orion", "chrome", "javascript", "data",
                                                 "file", "view-source", "mailto"};
    const std::string scheme = to_lower_ascii(text.substr(start, i - start));
    for (const char* known : kAlwaysAddress) {
        if (scheme == known) return true;
    }
    for (size_t j = i + 1; j < text.size(); j++) {
        if (std::isspace(static_cast<unsigned char>(text[j]))) return false;
    }
    return true;
}

// A small JSON reader that only understands what the suggestion parser needs: it can skip any
// value, read a string, and walk the elements of an array. Depth is bounded.
class JsonReader {
public:
    explicit JsonReader(const std::string& text) : m_text(text) {}

    void skip_space()
    {
        while (m_pos < m_text.size() && (m_text[m_pos] == ' ' || m_text[m_pos] == '\t' ||
                                         m_text[m_pos] == '\n' || m_text[m_pos] == '\r')) {
            m_pos++;
        }
    }

    bool peek(char c)
    {
        skip_space();
        return m_pos < m_text.size() && m_text[m_pos] == c;
    }

    bool consume(char c)
    {
        if (!peek(c)) return false;
        m_pos++;
        return true;
    }

    bool at_end()
    {
        skip_space();
        return m_pos >= m_text.size();
    }

    std::optional<std::string> read_string()
    {
        if (!consume('"')) return std::nullopt;
        std::string out;
        while (m_pos < m_text.size()) {
            char c = m_text[m_pos++];
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20) return std::nullopt;
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (m_pos >= m_text.size()) return std::nullopt;
            char e = m_text[m_pos++];
            switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    auto cp = read_hex4();
                    if (!cp) return std::nullopt;
                    gunichar ch = *cp;
                    if (ch >= 0xD800 && ch <= 0xDBFF) {
                        // High surrogate: must be followed by \uDC00..\uDFFF
                        if (m_pos + 1 >= m_text.size() || m_text[m_pos] != '\\' || m_text[m_pos + 1] != 'u')
                            return std::nullopt;
                        m_pos += 2;
                        auto low = read_hex4();
                        if (!low || *low < 0xDC00 || *low > 0xDFFF) return std::nullopt;
                        ch = 0x10000 + ((ch - 0xD800) << 10) + (*low - 0xDC00);
                    } else if (ch >= 0xDC00 && ch <= 0xDFFF) {
                        return std::nullopt;
                    }
                    if (ch == 0) return std::nullopt;
                    char buf[6];
                    int n = g_unichar_to_utf8(ch, buf);
                    out.append(buf, static_cast<size_t>(n));
                    break;
                }
                default: return std::nullopt;
            }
        }
        return std::nullopt; // unterminated
    }

    // Skips one JSON value of any type.
    bool skip_value(int depth = 0)
    {
        if (depth > 16) return false;
        skip_space();
        if (m_pos >= m_text.size()) return false;
        char c = m_text[m_pos];
        if (c == '"') return read_string().has_value();
        if (c == '[' || c == '{') {
            const char close = c == '[' ? ']' : '}';
            m_pos++;
            if (consume(close)) return true;
            while (true) {
                if (c == '{') {
                    if (!read_string() || !consume(':')) return false;
                }
                if (!skip_value(depth + 1)) return false;
                if (consume(',')) continue;
                return consume(close);
            }
        }
        // number, true, false, null
        size_t start = m_pos;
        while (m_pos < m_text.size() && (std::isalnum(static_cast<unsigned char>(m_text[m_pos])) ||
                                         m_text[m_pos] == '-' || m_text[m_pos] == '+' || m_text[m_pos] == '.')) {
            m_pos++;
        }
        return m_pos > start;
    }

private:
    std::optional<unsigned> read_hex4()
    {
        if (m_pos + 4 > m_text.size()) return std::nullopt;
        unsigned value = 0;
        for (int i = 0; i < 4; i++) {
            int d = g_ascii_xdigit_value(m_text[m_pos++]);
            if (d < 0) return std::nullopt;
            value = value * 16 + static_cast<unsigned>(d);
        }
        return value;
    }

    const std::string& m_text;
    size_t m_pos = 0;
};

} // namespace

bool
should_fetch_search_suggestions(const std::string& text)
{
    if (is_blank(text)) return false;
    if (text.size() > kMaxSuggestionQueryBytes) return false;
    if (!g_utf8_validate(text.c_str(), static_cast<gssize>(text.size()), nullptr)) return false;
    if (has_url_scheme(text)) return false;
    return !is_probably_url(text);
}

std::string
build_search_suggestions_url(const std::string& url_template, const std::string& query)
{
    if (is_blank(query)) return {};
    if (url_template.rfind("https://", 0) != 0 && url_template.rfind("http://", 0) != 0) return {};
    size_t pos = url_template.find("%s");
    if (pos == std::string::npos) return {};

    char* escaped = g_uri_escape_string(query.c_str(), nullptr, FALSE);
    std::string url = url_template;
    url.replace(pos, 2, escaped);
    g_free(escaped);
    return url;
}

std::vector<std::string>
parse_search_suggestions(const std::string& body, const std::string& query)
{
    std::vector<std::string> out;
    JsonReader json(body);

    if (!json.consume('[')) return {};
    if (!json.skip_value()) return {}; // the echoed query
    if (!json.consume(',')) return {};
    if (!json.consume('[')) return {};

    const std::string lowered_query = to_lower_ascii(query);
    if (!json.consume(']')) {
        while (true) {
            if (json.peek('"')) {
                auto item = json.read_string();
                if (!item) return {};
                if (!item->empty() && !is_blank(*item) && to_lower_ascii(*item) != lowered_query &&
                    out.size() < kMaxSuggestionRows) {
                    out.push_back(*item);
                }
            } else if (!json.skip_value()) {
                return {};
            }
            if (json.consume(',')) continue;
            if (json.consume(']')) break;
            return {};
        }
    }
    // The rest (descriptions, URLs, metadata) is never used and not validated further.
    return out;
}

} // namespace orion
