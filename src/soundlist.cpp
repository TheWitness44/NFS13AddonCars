#include "soundlist.hpp"

#include <algorithm>

#include "dropin.hpp"
#include "enginesound.hpp"
#include "inductionsound.hpp"

std::vector<GameSound> GameSounds(const fs::path& game)
{
    constexpr GameSound kAll[] = {
        {1085698, "4C CONCEPT"},       {1085007, "911 CARRERA S"},   {2076399, "911 GT2"},         {1085186, "911 TURBO 3.0"},
        {1085830, "918 SPYDER"},       {589261, "AGERA R"},          {1160082, "ATOM 500 V8"},     {392074, "AVENTADOR"},
        {1551590, "B2"},               {1160025, "BAC MONO"},        {122716, "BOSS 302"},         {122704, "CHALLENGER SRT8"},
        {2196466, "CHARGER R/T"},      {122706, "CHARGER SRT8"},     {1085576, "COBRA 427"},       {122701, "CORVETTE ZR1"},
        {1085091, "COUNTACH"},         {2196529, "DB5"},             {1097100, "DELTA INTEGRALE"}, {2076339, "DIABLO SV"},
        {866832, "EVOLUTION X"},       {1085958, "EVOQUE"},          {2076070, "F1 LM"},           {2196399, "FIREBIRD T/A"},
        {1160480, "FOCUS RS500"},      {1399539, "FOCUS ST"},        {122714, "FORD GT"},          {1085633, "GALLARDO"},
        {122757, "GRANTURISMO"},       {435169, "GT-R EGOIST"},      {535435, "HUAYRA"},           {122814, "IMPREZA"},
        {1085511, "LFA"},              {122682, "M3 COUPE"},         {393276, "M3 GTR"},           {2196065, "1 SERIES M"},
        {122765, "MP4-12C"},           {2076462, "350Z"},            {535621, "PANAMERA TURBO S"}, {122769, "SL 65 AMG"},
        {2076524, "SKYLINE GT-R"},     {122773, "SLS AMG"},          {866774, "SUPERSPORTS"},      {122672, "V12 VANTAGE"},
        {2076137, "VENOM GT"},         {122692, "VEYRON"},           {1160350, "VIPER GTS"},       {1399602, "XKR"},
        {2076266, "ZONDA R"},
    };
    std::vector<GameSound> out;
    std::error_code ec;
    for (const GameSound& s : kAll)
        if (fs::exists(game / "VEHICLES" / Fmt("VEH_%u_HI.BNDL", s.car), ec))   // some of them are DLC
            out.push_back(s);
    return out;
}

std::vector<SoundFolder> SoundFolders(const fs::path& addons)
{
    std::vector<SoundFolder> out;
    std::error_code ec;
    for (const auto& dir : fs::directory_iterator(addons / "_sounds", ec)) {
        if (!dir.is_directory(ec))
            continue;
        SoundFolder f;
        f.name = NameOf(dir.path());
        for (auto it = fs::recursive_directory_iterator(dir.path(), ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (ec)
                break;
            const fs::path& p = it->path();
            const std::string ext = Lower(p.extension().u8string());
            if (ext == ".ini")
                f.ini = p;
            else if (ext == ".png" || ext == ".jpg" || ext == ".tga" || ext == ".bmp")
                f.picture = p;
            else if ((ext == ".wav" || ext == ".gin") && IsEngineSoundFile(p))
                f.engine.push_back(p);
            else if (ext == ".wav" && IsInductionSoundFile(p))
                f.whine.push_back(p);
            else if (ext == ".wav" || ext == ".gin")
                Log("  _sounds\\%s\\%s left out: name it like the files in a car's sound folder (full_1000-7000.wav, idle.wav...)",
                    f.name.c_str(), NameOf(p).c_str());
        }
        std::sort(f.engine.begin(), f.engine.end());
        std::sort(f.whine.begin(), f.whine.end());
        if (f.engine.empty())
            Log("  _sounds\\%s left out: there's no engine sound in it (full_1000-7000.wav, idle.wav...)", f.name.c_str());
        else
            out.push_back(std::move(f));
    }
    std::sort(out.begin(), out.end(), [](const SoundFolder& a, const SoundFolder& b) { return Lower(a.name) < Lower(b.name); });
    return out;
}
