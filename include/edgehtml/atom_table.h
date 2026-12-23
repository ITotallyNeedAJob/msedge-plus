// SPDX-License-Identifier: MIT
//
// Portable reconstruction of CAtomTable from edgehtml.dll
// 11.00.17763.9623. See docs/EVIDENCE.md for function addresses.
#pragma once

#include <cstdint>
#include <deque>
#include <string>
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
  std::deque<std::u16string> names;    // owns what the entry name pointers point at
  unsigned int last_hash = 0;         // +32, set by the add path
  unsigned int count() const {
    return static_cast<unsigned int>(entries.size()); // +12
  }
};

// CAtomTable::AddNameToAtomTableSlow (0x180336E88) result. At 20 entries the
// DLL converts the table to its hash form, which is not modeled yet.
enum class AtomAddStatus {
  Ok,
  ConvertedToHash,
};

// CAtomTable::AddNameToAtomTableSlow/Fast (0x180336E88/0x180337878), array
// form: hash = 4 * HashStringCiDetectW(name, length, 0) is stored at +32, and
// an existing entry with that hash and the same (case-sensitive) name gives its
// index. Otherwise a new entry (id = count, the stored hash, the name) is
// appended and its id returned - unless the table already has 20 entries, when
// the DLL converts to the hash form (ConvertedToHash here).
AtomAddStatus add_name_to_atom_table(AtomTableModel* table,
                                     const char16_t* name, unsigned int* out);

// CHashAtomTable::CompareIt (0x180369FF0): compares a hash key with an entry's
// atom name (at +12). The key's low bit is a flag: when it is set and the entry
// holds exactly one atom, the names are compared exactly; otherwise
// case-insensitively (_tcsicmp, modeled with ASCII folding only).
bool compare_it(const char16_t* atom_name, std::uintptr_t key,
                int entry_count);

// CAtomTable::GetNameFromAtom (0x180437F40): the name of the atom at index
// `atom` (0 and the pointer in `out`), or 0x80020003 when it is out of range
// (`out` is then untouched). Only the array form is modeled; the DLL reads the
// same entry fields through its hash table.
int get_name_from_atom(const AtomTableModel& table, unsigned int atom,
                       const char16_t** out);

}  // namespace edgehtml
