#pragma once

// Text -> ActionScript 2 actions, in the same notation As2::Describe prints:
//
//   // comment
//   DefineFunction2 f_HCCrit(player@r1) regs=4 flags=0x002A
//       Push r1, 'critical'
//       GetMember
//       If has_stat          // labels: `name:` on their own line
//       Push 1
//       Return
//   has_stat:
//       ...
//   EndFunction
//
// Push values: 'string' or "string" (\\ \' \" \n escapes), integers, decimals,
// true, false, null, undefined, r<N>. Branch targets are labels; a label at
// the very end means "after this snippet". DefineFunction (v1) takes plain
// parameter names. Every other action is written by name without operands,
// except StoreRegister r<N>, GoToLabel 'label', GotoFrame <n>.
#include "As2Code.h"

#include <string>
#include <vector>

namespace HookCrashers::SWF::As2 {

// Appends the assembled actions to `out` (branch targets and function ends
// are indices into `out` as returned, relative to its start). No End action
// is added.
bool Assemble(const std::string& text, std::vector<Action>& out, std::string& error);

} // namespace HookCrashers::SWF::As2
