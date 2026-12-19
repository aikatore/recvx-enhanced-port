#include "gen_log.h"

#include <cstdarg>
#include <cstdio>

namespace brn
{
    void GenLog::Linef(const char* fmt, ...)
    {
        char buf[1024];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        Line(buf);
    }
}
