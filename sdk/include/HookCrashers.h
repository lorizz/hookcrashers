#pragma once

#include <cstdint>

#if defined(HOOKCRASHERS_EXPORTS)
#define HOOKCRASHERS_API __declspec(dllexport)
#else
#define HOOKCRASHERS_API __declspec(dllimport)
#endif

#define HOOKCRASHERS_MOD_EXPORT extern "C" __declspec(dllexport)

#include "CurrentCharacterData.h"
#include "HookCrashersMovieTypes.h"

#if defined(_MSC_VER) && !defined(HOOKCRASHERS_NO_AUTOLINK)
#pragma comment(lib, "HookCrashers.lib")
#endif

namespace HookCrashers::Enums {

enum class Weapon : std::uint8_t {
    SkinnySword = 0x02,
    ThinSword = 0x03,
    ThickSword = 0x04,
    PumpkinPeeler = 0x05,
    GladiatorSword = 0x06,
    ButcherKnife = 0x07,
    HalfSword = 0x08,
    Carrot = 0x09,
    ThiefSword = 0x0A,
    GoldSword = 0x0B,
    DualProngSword = 0x0C,
    Zigzag = 0x0D,
    PlaydoPastaMaker = 0x0E,
    Falchion = 0x0F,
    PointySword = 0x10,
    ChewedUpSword = 0x11,
    FencersFoil = 0x12,
    BarbarianAxe = 0x13,
    Pitchfork = 0x14,
    CurvedSword = 0x15,
    KeySword = 0x16,
    ApplePeeler = 0x17,
    RubberHandleSword = 0x18,
    Mace = 0x19,
    Club = 0x1A,
    UglyMace = 0x1B,
    RefinedMace = 0x1C,
    Fish = 0x1D,
    WrappedSword = 0x1E,
    SkeletorMace = 0x1F,
    ClunkyMace = 0x20,
    SnakeyMace = 0x21,
    RatBeatingBat = 0x22,
    BlackMorningStar = 0x23,
    KingsMace = 0x24,
    MeatTenderizer = 0x25,
    Leaf = 0x26,
    SheathedSword = 0x27,
    PracticeFoil = 0x28,
    Twig = 0x29,
    LeafyTwig = 0x2A,
    LightSaber = 0x2B,
    Staff = 0x2C,
    WoodenSpoon = 0x2D,
    BoneLeg = 0x2E,
    AlienGun = 0x2F,
    FishingSpear = 0x30,
    Lance = 0x31,
    Sai = 0x32,
    UnicornHorn = 0x33,
    Ribeye = 0x34,
    Kielbasa = 0x35,
    Lobster = 0x36,
    Umbrella = 0x37,
    BroadAx = 0x38,
    EvilSword = 0x39,
    IceSword = 0x3A,
    Candlestick = 0x3B,
    PanicMallet = 0x3C,
    FishingRod = 0x3D,
    Wrench = 0x3E,
    NGLollipop = 0x3F,
    GoldSkullMace = 0x40,
    NGGoldSword = 0x41,
    Chainsaw = 0x42,
    BroadSpear = 0x43,
    Glowstick = 0x44,
    ChickenStick = 0x45,
    DemonSword = 0x46,
    BroccoliSword = 0x47,
    ManCatcher = 0x48,
    WoodenMace = 0x49,
    NinjaClaw = 0x4A,
    BuffaloMace = 0x4B,
    ElectricEel = 0x4C,
    Scissors = 0x4D,
    DinnerFork = 0x4E,
    CattleProd = 0x4F,
    LightningBolt = 0x50,
    TwoByFour = 0x51,
    WoodenSword = 0x52,
    CardboardTube = 0x53,
    EmeraldSword = 0x54,
    Hammer = 0x55,
    Pencil = 0x56
};

enum class Pet : std::uint8_t {
    None = 0x00,
    Cardinal = 0x01,
    Owlet = 0x02,
    Rammy = 0x03,
    Frogglet = 0x04,
    Monkeyface = 0x05,
    BiPolarBear = 0x06,
    BiteyBat = 0x07,
    Yeti = 0x08,
    Troll = 0x09,
    Snailburt = 0x0A,
    Giraffey = 0x0B,
    Zebra = 0x0C,
    Meowburt = 0x0D,
    Pazzo = 0x0E,
    BurlyBear = 0x0F,
    Hawkster = 0x10,
    Snoot = 0x11,
    Piggy = 0x12,
    Spiny = 0x13,
    Scratchpaw = 0x14,
    Seahorse = 0x15,
    Chicken = 0x16,
    InstallBall = 0x17,
    MrBuddy = 0x18,
    Sherbert = 0x19,
    Pelter = 0x1A,
    Dragonhead = 0x1B,
    Beholder = 0x1C,
    GoldenWhale = 0x1D
};

} // namespace HookCrashers::Enums

