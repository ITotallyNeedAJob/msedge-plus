// SPDX-License-Identifier: MIT
//
// Portable reconstruction of CAtomTable from edgehtml.dll
// 11.00.17763.9623. See docs/EVIDENCE.md for function addresses.
#include "edgehtml/atom_table.h"

namespace edgehtml {

int get_name_from_atom(const AtomTableModel& table, unsigned int atom,
                       const char16_t** out) {
  // GetNameFromAtom (0x180437F40):
  //   if (this->hash_table) {
  //     if (a2 < hash_table[+44]) { *a3 = hash_entry[a2][+12]; return 0; }
  //   } else if (this->count(+12) > a2) {
  //     *a3 = entry[a2][+12]; return 0;
  //   }
  //   return 0x80020003;
  if (atom < table.count()) {
    *out = table.entries[atom].name;
    return 0;
  }
  return static_cast<int>(0x80020003u);
}

}  // namespace edgehtml
