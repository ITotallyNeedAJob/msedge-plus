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

namespace {

// The prime table used by Grow, extracted from edgehtml.dll (39 ascending
// primes starting at 37, followed by a zero word; identical copies exist per
// template instantiation).
constexpr unsigned int kAtomHashPrimes[] = {
    37u,        59u,        89u,        139u,       227u,       359u,
    577u,       929u,       1499u,      2423u,      3919u,      6337u,
    10253u,     16573u,     26821u,     43391u,     70207u,     113591u,
    183797u,    297377u,    481171u,    778541u,    1259701u,   2038217u,
    3297913u,   5336129u,   8633983u,   13970093u,  22604069u,  36574151u,
    59178199u,  95752333u,  154930511u, 250682837u, 405613333u, 656296153u,
    1061909479u, 1718205583u, 2780115059u,
};

}  // namespace

void hash_grow(HashAtomTableModel* table) {
  // Grow (0x180519E8C):
  //   prime = 37; p = table;
  //   if (capacity >= 37) do prime = *++p; while (*p <= capacity);
  //   extra = p > table ? 4 * p[-1] / 10 : 0;
  //   if (prime >= 0xFFFFFFF) RaiseFailFastException();
  //   else entries = HeapRealloc(entries, 16 * prime);
  //   this[+20] = extra; this[+0] = entries; this[+16] = 8 * prime / 10;
  //   v6 = 1; while (v6 < prime) v6 *= 2; this[+28] = (v6 >> 1) - 1;
  //   memset(&entries[16 * old], 0, 16 * (prime - old));
  //   if (old == 1) entries[0] = 0;
  //   Rehash(this, prime);
  const std::size_t old_capacity = table->entries.size();
  unsigned int prime = kAtomHashPrimes[0];
  std::size_t index = 0;
  for (std::size_t i = 0; i < std::size(kAtomHashPrimes); ++i) {
    if (kAtomHashPrimes[i] > old_capacity) {
      prime = kAtomHashPrimes[i];
      index = i;
      break;
    }
  }
  if (prime >= 0xFFFFFFFu) return;  // the DLL raises a fail-fast exception
  const unsigned int extra =
      index > 0 ? 4u * kAtomHashPrimes[index - 1] / 10u : 0u;
  table->entries.resize(prime);
  table->extra = extra;
  table->capacity_limit = 8u * prime / 10u;
  unsigned int power = 1;
  while (power < prime) power *= 2;
  table->mask = (power >> 1) - 1;
  if (old_capacity == 1) table->entries[0] = HashTableEntryModel{};
  hash_rehash(table, prime);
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

namespace {

// wcsncmp(text, other, count) == 0, stopping at a NUL like the CRT.
bool z_prefix_equal(const char16_t* a, const char16_t* b, unsigned int count) {
  for (unsigned int i = 0; i < count; ++i) {
    if (a[i] != b[i]) return false;
    if (a[i] == 0) return true;
  }
  return true;
}

// _tcsnicmp with ASCII folding.
bool z_prefix_ci_equal(const char16_t* a, const char16_t* b,
                       unsigned int count) {
  const auto fold = [](char16_t c) -> char16_t {
    return (c >= u'A' && c <= u'Z') ? static_cast<char16_t>(c + 32) : c;
  };
  for (unsigned int i = 0; i < count; ++i) {
    if (fold(a[i]) != fold(b[i])) return false;
    if (a[i] == 0) return true;
  }
  return true;
}

}  // namespace

int get_atom_from_name(AtomTableModel* table, const char16_t* name,
                       unsigned int length, int* position,
                       bool case_sensitive, bool store_hash_on_miss) {
  // GetAtomFromName (0x18036B450), array form (this->hash_table == 0):
  //   index = a5 ? 0 : max(*a4 + 1, 0);
  //   if (count >= 6) {
  //     hash = 4 * HashStringCiDetectW(name, length, 0); this[+32] = hash;
  //     for (i = index; i < count; ++i)
  //       if (entry[i].hash == hash &&
  //           (a5 ? !wcsncmp(name, entry[i].name, entry[i].len)
  //               : !_tcsnicmp(name, entry[i].name, entry[i].len))) goto found;
  //   } else if (index < count) {
  //     for (i = index; i < count; ++i)
  //       if (length == entry[i].len &&
  //           (a5 ? !wcsncmp(...) : !_tcsnicmp(...))) {
  //         this[+32] = entry[i].hash; goto found;
  //       }
  //   }
  //   if (index >= count) { if (count < 6 && a6) this[+32] = 4 * hash(...);
  //                        return 0x80020003; }
  // found: *a4 = index; return 0;
  const unsigned int count = table->count();
  int index = 0;
  if (!case_sensitive) {
    index = *position + 1;
    if (index < 0) index = 0;
  }
  if (count >= 6) {
    // The hash is computed and cached before the start index is checked.
    table->last_hash =
        4u * hash_string_ci_detect(u16string_view(name, length), 0);
  }
  for (unsigned int i = static_cast<unsigned int>(index); i < count; ++i) {
    const AtomEntryView& entry = table->entries[i];
    if (count >= 6) {
      if (entry.hash != table->last_hash) continue;
    } else if (entry.name_length != length) {
      continue;
    }
    const bool equal =
        case_sensitive
            ? z_prefix_equal(name, entry.name, entry.name_length)
            : z_prefix_ci_equal(name, entry.name, entry.name_length);
    if (!equal) continue;
    if (count < 6) table->last_hash = entry.hash;  // LABEL_88
    *position = static_cast<int>(i);
    return 0;
  }
  if (count < 6 && store_hash_on_miss) {
    table->last_hash =
        4u * hash_string_ci_detect(u16string_view(name, length), 0);
  }
  return static_cast<int>(0x80020003u);
}

void hash_rehash(HashAtomTableModel* table, unsigned int new_capacity) {
  // Rehash (0x1801DE1C0):
  //   old = capacity; collisions = 0; entries = block; capacity = a2;
  //   for (e in entries[0..old)) {
  //     if (e.key <= 1) { e.value = 0; e.key = 0; }
  //     else e.key = (e.key & ~3) | 2;
  //   }
  //   for (e in entries[0..old)) {
  //     while (e.key & 2) {
  //       key = e.key & ~2; e.key = key;
  //       index = key % capacity; step = (mask & (key >> 2)) + 1;
  //       while (1) {
  //         t = &entries[index];
  //         if (t == e) break;
  //         if (t->key == 0) { *t = *e; *e = 0; break; }
  //         if (t->key & 2) {
  //           tmp = *t; cur = *e;
  //           if (e->key & 1) tmp.key |= 1; else tmp.key &= ~1;
  //           if (t->key & 1) cur.key |= 1; else cur.key &= ~1;
  //           *e = tmp; *t = cur;
  //           continue;
  //         }
  //         t->key |= 1; index = (step + index) % capacity;
  //       }
  //     }
  //   }
  const unsigned int old_capacity =
      static_cast<unsigned int>(table->entries.size());
  table->collisions = 0;
  table->entries.resize(new_capacity);
  for (unsigned int i = 0; i < old_capacity; ++i) {
    HashTableEntryModel& entry = table->entries[i];
    if (entry.key <= 1) {
      entry.list = -1;
      entry.key = 0;
    } else {
      entry.key = (entry.key & ~3ull) | 2ull;
    }
  }
  for (unsigned int i = 0; i < old_capacity; ++i) {
    HashTableEntryModel* entry = &table->entries[i];
    while ((entry->key & 2u) != 0) {
      const std::uint64_t key = entry->key & ~2ull;
      entry->key = key;
      std::size_t index = key % new_capacity;
      const unsigned int step =
          static_cast<unsigned int>((table->mask & (key >> 2)) + 1);
      while (true) {
        HashTableEntryModel* target = &table->entries[index];
        if (target == entry) break;
        if (target->key == 0) {
          *target = *entry;
          *entry = HashTableEntryModel{};
          break;
        }
        if ((target->key & 2u) != 0) {
          HashTableEntryModel moved_to = *target;
          HashTableEntryModel moved_from = *entry;
          if ((entry->key & 1u) != 0) {
            moved_to.key |= 1u;
          } else {
            moved_to.key &= ~1ull;
          }
          if ((target->key & 1u) != 0) {
            moved_from.key |= 1u;
          } else {
            moved_from.key &= ~1ull;
          }
          *entry = moved_to;
          *target = moved_from;
          continue;  // re-check this entry
        }
        target->key |= 1u;
        index = (step + index) % new_capacity;
      }
    }
  }
}

void convert_to_hash(
    AtomTableModel* table, HashAtomTableModel* hash,
    const std::function<void(HashAtomTableModel&, const AtomEntryView&)>&
        add_name_by_s_atom) {
  // ConvertToHash (0x18053EA88):
  //   hash = new CHashAtomTable(); this->hash_table = hash;
  //   for (i = 0; i < this->count; ++i) {
  //     if (entry[i][+4] == 0) AssertionFailed();
  //     hash->AddNameBySAtom(&entry[i]);
  //   }
  //   CImplAry::DeleteAll(this);
  for (const AtomEntryView& entry : table->entries) {
    if (entry.hash == 0) return;  // the DLL abandons
    add_name_by_s_atom(*hash, entry);
  }
  table->entries.clear();
}

void atom_table_free(AtomTableModel* table) {
  // Free (0x1801529A4):
  //   if (this->hash_table) { CHashAtomTable::Free(hash); free(hash); null; }
  //   else FreeArray(this);
  // FreeArray (0x180152A04):
  //   for (i = 0; i < count; ++i) if (block[i]) HeapFree(block[i]);
  //   CImplAry::DeleteAll(this);
  table->entries.clear();
  table->names.clear();
  table->last_hash = 0;
}

void hash_atom_table_free(HashAtomTableModel* table) {
  // Free (0x18023C370): the list pointers stored in the hash entries are
  // destructed and freed, the atom array's entries are freed, the hash table
  // is reinitialized and the array cleared.
  table->entries.clear();
  table->lists.clear();
  table->used = 0;
  table->collisions = 0;
  table->capacity_limit = 0;
  table->mask = 0;
  table->extra = 0;
}

}  // namespace edgehtml