namespace HookCrashers {
using PromptCallback = void(__stdcall*)(void* userData);

// Menu API (see docs/menu-api.md). `value`: 0 for buttons and close, 0/1 for
// toggles, the 0-based option index for choices. Called on the game thread.
using MenuCallback = void(__stdcall*)(const char* menuId, const char* itemId, int value, void* userData);

enum class MenuOpenResult : int {
    Opened = 0,      // shown now
    Queued = 1,      // shown as soon as the main menu is available
    Unavailable = 2, // unsupported build or Menu API disabled (see HookCrashers.log)
    UnknownMenu = 3,
};
}

extern "C" {
HOOKCRASHERS_API const char* __stdcall HookCrashers_GetVersionString();
HOOKCRASHERS_API void __stdcall HookCrashers_LogInfo(const char* message);
HOOKCRASHERS_API void __stdcall HookCrashers_LogWarn(const char* message);
HOOKCRASHERS_API void __stdcall HookCrashers_LogError(const char* message);
HOOKCRASHERS_API bool __stdcall HookCrashers_RegisterCharacter(
    const char* name,
    std::uint8_t startingWeapon,
    std::uint8_t startingPet,
    bool initiallyUnlocked,
    bool freshOnly);
// Character record fields (see docs/character-fields.md). Register while the
// mod loads (ModInit); read/write on the live save of a local player port 0..3.
HOOKCRASHERS_API bool __stdcall HookCrashers_RegisterCharacterField(
    const char* name, std::uint32_t size, const char* after, std::uint32_t defaultValue);
HOOKCRASHERS_API bool __stdcall HookCrashers_ReadCharacterField(
    int port, int record, const char* name, std::uint64_t* value);
HOOKCRASHERS_API bool __stdcall HookCrashers_WriteCharacterField(
    int port, int record, const char* name, std::uint64_t value);
HOOKCRASHERS_API int __stdcall HookCrashers_GetCharacterRecord(int port);
HOOKCRASHERS_API std::uint32_t __stdcall HookCrashers_GetCharacterRecordSize();
HOOKCRASHERS_API bool __stdcall HookCrashers_CreatePrompt(
    const char* message,
    HookCrashers::PromptCallback onConfirm,
    HookCrashers::PromptCallback onDecline,
    void* userData);

HOOKCRASHERS_API bool __stdcall HookCrashers_MenuCreate(const char* menuId, const char* title);
HOOKCRASHERS_API bool __stdcall HookCrashers_MenuAddButton(
    const char* menuId, const char* itemId, const char* label,
    HookCrashers::MenuCallback onClick, void* userData);
HOOKCRASHERS_API bool __stdcall HookCrashers_MenuAddToggle(
    const char* menuId, const char* itemId, const char* label, bool initial,
    HookCrashers::MenuCallback onChange, void* userData);
HOOKCRASHERS_API bool __stdcall HookCrashers_MenuAddChoice(
    const char* menuId, const char* itemId, const char* label,
    const char* const* options, int optionCount, int initialIndex,
    HookCrashers::MenuCallback onChange, void* userData);
HOOKCRASHERS_API bool __stdcall HookCrashers_MenuAddSubmenu(
    const char* menuId, const char* itemId, const char* label, const char* targetMenuId);
HOOKCRASHERS_API bool __stdcall HookCrashers_MenuAddLabel(const char* menuId, const char* itemId, const char* text);
HOOKCRASHERS_API bool __stdcall HookCrashers_MenuAddGraphic(
    const char* menuId, const char* itemId, const char* graphicId, float x, float y);
HOOKCRASHERS_API bool __stdcall HookCrashers_MenuSetOnClose(
    const char* menuId, HookCrashers::MenuCallback onClose, void* userData);
HOOKCRASHERS_API bool __stdcall HookCrashers_MenuSetBackground(const char* menuId, bool enabled);
HOOKCRASHERS_API int __stdcall HookCrashers_MenuOpen(const char* menuId);
HOOKCRASHERS_API bool __stdcall HookCrashers_MenuClose();
HOOKCRASHERS_API bool __stdcall HookCrashers_MenuSetItemText(const char* menuId, const char* itemId, const char* text);
HOOKCRASHERS_API bool __stdcall HookCrashers_MenuSetItemValue(const char* menuId, const char* itemId, int value);
HOOKCRASHERS_API int __stdcall HookCrashers_MenuGetItemValue(const char* menuId, const char* itemId);
HOOKCRASHERS_API bool __stdcall HookCrashers_MenuSetItemEnabled(const char* menuId, const char* itemId, bool enabled);
HOOKCRASHERS_API bool __stdcall HookCrashers_RegisterMenuGraphic(
    const char* graphicId, const char* swfPath, const char* exportName);

// Movie API (docs/movie-api.md): edit a game movie (SWF) in memory while it
// loads. `movie` is the file name without folder and extension ("main",
// "map_new", "lobby"). Callbacks run once per load, in registration order; a
// callback that returns false has all its edits discarded.
typedef bool(__stdcall* HookCrashersMoviePatch)(HookCrashersMovie* movie, void* userData);
HOOKCRASHERS_API bool __stdcall HookCrashers_RegisterMoviePatch(const char* movie, HookCrashersMoviePatch patch, void* userData);
HOOKCRASHERS_API const char* __stdcall HookCrashers_MovieName(HookCrashersMovie* movie);
HOOKCRASHERS_API const char* __stdcall HookCrashers_MovieLastError(HookCrashersMovie* movie);
// ActionScript: `code` is AS2 assembly, `pattern` normalized actions (one per line).
HOOKCRASHERS_API bool __stdcall HookCrashers_MovieInsertCode(HookCrashersMovie* movie, const char* function,
    const char* pattern, int occurrence, int offset, const char* code);
HOOKCRASHERS_API bool __stdcall HookCrashers_MovieReplaceCode(HookCrashersMovie* movie, const char* function,
    const char* pattern, int occurrence, int offset, int count, const char* code);
HOOKCRASHERS_API bool __stdcall HookCrashers_MovieReplaceBetween(HookCrashersMovie* movie, const char* function,
    const char* startPattern, int occurrence, const char* endPattern, const char* code);
HOOKCRASHERS_API bool __stdcall HookCrashers_MovieAppendCode(HookCrashersMovie* movie, const char* besideFunction, const char* code);
HOOKCRASHERS_API bool __stdcall HookCrashers_MovieLogFunction(HookCrashersMovie* movie, const char* function);
// Sprites and placements (sprite 0 = root timeline).
HOOKCRASHERS_API std::uint16_t __stdcall HookCrashers_MovieFindSprite(HookCrashersMovie* movie,
    const char* const* instanceNames, int count);
HOOKCRASHERS_API std::uint16_t __stdcall HookCrashers_MovieCloneSprite(HookCrashersMovie* movie, std::uint16_t spriteId);
HOOKCRASHERS_API int __stdcall HookCrashers_MovieFrameCount(HookCrashersMovie* movie, std::uint16_t spriteId);
HOOKCRASHERS_API int __stdcall HookCrashers_MoviePlacementCount(HookCrashersMovie* movie, std::uint16_t spriteId);
HOOKCRASHERS_API bool __stdcall HookCrashers_MovieGetPlacement(HookCrashersMovie* movie, std::uint16_t spriteId,
    int index, HookCrashersPlacement* out);
HOOKCRASHERS_API int __stdcall HookCrashers_MovieFindPlacement(HookCrashersMovie* movie, std::uint16_t spriteId,
    const char* name, HookCrashersPlacement* out);
HOOKCRASHERS_API bool __stdcall HookCrashers_MovieSetPlacementMatrix(HookCrashersMovie* movie, std::uint16_t spriteId,
    int index, const HookCrashersMatrix* matrix);
// The 1-based frame of a placement (index as for GetPlacement); 0 when missing.
HOOKCRASHERS_API int __stdcall HookCrashers_MoviePlacementFrame(HookCrashersMovie* movie, std::uint16_t spriteId, int index);
// Sets or replaces the instance name of a placement (to address it from code).
HOOKCRASHERS_API bool __stdcall HookCrashers_MovieSetPlacementName(HookCrashersMovie* movie, std::uint16_t spriteId,
    int index, const char* name);
// Shows another character at a placement (matrix, name and the rest are kept).
HOOKCRASHERS_API bool __stdcall HookCrashers_MovieSetPlacementCharacter(HookCrashersMovie* movie, std::uint16_t spriteId,
    int index, std::uint16_t characterId);
HOOKCRASHERS_API std::uint16_t __stdcall HookCrashers_MovieAddPlacement(HookCrashersMovie* movie, std::uint16_t spriteId,
    int frame, const HookCrashersPlacement* placement);
HOOKCRASHERS_API bool __stdcall HookCrashers_MovieRemoveAtFrame(HookCrashersMovie* movie, std::uint16_t spriteId,
    int frame, std::uint16_t depth);
// New definitions (shapes, sprites, imports) always get the next free id and
// go after the last definition of the movie: the engine needs ascending ids.
HOOKCRASHERS_API std::uint16_t __stdcall HookCrashers_MovieAddShape(HookCrashersMovie* movie,
    const HookCrashersPolygon* polygons, int count);
// Imports `symbol` (a linkage name, or "#<id>") from mods/<mod>/graphics/<file>,
// an uncompressed SWF, with everything it uses; returns its new id (0 on error).
// `exportAs` (optional) gives the new symbol a linkage name in the game movie.
HOOKCRASHERS_API std::uint16_t __stdcall HookCrashers_MovieImport(HookCrashersMovie* movie, const char* file,
                                                                  const char* symbol, const char* exportAs);
HOOKCRASHERS_API std::uint16_t __stdcall HookCrashers_MovieCreateSprite(HookCrashersMovie* movie, int frames);
HOOKCRASHERS_API bool __stdcall HookCrashers_MovieAddFrames(HookCrashersMovie* movie, std::uint16_t sprite, int count);
}

