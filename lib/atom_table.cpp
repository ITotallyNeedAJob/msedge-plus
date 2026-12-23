// SPDX-License-Identifier: MIT
//
// Portable reconstruction of CAtomTable from edgehtml.dll
// 11.00.17763.9623. See docs/EVIDENCE.md for function addresses.
#include "edgehtml/atom_table.h"

#include <cstring>

#include "edgehtml/dom.h"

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

AtomAddStatus add_name_to_atom_table(AtomTableModel* table,
                                     const char16_t* name, unsigned int* out) {
  // AddNameToAtomTableSlow (0x180336E88), array form:
  //   count = this->count(+12); length = wcslen(a3);
  //   hash = 4 * HashStringCiDetectW(a3, length, 0); this[+32] = hash;
  //   for (i = 0; i < count; ++i)
  //     if (entry[i].hash == hash && !wcscmp(entry[i].name, a3)) break;
  //   if (i == count) AddNameToAtomTableFast(this, a3, length, a4);
  //   else *a4 = i;
  // AddNameToAtomTableFast (0x180337878), array form:
  //   if (count >= 20) { ConvertToHash(this); hash_add(...); }
  //   else { entry = alloc(2 * (length + 1) + 12);
  //          entry[+0] = count; entry[+4] = this[+32]; entry[+8] = length;
  //          StringCchCopyExW(entry + 12, length + 1, a3);
  //          Append(this, entry); *a4 = entry[+0]; }
  const std::size_t length = std::char_traits<char16_t>::length(name);
  const unsigned int hash =
      4u * hash_string_ci_detect(u16string_view(name, length), 0);
  table->last_hash = hash;
  for (unsigned int i = 0; i < table->count(); ++i) {
    const AtomEntryView& entry = table->entries[i];
    if (entry.hash != hash) continue;
    if (std::char_traits<char16_t>::compare(entry.name, name,
                                           std::char_traits<char16_t>::length(name) + 1) == 0) {
      *out = i;
      return AtomAddStatus::Ok;
    }
  }
  if (table->count() >= 20) return AtomAddStatus::ConvertedToHash;
  table->names.emplace_back(name, length);
  AtomEntryView entry;
  entry.id = table->count();
  entry.hash = hash;
  entry.name_length = static_cast<unsigned int>(length);
  entry.name = table->names.back().c_str();
  table->entries.push_back(entry);
  *out = entry.id;
  return AtomAddStatus::Ok;
}

}  // namespace edgehtml
