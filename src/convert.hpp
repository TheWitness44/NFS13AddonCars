// Turns replacer cars (VEH_<donor>_HI/LO.BNDL) into addon cars, same way make_addon.py does it. It renumbers
// everything that would clash with the donor, splits off the handling record and sound sets, and adds the car to the
// car list with a name and one of the donor's jack spots.
#pragma once

#include <functional>
#include <memory>

#include "bundle.hpp"
#include "callouts.hpp"
#include "convertedcar.hpp"
#include "custmenu.hpp"
#include "inductionsound.hpp"
#include "langtable.hpp"
#include "paintpacks.hpp"
#include "rims.hpp"
#include "sculpt.hpp"
#include "worldspots.hpp"

struct GameIndex {
    fs::path game;
    std::vector<std::string> paths;                       // stock bundles, relative to the game folder
    std::unordered_map<u64, std::vector<u32>> users;      // resource id -> the stock bundles it's in
    IdSet taken;                                          // every id in use, including mods (grows as we add cars)
    IdSet takenLows;                                      // low halves of those ids
    std::string signature;                                // changes when one of those bundles does
    // kept: a file with what the last start read, so we only have to read the files that changed. Empty for none
    bool Build(const fs::path& gameDir, const fs::path& kept, std::string* err);
};

// a bodykit: another full pair of car files, made for the same original car
struct KitSpec {
    std::string name;     // the folder's name, which is what the menu shows
    fs::path hi, lo;
    fs::path picture;     // a small picture for the menu. Empty for a plain one
};

// a spoiler or other part in the car's files (and its kits'), and the body models that only show with it
struct PartSpec {
    std::string name;            // shown in the menu
    std::vector<u32> models;     // their numbers in the HI and LO files. Empty for no part at all
    fs::path picture;
    Bytes drawn;                 // the picture itself (kThumbW x kThumbH RGBA) if there's no file
};
using PartLists = std::array<std::vector<PartSpec>, kPartKindCount>;   // by kind. The first one of each is stock

// rims to pick from, taken from the car in a HI file
struct RimSource {
    std::string name;    // shown in the menu
    fs::path file;
    u32 car = 0;         // the number in the file name
    fs::path picture;    // empty: draw it from the rim
};

struct AddonSpec {
    std::string folder;        // the addon's folder name, which is how we identify it
    fs::path hi, lo;           // the replacer car's files
    u32 donor = 0;             // the stock car they replace
    std::string name;          // what to call the car. Empty keeps the donor's name
    u32 vehicleId = 0;         // 0: picked from the folder name
    int jackSpot = 0;          // n-th of the donor's remaining jack spots (1 = first), 0 = first free, -1 = none
    std::vector<SpotSpec> spots;   // custom jack spots. The donor keeps all of its spots then
    u32 idBase = 0;            // first new resource number. 0: picked from the folder name
    std::vector<fs::path> sounds;  // engine sound files (enginesound.hpp). Empty keeps the donor's engine
    float soundVolume = 0;     // dB
    InductionSoundSpec whine;  // turbo, supercharger and blow-off sounds. Empty keeps the donor's
    bool blown = false;        // it's supposed to have a turbo or a supercharger
    fs::path stats;            // optional stats.ini in car_stats.py format
    fs::path dir;              // the car's folder. If there's no stats.ini, one gets made here
    bool races = true;         // join every race (single player event) racesOf is in
    u32 racesOf = 0;           // a vanilla car. 0: the donor
    std::string manufacturer;  // a manufacturer the game has, or a new one. Empty keeps the donor's
    std::string country;       // a new manufacturer's country (France, Germany, Italy, Japan, Sweden, UK, USA, Russia).
                               // Empty uses the donor's
    fs::path logo;             // a new manufacturer's logo. Empty for a blank logo
    bool makerCallouts = true; // cops say the manufacturer. false: they say the donor, like they would with the replacer
                               // mod
    std::vector<KitSpec> kits;
    fs::path stockPicture;     // the menu's picture for the car without a bodykit
    PartLists parts;           // everything except rims
    std::vector<RimSource> rims;
    std::vector<std::pair<std::string, u32>> zones;   // Autosculpt: the menu order, and where each one starts (percent)
    std::map<int, std::string> paintNames;   // names for the car's paints by number (1 = first)
    std::string movie;         // whose intro a new manufacturer plays on car swaps. Empty uses the donor's
};

