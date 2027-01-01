#include "carmaker.hpp"

#include <chrono>

#include "convert.hpp"
#include "damage.hpp"
#include "dropin.hpp"
#include "loader.hpp"

namespace {

std::vector<StockCar> CarsOf(const fs::path& game, std::string* why)
{
    GameIndex index;
    index.game = game;
    AddonBuild build(index);
    if (!build.LoadShared(game / AddonBuild::kVehicleList, game / AddonBuild::kGameplay, {game / AddonBuild::LanguageFile(1)}, why))
        return {};
    return build.StockCars();
}

// sets a key in [Addon], replacing the line that already has it (even if it's commented out)
void SetKey(std::string& ini, const std::string& key, const std::string& value)
{
    const std::string line = key + " = " + value;
    for (size_t at = 0; at < ini.size();) {
        const size_t end = std::min(ini.find('\n', at), ini.size());
        const size_t text = ini.find_first_not_of("; ", at);
        if (text < end && !ini.compare(text, key.size() + 2, key + " =")) {
            ini.replace(at, (end > at && ini[end - 1] == '\r' ? end - 1 : end) - at, line);
            return;
        }
        at = end + 1;
    }
    const std::string section = "[Addon]";
    const size_t at = ini.find(section);
    if (at == std::string::npos)
        ini = section + "\r\n" + line + "\r\n" + ini;
    else
        ini.insert(at + section.size(), "\r\n" + line);
}

}  // namespace

bool ListCars(const fs::path& game)
{
    std::string why;
    const std::vector<StockCar> cars = CarsOf(game, &why);
    for (const StockCar& c : cars)
        Log("%8u  %s", c.car, c.name.c_str());
    if (cars.empty())
        Log("the game's cars can't be read: %s", why.c_str());
    return !cars.empty();
}

bool NewCar(const fs::path& game, const fs::path& addons, const std::string& name, const fs::path& from)
{
    const auto fail = [](const std::string& why) {
        Log("couldn't make the car: %s", why.c_str());
        return false;
    };
    std::error_code ec;
    if (name.empty() || name[0] == '_' || name[0] == '.' || name.find_first_of("\\/:*?\"<>|") != std::string::npos)
        return fail("\"" + name + "\" doesn't work as a folder name. Don't use \\ / : * ? \" < > | in it, and don't start it with _ or .");
    const fs::path dir = addons / fs::u8path(name);
    if (fs::exists(dir, ec))
        return fail(dir.u8string() + " already exists");
    const std::string number = from.u8string();
    const bool stock = !number.empty() && number.find_first_not_of("0123456789") == std::string::npos;
    const fs::path hi = stock ? game / "VEHICLES" / ("VEH_" + number + "_HI.BNDL") : from;
    const u32 car = DonorOf(hi, "_HI.BNDL");
    if (!car || !fs::exists(hi, ec))
        return fail(number + " isn't one of the game's cars (--list-cars shows their numbers) or a VEH_<number>_HI.BNDL");
    if (const std::string why = BundleProblem(hi); !why.empty())
        return fail(hi.u8string() + " is " + why);

    fs::create_directories(dir, ec);
    if (ec)
        return fail(dir.u8string() + " can't be made: " + ec.message());
    for (const char* end : {"HI", "LO"}) {
        const std::string file = Fmt("VEH_%u_%s.BNDL", car, end);
        if (fs::exists(hi.parent_path() / file, ec) && !fs::copy_file(hi.parent_path() / file, dir / file, ec))
            return fail(file + " can't be copied: " + ec.message());
    }
    Bytes example;
    ReadWholeFile(addons / "_example" / "addon.ini", example);
    std::string ini(example.begin(), example.end());
    ini.erase(0, std::min(ini.find("[Addon]"), ini.size()));   // skip the part where the example explains itself
    const u64 now = static_cast<u64>(std::chrono::system_clock::now().time_since_epoch().count());
    SetKey(ini, "Requires", kAddonCarsVersion);
    // random instead of from the folder's name, since two people could name their car the same thing
    SetKey(ini, "VehicleId", Fmt("%u", 8000000 + Crc32(name + Fmt("%llu", static_cast<unsigned long long>(now))) % 8000000));
    SetKey(ini, "Name", name);
    if (!WriteWholeFile(dir / "addon.ini", Bytes(ini.begin(), ini.end())))
        return fail("its addon.ini can't be written");
    Log("%s: made from car %u. Change its VEH_%u files and its addon.ini, keep the VehicleId, then --check-car it", dir.u8string().c_str(), car, car);
    return true;
}

