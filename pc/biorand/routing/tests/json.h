// A small JSON reader for the routing test data (tests/data, from biorand/common's test project): objects keep
// their member order (the C# reads them into insertion-ordered dictionaries), // comments are skipped (re2.json
// has some), numbers are integers (all the data has). Not for untrusted input.
#pragma once

#include <cctype>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace biorand::routing::test
{
    struct Json
    {
        enum class Type { Null, Bool, Number, String, Array, Object } Kind = Type::Null;
        bool Bool = false;
        long long Number = 0;
        std::string String;
        std::vector<Json> Array;
        std::vector<std::pair<std::string, Json>> Object;

        // Member by name, or null if absent.
        const Json& operator[](const std::string& name) const
        {
            static const Json null;
            for (const auto& kv : Object)
                if (kv.first == name)
                    return kv.second;
            return null;
        }
        bool IsNull() const { return Kind == Type::Null; }

        static Json Parse(const std::string& text)
        {
            size_t pos = 0;
            Json result = ParseValue(text, pos);
            SkipSpace(text, pos);
            if (pos != text.size())
                throw std::runtime_error("json: trailing data");
            return result;
        }

        static Json ParseFile(const std::string& path)
        {
            std::ifstream f(path, std::ios::binary);
            if (!f)
                throw std::runtime_error("cannot open " + path);
            std::stringstream ss;
            ss << f.rdbuf();
            return Parse(ss.str());
        }

    private:
        static void SkipSpace(const std::string& s, size_t& p)
        {
            for (;;)
            {
                while (p < s.size() && std::isspace((unsigned char)s[p]))
                    p++;
                if (p + 1 < s.size() && s[p] == '/' && s[p + 1] == '/')
                {
                    while (p < s.size() && s[p] != '\n')
                        p++;
                    continue;
                }
                if (p + 2 < s.size() && (unsigned char)s[p] == 0xEF && (unsigned char)s[p + 1] == 0xBB && (unsigned char)s[p + 2] == 0xBF)
                {
                    p += 3;   // UTF-8 byte order mark
                    continue;
                }
                return;
            }
        }

        static void Expect(const std::string& s, size_t& p, char c)
        {
            SkipSpace(s, p);
            if (p >= s.size() || s[p] != c)
                throw std::runtime_error(std::string("json: expected '") + c + "' at " + std::to_string(p));
            p++;
        }

        static std::string ParseString(const std::string& s, size_t& p)
        {
            Expect(s, p, '"');
            std::string out;
            while (p < s.size() && s[p] != '"')
            {
                char c = s[p++];
                if (c == '\\' && p < s.size())
                {
                    char e = s[p++];
                    switch (e)
                    {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case 'u': out += '?'; p += 4; break;   // not in the data
                    default: out += e; break;
                    }
                }
                else
                {
                    out += c;
                }
            }
            Expect(s, p, '"');
            return out;
        }

        static Json ParseValue(const std::string& s, size_t& p)
        {
            SkipSpace(s, p);
            if (p >= s.size())
                throw std::runtime_error("json: unexpected end");
            Json v;
            char c = s[p];
            if (c == '{')
            {
                v.Kind = Type::Object;
                p++;
                SkipSpace(s, p);
                if (s[p] == '}')
                {
                    p++;
                    return v;
                }
                for (;;)
                {
                    std::string name = ParseString(s, p);
                    Expect(s, p, ':');
                    v.Object.emplace_back(std::move(name), ParseValue(s, p));
                    SkipSpace(s, p);
                    if (s[p] == ',')
                    {
                        p++;
                        continue;
                    }
                    Expect(s, p, '}');
                    return v;
                }
            }
            if (c == '[')
            {
                v.Kind = Type::Array;
                p++;
                SkipSpace(s, p);
                if (s[p] == ']')
                {
                    p++;
                    return v;
                }
                for (;;)
                {
                    v.Array.push_back(ParseValue(s, p));
                    SkipSpace(s, p);
                    if (s[p] == ',')
                    {
                        p++;
                        continue;
                    }
                    Expect(s, p, ']');
                    return v;
                }
            }
            if (c == '"')
            {
                v.Kind = Type::String;
                v.String = ParseString(s, p);
                return v;
            }
            if (s.compare(p, 4, "true") == 0 || s.compare(p, 5, "false") == 0)
            {
                v.Kind = Type::Bool;
                v.Bool = s[p] == 't';
                p += v.Bool ? 4 : 5;
                return v;
            }
            if (s.compare(p, 4, "null") == 0)
            {
                p += 4;
                return v;
            }
            size_t end = p;
            if (end < s.size() && s[end] == '-')
                end++;
            while (end < s.size() && std::isdigit((unsigned char)s[end]))
                end++;
            if (end == p)
                throw std::runtime_error("json: bad value at " + std::to_string(p));
            v.Kind = Type::Number;
            v.Number = std::stoll(s.substr(p, end - p));
            p = end;
            return v;
        }
    };
}