// one of the vanilla cars you can drive
struct StockCar {
    u32 car = 0;
    std::string name;
    std::vector<u32> files;   // the numbers of its files. Heroes cars have an extra one for each livery
};

// an engine sound to choose
struct SoundChoice {
    std::string name;    // shown in the menu
    u32 whose = 0;       // the number of the car it's from
    fs::path picture;    // empty: use the logo of the car's manufacturer
};

struct AddonResult {
    bool ok = false;
    bool kept = false;                 // its converted files were still good
    std::string error;
    u32 vehicleId = 0;
    int jackSpotRecord = -1;
    int newSpots = 0;                  // custom jack spots
    bool ownSound = false;             // it got a custom engine sound
    int renumbered = 0;
    int textIds = 0;                   // animation ids we rewrote in the state machines' text
    std::string manufacturer;          // the manufacturer it got. Empty if it kept the donor's
    bool newManufacturer = false;      // the game didn't have this manufacturer
    std::string callouts;              // the manufacturer cops say. Empty if it kept the donor's callouts
    fs::path statsWritten;             // the stats.ini we made for the car, if it didn't have one
    int kits = 0;                      // bodykits it got
    int paints = 0;                    // paints the menu shows
    std::array<int, kPartKindCount> parts = {};   // and parts, by kind
    int zones = 0;                     // and Autosculpt zones
    int races = 0;                     // how many races it's in
    u32 racesOf = 0;                   // and whose they are
    std::vector<std::string> files;    // written, relative to the output root
};

class AddonBuild {
public:
    explicit AddonBuild(GameIndex& index) : idx_(index) {}

    // loads the files the addons get merged into, either the game's or ones another mod installed
    bool LoadShared(const fs::path& vehicleList, const fs::path& gameplay, const std::vector<fs::path>& languages,
                    std::string* err);
    // sets the world file that new jack spots go into, and how many spots the game has room for in total
    void SetWorld(const fs::path& triggers, int spotLimit) { worldFile_ = triggers; spotLimit_ = spotLimit; }
    // sets kCustomizeScreens and the menu's states, which get Customize Car's pages
    void SetMenu(const std::array<fs::path, kCustomizeScreens.size()>& screens, const fs::path& states) { menuScreens_ = screens; menuStates_ = states; }
    // sets the police radio's speech file, so cars get callouts for their manufacturer
    void SetSpeech(const fs::path& speech);
    // Loads the textures every car shares, because rims from other cars bring theirs. Call it before any car, with
    // every source the cars use.
    void LoadRims(const fs::path& textures, const std::vector<RimSource>& sources);
    // Adds a string to every language table. Call it before Add, so new car names stay clear of its id.
    void AddText(u32 id, const std::string& utf8);
    u32 MenuText(const std::string& utf8);   // one with a new id
    // car: what the last conversion gave us, if everything that went into it is still the same, otherwise empty. Gets
    // filled with what this one gives, and the caller sets its key and the file stamps
    AddonResult Add(const AddonSpec& spec, const fs::path& outRoot, ConvertedCar& car);
    // Gives the vanilla cars rims to pick from and what TUNING needs, in separate copies of their files. They keep
    // their paints. Call it after the addon cars. n is the car's place among them, and the rest is the same as Add.
    std::vector<StockCar> StockCars() const;
    bool AddStock(const StockCar& stock, u32 n, const std::vector<RimSource>& rims, const fs::path& outRoot, ConvertedCar& car,
                  std::string* err);
    // The ENGINE SOUND list for every car.
    // MakeSound turns sound files (spec: folder, sounds, whine) into a car sound file (soundswap.hpp). Returns its
    // number, or 0 and a reason if there isn't one.
    u32 MakeSound(const AddonSpec& spec, const fs::path& outRoot, std::string* err);
    // copies the part of a car file that SoundFile needs
    static bool CopySound(const fs::path& car, const fs::path& to, std::string* err);
    void SetSounds(std::vector<SoundChoice> sounds) { sounds_ = std::move(sounds); }
    bool WriteShared(const fs::path& outRoot, std::vector<std::string>* written, std::string* err);
    int Count() const { return static_cast<int>(pending_.size()); }
    SculptTable& Sculpt() { return sculpt_; }   // for the plugin, covers every car
    const std::map<u32, u32>& PartNumbers() const { return partNumbers_; }   // this too: the part groups' numbers, by id

