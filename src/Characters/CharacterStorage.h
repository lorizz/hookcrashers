#pragma once

#include <cstdint>

// Character fields by name on the live save (the game's per-player save
// stream), for ActionScript, Lua and C++.
//
// ActionScript: the game's ReadStorage/WriteStorage natives (0x3F/0x40) take a
// field name in place of the byte offset:
//
//   ReadStorage(port, "agility")              // character last accessed by `port`
//   ReadStorage(port, "critical", record)     // explicit record index
//   WriteStorage(port, "critical", value)
//   WriteStorage(port, "critical", value, record)
//
// The value is the whole field as an unsigned little-endian integer (gold,
// experience: 4 bytes). The numeric forms keep their vanilla behaviour. The
// "current" character of a port is the record its last numeric
// ReadStorage/WriteStorage offset fell into (the game seeks to a character's
// record before reading its fields). Record index = (offset - 0x40) / record size.
namespace HookCrashers::Characters::Storage {

// From the AS2 dispatcher hook; true when the call was handled here.
bool HandleNative(std::uint32_t functionId, int paramCount, void** args, std::uint32_t* result);

// -1 when the port has not accessed a character record yet.
int CurrentRecord(int port);
bool ReadField(int port, int record, const char* name, std::uint64_t& value);
bool WriteField(int port, int record, const char* name, std::uint64_t value);

} // namespace HookCrashers::Characters::Storage