namespace HookCrashers {

inline const char* GetVersionString() {
    return HookCrashers_GetVersionString();
}

inline void LogInfo(const char* message) {
    HookCrashers_LogInfo(message);
}

inline void LogWarn(const char* message) {
    HookCrashers_LogWarn(message);
}

inline void LogError(const char* message) {
    HookCrashers_LogError(message);
}

inline bool RegisterCharacter(const char* name,
                              std::uint8_t startingWeapon,
                              std::uint8_t startingPet,
                              bool initiallyUnlocked,
                              bool freshOnly) {
    return HookCrashers_RegisterCharacter(
        name, startingWeapon, startingPet, initiallyUnlocked, freshOnly);
}

inline bool RegisterCharacter(const char* name,
                              Enums::Weapon startingWeapon,
                              Enums::Pet startingPet,
                              bool initiallyUnlocked,
                              bool freshOnly) {
    return HookCrashers_RegisterCharacter(
        name,
        static_cast<std::uint8_t>(startingWeapon),
        static_cast<std::uint8_t>(startingPet),
        initiallyUnlocked,
        freshOnly);
}

// Adds `size` bytes to every character record of the save. `after` is a
// vanilla or mod field name (logical order only; "" = after the vanilla fields).
inline bool RegisterCharacterField(const char* name, std::uint32_t size = 1, const char* after = "",
                                   std::uint32_t defaultValue = 0) {
    return HookCrashers_RegisterCharacterField(name, size, after, defaultValue);
}

// `record`: save record index (character id - 1 for base and addon characters);
// GetCharacterRecord(port) is the character the port last accessed.
inline bool ReadCharacterField(int port, int record, const char* name, std::uint64_t& value) {
    return HookCrashers_ReadCharacterField(port, record, name, &value);
}

inline bool WriteCharacterField(int port, int record, const char* name, std::uint64_t value) {
    return HookCrashers_WriteCharacterField(port, record, name, value);
}

inline int GetCharacterRecord(int port) {
    return HookCrashers_GetCharacterRecord(port);
}

inline std::uint32_t GetCharacterRecordSize() {
    return HookCrashers_GetCharacterRecordSize();
}

inline bool CreatePrompt(const char* message,
                         PromptCallback onConfirm,
                         PromptCallback onDecline,
                         void* userData = nullptr) {
    return HookCrashers_CreatePrompt(message, onConfirm, onDecline, userData);
}

// Thin wrapper over the Menu C API. Ids: letters, digits, '_', '.', '-', ':'
// (max 64). Text is UTF-8. Build a menu once (e.g. in your mod init), then
// Open() it from a callback, a prompt or at startup.
class Menu {
public:
    explicit Menu(const char* id) : m_id(id) {}

