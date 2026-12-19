// The generated mod's folder (plan §1.3): <runs>/<id>/ with mod.ini ([mod], [behaviours], [run]; host/modpack.h reads
// it), run.json, generation.log and the room files that changed (none before milestone M5: a vanilla-equivalent mod).
// Written into <runs>/.tmp-<id>/ and renamed into place when complete, so a half-written run is never played; a failed
// run's log goes to <runs>/failed-<id>/ (the newest failure only). Paths are UTF-8 (std::filesystem::u8path).
#pragma once

#include "disc.h"

#include <cstdint>
#include <stdexcept>
#include <string>

namespace brn
{
    struct WriteFailure : std::runtime_error
    {
        using std::runtime_error::runtime_error;
    };

    class ModWriter
    {
    public:
        ModWriter(const std::string& runs_dir, uint64_t id);
        ~ModWriter() { Abort(); }

        static bool Exists(const std::string& runs_dir, uint64_t id);   // the run's folder with its mod.ini is there
        std::string Folder() const { return _final; }

        void Begin();                                                      // a fresh temporary folder
        void File(const std::string& name, const std::string& bytes);   // a file into it
        void Commit();                                                     // renamed into place
        void Abort();                                                      // the temporary folder deleted (if any)
        void Failed(const std::string& log);                               // the log into failed-<id>/
        static std::string ModIni(uint32_t seed, uint64_t id, const std::string& version, const DiscId& disc,
                                  const std::string& seeds_ini);

    private:
        std::string _runs, _tmp, _final, _hex;
        bool _open = false;
    };

    int PruneRuns(const std::string& runs_dir, int keep, const std::string& keep_id);
}
