// SPDX-License-Identifier: MIT
//
// Portable reconstruction of CAtomTable from edgehtml.dll
// 11.00.17763.9623. See docs/EVIDENCE.md for function addresses.
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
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

// The atom table's hash form: an open-addressed array of 16-byte entries
// {key at +0 (0 or 1 = empty, low bit = collision marker), value at +8}, the
// used count at +8, the collision count at +12, the growth threshold at +16,
// the capacity at +24 and the probe mask at +28. Each value points at an atom
// list whose first atom name is at +0 and whose count is at +12.
struct AtomListEntryView {
  std::vector<const char16_t*> atoms; // +0; its size is the count at +12
};
struct HashTableEntryModel {
  std::uint64_t key = 0; // +0
  int list = -1;        // +8, index into HashAtomTableModel::lists
};
struct HashAtomTableModel {
  std::vector<HashTableEntryModel> entries; // +0 (the capacity at +24)
  std::vector<AtomListEntryView> lists;
  unsigned int used = 0;           // +8
  unsigned int collisions = 0;     // +12
  unsigned int capacity_limit = 0; // +16
  unsigned int extra = 0;          // +20
  unsigned int mask = 0;           // +28
};

// Insert (0x180337CA0) result. The DLL grows or rehashes the table first;
// those are not ported yet.
enum class HashInsertStatus {
  Ok,
  NeedsGrow,
};

// CAtomTable::GetAtomFromName (0x18036B450), array form: the search starts at
// 0, or at `*position + 1` (clamped at 0) when `case_sensitive` is false. With
// six or more entries the cached hash (+32) is recomputed and entries are
// skipped by it; each candidate is compared with the query for at most the
// entry's name length (`wcsncmp`/`_tcsnicmp` - so a shorter entry name can
// match a longer query prefix). A match stores its index in `*position` and
// returns 0; otherwise 0x80020003 is returned and, below six entries with
// `store_hash_on_miss`, the hash is still cached. Returns 0x80020003 exactly
// like the DLL.
int get_atom_from_name(AtomTableModel* table, const char16_t* name,
                       unsigned int length, int* position,
                       bool case_sensitive, bool store_hash_on_miss);

// CHtPvPvBaseT::Insert (0x180337CA0): when collisions + used reaches the
// threshold the table must grow (NeedsGrow here); otherwise the key probes
// from key % capacity with step (mask & (key >> 2)) + 1, marking every occupied
// slot it passes with the low bit, and is stored in the first free slot. A slot
// that already carried the low bit gives it up (the collision count drops) and
// the key gains the bit.
HashInsertStatus hash_insert(HashAtomTableModel* table, std::uint64_t key,
                             int list);

// CAtomTable::Free / FreeArray (0x1801529A4 / 0x180152A04): the hash table
// (when present) is freed and released, otherwise every atom entry is freed;
// the array is then deleted. The model releases the entries and the names.
void atom_table_free(AtomTableModel* table);

// CHashAtomTable::Free (0x18023C370): every atom list referenced by the hash
// entries is freed, then every atom of the table's array, then the hash table
// and the array are cleared.
void hash_atom_table_free(HashAtomTableModel* table);

// CAtomTable::ConvertToHash (0x18053EA88): the hash table is created, then
// every array entry is added with CHashAtomTable::AddNameBySAtom - each entry
// must have a non-zero hash (the DLL asserts) - and finally the array is
// deleted. AddNameBySAtom is unported (one SAtom field it writes is not
// established), so it is a callback.
void convert_to_hash(
    AtomTableModel* table, HashAtomTableModel* hash,
    const std::function<void(HashAtomTableModel&, const AtomEntryView&)>&
        add_name_by_s_atom);

// CHtPvPvBaseT::Grow (0x180519E8C): picks the first prime above the capacity
// from the DLL's table (37, 59, 89, ... - extracted from the binary), sets +20
// to 40% of the previous prime (0 for 37), resizes the entry array to the
// prime, the threshold to 8/10 of it and the mask to the highest power of two
// below it minus one, zeroes the new slots (entry 0 too when the old capacity
// was 1) and rehashes. A prime of 0xFFFFFFF or more is where the DLL raises a
// fail-fast exception; the port returns unchanged.
void hash_grow(HashAtomTableModel* table);

// CHtPvPvBaseT::Rehash (the shared template; dumped from the CFormatCache
// instantiation at 0x1801DE1C0): the collisions are reset and the capacity
// becomes `new_capacity`. Every live entry is marked (key bits 2..) and the
// value dropped for empty slots, then each marked entry is moved to its new
// probe position - swapping with other marked entries (each keeps the other's
// low bit) and setting the low bit on the slots it passes. In place.
void hash_rehash(HashAtomTableModel* table, unsigned int new_capacity);

// FindEntrySlow (0x180337260): a zero key finds nothing; the entry at
// key % capacity is compared (key equality, then CompareIt with the entry's
// first atom name, `name_key` and the list count), and when it is marked the
// probe continues with the same step until a match or an unmarked slot. Null
// when nothing matches.
const HashTableEntryModel* find_entry_slow(const HashAtomTableModel& table,
                                           std::uint64_t key,
                                           std::uintptr_t name_key);

// CAtomTable::GetNameFromAtom (0x180437F40): the name of the atom at index
// `atom` (0 and the pointer in `out`), or 0x80020003 when it is out of range
// (`out` is then untouched). Only the array form is modeled; the DLL reads the
// same entry fields through its hash table.
int get_name_from_atom(const AtomTableModel& table, unsigned int atom,
                       const char16_t** out);

}  // namespace edgehtml