bool CheckCar(const fs::path& game, const fs::path& folder)
{
    std::error_code ec;
    const fs::path dir = fs::weakly_canonical(folder, ec);
    if (!fs::is_directory(dir, ec)) {
        Log("%s is not a folder", folder.u8string().c_str());
        return false;
    }
    const u64 now = static_cast<u64>(std::chrono::system_clock::now().time_since_epoch().count());
    fs::path work;
    int n = 0;   // another check could've started at the exact same time
    do
        work = fs::temp_directory_path(ec) / Fmt("NFS13AddonCarsCheck_%llx_%d", static_cast<unsigned long long>(now), n++);
    while (!fs::create_directory(work, ec) && !ec && n < 100);
    LoaderOptions opt;
    opt.game = game;
    opt.addons = work / "addons";
    opt.outRoot = work / "out";
    opt.mergeWithMods = false;
    opt.gameSounds = false;
    const fs::path car = opt.addons / (dir.filename().u8string()[0] == '_' ? fs::path("car") : dir.filename());
    fs::create_directories(opt.addons, ec);
    fs::copy(dir, car, fs::copy_options::recursive, ec);
    if (ec) {
        Log("%s can't be copied: %s", dir.u8string().c_str(), ec.message().c_str());
        fs::remove_all(work, ec);
        return false;
    }
    std::vector<std::string> wrong, notes;
    const LoaderResult r = RunAddons(opt);
    for (const auto& [name, why] : r.problems)
        wrong.push_back(name + ": " + why);
    if (r.cars == 0 && wrong.empty())
        wrong.push_back("there's no car in it that works");
    if (r.cars > 1)
        notes.push_back(Fmt("it has %d cars in it, but a folder should only have one", r.cars));
    bool ini = false;
    for (const auto& e : fs::recursive_directory_iterator(car, ec)) {
        const std::string name = e.path().lexically_relative(car).u8string();
        if (Lower(e.path().filename().u8string()) == "addon.ini") {
            ini = true;
            for (const std::string& key : UnknownKeys(e.path()))
                notes.push_back(name + ": " + key + " isn't something this version knows");
            Ini file;
            file.Load(e.path());
            if (!file.Has("Addon", "VehicleId"))
                notes.push_back(name + " has no VehicleId, so if you rename the folder it turns into a different car. Online, it only counts as the same car "
                                       "for people who have it in a folder with the same name");
        }
        Bundle b;
        DamageReport damage;
        std::string why;
        if (DonorOf(e.path(), "_HI.BNDL") && b.Load(e.path()) && CheckDamage(b, damage, &why) && !damage.faults.empty())
            notes.push_back(name + ": it'll stretch into spikes when it crashes (--check-damage shows you where, --wire-damage can fix it)");
    }
    if (!ini)
        notes.push_back("there's no addon.ini, so the car gets its name and number from the folder's name");
    fs::remove_all(work, ec);
    Log("%s", "");
    for (const std::string& s : wrong)
        Log("PROBLEM  %s", s.c_str());
    for (const std::string& s : notes)
        Log("note     %s", s.c_str());
    Log("%s: %s", dir.filename().u8string().c_str(), wrong.empty() ? "works" : "doesn't work yet");
    return wrong.empty();
}
