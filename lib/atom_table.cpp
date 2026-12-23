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

bool compare_it(const char16_t* atom_name, std::uintptr_t key,
                int entry_count) {
  // CompareIt (0x180369FF0):
  //   name = **a3;                       // the first atom's name at +12
  //   if ((a2 & 1) && a3[3] == 1) {       // exact comparison
  //     p = a2 & ~1;
  //     do { d = *p - *q; if (d) break; ++q; ++p; } while (*p_prev);
  //     return d == 0;
  //   }
  //   return _tcsicmp(name, a2 & ~1) == 0;
  const char16_t* other = reinterpret_cast<const char16_t*>(
      key & ~static_cast<std::uintptr_t>(1));
  if ((key & 1u) != 0 && entry_count == 1) {
    while (*atom_name != 0 && *atom_name == *other) {
      ++atom_name;
      ++other;
    }
    return *atom_name == *other;
  }
  // _tcsicmp, ASCII folding only (the CRT is locale-aware).
  const auto fold = [](char16_t c) -> char16_t {
    return (c >= u'A' && c <= u'Z') ? static_cast<char16_t>(c + 32) : c;
  };
  while (fold(*atom_name) == fold(*other) && *atom_name != 0) {
    ++atom_name;
    ++other;
  }
  return fold(*atom_name) == fold(*other);
}

HashInsertStatus hash_insert(HashAtomTableModel* table, std::uint64_t key,
                             int list) {
  // Insert (0x180337CA0):
  //   if (collisions + used >= threshold) { Rehash(cap) or Grow(); }
  //   index = key % capacity;
  //   entry = &entries[index];
  //   while (entry->key > 1) {
  //     entry->key |= 1;
  //     step = (mask & (key >> 2)) + 1;
  //     index = (step + index) % capacity;
  //     entry = &entries[index];
  //   }
  //   if (entry->key & 1) { --collisions; key |= 1; }
  //   entry->key = key; entry->value = list; ++used;
  if (table->entries.empty()) return HashInsertStatus::NeedsGrow;
  if (table->collisions + table->used >= table->capacity_limit) {
    return HashInsertStatus::NeedsGrow;
  }
  const std::uint64_t capacity = table->entries.size();
  std::size_t index = key % capacity;
  HashTableEntryModel* entry = &table->entries[index];
  if (entry->key > 1) {
    const unsigned int step =
        static_cast<unsigned int>((table->mask & (key >> 2)) + 1);
    while (true) {
      entry->key |= 1u;
      index = (step + index) % capacity;
      entry = &table->entries[index];
      if (entry->key <= 1) break;
    }
  }
  if ((entry->key & 1u) != 0) {
    --table->collisions;
    key |= 1u;
  }
  entry->key = key;
  entry->list = list;
  ++table->used;
  return HashInsertStatus::Ok;
}

const HashTableEntryModel* find_entry_slow(const HashAtomTableModel& table,
                                           std::uint64_t key,
                                           std::uintptr_t name_key) {
  // FindEntrySlow (0x180337260):
  //   if (!key) return 0;
  //   index = key % capacity; entry = &entries[index];
  //   match(e) = e->key == key &&
  //              CompareIt(compare_ctx, name_key, e->value, false);
  //   if (match(entry)) return entry;
  //   if (entry->key & 1) {
  //     step = (mask & (key >> 2)) + 1;
  //     do { index = (step + index) % capacity; entry = &entries[index];
  //          if (match(entry)) return entry;
  //     } while (entry->key & 1);
  //   }
  //   return 0;
  if (key == 0) return nullptr;
  if (table.entries.empty()) return nullptr;
  const std::uint64_t capacity = table.entries.size();
  const auto entry_matches = [&table, key, name_key](
                                 const HashTableEntryModel& entry) {
    if (entry.key != key) return false;
    if (entry.list < 0 ||
        static_cast<std::size_t>(entry.list) >= table.lists.size()) {
      return false;
    }
    const AtomListEntryView& list = table.lists[entry.list];
    const char16_t* atom_name = list.atoms.empty() ? u"" : list.atoms[0];
    return compare_it(atom_name, name_key,
                      static_cast<int>(list.atoms.size()));
  };
  std::size_t index = key % capacity;
  const HashTableEntryModel* entry = &table.entries[index];
  if (entry_matches(*entry)) return entry;
  if ((entry->key & 1u) != 0) {
    const unsigned int step =
        static_cast<unsigned int>((table.mask & (key >> 2)) + 1);
    while (true) {
      index = (step + index) % capacity;
      entry = &table.entries[index];
      if (entry_matches(*entry)) return entry;
      if ((entry->key & 1u) == 0) return nullptr;
    }
  }
  return nullptr;
}

}  // namespace edgehtml
