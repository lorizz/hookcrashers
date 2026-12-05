#include "CharacterApi.h"

#include "CharacterExpansion.h"
#include "CharacterFields.h"
#include "CharacterStorage.h"
#include "../Core/Logger.h"
#include "CharacterRegistry.h"
#include "../Core/ModLoader.h"
#include "../SWF/InitSaveSystemBytecode.h"

#include <vector>

#pragma comment(linker, "/EXPORT:HookCrashers_RegisterCharacterField=_HookCrashers_RegisterCharacterField@16")
#pragma comment(linker, "/EXPORT:HookCrashers_ReadCharacterField=_HookCrashers_ReadCharacterField@16")
#pragma comment(linker, "/EXPORT:HookCrashers_WriteCharacterField=_HookCrashers_WriteCharacterField@20")
#pragma comment(linker, "/EXPORT:HookCrashers_GetCharacterRecord=_HookCrashers_GetCharacterRecord@4")
#pragma comment(linker, "/EXPORT:HookCrashers_GetCharacterRecordSize=_HookCrashers_GetCharacterRecordSize@0")

extern "C" __declspec(dllexport)
bool __stdcall HookCrashers_RegisterCharacter(const char* name,
                                              std::uint8_t startingWeapon,
                                              std::uint8_t startingPet,
                                              bool initiallyUnlocked,
                                              bool freshOnly) {
    HookCrashers::Characters::AddonCharacter character;
    character.name = name ? name : "";
    const std::string& modDirectory = HookCrashers::Core::ModLoader::CurrentNativeModDirectory();
    if (!modDirectory.empty() && !character.name.empty()) {
        character.assetDirectory = modDirectory + "\\characters\\" + character.name;
    }
    character.startingWeapon = startingWeapon;
    character.startingPet = startingPet;
    character.initiallyUnlocked = initiallyUnlocked;
    character.freshOnly = freshOnly;
    return HookCrashers::Characters::Registry::Instance().RegisterCharacter(character);
}

extern "C" __declspec(dllexport)
bool __stdcall HookCrashers_InstallCharacterExpansion() {
    return HookCrashers::Characters::CharacterExpansion::Install();
}

extern "C" __declspec(dllexport)
void __stdcall HookCrashers_RemoveCharacterExpansion() {
    HookCrashers::Characters::CharacterExpansion::Remove();
}

extern "C" __declspec(dllexport)
bool __stdcall HookCrashers_GetInitSaveSystemBytecode(const std::uint8_t** data, std::uint32_t* size) {
    static std::vector<std::uint8_t> bytecode;
    bytecode = HookCrashers::SWF::BuildInitSaveSystemBytecode();
    if (!data || !size || bytecode.empty()) {
        return false;
    }
    *data = bytecode.data();
    *size = static_cast<std::uint32_t>(bytecode.size());
    return true;
}

extern "C" __declspec(dllexport)
bool __stdcall HookCrashers_RegisterCharacterField(const char* name, std::uint32_t size, const char* after,
                                                   std::uint32_t defaultValue) {
    std::string error;
    const std::string owner = HookCrashers::Core::ModLoader::CurrentModName();
    if (!HookCrashers::Characters::FieldRegistry::Instance().Register(name ? name : "", size, after ? after : "",
                                                                     defaultValue, owner, error)) {
        HookCrashers::Core::Logger::Error("RegisterCharacterField: %s", error.c_str());
        return false;
    }
    HookCrashers::Core::Logger::Info("Character field registered: '%s' size=%u after='%s' default=%u mod='%s' record=0x%X",
                                     name, size, after ? after : "", defaultValue, owner.c_str(),
                                     static_cast<unsigned>(HookCrashers::Characters::FieldRegistry::Instance().Stride()));
    return true;
}

extern "C" __declspec(dllexport)
bool __stdcall HookCrashers_ReadCharacterField(int port, int record, const char* name, std::uint64_t* value) {
    std::uint64_t result = 0;
    if (!value || !HookCrashers::Characters::Storage::ReadField(port, record, name, result)) return false;
    *value = result;
    return true;
}

extern "C" __declspec(dllexport)
bool __stdcall HookCrashers_WriteCharacterField(int port, int record, const char* name, std::uint64_t value) {
    return HookCrashers::Characters::Storage::WriteField(port, record, name, value);
}

extern "C" __declspec(dllexport)
int __stdcall HookCrashers_GetCharacterRecord(int port) {
    return HookCrashers::Characters::Storage::CurrentRecord(port);
}

extern "C" __declspec(dllexport)
std::uint32_t __stdcall HookCrashers_GetCharacterRecordSize() {
    return static_cast<std::uint32_t>(HookCrashers::Characters::FieldRegistry::Instance().Stride());
}
