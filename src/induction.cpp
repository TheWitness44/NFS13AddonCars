#include "induction.hpp"

Induction StockInduction(u32 car)
{
    // the game's cars that come with a turbo or supercharger (the Tesla doesn't have an engine to boost)
    static const std::map<u32, Induction> cars = [] {
        std::map<u32, Induction> m;
        for (u32 id : {122692u, 122765u, 122769u, 122814u, 435169u, 535435u, 535621u, 589261u, 866774u, 866832u,
                       1085089u, 1085186u, 1085698u, 1085958u, 1097100u, 1097968u, 1160139u, 1160480u, 1160687u,
                       1399539u, 1467179u, 2076005u, 2076137u, 2076399u, 2076524u, 2196065u, 2196131u, 2196197u,
                       2196263u})
            m[id] = Induction::Turbo;
        for (u32 id : {122701u, 122714u, 621053u, 1399602u, 2196334u})
            m[id] = Induction::Supercharger;
        m[1085764u] = Induction::None;
        return m;
    }();
    auto it = cars.find(car);
    return it != cars.end() ? it->second : Induction::Natural;
}

bool ParseInduction(const std::string& text, Induction& out)
{
    const std::string s = Lower(text);
    if (s == "turbo" || s == "turbocharger" || s == "turbocharged" || s == "twin-turbo" || s == "twin turbo")
        out = Induction::Turbo;
    else if (s == "supercharger" || s == "supercharged" || s == "super")
        out = Induction::Supercharger;
    else if (s == "natural" || s == "na" || s == "n/a" || s == "naturally aspirated")
        out = Induction::Natural;
    else if (s == "none" || s == "electric")
        out = Induction::None;
    else
        return false;
    return true;
}

const char* InductionName(Induction i)
{
    switch (i) {
    case Induction::Turbo: return "turbo";
    case Induction::Supercharger: return "supercharger";
    case Induction::None: return "none";
    default: return "natural";
    }
}
