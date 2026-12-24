#include "mod_writer.h"

#include "../core/mod_builder.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

namespace fs = std::filesystem;

namespace brn
{
    static fs::path P(const std::string& utf8) { return fs::u8path(utf8); }

    static bool IsRunName(const std::string& n)
    {
        return n.size() == 16 && std::all_of(n.begin(), n.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
    }

    ModWriter::ModWriter(const std::string& runs_dir, uint64_t id) : _runs(runs_dir), _hex(Hex64(id))
    {
        _tmp = runs_dir + "/.tmp-" + _hex;
        _final = runs_dir + "/" + _hex;
    }

    // the bytes of the room files in dir (mod.ini's rooms_size: one missing or cut short changes it)
    static uint64_t RoomsSize(const std::string& dir)
    {
        std::error_code ec, ec2;
        uint64_t n = 0;
        for (fs::directory_iterator e(P(dir), ec), end; !ec && e != end; e.increment(ec))
            if (e->path().extension() == ".RDX")
            {
                uint64_t k = fs::file_size(e->path(), ec2);
                n += ec2 ? 0 : k;
            }
        return n;
    }

    bool ModWriter::Exists(const std::string& runs_dir, uint64_t id)
    {
        const std::string dir = runs_dir + "/" + Hex64(id);
        std::ifstream f(P(dir + "/mod.ini"), std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        const std::string ini = ss.str();
        if (!f || ini.find("\nid = " + Hex64(id) + "\n") == std::string::npos)
            return false;
        // (a run made before the size was written counts as whole)
        return ini.find("\nrooms_size = ") == std::string::npos || ini.find("\nrooms_size = " + std::to_string(RoomsSize(dir)) + "\n") != std::string::npos;
    }

    void ModWriter::Begin()
    {
        std::error_code ec;
        fs::remove_all(P(_tmp), ec);   // (a run killed while it wrote)
        fs::create_directories(P(_tmp), ec);
        if (ec)
            throw WriteFailure("Cannot create " + _tmp + ": " + ec.message());
        _open = true;
    }

    void ModWriter::File(const std::string& name, std::string_view bytes)
    {
        std::ofstream f(P(_tmp + "/" + name), std::ios::binary | std::ios::trunc);
        f.write(bytes.data(), (std::streamsize)bytes.size());
        f.close();
        if (!f)
            throw WriteFailure("Cannot write " + _tmp + "/" + name + " (is the disk full?)");
    }

    void ModWriter::Commit()
    {
        std::error_code ec;
        fs::remove_all(P(_final), ec);   // (a folder of this id without a complete mod.ini: Exists said no)
        fs::rename(P(_tmp), P(_final), ec);
        if (ec)
            throw WriteFailure("Cannot rename " + _tmp + " to " + _final + ": " + ec.message());
        _open = false;
    }

    void ModWriter::Abort()
    {
        std::error_code ec;
        if (_open)
            fs::remove_all(P(_tmp), ec);
        _open = false;
    }

    void ModWriter::Failed(const std::string& log)
    {
        std::error_code ec;
        Abort();
        for (const auto& e : fs::directory_iterator(P(_runs), ec))   // the newest failure only
            if (e.path().filename().u8string().rfind("failed-", 0) == 0)
                fs::remove_all(e.path(), ec);
        std::string dir = _runs + "/failed-" + _hex;
        fs::create_directories(P(dir), ec);
        std::ofstream f(P(dir + "/generation.log"), std::ios::binary | std::ios::trunc);
        f << log;
    }

    std::string ModWriter::ModIni(uint32_t seed, uint64_t id, const std::string& version, const DiscId& disc, const std::string& seeds_ini) const
    {
        std::string s;
        s += "; A run of the native BioRand (docs/BIORAND_INGAME.md \"Native BioRand\"), generated from your own disc.\n";
        s += "; Its room files hold disc data: keep them to yourself. Share the run instead (run.json: seed and options).\n";
        s += "[mod]\nname = BioRand " + std::to_string(seed) + "\nkind = biorand\n";
        s += "disc = SLUS-20184 " + Hex64(disc.ExeHash) + "\n";
        // classic's CVX patches, which its items count on (REQUIREMENTS.md §7; host/modpack.h): rifle bullets stack (the
        // amounts), the Nosferatu cure, key items in the box, no weapon a script hands over that the bag lacks (a
        // weapon's spot may hold another item), and a co-op guest's start inventory from room 0/0's block
        s += "[behaviours]\nrifle_ammo_stack = 1\nnosferatu_cure = 1\nbox_key_items = 1\nscript_weapon_skip = 1\nstart_kit = 1\n";
        s += "[run]\ngenerator = " + version + "\nseed = " + std::to_string(seed) + "\nid = " + Hex64(id) + "\nconfig = run.json\nrooms_size = " + std::to_string(RoomsSize(_tmp)) + "\n";
        s += seeds_ini;
        return s;
    }

    int PruneRuns(const std::string& runs_dir, int keep, const std::string& keep_ids)
    {
        std::error_code ec;
        std::vector<std::pair<fs::file_time_type, fs::path>> runs;
        std::vector<fs::path> gone;
        for (const auto& e : fs::directory_iterator(P(runs_dir), ec))
        {
            std::string n = e.path().filename().u8string();
            std::error_code ec2;
            if (n.rfind(".tmp-", 0) == 0)
                gone.push_back(e.path());
            else if (IsRunName(n) && keep_ids.find(n) == std::string::npos && fs::exists(e.path() / "mod.ini", ec2))
                runs.push_back({fs::last_write_time(e.path() / "mod.ini", ec2), e.path()});
        }
        std::sort(runs.begin(), runs.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
        keep -= !keep_ids.empty();   // (the first of keep_ids counts as one of the kept)
        for (size_t i = (size_t)std::max(keep, 0); i < runs.size(); i++)
            gone.push_back(runs[i].second);
        int n = 0;
        for (const auto& p : gone)
            n += fs::remove_all(p, ec) > 0 && !ec;   // (an error: the largest count)
        return n;
    }
}