    static const char* kVehicleList;   // VEHICLES\VEHICLELIST.BNDL
    static const char* kGameplay;      // GAMELOGIC\GAMEPLAY.BNDL
    static const char* kTextures;      // VEHICLES\VEHICLETEX.BNDL
    static std::string LanguageFile(int k);   // UI\LANGUAGE\0001.BNDL ...
    static std::string LogoFile(u32 id);      // UI\IMAGES\STREAMED\<id>.BNDL

private:
    const Bundle* Stock(const std::string& rel);
    bool SameAsStock(const Resource& r, u32 donor);
    // the numbers a car's resources ended up with
    struct Numbering {
        std::unordered_map<u64, u64> map;                    // old id -> new id
        std::unordered_map<u64, std::vector<u64>> before;    // old id -> what it contained
        std::unordered_set<u64> renumbered;                  // new ids that only this car (or kit) has
    };
    // the .sculpt files of a car and its kits, and where their zones are in sculpt_
    struct CarSculpt {
        std::map<fs::path, SculptFile> files;   // by the car file each belongs to
        std::map<std::string, u32> zones;       // by name in lower case
    };
    bool ApplySounds(const AddonSpec& spec, Bundle& hi, Bundle& lo, bool log);
    std::string Maker(const AddonSpec& spec, const Bytes& entry) const;
    bool ApplyCallouts(const std::string& maker, Bundle& hi, Bundle& lo, std::map<u32, u32>& used);
    bool NumberFree(u32 v) const;
    u32 FreeNumber(const std::string& folder) const;
    bool Renumber(Bundle& hi, Bundle& lo, u32 donor, u32 vid, u32 nextLow, const Numbering* car, Numbering& out,
                  int& textIds, std::string* err);
    u64 FreshId(u64 old, const std::string& key);
    // The rims a car can get, and the numbers of everything they add to its files, by contents. The car's kits use
    // the same ones.
    struct CarRims {
        std::vector<const RimSet*> sets;
        std::array<std::map<u64, u64>, 2> numbers;   // the HI file's, the LO file's
    };
    CarRims RimsOf(const std::vector<RimSource>& sources) const;
    bool GiveRims(CarRims& rims, const std::array<RimFit, 2>& fits, u32 vid, u32 file, u16 ownMark, Bundle& hi, Bundle& lo,
                  std::string* err);
    bool Fits(const ConvertedCar& car);
    std::shared_ptr<void> NoteIn(ConvertedCar& car);
    bool ConvertStock(const StockCar& stock, u32 n, const std::vector<RimSource>& rims, const fs::path& outRoot, ConvertedCar& car,
                      std::string* err);
    void Keep(const ConvertedCar& car, size_t firstZone);
    bool Convert(const AddonSpec& spec, const Bytes& donorEntry, const fs::path& outRoot, CarSculpt& sculpt, ConvertedCar& car,
                 AddonResult& res, std::string* err);
    void ConvertKits(const AddonSpec& spec, u32 vid, const Numbering& numbers, const Bundle& carHi, const Bundle& carLo,
                     const CarSculpt& sculpt, CarRims& rims, const fs::path& outRoot, ConvertedCar& car);
    std::vector<Bytes> AddKits(const AddonSpec& spec, const ConvertedCar& car, const Bytes& entry, const CarSculpt& sculpt);
    void AddPaints(const AddonSpec& spec, const ConvertedCar& car, Bytes& entry, AddonResult& res);
    void MarkParts(const PartLists& parts, u32 slot, Bundle& hi, Bundle& lo, const char* what) const;
    void AddParts(const AddonSpec& spec, const ConvertedCar& car, AddonResult& res);
    std::vector<PartSpec> RimParts(const std::vector<RimSource>& sources, const ConvertedCar& car) const;
    void AddPartList(u32 car, u32 kind, u32 number, const std::vector<PartSpec>& parts);
    CarSculpt ReadSculpt(const AddonSpec& spec, u32 vid);
    void MarkZones(const CarSculpt& sculpt, const fs::path& file, Bundle& car, u32 vehicle, u32 vid);
    void AddTuning();
    u32 MakerLogo(u32 car) const;
    void MarkCars(Bundle& hi, Bundle& lo, u32 file, u32 vid) const;
    void AddZones(const AddonSpec& spec, u32 vid, const CarSculpt& sculpt, AddonResult& res);
    std::pair<u32, u32> MenuItem(const std::string& name, const std::string& key, const fs::path& picture, const Bytes& drawn = {});
    bool SaveMenu(const fs::path& outRoot, std::vector<std::string>* written, std::string* err);
    u32 MenuImage(const std::string& key, const std::function<Bytes()>& rgba);
    u32 PackId(const std::string& key);
    bool ApplyStats(const AddonSpec& spec, u32 vid, Bundle& hi, Bundle& lo, Bytes& entry, std::string* err);
    void AddSpots(const AddonSpec& spec, u32 vid, const std::vector<CarPaint>& carPaints, u32 usualPaint, AddonResult& res);
    u32 NewText(const std::string& key, const std::string& utf8);   // a string under a new id, which it returns
    bool SetManufacturer(const AddonSpec& spec, Bytes& entry, AddonResult& res, std::string* err);