    bool Create(const char* title) const { return HookCrashers_MenuCreate(m_id, title); }
    bool AddButton(const char* itemId, const char* label, MenuCallback onClick, void* userData = nullptr) const {
        return HookCrashers_MenuAddButton(m_id, itemId, label, onClick, userData);
    }
    bool AddToggle(const char* itemId, const char* label, bool initial, MenuCallback onChange, void* userData = nullptr) const {
        return HookCrashers_MenuAddToggle(m_id, itemId, label, initial, onChange, userData);
    }
    bool AddChoice(const char* itemId, const char* label, const char* const* options, int optionCount,
                   int initialIndex, MenuCallback onChange, void* userData = nullptr) const {
        return HookCrashers_MenuAddChoice(m_id, itemId, label, options, optionCount, initialIndex, onChange, userData);
    }
    bool AddSubmenu(const char* itemId, const char* label, const char* targetMenuId) const {
        return HookCrashers_MenuAddSubmenu(m_id, itemId, label, targetMenuId);
    }
    bool AddLabel(const char* itemId, const char* text) const { return HookCrashers_MenuAddLabel(m_id, itemId, text); }
    bool AddGraphic(const char* itemId, const char* graphicId, float x, float y) const {
        return HookCrashers_MenuAddGraphic(m_id, itemId, graphicId, x, y);
    }
    bool OnClose(MenuCallback onClose, void* userData = nullptr) const {
        return HookCrashers_MenuSetOnClose(m_id, onClose, userData);
    }
    bool SetBackground(bool enabled) const { return HookCrashers_MenuSetBackground(m_id, enabled); }
    MenuOpenResult Open() const { return static_cast<MenuOpenResult>(HookCrashers_MenuOpen(m_id)); }
    bool SetText(const char* itemId, const char* text) const { return HookCrashers_MenuSetItemText(m_id, itemId, text); }
    bool SetValue(const char* itemId, int value) const { return HookCrashers_MenuSetItemValue(m_id, itemId, value); }
    int GetValue(const char* itemId) const { return HookCrashers_MenuGetItemValue(m_id, itemId); }
    bool SetEnabled(const char* itemId, bool enabled) const { return HookCrashers_MenuSetItemEnabled(m_id, itemId, enabled); }
    const char* Id() const { return m_id; }

private:
    const char* m_id;
};

inline bool CloseMenu() {
    return HookCrashers_MenuClose();
}

// Movie API wrapper (see docs/movie-api.md).
class Movie {
public:
    explicit Movie(HookCrashersMovie* movie) : m_movie(movie) {}
    const char* Name() const { return HookCrashers_MovieName(m_movie); }
    const char* LastError() const { return HookCrashers_MovieLastError(m_movie); }
    bool Insert(const char* function, const char* pattern, int occurrence, int offset, const char* code) const {
        return HookCrashers_MovieInsertCode(m_movie, function, pattern, occurrence, offset, code);
    }
    bool Replace(const char* function, const char* pattern, int occurrence, int offset, int count, const char* code) const {
        return HookCrashers_MovieReplaceCode(m_movie, function, pattern, occurrence, offset, count, code);
    }
    bool ReplaceBetween(const char* function, const char* startPattern, int occurrence, const char* endPattern,
                        const char* code) const {
        return HookCrashers_MovieReplaceBetween(m_movie, function, startPattern, occurrence, endPattern, code);
    }
    bool Append(const char* besideFunction, const char* code) const {
        return HookCrashers_MovieAppendCode(m_movie, besideFunction, code);
    }
    bool LogFunction(const char* function) const { return HookCrashers_MovieLogFunction(m_movie, function); }
    std::uint16_t FindSprite(const char* const* names, int count) const {
        return HookCrashers_MovieFindSprite(m_movie, names, count);
    }
    std::uint16_t CloneSprite(std::uint16_t id) const { return HookCrashers_MovieCloneSprite(m_movie, id); }
    int FrameCount(std::uint16_t sprite) const { return HookCrashers_MovieFrameCount(m_movie, sprite); }
    int PlacementCount(std::uint16_t sprite) const { return HookCrashers_MoviePlacementCount(m_movie, sprite); }
    bool GetPlacement(std::uint16_t sprite, int index, HookCrashersPlacement& out) const {
        return HookCrashers_MovieGetPlacement(m_movie, sprite, index, &out);
    }
    int FindPlacement(std::uint16_t sprite, const char* name, HookCrashersPlacement& out) const {
        return HookCrashers_MovieFindPlacement(m_movie, sprite, name, &out);
    }
    bool SetPlacementMatrix(std::uint16_t sprite, int index, const HookCrashersMatrix& matrix) const {
        return HookCrashers_MovieSetPlacementMatrix(m_movie, sprite, index, &matrix);
    }
    int PlacementFrame(std::uint16_t sprite, int index) const {
        return HookCrashers_MoviePlacementFrame(m_movie, sprite, index);
    }
    bool SetPlacementName(std::uint16_t sprite, int index, const char* name) const {
        return HookCrashers_MovieSetPlacementName(m_movie, sprite, index, name);
    }
    bool SetPlacementCharacter(std::uint16_t sprite, int index, std::uint16_t characterId) const {
        return HookCrashers_MovieSetPlacementCharacter(m_movie, sprite, index, characterId);
    }
    std::uint16_t AddPlacement(std::uint16_t sprite, int frame, const HookCrashersPlacement& placement) const {
        return HookCrashers_MovieAddPlacement(m_movie, sprite, frame, &placement);
    }
    bool RemoveAtFrame(std::uint16_t sprite, int frame, std::uint16_t depth) const {
        return HookCrashers_MovieRemoveAtFrame(m_movie, sprite, frame, depth);
    }
    std::uint16_t AddShape(const HookCrashersPolygon* polygons, int count) const {
        return HookCrashers_MovieAddShape(m_movie, polygons, count);
    }
    std::uint16_t Import(const char* file, const char* symbol, const char* exportAs = nullptr) const {
        return HookCrashers_MovieImport(m_movie, file, symbol, exportAs);
    }
    std::uint16_t CreateSprite(int frames) const {
        return HookCrashers_MovieCreateSprite(m_movie, frames);
    }
    bool AddFrames(std::uint16_t sprite, int count) const { return HookCrashers_MovieAddFrames(m_movie, sprite, count); }

private:
    HookCrashersMovie* m_movie;
};

inline bool RegisterMoviePatch(const char* movie, HookCrashersMoviePatch patch, void* userData = nullptr) {
    return HookCrashers_RegisterMoviePatch(movie, patch, userData);
}

inline bool RegisterMenuGraphic(const char* graphicId, const char* swfPath, const char* exportName) {
    return HookCrashers_RegisterMenuGraphic(graphicId, swfPath, exportName);
}

} // namespace HookCrashers
