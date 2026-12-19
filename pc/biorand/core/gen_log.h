// The generation log (plan §1.4): everything a run did, in order, as text - the inputs, each stage with its decisions,
// every retry with its reason, the failure if there is one, and timings. Buffered in memory; the mod writer saves it as
// generation.log, also when the run fails. Timings are the only part that differs between two runs of the same input:
// they are on lines of their own starting "time:", so a golden test can drop them. The log never reads a clock itself
// (the caller passes the milliseconds), so decision code stays free of one (ctest biorand_lint).
#pragma once

#include <cstdint>
#include <string>

namespace brn
{
    class GenLog
    {
    public:
        void Section(const std::string& name) { _text += "\n== " + name + " ==\n"; }
        void Line(const std::string& s) { _text += s + "\n"; }
        void Linef(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
        void Retry(const std::string& stage, int attempt, const std::string& reason)
        {
            Linef("retry: %s attempt %d failed: %s", stage.c_str(), attempt, reason.c_str());
        }
        void Timing(const std::string& stage, uint64_t ms) { Linef("time: %s %llu ms", stage.c_str(), (unsigned long long)ms); }
        const std::string& Text() const { return _text; }

    private:
        std::string _text;
    };
}
