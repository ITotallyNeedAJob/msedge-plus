// SPDX-License-Identifier: MIT
//
// Portable reconstruction of CAtomTable from edgehtml.dll
// 11.00.17763.9623. See docs/EVIDENCE.md for function addresses.
#pragma once

#include <cstdint>
#include <vector>

namespace edgehtml {

// CAtomTable in its array form: the block at +0 holds one entry pointer per
// index and the count is at +12. An entry has the id at +0, the hash at +4,
// the name length at +8 and the UTF-16 name at +12. The optional hash table
// (CHashAtomTable at +24) is not modeled yet.
struct AtomEntryView {
  unsigned int id = 0;            // +0
  unsigned int hash = 0;          // +4
  unsigned int name_length = 0;   // +8
  const char16_t* name = nullptr; // +12
};

struct AtomTableModel {
  std::vector<AtomEntryView> entries; // the block at +0
  unsigned int last_hash = 0;         // +32, set by the add path
  unsigned int count() const {
    return static_cast<unsigned int>(entries.size()); // +12
  }
};

// CAtomTable::GetNameFromAtom (0x180437F40): the name of the atom at index
// `atom` (0 and the pointer in `out`), or 0x80020003 when it is out of range
// (`out` is then untouched). Only the array form is modeled; the DLL reads the
// same entry fields through its hash table.
int get_name_from_atom(const AtomTableModel& table, unsigned int atom,
                       const char16_t** out);

}  // namespace edgehtml
