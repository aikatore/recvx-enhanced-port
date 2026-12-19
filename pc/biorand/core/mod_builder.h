// What a run decided (plan §1.1 mod_builder, after CS/ModBuilder.cs): one entry per decision, keyed by the decision's
// stable name ("doors", "seeds/enemies", later "items/<place>/<itFlg>" ...), its value as JSON text. Kept in a sorted
// map, so run.json lists the decisions in byte order of their names whatever order the stages made them in: run.json is
// canonical, and its digest is what the golden test compares across platforms (ctest biorand_golden).
// run.json holds no game data (seed, configuration, generator version, decisions only), so a run can be shared.
#pragma once

#include <cstdint>
#include <map>
#include <string>

namespace brn
{
    class ModBuilder
    {
    public:
        void Set(const std::string& name, const std::string& json) { _decisions[name] = json; }
        void SetText(const std::string& name, const std::string& text);
        void SetNumber(const std::string& name, uint64_t v) { _decisions[name] = std::to_string(v); }
        const std::map<std::string, std::string>& Decisions() const { return _decisions; }

        // {"config":<canonical>,"decisions":{...},"generator":"<version>","id":"<16 hex>","seed":<n>} and a newline
        std::string RunJson(const std::string& version, uint32_t seed, uint64_t id, const std::string& config) const;

    private:
        std::map<std::string, std::string> _decisions;
    };

    std::string JsonString(const std::string& s);   // s as a JSON string literal
    std::string Hex64(uint64_t v);                   // 16 lowercase hex digits
}
