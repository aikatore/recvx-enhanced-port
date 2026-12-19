#include "mod_builder.h"

#include "brn_json.h"

#include <vector>

namespace brn
{
    std::string JsonString(const std::string& s)
    {
        std::vector<char> buf(s.size() * 6 + 3);
        size_t len = 0;
        buf[0] = 0;
        bj_put_str(buf.data(), buf.size(), &len, s.c_str());
        return std::string(buf.data(), len);
    }

    std::string Hex64(uint64_t v)
    {
        static const char hex[] = "0123456789abcdef";
        std::string s(16, '0');
        for (int i = 15; i >= 0; i--, v >>= 4)
            s[i] = hex[v & 15];
        return s;
    }

    void ModBuilder::SetText(const std::string& name, const std::string& text) { _decisions[name] = JsonString(text); }

    std::string ModBuilder::RunJson(const std::string& version, uint32_t seed, uint64_t id, const std::string& config) const
    {
        std::string s = "{\"config\":" + config + ",\"decisions\":{";
        bool first = true;
        for (const auto& [name, value] : _decisions)
        {
            s += (first ? "" : ",") + JsonString(name) + ":" + value;
            first = false;
        }
        s += "},\"generator\":" + JsonString(version) + ",\"id\":\"" + Hex64(id) + "\",\"seed\":" + std::to_string(seed) + "}\n";
        return s;
    }
}