    // manufacturers added to the car list this run: {key, name string, country, logo id, movie id}
    struct NewMaker {
        std::string name;
        u32 rec[5];
        fs::path logo;
    };
    std::vector<NewMaker> makers_;
    // the menu's texts, pictures and packs
    struct MenuPicture {
        u32 id = 0;
        Bytes rgba;
    };
    std::array<fs::path, kCustomizeScreens.size()> menuScreens_;
    fs::path menuStates_;
    std::map<std::string, u32> menuTexts_;
    std::map<std::string, MenuPicture> menuImages_;
    std::vector<PaintGroup> paintGroups_;
    std::set<u32> packIds_;   // in use
    std::vector<SoundChoice> sounds_;
    std::map<u32, u32> partNumbers_;
    IdSet usedSlots_;         // of PartNumber
    int stockCars_ = 0;
    std::map<fs::path, RimSet> rims_;   // by file
    Bundle textures_;         // the ones every car shares
    SculptTable sculpt_;
    // entries the addons add to the race lists, by list offset in the gameplay file (races.py)
    std::map<u32, std::vector<Bytes>> raceAdds_;

    std::unique_ptr<Callouts> callouts_;   // null if there's no speech file

    fs::path worldFile_;
    int spotLimit_ = 0;
    std::unique_ptr<WorldSpots> world_;   // gets loaded with the first new spot

    GameIndex& idx_;
    std::map<std::string, std::unique_ptr<Bundle>> stock_;
    Bundle vehicleList_, gameplay_;
    std::vector<Bundle> langBundles_;
    std::vector<LangTable> lang_;
    std::vector<Bytes> pending_;        // new car list entries
    IdSet usedVehicleIds_;
};
