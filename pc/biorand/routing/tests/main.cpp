// Runs every routing test case, or those whose name contains argv[1].
#include "test.h"

#include <chrono>
#include <cstdio>
#include <cstring>

int main(int argc, char** argv)
{
    using namespace biorand::routing::test;
    int failed = 0, run = 0;
    for (const auto& c : Cases())
    {
        if (argc > 1 && !strstr(c.Name.c_str(), argv[1]))
            continue;
        run++;
        auto t0 = std::chrono::steady_clock::now();   // for the report only, never for a result
        try
        {
            c.Run();
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
            printf("ok    %s (%lld ms)\n", c.Name.c_str(), (long long)ms);
        }
        catch (const std::exception& e)
        {
            printf("FAIL  %s: %s\n", c.Name.c_str(), e.what());
            failed++;
        }
    }
    printf("%d/%d passed\n", run - failed, run);
    return failed ? 1 : 0;
}
