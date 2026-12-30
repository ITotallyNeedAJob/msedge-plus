// SPDX-License-Identifier: MIT
//
// DOM node tree used by the reconstructed HTML tree constructor, selector
// matcher and layout engine. Node kinds, attributes and tree helpers follow
// the HTML DOM shape used by EdgeHTML's tree constructor (Document,
// DocumentType, Element, Text, Comment).
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "edgehtml/types.h"

namespace edgehtml {

enum class NodeType { Document, DocumentType, Element, Text, Comment };
enum class Namespace { HTML, SVG, MathML };

const char* node_type_name(NodeType type);

struct DomAttribute {
  u16string name;   // lowercased for HTML elements
  u16string value;
  bool has_prefix = false;  // attribute name contained ':'
  // Namespace of a foreign-content attribute (xlink:*, xml:*, xmlns*).
  u16string namespace_uri;
};

class Node;

// ---- Constraint validation ----
// The htmlInput enum from s_propdescCInputtype (0x181190AA0): the enum table
// at +0x48 (0x181165980) maps names to ids, and +0x18 holds the default 12
// (text). GetAAtype (0x1800842F4) returns 12 when the type attribute is absent.
constexpr int kInputTypeButton = 1;
constexpr int kInputTypeCheckbox = 2;
constexpr int kInputTypeFile = 3;
constexpr int kInputTypeHidden = 4;
constexpr int kInputTypeImage = 5;
constexpr int kInputTypePassword = 6;
constexpr int kInputTypeRadio = 7;
constexpr int kInputTypeReset = 8;
constexpr int kInputTypeSelectOne = 9;
constexpr int kInputTypeSelectMultiple = 10;
constexpr int kInputTypeSubmit = 11;
constexpr int kInputTypeText = 12;
constexpr int kInputTypeTextarea = 13;
constexpr int kInputTypeHtmlarea = 14;
constexpr int kInputTypeRange = 15;
constexpr int kInputTypeUrl = 16;
constexpr int kInputTypeEmail = 17;
constexpr int kInputTypeNumber = 18;
constexpr int kInputTypeTel = 19;
constexpr int kInputTypeSearch = 20;
constexpr int kInputTypeDate = 21;
constexpr int kInputTypeMonth = 22;
constexpr int kInputTypeWeek = 23;
constexpr int kInputTypeTime = 24;
constexpr int kInputTypeDatetimeLocal = 25;
constexpr int kInputTypeColor = 26;

// The enum id for a type name (0 when unknown); the attribute default is text.
int input_type_id(u16string_view type);
// CInput::GetSupportedValidationContraints (0x18026FB20): the capability
// mask for an enum id. Bits used by DoValidation: 0x1 required, 0x2 type
// constraint, 0x4 pattern, 0x200 too-short, 0x71 numeric constraint set.
int supported_validation_constraints(int type_id);

// Validity error bits as CSite::DoValidation (0x180086D18) accumulates them;
// the fast-DOM getters test the same bits (validity.tooLong -> 0x8,
// tooShort -> 0x200; §162/§163/§164).
constexpr int kValidityValueMissing = 0x1;
constexpr int kValidityTypeMismatch = 0x2;
constexpr int kValidityPatternMismatch = 0x4;
constexpr int kValidityTooLong = 0x8;
constexpr int kValidityRangeUnderflow = 0x10;
constexpr int kValidityRangeOverflow = 0x20;
constexpr int kValidityStepMismatch = 0x40;
constexpr int kValidityCustomError = 0x80;
constexpr int kValidityBadInput = 0x100;
constexpr int kValidityTooShort = 0x200;

// CSite::MatchValidOrInvalidSelector (0x1808C6090) computes these per
// candidate; IsValueValid (0x180086B20) treats any set flag as invalid.
// Implemented by validity_state() in lib/css_parser.cpp.
struct ValidityState {
  // Not a validity bit: a barred control (e.g. disabled) matches neither
  // :valid nor :invalid, while valid() is still true for it.
  bool barred = false;
  bool value_missing = false;
  bool type_mismatch = false;
  bool pattern_mismatch = false;
  bool too_long = false;  // never produced by this build (§164)
  bool too_short = false;
  bool range_underflow = false;
  bool range_overflow = false;
  bool step_mismatch = false;
  bool bad_input = false;
  bool custom_error = false;
  bool valid() const {
    return !(value_missing || type_mismatch || pattern_mismatch || too_long ||
             too_short || range_underflow || range_overflow ||
             step_mismatch || bad_input || custom_error);
  }
  // CSite::IsValueValid (0x180086B20): a barred control is valid; otherwise
  // the error WORD decides.
  bool is_value_valid() const { return barred || valid(); }
  // The EdgeHTML error WORD for the same state.
  int error_bits() const;
};

ValidityState validity_state(const Node& element);

// CSite::ValidateMaxLength (0x1808C65B0): true for the error code
// 0x80700001 when the length is negative or below the companion limit
// (`a2 < 0 || (a3 != -1 && a2 < a3)`). Its call sites pass an int converted
// from the script argument and another length property, so this validates
// the maxlength attribute rather than the tooLong validity bit (see
// docs/EVIDENCE.md §161).
bool max_length_attribute_error(int max_length, int companion_limit);

// CTemplatePrinter::DecimalWCHARToFixed (0x180B0276C): parses a decimal print
// dimension (leading spaces skipped, up to five fraction digits, unsigned
// 32-bit accumulation) into a fixed-point int with five fractional digits.
int decimal_wchar_to_fixed(u16string_view text);

// CTemplatePrinter margin getters (0x180B08150..0x180B08210): the margin is
// stored in thousandths and exposed as stored / 1000 (truncating integer
// division). A null out-parameter yields E_POINTER (0x80004003).
int print_margin_inches(int stored_thousandths);

// CTemplatePrinter margin setters (0x180B08B80 top, 0x180B08AF0 bottom,
// 0x180B08B20 left, 0x180B08B50 right): a negative margin is rejected with
// E_INVALIDARG (0x80070057) and `stored` is left untouched; otherwise the
// stored value is 1000 * inches. The DLL multiplies in 32 bits without an
// overflow check, so large values wrap (reproduced deliberately).
bool print_margin_thousandths(int inches, int* stored);

// CTemplatePrinter page extent getters (0x180B083F0 pageHeight, 0x180B08450
// pageWidth): the stored extent is exposed as stored / 10 (truncating integer
// division). A null out-parameter yields E_POINTER.
int print_page_extent(int stored);

// CTemplatePrinter::get_orientation (0x180B08370): "landscape" when the page
// width is greater than the page height, otherwise "portrait".
bool print_is_landscape(int page_width, int page_height);

// CTemplatePrinter::get_resolution (0x180B08490): the smaller of the two
// stored dwords (signed minimum). A null out-parameter yields E_POINTER.
int print_resolution(int first, int second);

// InputDateTimeState::ValidateNumericConstraints (0x1800D32CC): combines the
// range and step error bits for a date/time value (Windows FILETIME, 100 ns
// ticks): value < min -> 0x10, value > max -> 0x20, and when the allowed step
// is non-zero (step_base - value) % step != 0 -> 0x40. The two range tests are
// independent. C++ integer modulo truncates toward zero exactly like the
// DLL's idiv.
int datetime_numeric_error_bits(std::int64_t value, bool has_min,
                                std::int64_t min, bool has_max,
                                std::int64_t max, std::int64_t allowed_step,
                                std::int64_t step_base);

// The Windows DateTime epoch (1601-01-01) to Unix epoch offset in 100 ns
// ticks: 0x19DB1DED53E8000 = 116444736000000000, used as the default step base.
constexpr std::int64_t kDateTimeUnixEpochTicks = 116444736000000000;

// InputDateTimeState::_GetStepBase (0x180BE3884): the minimum when present,
// otherwise the current value when present, otherwise the Unix epoch. The
// DLL normalizes the result through a CSS value interface afterwards; that
// normalization is not reconstructed.
std::int64_t datetime_step_base(bool has_min, std::int64_t min, bool has_value,
                                std::int64_t value);

// CInput::IsValidNumber (0x1800D30E8): leading spaces are skipped, wcstod
// must consume a finite number starting at the first non-space, and in strict
// mode trailing spaces are allowed. `normalized` (optional) receives the
// number text trimmed of surrounding spaces when any were present.
bool is_valid_number(u16string_view text, bool strict, double* value,
                     u16string* normalized = nullptr);

// CInput::IsEmptyOrIsValidNumber (0x1800D30B0): empty text clears the
// normalized string and is accepted; otherwise it defers to is_valid_number
// without a value output.
bool is_empty_or_valid_number(u16string_view text, bool strict,
                              u16string* normalized);

// CInput::SanitizeEmailValue (0x1802DD94C): rewrites the text in place,
// collapsing runs of CSS whitespace into one space. Leading whitespace is
// dropped, and with `strip_comma` the whitespace before a comma is dropped and
// a comma resets the "seen" state. Returns the new length.
int sanitize_email_value(u16string* text, bool strip_comma);

// CInput::SanitizeEmailValue (0x1802DD94C): trims the value, keeps interior
// whitespace runs, and with `multiple` also drops whitespace next to commas.
void sanitize_email_value(u16string& value, bool multiple);

// CCharPreprocess::StripWhiteSpace (0x180BC66E4): trims IsCharSpaceW from
// both ends. IsCharSpaceW is imported from api-ms-win-core-shlwapi-legacy
// and is the CRT isspace set in the C locale: 0x09..0x0D and 0x20 (note the
// vertical tab, unlike HTML/CSS whitespace). Unlike the DLL it returns the
// trimmed string instead of copying into a caller buffer.
u16string strip_char_space_w(u16string_view text);

// One queued DOMAttrModified notification for the page-script bridge. The
// C++ DOM dispatches synchronously; scripts are drained from the root
// document's queue on the next binding call.
struct DomAttrMutation {
  Node* target = nullptr;
  u16string name;  // local name
  u16string namespace_uri;
  int attr_change = 0;
  u16string prev_value;
  u16string new_value;
};

// ---- Property descriptors ----
// Edge maps a node name to a PROPERTYDESC through a VTABLEDESC hash bag
// (GetPropDescAndDispIDFromNodeNameNS 0x1803DCEE0, FindPropDescForName
// 0x18034A320). The bag data is not extracted yet; this models the lookup.
struct PropertyDescriptor {
  u16string name;
  int dispid = 0;
  bool html_owner = true;  // VTABLEDESC_OWNERENUM 1
};

// HashStringCi (0x1803501C0): per code unit, (c & 0xDF) + rotate-right 7.
std::uint32_t hash_string_ci(u16string_view text, std::uint32_t seed = 0);

// HashStringCiDetectW (0x180420FD8): while every unit is ASCII the same fold
// is applied; the first unit at or above 0x80 restarts with HashStringCiW on
// the whole text and the original seed (modeled by the ported
// hash_string_ci). A zero result becomes 1.
std::uint32_t hash_string_ci_detect(u16string_view text,
                                    std::uint32_t seed = 0);

// The name used for the lookup: GetPropDescAndDispIDFromNodeNameNS splits a
// qualified name at the first ':' and looks up the part after it.
u16string property_lookup_name(u16string_view node_name);

// Internal DISPIDs share the 0x80010000 prefix (CBase::GetInternalNextDispID
// 0x1807F685C checks `(dispid & 0xFFFF0000) == 0x80010000`). The identifier
// table (CMarkup::AddElementToIdentifierTableByDispid 0x1805425B8) maps
// 0x80010000 to the element name and 0x800103EA to its id; every other
// internal DISPID is a unique name.
constexpr int kNameDispId = static_cast<int>(0x80010000u);
constexpr int kIdDispId = static_cast<int>(0x800103EAu);
bool is_internal_dispid(int dispid);

// CMarkup::IsTemporaryDISPID (0x18033A0F8): a range/bit-mask test over the
// internal 0x8001xxxx DISPID space (plus a few fixed values).
bool is_temporary_dispid(int dispid);

// CDocument::get_compatMode (0x180573FA0): E_POINTER for a null output;
// otherwise the s_enumdeschtmlCompatMode text - "BackCompat" in quirks mode
// and "CSS1Compat" in standards mode (index = markup+1088 == 0).
int get_compat_mode(const Node& document, u16string* out);

// CInput::IsTextAndNotHiddenInternal (0x1800897D0): an input type at most 0x14
// whose bit is set in the mask 0x1F1040.
bool is_text_and_not_hidden_internal(unsigned int input_type);

// CInput::IsDateTimeControl (0x180089410): the type bits (+364) masked with
// 0x1F0 lie in [0x150, 0x190].
bool is_date_time_control(unsigned int type_flags);

// CInput::IsReadOnlyEligible (0x180087554): a text (not hidden) type, from
// bits 4-8 of +364, or a date/time control.
bool is_read_only_eligible(unsigned int type_flags);

// The Tree::ElementNode fields these quirks helpers read: the flags dword at
// +84, the two node pointers at +40/+48, the tag id (a signed word) at +122,
// and the markup's quirks byte at +1088 (carried on the node).
struct ElementNodeView {
  std::uint32_t flags84 = 0;                 // +84
  const ElementNodeView* field40 = nullptr;  // +40
  const ElementNodeView* field48 = nullptr;  // +48
  const ElementNodeView* field64 = nullptr;  // +64, next sibling
  const ElementNodeView* field56 = nullptr;  // +56 (observed: read from the +144 child on backward moves)
  const ElementNodeView* field144 = nullptr; // +144, first child
  std::uint32_t tag_dword120 = 0;            // +120 (the tag id in its high word)
  std::uint16_t word124 = 0;                 // +124, a format index
  std::uint16_t word126 = 0;                 // +126, a format index
  std::uint16_t word130 = 0;                 // +130, a format index
  bool quirks_mode = false;                  // the markup byte at +1088
  std::uint32_t field_364 = 0;               // +364
  std::uint32_t field_80 = 0;                // +80 (the sibling order index)
  const std::uint32_t* field_104 = nullptr;  // +104 (a pointer to the length)
  std::uint32_t field_156 = 0;               // +156
  std::uint32_t field_216 = 0;               // +0xD8
  const ElementNodeView* field_328 = nullptr; // +0x148
  std::uint32_t field_172 = 0;               // +172
  std::uint8_t field_284 = 0;                // +284
  std::uint32_t field_340 = 0;               // +340
  std::uint32_t field_464 = 0;               // +464
  std::uint8_t field_368 = 0;                // +368
};

// The prologue several tree functions share: when the +84 flags are not
// 0x4000001 and the +48 pointer exists, the node at +40 is used; otherwise the
// node itself. A null +40 falls back to the node.
const ElementNodeView& effective_element_node(const ElementNodeView& node);

// Tree::ANode::Parent (0x1803A4C30, also reached through TreeReader::GetParent
// 0x180585378): null when (+84 & 0x4000001) is 0x4000001, otherwise the
// pointer at +48.
const ElementNodeView* parent(const ElementNodeView& node);

// Tree::ElementNode::GetRootFontHeightInTwips (0x180158A60), the early
// defaults: 240 when the effective node lacks +84 bit 2 or has no markup at
// +40; otherwise the tree walk continues (nullopt).
std::optional<int> root_font_height_early(const ElementNodeView& node);

// The element table's low flag bit (0x181167680, 56-byte records), read from
// the DLL: the tags 0, 29, 35, 91, 237 and 239-246 are marked. The walk asserts
// the flag for tags 35, 91 and 237.
bool element_table_flag(int tag);

// GetRootFontHeightInTwips' element walk (0x180158A60): from the root node's
// first child, advance in preorder while +84 bit 1 is clear, then by siblings
// while +84 bit 0 is clear, then past special tags (advancing to siblings with
// +84 bit 0) until a non-special tag. The root is returned when the walk runs
// out.
const ElementNodeView* find_root_font_element(const ElementNodeView* root_node);

// Tree::ElementNode::IsQuirksBodyElement (0x180450150): the tag id's high
// word is 0x12 and the markup is in quirks mode.
bool is_quirks_body_element(const ElementNodeView& node);

// Tree::ElementNode::AreAllFormatsValid (0x180459BE0): the +120 flags have
// 0x2000, 0x1000 and 0x4000 set and the words at +126, +124 and +130 are all
// non-zero.
bool are_all_formats_valid(const ElementNodeView& node);

// The CCharFormat cache GetCharFormatDirect reads: the count at +64 and the
// block-pointer array at +56 (each block holds 128 entries of 24 bytes, the
// entry's first qword being the CCharFormat pointer).
struct CharFormatCacheView {
  std::uint32_t count = 0;              // +64
  const void* const* blocks = nullptr;  // +56
};

// GetCharFormatDirect (0x180377670), the index: +126 when +120 bit 0x2000 is
// set and the word is non-zero; otherwise the formats must be computed first
// (ComputeFormatsHelper then GetICF, not modeled).
std::optional<std::uint16_t> char_format_index(const ElementNodeView& node);

// GetCharFormatDirect's cache lookup: the block at index / 128, the entry at
// 24 * (index % 128), dereferenced as the format pointer. An out-of-range
// index is null (the DLL debug-breaks).
const void* char_format_at(const CharFormatCacheView& cache, int index);

// Tree::TreeReader::GetNextPreorderNode (0x1803C0ED0): the next node in
// preorder within `root`'s subtree - the first child when the node's +84 bit 0
// is set and it has one, otherwise the next sibling, climbing parents
// (+48, null when the flags are 0x4000001) until one has a sibling; null at
// the end.
const ElementNodeView* get_next_preorder_node(const ElementNodeView* root,
                                              const ElementNodeView* node);

// Tree::ANode::Parent as the tree code inlines it: null when the node's flags
// are 0x4000001 (or the node is null), otherwise the +48 pointer.
const ElementNodeView* element_node_parent(const ElementNodeView* node);

// Dom::TreeReader::GetNextSibling (0x18045B810): the next node after `node`
// that is not inside a subtree whose +84 bit 1 is set - the next sibling, or
// the sibling of an ancestor, skipping flagged subtrees in preorder.
const ElementNodeView* get_next_sibling(const ElementNodeView* node);

// Tree::ElementNode::IsQuirksZeroTopBottomChildMargins (0x1804536F0): the
// effective node (itself or the +48 pointer) has flag +84 bit 2 and, through
// +40, a quirks markup, and its tag is 18, 112 or 115 (with tag < 19 or
// >= 112).
bool is_quirks_zero_top_bottom_child_margins(const ElementNodeView& node);

// The VTABLEDESC words VTableDescToString reads: the qword array at +0 and the
// flags dword at +12.
struct VTableDescView {
  const void* const* data = nullptr;  // +0
  std::uint32_t flags = 0;            // +12
  const VTableDescView* next = nullptr;  // +16, the version chain
  std::uint32_t hash = 0;             // +24, the name hash
};

// VTableDescToString (0x18034A580): with flags bit 28 the array is indirected
// once; flags bit 27 prefers the third entry then the second, bit 26 the
// second then the third; otherwise the result is null.
const char16_t* vtable_desc_to_string(const VTableDescView& desc);

// VTABLEDESC::SlowGetPropDesc (0x18034A740): the descriptor entry for an owner
// (0 or 1). Without the indirect flag it is the first entry, only when the
// owner's bit (27 for 0, 26 for 1) is set; with the indirect flag (bit 28) the
// first entry points to an array whose first (owner 0) or second (owner 1)
// entry is returned. Other owners give null.
const void* slow_get_prop_desc(const VTableDescView& desc, int owner);

// VTABLEDESC::FastGetPropDesc (0x1804DF9D8): the first entry, unless flags bit
// 28 is set, in which case that entry points to an array whose first (owner 0)
// or second (owner 1) entry is returned.
const void* fast_get_prop_desc(const VTableDescView& desc, int owner);

// _wcsnzequal (0x18034A6E0): the candidate is exactly `count` code units long
// and equals the first `count` of `text`. _7csnziequal (0x18034B2A0) also
// folds ASCII letter case.
bool names_equal_exact(std::u16string_view text, std::u16string_view candidate);
bool names_equal_ci(std::u16string_view text, std::u16string_view candidate);

// CSVGHelpers::GetInternalStorageDispidForTransformPropertyDesc
// (0x180152D00): compares the descriptor address against three singletons and
// returns 0x80011537 for s_propdescCSVGMixinPropertiestransform, 0x41D for
// s_propdescCSVGGradientElementgradientTransform, 0x41F for
// s_propdescCSVGPatternElementpatternTransform, or -1. The port matches the
// descriptor's name instead of its address (they are singletons).
int get_internal_storage_dispid_for_transform_property_desc(
    std::u16string_view name);

// WebGL objects: only the fields this check reads.
struct WebGLProgramView {
  int field_30 = 0;  // +0x30
  int field_58 = 0;  // +0x58
};
struct WebGLUniformLocationView {
  int field_58 = 0;  // +0x58
  int field_5c = 0;  // +0x5C
};
struct WebGLRenderingContextView {
  const WebGLProgramView* current_program = nullptr;  // +0x1A0
};

// CWebGLRenderingContextBase::IsUniformInCurrentProgram (0x1800E45F0): the
// error code for a uniform location - 0 when the current program exists and
// both location fields match it, 0x80046027 without a program, 0x8004602B on a
// mismatch.
int is_uniform_in_current_program(const WebGLRenderingContextView& context,
                                  const WebGLUniformLocationView& location);

// CAssocArrayVTable: the bucket array at +0, the bucket count at +10 and the
// probe mask at +12.
struct AssocArrayVTableModel {
  const VTableDescView* const* entries = nullptr;  // +0
  std::uint16_t bucket_count = 0;                  // +10
  std::uint16_t mask = 0;                          // +12
};

// CAssocArrayVTable::AssocFromString (0x18034E218) / AssocFromStringCi
// (0x18034A790): probes `hash % bucket_count` with step `(hash & mask) + 1`
// until an empty bucket, comparing each entry's hash (+24) and name.
const VTableDescView* assoc_from_string(const AssocArrayVTableModel& table,
                                        std::u16string_view text,
                                        unsigned hash, bool case_insensitive);

// CPtrBagVTableAggregate::GetCs (0x18034E170): walks the null-terminated table
// array, looking each text up case-sensitively, and keeps the first table
// entry that has a property descriptor for `owner` and maps to OM version
// `version`; on success `out_index` is its array index.
const VTableDescView* get_cs(const AssocArrayVTableModel* const* aggregate,
                             std::u16string_view text, unsigned hash,
                             int owner, int version, unsigned* out_index);

// CBase::FindPropDescForName (0x18034A320), the no-hash search: for each
// table in the null-terminated aggregate, probe case-insensitively with the
// name's HashStringCi value, require an owner-1 property descriptor and map it
// to OM version 1; the first mapped descriptor wins. The CBase-dependent
// parts (the class descriptor and the final property check) are not modeled.
const VTableDescView* find_prop_desc_in_aggregate_ci(
    const AssocArrayVTableModel* const* aggregate, std::u16string_view name);

// CPtrBagVTable::VTableDescToOMVersionedDesc (0x18034A530): follows the +16
// chain to the descriptor whose version field ((flags >> 20) & 0x3F) equals
// `version` (0 is treated as 1), returning the last one not above it.
const VTableDescView* vtable_desc_to_om_versioned_desc(
    const VTableDescView* desc, int version);

// CPtrBagVTable entry: the descriptor pointer stored in the bag's array and
// the packed counts dword the DLL reads at descriptor+8 (low 12 bits for
// owner 1, the next bits for owner 0).
struct PtrBagEntryView {
  const void* descriptor = nullptr;
  std::uint32_t counts = 0;
};

// CPtrBagVTable: the entry-pointer array at +0 and the initial entry indices
// at +14 (owner 0) and +16 (owner 1).
struct PtrBagVTableModel {
  const PtrBagEntryView* const* entries = nullptr;  // +0
  std::uint16_t owner0_start = 0;                   // +14
  std::uint16_t owner1_start = 0;                   // +16
};

// CPtrBagVTable::CIterator: the bag at +0, the entry index at +8, the owner at
// +12.
struct PtrBagIterator {
  const PtrBagVTableModel* bag = nullptr;  // +0
  std::uint16_t index = 0;                 // +8
  int owner = 0;                          // +12
};

// CPtrBagVTableAggregate::CIterator: the bag array at +0, the inner iterator
// at +8, the bag index at +24, the owner at +28.
struct PtrBagAggregateIterator {
  const PtrBagVTableModel* const* aggregate = nullptr;  // +0
  PtrBagIterator inner;                                 // +8
  std::uint16_t aggregate_index = 0;                     // +24
  int owner = 0;                                        // +28
};

// CPtrBagVTable::CIterator::Start (0x1804DFA84): stores the bag when given,
// the owner, and the owner's initial index (+14 or +16).
void ptr_bag_iterator_start(PtrBagIterator* it, int owner,
                            const PtrBagVTableModel* bag);
// CPtrBagVTable::CIterator::Next (0x1804DF958): advances the entry index from
// the current entry's packed counts (owner 0: >> 12, owner 1: low 12 bits),
// masked to 12 bits.
void ptr_bag_iterator_next(PtrBagIterator* it);
// CPtrBagVTableAggregate::CIterator::Item (0x1801FDE7C): the current entry's
// descriptor, or null when the aggregate slot is empty.
const void* ptr_bag_aggregate_iterator_item(const PtrBagAggregateIterator& it);
// CPtrBagVTableAggregate::CIterator::Next (0x1804DF8FC): advances the inner
// iterator and, while its index is the 4095 end sentinel, moves to the next
// non-null bag and starts the inner iterator over it.
void ptr_bag_aggregate_iterator_next(PtrBagAggregateIterator* it);

enum class IdentifierKind { Id, Name, Unique };
IdentifierKind identifier_kind_for_dispid(int dispid);

// Result of GetPropDescAndDispIDFromNodeNameNS (0x1803DCEE0).
struct DomPropertyLookup {
  const PropertyDescriptor* descriptor = nullptr;
  int dispid = 0;
  // True when the DISPID came from the expando allocator rather than a
  // descriptor. A descriptor discarded because the name had a prefix (or an
  // explicit namespace was passed) keeps its DISPID but is not reported.
  bool expando = false;
};

// Case-sensitive lookup uses the node-name comparison mode of the element
// (EnsureCaseSensitiveForAttributesChecked); case-insensitive is the default.
class PropertyDescriptorTable {
 public:
  void add(PropertyDescriptor descriptor) {
    entries_.push_back(std::move(descriptor));
  }
  const PropertyDescriptor* find(u16string_view name,
                                 bool case_sensitive = false) const;
  std::size_t size() const { return entries_.size(); }

 private:
  std::vector<PropertyDescriptor> entries_;
};

// The HTML-owned OMVersion-1 interface descriptors of the text input class
// (CInput::s_classdescText), extracted from edgehtml.i64. Both plain interface
// DISPIDs (2000..2044) and the 0x8001xxxx interface group are included, plus
// the owner-0 entries resolved in §121 (status, select, createTextRange,
// defaultChecked, complete).
const PropertyDescriptorTable& html_input_text_property_table();

// The HTML-owned interface descriptors of the textarea class
// (CTextArea::s_classdesc): the IHTMLTextAreaElement block 7001..7006 plus
// the shared input/form entries 2000, 2001, 2003, 2034 and 2044.
const PropertyDescriptorTable& html_textarea_property_table();

// The HTML-owned interface descriptors shared by the three button class
// descriptors (CButton::s_classdescTagButton/-ButtonSubmit/-ButtonReset):
// type 2000, the form-override entries 2036..2040 and status/createTextRange
// (8001/8002, owner-0 path).
const PropertyDescriptorTable& html_button_property_table();

// The HTML-owned OMVersion-1 interface descriptors of the anchor class
// (CAnchorElement::s_classdesc): the IHTMLAnchorElement block 1003..1032.
// `href` resolves to DISPID 0 in the table.
const PropertyDescriptorTable& html_anchor_property_table();

// The HTML-owned OMVersion-1 interface descriptors of the image class
// (CImgElement::s_classdesc): the IHTMLImgElement block (1002..1013,
// 1157..1162 including the msPlayTo aliases, 2002..2019 plus 2010..2017).
const PropertyDescriptorTable& html_image_property_table();

// The HTML-owned OMVersion-1 interface descriptors of the link class
// (CLinkElement::s_classdesc): the IHTMLLinkElement block (1005..1022).
const PropertyDescriptorTable& html_link_property_table();

// The HTML-owned OMVersion-1 interface descriptors of the form class
// (CFormElement::s_classdesc): the IHTMLFormElement block.
const PropertyDescriptorTable& html_form_property_table();

// The HTML-owned OMVersion-1 interface descriptors of the option class
// (COptionElement::s_classdesc): selected, value, label, defaultSelected,
// text, index and form.
const PropertyDescriptorTable& html_option_property_table();

// The HTML-owned OMVersion-1 interface descriptors of the script class
// (CScriptElement::s_classdesc): the IHTMLScriptElement block.
const PropertyDescriptorTable& html_script_property_table();

// The HTML-owned OMVersion-1 interface descriptors of the table class
// (CTable::s_classdesc): the IHTMLTable block.
const PropertyDescriptorTable& html_table_property_table();

// The interface descriptors of the HTML5 attribute-selector class
// (CHTML5AttributeSelectorCI::s_classdesc): the contiguous 1001..1046 block of
// known HTML attribute names.
const PropertyDescriptorTable& html5_attribute_selector_property_table();

// The HTML-owned OMVersion-1 interface descriptors of the select class
// (CSelectElement::s_classdesc). These are owner-0 VTABLEDESC entries
// (VTABLEDESC::SlowGetPropDesc 0x18034A740, owner enum 0).
const PropertyDescriptorTable& html_select_property_table();

// The interface descriptors of the document class (CDocument::s_classdesc):
// the 87 positive IHTMLDocument members, 1001..1141.
const PropertyDescriptorTable& html_document_property_table();

// The interface descriptors of the SVG root class
// (CSVGSVGElement::s_classdesc): the SVGSVGElement members 1001..1092.
const PropertyDescriptorTable& svg_svg_element_property_table();

// The interface descriptors of the SVG path class
// (CSVGPathElement::s_classdesc): shared SVG element members plus the
// 1051..1078 path and path-segment API.
const PropertyDescriptorTable& svg_path_property_table();

// The interface descriptors of the SVG text class
// (CSVGTextElement::s_classdesc): shared SVG element members plus the
// text positioning members.
const PropertyDescriptorTable& svg_text_property_table();

// The interface descriptors of the media element classes. CVideoElement has
// the video-specific poster/videoWidth/videoHeight members; CAudioElement is
// the same interface without them.
const PropertyDescriptorTable& media_video_property_table();
const PropertyDescriptorTable& media_audio_property_table();

// The interface descriptors of the legacy TextRange class
// (CAutoRange::s_classdesc): the IHTMLTxtRange members.
const PropertyDescriptorTable& text_range_property_table();

// The interface descriptors of the DOM Range class
// (CDomRange::s_classdesc): the DOM Level 2 Range members.
const PropertyDescriptorTable& dom_range_property_table();

// The interface descriptors of the printing helper classes.
// CPrintManagerTemplatePrinter is a superset of CTemplatePrinter.
const PropertyDescriptorTable& print_manager_property_table();
const PropertyDescriptorTable& template_printer_property_table();

// The interface descriptors of further SVG element classes:
// CSVGTSpanElement, CSVGTextPathElement, CSVGRectElement and
// CSVGLineElement.
const PropertyDescriptorTable& svg_tspan_property_table();
const PropertyDescriptorTable& svg_text_path_property_table();
const PropertyDescriptorTable& svg_rect_property_table();
const PropertyDescriptorTable& svg_line_property_table();

// CSVGFEConvolveMatrixElement, CSVGTextContentElement, CSVGImageElement and
// CSVGPatternElement.
const PropertyDescriptorTable& svg_fe_convolve_matrix_property_table();
const PropertyDescriptorTable& svg_text_content_property_table();
const PropertyDescriptorTable& svg_image_property_table();
const PropertyDescriptorTable& svg_pattern_property_table();

// DOM event classes sharing the Event block: CSVGZoomEvent, CDOMTextEvent,
// CDOMCompositionEvent, CDOMMutationEvent, CDOMStorageEvent, CDOMFocusEvent
// and CDOMMSManipulationEvent.
const PropertyDescriptorTable& svg_zoom_event_property_table();
const PropertyDescriptorTable& dom_text_event_property_table();
const PropertyDescriptorTable& dom_composition_event_property_table();
const PropertyDescriptorTable& dom_mutation_event_property_table();
const PropertyDescriptorTable& dom_storage_event_property_table();
const PropertyDescriptorTable& dom_focus_event_property_table();
const PropertyDescriptorTable& dom_ms_manipulation_event_property_table();

// CSVGUseElement, CMSPerformanceTiming, CSVGAElement, CAttribute,
// CSVGClipPathElement and CSVGMarkerElement.
const PropertyDescriptorTable& svg_use_property_table();
const PropertyDescriptorTable& ms_performance_timing_property_table();
const PropertyDescriptorTable& svg_a_property_table();
const PropertyDescriptorTable& attribute_property_table();
const PropertyDescriptorTable& svg_clip_path_property_table();
const PropertyDescriptorTable& svg_marker_property_table();

// CSVGDefsElement, CSVGEllipseElement, CSVGForeignObjectElement,
// CSVGGElement, CSVGSwitchElement, CSVGCircleElement, CSVGFilterElement and
// CSVGMaskElement.
const PropertyDescriptorTable& svg_defs_property_table();
const PropertyDescriptorTable& svg_ellipse_property_table();
const PropertyDescriptorTable& svg_foreign_object_property_table();
const PropertyDescriptorTable& svg_g_property_table();
const PropertyDescriptorTable& svg_switch_property_table();
const PropertyDescriptorTable& svg_circle_property_table();
const PropertyDescriptorTable& svg_filter_property_table();
const PropertyDescriptorTable& svg_mask_property_table();

// CSVGLinearGradientElement, CSVGRadialGradientElement, CSVGMatrix,
// CSVGFEBlendElement, CSVGFEColorMatrixElement, CSVGFEImageElement,
// CSVGFEOffsetElement and CSVGFESpotLightElement.
const PropertyDescriptorTable& svg_linear_gradient_property_table();
const PropertyDescriptorTable& svg_radial_gradient_property_table();
const PropertyDescriptorTable& svg_matrix_property_table();
const PropertyDescriptorTable& svg_fe_blend_property_table();
const PropertyDescriptorTable& svg_fe_color_matrix_property_table();
const PropertyDescriptorTable& svg_fe_image_property_table();
const PropertyDescriptorTable& svg_fe_offset_property_table();
const PropertyDescriptorTable& svg_fe_spot_light_property_table();

// CSVGElement, CSVGStyleElement, CSVGSymbolElement, CSVGViewElement,
// CSVGGradientElement, CSVGTitleElement, CSVGScriptElement and
// CSVGDescElement.
const PropertyDescriptorTable& svg_element_property_table();
const PropertyDescriptorTable& svg_style_element_property_table();
const PropertyDescriptorTable& svg_symbol_element_property_table();
const PropertyDescriptorTable& svg_view_element_property_table();
const PropertyDescriptorTable& svg_gradient_element_property_table();
const PropertyDescriptorTable& svg_title_element_property_table();
const PropertyDescriptorTable& svg_script_element_property_table();
const PropertyDescriptorTable& svg_desc_element_property_table();

// CSVGFECompositeElement, CSVGFESpecularLightingElement,
// CSVGFETurbulenceElement, CSVGFEDiffuseLightingElement,
// CSVGFEDisplacementMapElement, CSVGFEMorphologyElement,
// CSVGFEGaussianBlurElement and CSVGFEComponentTransferElement.
const PropertyDescriptorTable& svg_fe_composite_property_table();
const PropertyDescriptorTable& svg_fe_specular_lighting_property_table();
const PropertyDescriptorTable& svg_fe_turbulence_property_table();
const PropertyDescriptorTable& svg_fe_diffuse_lighting_property_table();
const PropertyDescriptorTable& svg_fe_displacement_map_property_table();
const PropertyDescriptorTable& svg_fe_morphology_property_table();
const PropertyDescriptorTable& svg_fe_gaussian_blur_property_table();
const PropertyDescriptorTable& svg_fe_component_transfer_property_table();

// SVG list and path-segment classes: CSVGNumberList, CSVGPointList,
// CSVGLengthList, CSVGStringList, CSVGPathSegList, CSVGPathSegArcAbs,
// CSVGPathSegArcRel and CSVGElementInstance.
const PropertyDescriptorTable& svg_number_list_property_table();
const PropertyDescriptorTable& svg_point_list_property_table();
const PropertyDescriptorTable& svg_length_list_property_table();
const PropertyDescriptorTable& svg_string_list_property_table();
const PropertyDescriptorTable& svg_path_seg_list_property_table();
const PropertyDescriptorTable& svg_path_seg_arc_abs_property_table();
const PropertyDescriptorTable& svg_path_seg_arc_rel_property_table();
const PropertyDescriptorTable& svg_element_instance_property_table();

// COmNavigator and further SVG path-segment classes.
const PropertyDescriptorTable& navigator_property_table();
const PropertyDescriptorTable& svg_path_seg_curveto_cubic_abs_property_table();
const PropertyDescriptorTable& svg_path_seg_curveto_cubic_rel_property_table();
const PropertyDescriptorTable& svg_path_seg_curveto_quadratic_abs_property_table();
const PropertyDescriptorTable& svg_path_seg_curveto_quadratic_rel_property_table();
const PropertyDescriptorTable& svg_path_seg_lineto_abs_property_table();
const PropertyDescriptorTable& svg_path_seg_lineto_rel_property_table();
const PropertyDescriptorTable& svg_path_seg_moveto_abs_property_table();

// COptionsHolder, CStyleSheet, CHTMLSelection, CAreaElement, CHTMLDlg,
// CScreen, COmLocation and CMarquee.
const PropertyDescriptorTable& options_holder_property_table();
const PropertyDescriptorTable& stylesheet_property_table();
const PropertyDescriptorTable& html_selection_property_table();
const PropertyDescriptorTable& area_element_property_table();
const PropertyDescriptorTable& html_dialog_property_table();
const PropertyDescriptorTable& screen_property_table();
const PropertyDescriptorTable& location_property_table();
const PropertyDescriptorTable& marquee_property_table();

// CTableCell, TextNode, CCommentElement, COpsProfile, CTableRow, CStorage,
// CRulesAppliedCollection and CTraversalNodeIterator.
const PropertyDescriptorTable& table_cell_property_table();
const PropertyDescriptorTable& text_node_property_table();
const PropertyDescriptorTable& comment_element_property_table();
const PropertyDescriptorTable& ops_profile_property_table();
const PropertyDescriptorTable& table_row_property_table();
const PropertyDescriptorTable& storage_property_table();
const PropertyDescriptorTable& rules_applied_collection_property_table();
const PropertyDescriptorTable& traversal_node_iterator_property_table();

// CDataTransfer, CElementCollection, CTrackElement, COMRect, COmHistory,
// CParamElement, CSpanElement and CStyleElement.
const PropertyDescriptorTable& data_transfer_property_table();
const PropertyDescriptorTable& element_collection_property_table();
const PropertyDescriptorTable& track_element_property_table();
const PropertyDescriptorTable& om_rect_property_table();
const PropertyDescriptorTable& om_history_property_table();
const PropertyDescriptorTable& param_element_property_table();
const PropertyDescriptorTable& span_element_property_table();
const PropertyDescriptorTable& style_element_property_table();

// CBodyElement, CMetaElement, CDocumentType, CFrameSetSite, CSourceElement,
// CTableSection, CSelectionObject and CRulesApplied.
const PropertyDescriptorTable& body_element_property_table();
const PropertyDescriptorTable& meta_element_property_table();
const PropertyDescriptorTable& document_type_property_table();
const PropertyDescriptorTable& frame_set_site_property_table();
const PropertyDescriptorTable& source_element_property_table();
const PropertyDescriptorTable& table_section_property_table();
const PropertyDescriptorTable& selection_object_property_table();
const PropertyDescriptorTable& rules_applied_property_table();

// CHTMLPopup, CHTMLStyleSheetRulesAppliedCollection, CWebGeolocation,
// CTimeRanges, CMSPerformance, CMSPerformanceNavigation, CLabelElement and
// CTableCol.
const PropertyDescriptorTable& html_popup_property_table();
const PropertyDescriptorTable& html_stylesheet_rules_applied_collection_property_table();
const PropertyDescriptorTable& web_geolocation_property_table();
const PropertyDescriptorTable& time_ranges_property_table();
const PropertyDescriptorTable& ms_performance_property_table();
const PropertyDescriptorTable& ms_performance_navigation_property_table();
const PropertyDescriptorTable& label_element_property_table();
const PropertyDescriptorTable& table_col_property_table();

// CBaseElement, CGenericElement, CBlockElement, CHeaderElement, COListElement,
// CParaElement, CPhraseElement and CProcessingInstruction.
const PropertyDescriptorTable& base_element_property_table();
const PropertyDescriptorTable& generic_element_property_table();
const PropertyDescriptorTable& block_element_property_table();
const PropertyDescriptorTable& header_element_property_table();
const PropertyDescriptorTable& o_list_element_property_table();
const PropertyDescriptorTable& para_element_property_table();
const PropertyDescriptorTable& phrase_element_property_table();
const PropertyDescriptorTable& processing_instruction_property_table();

// CDOMProgressEvent, CSVGPolylineElement, CSVGPolygonElement, CDOMUIEvent,
// CDOMMSTransitionEvent, CDOMMSAnimationEvent, CDOMSiteModeEvent and
// CDOMCustomEvent.
const PropertyDescriptorTable& dom_progress_event_property_table();
const PropertyDescriptorTable& svg_polyline_property_table();
const PropertyDescriptorTable& svg_polygon_property_table();
const PropertyDescriptorTable& dom_ui_event_property_table();
const PropertyDescriptorTable& dom_ms_transition_event_property_table();
const PropertyDescriptorTable& dom_ms_animation_event_property_table();
const PropertyDescriptorTable& dom_site_mode_event_property_table();
const PropertyDescriptorTable& dom_custom_event_property_table();

// CDOMCloseEvent, CDOMBeforeUnloadEvent, CDOMEvent, CTraversalTreeWalker and
// the four CSVGFEFunc*Element classes.
const PropertyDescriptorTable& dom_close_event_property_table();
const PropertyDescriptorTable& dom_before_unload_event_property_table();
const PropertyDescriptorTable& dom_event_property_table();
const PropertyDescriptorTable& traversal_tree_walker_property_table();
const PropertyDescriptorTable& svg_fe_func_r_property_table();
const PropertyDescriptorTable& svg_fe_func_g_property_table();
const PropertyDescriptorTable& svg_fe_func_b_property_table();
const PropertyDescriptorTable& svg_fe_func_a_property_table();

// CSVGFETileElement, CSVGFEMergeElement, CSVGFEFloodElement,
// CSVGFEPointLightElement, CSVGStopElement, CSVGFEDistantLightElement and two
// more path-segment classes.
const PropertyDescriptorTable& svg_fe_tile_property_table();
const PropertyDescriptorTable& svg_fe_merge_property_table();
const PropertyDescriptorTable& svg_fe_flood_property_table();
const PropertyDescriptorTable& svg_fe_point_light_property_table();
const PropertyDescriptorTable& svg_stop_element_property_table();
const PropertyDescriptorTable& svg_fe_distant_light_property_table();
const PropertyDescriptorTable& svg_path_seg_curveto_cubic_smooth_rel_property_table();
const PropertyDescriptorTable& svg_path_seg_curveto_cubic_smooth_abs_property_table();

// CSVGLength, CSVGFEMergeNodeElement, CSVGAngle, CAreasCollection,
// CSVGMetadataElement, CSVGRect, CSVGPathSegMovetoRel,
// CSVGPathSegCurvetoQuadraticSmoothRel/Abs, CAttrCollectionator, CSVGPoint
// and CSVGPathSegLinetoVerticalRel.
const PropertyDescriptorTable& svg_length_property_table();
const PropertyDescriptorTable& svg_fe_merge_node_property_table();
const PropertyDescriptorTable& svg_angle_property_table();
const PropertyDescriptorTable& areas_collection_property_table();
const PropertyDescriptorTable& svg_metadata_element_property_table();
const PropertyDescriptorTable& svg_rect_object_property_table();
const PropertyDescriptorTable& svg_path_seg_moveto_rel_property_table();
const PropertyDescriptorTable& svg_path_seg_curveto_quadratic_smooth_rel_property_table();
const PropertyDescriptorTable& svg_path_seg_curveto_quadratic_smooth_abs_property_table();
const PropertyDescriptorTable& attr_collectionator_property_table();
const PropertyDescriptorTable& svg_point_property_table();
const PropertyDescriptorTable& svg_path_seg_lineto_vertical_rel_property_table();

// CWebGeopositionError, CWebGeoposition, CStyleSheetRule, CStyleSheetPage,
// CSVGPreserveAspectRatio, CSVGPathSegClosePath, CSVGPathSeg,
// CSVGElementInstanceList, CSVGAnimatedTransformList, CSVGAnimatedString,
// CSVGAnimatedRect and CSVGAnimatedPreserveAspectRatio.
const PropertyDescriptorTable& web_geoposition_error_property_table();
const PropertyDescriptorTable& web_geoposition_property_table();
const PropertyDescriptorTable& stylesheet_rule_property_table();
const PropertyDescriptorTable& stylesheet_page_property_table();
const PropertyDescriptorTable& svg_preserve_aspect_ratio_property_table();
const PropertyDescriptorTable& svg_path_seg_close_path_property_table();
const PropertyDescriptorTable& svg_path_seg_property_table();
const PropertyDescriptorTable& svg_element_instance_list_property_table();
const PropertyDescriptorTable& svg_animated_transform_list_property_table();
const PropertyDescriptorTable& svg_animated_string_property_table();
const PropertyDescriptorTable& svg_animated_rect_property_table();
const PropertyDescriptorTable& svg_animated_preserve_aspect_ratio_property_table();

// The CSVGAnimated* value classes, CProgressElement, CFontSizeOptions,
// CDOMException and CUListElement.
const PropertyDescriptorTable& svg_animated_number_list_property_table();
const PropertyDescriptorTable& svg_animated_number_property_table();
const PropertyDescriptorTable& svg_animated_length_list_property_table();
const PropertyDescriptorTable& svg_animated_length_property_table();
const PropertyDescriptorTable& svg_animated_integer_property_table();
const PropertyDescriptorTable& svg_animated_enumeration_property_table();
const PropertyDescriptorTable& svg_animated_boolean_property_table();
const PropertyDescriptorTable& svg_animated_angle_property_table();
const PropertyDescriptorTable& progress_element_property_table();
const PropertyDescriptorTable& font_size_options_property_table();
const PropertyDescriptorTable& dom_exception_property_table();
const PropertyDescriptorTable& u_list_element_property_table();

// Remaining path-segment classes, CDOMImplementation, CDOMParser,
// CDOMXmlSerializer, CDOMChildrenCollection, CStaticNodeList, the three
// stylesheet arrays and COMRectCollection.
const PropertyDescriptorTable& svg_path_seg_lineto_vertical_abs_property_table();
const PropertyDescriptorTable& svg_path_seg_lineto_horizontal_rel_property_table();
const PropertyDescriptorTable& svg_path_seg_lineto_horizontal_abs_property_table();
const PropertyDescriptorTable& dom_implementation_property_table();
const PropertyDescriptorTable& dom_parser_property_table();
const PropertyDescriptorTable& dom_xml_serializer_property_table();
const PropertyDescriptorTable& dom_children_collection_property_table();
const PropertyDescriptorTable& static_node_list_property_table();
const PropertyDescriptorTable& stylesheet_array_property_table();
const PropertyDescriptorTable& stylesheet_page_array_property_table();
const PropertyDescriptorTable& stylesheet_rule_array_property_table();
const PropertyDescriptorTable& om_rect_collection_property_table();

// The last remaining classdescs: CSVGNumber, CMapElement,
// CMSHTMLWebViewElement, CListElement, CLIElement, CHtmlElement,
// CHeadElement, CHRElement, CFontNameOptions, CDivElement and
// CDListElement.
const PropertyDescriptorTable& svg_number_property_table();
const PropertyDescriptorTable& map_element_property_table();
const PropertyDescriptorTable& ms_html_web_view_element_property_table();
const PropertyDescriptorTable& list_element_property_table();
const PropertyDescriptorTable& li_element_property_table();
const PropertyDescriptorTable& html_element_property_table();
const PropertyDescriptorTable& head_element_property_table();
const PropertyDescriptorTable& hr_element_property_table();
const PropertyDescriptorTable& font_name_options_property_table();
const PropertyDescriptorTable& div_element_property_table();
const PropertyDescriptorTable& d_list_element_property_table();

// The interface descriptors of the window class. CWindow::s_classdesc and
// COmWindowProxy::s_classdesc resolve the same 58 positive entries.
const PropertyDescriptorTable& window_property_table();

// The interface descriptors of the event object class
// (CEventObj::s_classdesc): the IHTMLEventObj members 1001..1058.
const PropertyDescriptorTable& event_object_property_table();

// The interface descriptors of the DOM wheel event class
// (CDOMWheelEvent::s_classdesc). The 1001..1074 block is the DOM
// Event + MouseEvent interface shared with CDOMMouseEvent and CDOMDragEvent;
// 1101..1105 are the wheel-specific members.
const PropertyDescriptorTable& wheel_event_property_table();

// The interface descriptors of the DOM drag event class
// (CDOMDragEvent::s_classdesc): the same 1001..1074 block plus
// dataTransfer 1401 and initDragEvent 1402.
const PropertyDescriptorTable& drag_event_property_table();

// The interface descriptors of the DOM mouse event class
// (CDOMMouseEvent::s_classdesc): exactly the shared 1001..1074 block.
const PropertyDescriptorTable& mouse_event_property_table();

// The interface descriptors of the DOM keyboard event class
// (CDOMKeyboardEvent::s_classdesc): the Event/UIEvent block plus
// 1151..1164 keyboard members.
const PropertyDescriptorTable& keyboard_event_property_table();

// Models the visible rules of GetPropDescAndDispIDFromNodeNameNS: the name is
// split at the first ':', a descriptor found for a case-sensitive XHTML element
// is rejected when the original name contains an ASCII uppercase letter, and
// a namespace prefix or explicit namespace argument hides the descriptor while
// keeping its DISPID. Unknown names take `(*next_expando_dispid)++`.
// The SVG attribute-name adjustment is not modeled.
DomPropertyLookup resolve_dom_property(
    u16string_view node_name, bool case_sensitive_attributes,
    bool is_xhtml_element, bool has_namespace_argument,
    const PropertyDescriptorTable& table, int* next_expando_dispid);

// ---- Events ----
// MutationEvent attrChange values (DOM Level 2). The removed-attribute path
// in ie9_removeAttributeNSInternal (0x180047268) dispatches DOMAttrModified
// with 3 (removal) through CEventMgr::DispatchDOMAttrModified.
enum AttrChange { AttrModification = 1, AttrAddition = 2, AttrRemoval = 3 };

enum class EventPhase { None, Capturing, AtTarget, Bubbling };

struct Event {
  explicit Event(u16string event_type, bool can_bubble = false,
                 bool is_cancelable = false)
      : type(std::move(event_type)),
        bubbles(can_bubble),
        cancelable(is_cancelable) {}
  u16string type;
  Node* target = nullptr;
  Node* current_target = nullptr;
  EventPhase phase = EventPhase::None;
  bool bubbles = false;
  bool cancelable = false;
  bool default_prevented = false;
  bool propagation_stopped = false;
  bool immediate_stopped = false;
  // MutationEvent payload (DOMAttrModified).
  u16string attribute_name;
  u16string attribute_namespace;
  int attr_change = 0;
  u16string prev_value;
  u16string new_value;
  // CDOMMutationEvent+144: the related node (an attribute node in the DLL,
  // set by SetRelatedNode 0x1801CD0BC with relationship refcounting).
  // Attribute nodes are not modeled, so the dispatcher leaves it null.
  Node* related_node = nullptr;
  // CDOMMutationEvent+216: byte flag written from the second
  // DispatchDOMAttrModified overload's bool argument (0 from the Tree
  // overload). Its caller-level meaning is not established.
  bool mutation_flag_216 = false;
  void prevent_default() {
    if (cancelable) default_prevented = true;
  }
  void stop_propagation() { propagation_stopped = true; }
  void stop_immediate_propagation() {
    propagation_stopped = true;
    immediate_stopped = true;
  }
};

// CDOMMutationEvent::get_relatedNode (0x18108A130): a null out-parameter
// returns E_INVALIDARG; an unset related node yields null; otherwise the
// stored node is returned (the DLL QIs it for IDispatch, which is not
// modeled here).
int get_related_node(const Event& event, Node** out);

class Node {
 public:
  explicit Node(NodeType type);
  ~Node();

  Node(const Node&) = delete;
  Node& operator=(const Node&) = delete;

  NodeType type() const { return type_; }

  Node* parent() const { return parent_; }
  const std::vector<std::unique_ptr<Node>>& children() const { return children_; }
  std::vector<std::unique_ptr<Node>>& children() { return children_; }

  Node* append_child(std::unique_ptr<Node> child);
  Node* insert_before(std::unique_ptr<Node> child, Node* reference);
  std::unique_ptr<Node> remove_child(Node* child);
  void remove_all_children();

  // ---- Document ----
  Node* document_element() const;
  Node* head_element() const;
  Node* body_element() const;
  bool quirks_mode = false;

  // ---- DocumentType ----
  u16string doctype_name;
  u16string public_id;
  u16string system_id;
  bool force_quirks = false;

  // ---- Element ----
  u16string tag_name;  // local name, lowercased for HTML elements
  Namespace ns = Namespace::HTML;
  std::vector<DomAttribute> attributes;

  // ---- Text / Comment ----
  u16string data;

  // ---- Kind helpers ----
  bool is_element() const { return type_ == NodeType::Element; }
  bool is_text() const { return type_ == NodeType::Text; }
  bool is_comment() const { return type_ == NodeType::Comment; }
  bool is_document() const { return type_ == NodeType::Document; }
  bool is_doctype() const { return type_ == NodeType::DocumentType; }

  // ---- Element helpers ----
  const u16string* get_attribute(u16string_view name) const;
  bool has_attribute(u16string_view name) const;
  // Namespaced lookup (ie9_getAttributeNodeNSInternal 0x1800D96B8): the
  // namespace URI plus the local name. An empty URI matches attributes
  // without a prefix.
  const u16string* get_attribute_ns(u16string_view namespace_uri,
                                    u16string_view local_name) const;
  bool has_attribute_ns(u16string_view namespace_uri,
                        u16string_view local_name) const;
  // Namespaced mutation (ie9_removeAttributeNSInternal 0x180047268,
  // CreateDOMAttributeNS 0x1800487C4): attributes are keyed by
  // (namespace URI, local name); the qualified name carries the prefix.
  // Returns false for an invalid prefix/namespace combination.
  bool set_attribute_ns(u16string_view namespace_uri,
                        const u16string& qualified_name,
                        const u16string& value);
  bool remove_attribute_ns(u16string_view namespace_uri,
                           u16string_view local_name);
  void set_attribute(const u16string& name, const u16string& value);
  bool remove_attribute(u16string_view name);
  // ---- Script attribute-mutation bridge ----
  // The root document node holds the queue; the page script enables
  // collection when a DOMAttrModified listener is registered. A registered
  // dispatcher is offered each mutation first and may deliver it
  // synchronously (returning true); otherwise the mutation is queued for the
  // next binding boundary. The dispatcher is cleared when collection is
  // disabled.
  using AttrMutationDispatch = std::function<bool(const DomAttrMutation&)>;
  void set_attr_mutation_collection(bool enabled);
  void set_attr_mutation_dispatch(AttrMutationDispatch dispatch);
  void record_attr_mutation(const DomAttrMutation& mutation);
  std::vector<DomAttrMutation> take_attr_mutations();
  u16string id() const;
  std::vector<u16string> class_list() const;
  bool has_class(u16string_view cls) const;

  // ---- Tree helpers ----
  std::vector<Node*> element_children() const;
  Node* previous_element_sibling() const;
  Node* next_element_sibling() const;
  // 1-based index among element siblings; 0 when the node is not an element.
  std::size_t index_in_parent() const;
  // 1-based index among element siblings with the same tag name.
  std::size_t index_in_parent_of_type() const;
  Node* first_element_child() const;
  Node* last_element_child() const;
  // CSS :empty - no element children and no text children with data.
  bool is_empty_element() const;

  u16string text_content() const;
  void set_text_content(u16string_view text);
  // ---- Constraint validation ----
  // CSite keeps a 16-bit validity bitfield; GetValidationResult
  // (0x180086CC4) returns it and IsValueValid (0x180086B20) treats any
  // nonzero bit as invalid. DoValidation (0x180086D18) sets a bit when the
  // stored custom message is non-empty, so a custom error makes the control
  // invalid. Default per-type messages are not ported.
  void set_custom_validity(u16string_view message);
  bool custom_error() const { return !custom_validity_message_.empty(); }
  const u16string& custom_validity_message() const {
    return custom_validity_message_;
  }
  u16string validation_message() const;
  // True when the element matches the selector list (matches_selector_list).
  bool matches(u16string_view selector_list) const;

  // ---- Events ----
  // Listeners are identified by the handle returned from add_event_listener
  // (std::function has no reliable identity comparison). Dispatch follows the
  // DOM event path: capture from the root, target, then bubble when the event
  // bubbles. Returns false when a cancelable event was default-prevented.
  using EventListener = std::function<void(Event&)>;
  using EventListenerId = std::uint64_t;
  EventListenerId add_event_listener(u16string_view type,
                                     EventListener listener,
                                     bool capture = false);
  bool remove_event_listener(u16string_view type, EventListenerId id);
  bool has_event_listener(u16string_view type) const;
  bool dispatch_event(Event& event);
  // Character-data mutation (Text/Comment). Direct writes to `data` bypass
  // mutation observers; the DOM and the tree constructor use this method.
  void set_data(u16string_view text);
  // Appends text to the last child when it is a text node, otherwise creates
  // a new text child (used by the tree constructor's insert-a-character path).
  Node* append_text(u16string_view text);

  u16string serialize_html() const;

  // ---- Queries ----
  std::vector<Node*> get_elements_by_tag_name(u16string_view tag) const;
  Node* get_element_by_id(u16string_view id) const;
  std::vector<Node*> query_selector_all(u16string_view selector_list) const;
  Node* query_selector(u16string_view selector_list) const;

  // ---- Factories ----
  static std::unique_ptr<Node> make_document();
  static std::unique_ptr<Node> make_element(const u16string& tag,
                                            Namespace ns = Namespace::HTML);
  static std::unique_ptr<Node> make_text(u16string_view text);
  static std::unique_ptr<Node> make_comment(u16string_view text);
  static std::unique_ptr<Node> make_doctype(const u16string& name,
                                            const u16string& pub,
                                            const u16string& sys);

 private:
  void serialize_into(u16string& out) const;

  struct EventListenerEntry {
    u16string type;
    bool capture = false;
    EventListenerId id = 0;
    EventListener listener;
  };
  void invoke_event_listeners(Event& event, bool capture);

  NodeType type_;
  Node* parent_ = nullptr;
  std::vector<std::unique_ptr<Node>> children_;
  u16string custom_validity_message_;
  std::vector<EventListenerEntry> event_listeners_;
  EventListenerId next_event_listener_id_ = 1;
  std::vector<DomAttrMutation> attr_mutations_;
  AttrMutationDispatch attr_mutation_dispatch_;
  bool collect_attr_mutations_ = false;
};

// ---- Mutation observers ----
// CDOMNode::IsObservingMutations / CDOMNode::QueueMutationRecord are called
// from the attribute-removal path before the attribute is removed, with the
// old value captured beforehand (edgehtml.attrns.pseudocode.txt). The
// EObserverFlags bitmask is used for the mutation type; the dump shows 2 for
// attributes.
enum EObserverFlags : unsigned {
  ObserverChildList = 1,
  ObserverAttributes = 2,
  ObserverCharacterData = 4,
};

struct MutationObserverInit {
  bool child_list = false;
  bool attributes = false;
  bool character_data = false;
  bool subtree = false;
  bool attribute_old_value = false;
  bool character_data_old_value = false;
  std::vector<u16string> attribute_filter;
};

struct MutationRecord {
  u16string type;  // "attributes", "childList" or "characterData"
  Node* target = nullptr;
  std::vector<Node*> added_nodes;
  std::vector<Node*> removed_nodes;
  Node* previous_sibling = nullptr;
  Node* next_sibling = nullptr;
  u16string attribute_name;       // local name
  u16string attribute_namespace;
  bool has_old_value = false;
  u16string old_value;
};

// Records are queued per observer and delivered by deliver_mutation_records()
// (the microtask checkpoint). Removed nodes referenced by pending records stay
// alive until delivery.
class MutationObserver {
 public:
  using Callback = std::function<void(MutationObserver&,
                                      const std::vector<MutationRecord>&)>;
  explicit MutationObserver(Callback callback = nullptr);
  ~MutationObserver();
  MutationObserver(const MutationObserver&) = delete;
  MutationObserver& operator=(const MutationObserver&) = delete;

  void observe(Node* target, const MutationObserverInit& init);
  void disconnect();
  std::vector<MutationRecord> take_records();
  // Delivers this observer's pending records to its callback.
  void deliver();

 private:
  friend bool queue_mutation_record(Node* target, MutationRecord record);
  friend void deliver_mutation_records();
  friend void forget_mutation_node(Node* node);

  struct Registration {
    Node* target = nullptr;
    MutationObserverInit init;
    bool transient = false;
  };
  void add_transient_registration(Node* node,
                                  const MutationObserverInit& init);

  std::vector<Registration> registrations_;
  std::vector<MutationRecord> records_;
  Callback callback_;
};

// DOM-internal helpers. queue_mutation_record returns true when at least one
// observer queued the record (the removed nodes must then stay alive).
bool queue_mutation_record(Node* target, MutationRecord record);
void deliver_mutation_records();
void forget_mutation_node(Node* node);

// ImgCtxCookie: only the observed dword at +0.
struct ImgCtxCookieView {
  unsigned int field_0 = 0;  // +0
};

// ImgCtxCookie::IsEmpty (0x18042A8E0): with a zero low byte the whole dword
// must be below 0x100; low byte 1 is never empty; anything else is not empty.
bool is_empty(const ImgCtxCookieView& cookie);

// CMarkup::GetSandboxFlags (0x1804947A8): the +1012 dword's flag 0x100 gates
// it - the output starts as that bool and, when set, becomes
//   ((v >> 7) & 0x68) | (1 | 4 * ((byte +1004 & 1) == 0)) |
//   (((v & 0x200) | ((v & 0x800 | ((v >> 3) & 0x20000)) >> 5)) >> 5).
// Returns that composed value when the flag is set; the DLL's return is
// otherwise undefined (the port returns 0).
unsigned int get_sandbox_flags(unsigned int flags_1012, unsigned char byte_1004,
                               unsigned int* out);

// CONTENT_POSITION::Compare (0x18048E1BC): the two text positions are
// compared first by CPCompatibleCompare (which normalizes them and compares
// the tree nodes - the tree core is unported, so its result is passed in),
// then a differing flag byte returns -1 when the first is set and 1
// otherwise, and finally the int at +0 is subtracted.
int compare_content_position(int field_0_a, unsigned char flag_a, int field_0_b,
                             unsigned char flag_b, int position_compare);

// CMarkupPointer::IsPositioned (0x180B989E0), the API wrapper: E_INVALIDARG
// (0x80070057) for a null output, otherwise the inner result and 0.
int is_positioned_api(bool positioned, int* out);

// Tree::ANode::IsInMarkup (0x18045E170): a node whose +84 flags are not the
// markup-node pattern and that has a +48 pointer is redirected to +40 first;
// true when its +84 flags have bit 2.
bool is_in_markup(const ElementNodeView& node);

// Tree::ANode::Markup (0x18045E200): after the same redirect, the +40 pointer
// when the +84 flags have bit 2, otherwise null.
const void* markup(const ElementNodeView& node);

// Tree::ElementNode::Element (0x18045E1A0): flag 2 returns the node itself;
// otherwise (after the DLL's generated-node fail-fast check, not modeled) the
// +0xD8 flags 0x4078 select the +0x148 node.
const ElementNodeView& element(const ElementNodeView& node);

// Tree::ANode::RootNode (0x180355820): a node with the markup flag pattern
// (0x4000001) or without a +48 link is its own root; otherwise the +40 node.
const ElementNodeView& root_node(const ElementNodeView& node);

// Tree::ANode::SubordinateMaster (0x1803D6C60): the +48 node when the +84
// flags have bit 0x4000000, otherwise null.
const ElementNodeView* subordinate_master(const ElementNodeView& node);

// TreeReader::SubordinateDepth (0x18027ACB4): 1 plus one per
// SubordinateMaster step from the root until there is none.
int subordinate_depth(const ElementNodeView& node);

// TreeReader::SubordinateAncestor (0x180289114): walks
// SubordinateMaster(RootNode(node)) `count` times (nothing for count <= 0).
// Null when the chain ends early (the DLL would then fail).
const ElementNodeView* subordinate_ancestor(const ElementNodeView& node,
                                            int count);

// TreeReader::AreInSameTree (0x18048D36C): a node with a parent is
// represented by its +40 link, otherwise by itself; the two are compared.
bool are_in_same_tree(const ElementNodeView& a, const ElementNodeView& b);

// TreeReader::CompareInSameTree (0x18048D590): 0 for equal nodes. Otherwise the
// nodes are leveled by their +48 parent chains and walked together: a common
// ancestor gives 3 when the first node is the ancestor, 4 when the second is,
// else the two siblings are compared by their +80 order index - which is
// assigned (from 0x7FFFFFFF, step 256) over the parent's children when either
// index is zero. Returns the ComparisonResult (1 or 2 for siblings), or 3/4.
// The parent chain is followed through +48 and the sibling list through
// +0x90 (first child) and +0x40 (next).
int compare_in_same_tree(ElementNodeView* a, ElementNodeView* b);

// Tree::STextPosition: the node at +0, the offset at +8 and the end at +12.
struct TextPositionView {
  const ElementNodeView* node = nullptr;  // +0
  int offset = 0;                        // +8
  int end = 0;                           // +12
};

// STextPosition::IsBeforeCharacter (0x18048C2D0): 0 <= offset < end.
bool is_before_character(const TextPositionView& position);

// STextPosition::IsBeforeTextNodeEdge (0x18048C2A8): false when before a
// character, false for a node whose +84 flags have bit 0, true otherwise.
bool is_before_text_node_edge(const TextPositionView& position);

// STextPosition::MoveToNode (0x1803A1E80): sets the node, the end (0 for a
// node whose +84 flags have bit 0, else the +156 dword or the dword the +104
// pointer refers to), and the offset (-1 for the adjacencies 1 and 2, else the
// end); adjacencies 8 and 2 then run MoveToNextPosition. For a node without
// +84 flag 2 the parents are walked while ApplyFilter applies. Both callees
// are unported and passed in (ElementAdjacency's values are the observed ones).
void move_to_node(
    TextPositionView* position, const ElementNodeView* node, int adjacency,
    const std::function<bool(const ElementNodeView&)>& apply_filter,
    const std::function<void(TextPositionView*)>& move_to_next_position);

// STextPosition::MoveToNextPosition (0x1803A1D60) and its no-argument wrapper
// (0x18079820C, cross_document = false). Advances one character when
// 0 <= offset < end; enters an element's first child (or lookaside slot 6 when
// cross_document and flag 0x1000000) or offset 0 for text when offset == -1;
// moves to the +64 next sibling or parent (+48, or get_parent_cross_document
// when cross_document) when offset == end; otherwise clears to null.
// Element fields observed in 0x1803A1D60: +64 next sibling (field64), +144
// first child (field144), +120 tag/type dword (tag_dword120).
void move_to_next_position(
    TextPositionView* position, bool cross_document,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_lookaside_6,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_parent_cross_document,
    const std::function<void(TextPositionView*, const ElementNodeView*, int)>&
        move_to_node_fn);

void move_to_next_position(
    TextPositionView* position,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_lookaside_6,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_parent_cross_document,
    const std::function<void(TextPositionView*, const ElementNodeView*, int)>&
        move_to_node_fn);

// TextNode::TextLength (0x18038E690): the +156 dword when
// (flags84 & 0x2000002) == 0x2000000, else the dword the +104 pointer refers
// to (the DLL dereferences +104 unconditionally; a null pointer yields 0 here).
int text_length(const ElementNodeView& node);

// STextPosition::IsBeforeElementEdge (0x18048BC98): offset <= 0 and the node's
// +84 flags have bit 0.
bool is_before_element_edge(const TextPositionView& position);

// STextPosition::IsBeforeElementEnd (0x18039EBC0): offset <= 0, the node's +84
// flags have bit 0, and offset == end.
bool is_before_element_end(const TextPositionView& position);

// STextPosition::IsBeforeElementBegin (0x18011CB74): offset == -1 and
// IsBeforeElementEdge.
bool is_before_element_begin(const TextPositionView& position);

// STextPosition::IsAfterCharacter (0x18011EE8C): offset > 0, offset <= end and
// the node's +84 flags do not have bit 0.
bool is_after_character(const TextPositionView& position);

// STextPosition::MoveToTextNode (0x18008681C): calls the (side-effecting,
// result-ignored) GetNonGeneratedElementOrAncestor on the node, then sets
// node = a2, offset = a3 and end = TextLength(a2).
void move_to_text_node(
    TextPositionView* position, const ElementNodeView* node, int offset,
    const std::function<void(const ElementNodeView&)>&
        get_non_generated_element_or_ancestor);

// STextPosition::GetNodeBefore (0x180086864): copies the position, calls
// MoveToPreviousPosition(copy, false); when the copy still has a node returns
// GetNodeAfter(copy), else null.
const ElementNodeView* get_node_before(
    const TextPositionView& position,
    const std::function<void(TextPositionView*, bool)>&
        move_to_previous_position,
    const std::function<const ElementNodeView*(const TextPositionView&)>&
        get_node_after);

// STextPosition::IsAfterCharacterWithContinuation (0x18011EE4C): false unless
// IsAfterCharacter; then copies the position, moves it to the previous
// position and returns IsBeforeCharacterWithContinuation on the copy.
bool is_after_character_with_continuation(
    const TextPositionView& position,
    const std::function<void(TextPositionView*, bool)>&
        move_to_previous_position,
    const std::function<bool(const TextPositionView&)>&
        is_before_character_with_continuation);

// STextPosition::IsBeforeRootElementEnd (0x180121890): when
// IsBeforeElementEnd, GetNodeAfter(position) has its +120 dword masked with
// 0xFFFF0000 equal to 0x5D0000.
bool is_before_root_element_end(
    const TextPositionView& position,
    const std::function<const ElementNodeView*(const TextPositionView&)>&
        get_node_after);

// STextPosition::GetNodeAfter (0x18048BFB0): returns the node unless
// 0 <= offset < end or offset > end (i.e. the node is returned when offset < 0
// or offset == end).
const ElementNodeView* get_node_after(const TextPositionView& position);

// STextPosition::MoveToPreviousPosition (0x18039DF50) and its no-argument
// wrapper (0x180B9D350, cross_document = false). Decrements offset when
// 0 <= offset < end; at offset == end of a text node (+84 bit 0 clear) sets
// end - 1; at offset == end of an element enters the +144 child's +56 link
// (lookaside slot 6 when cross_document and flag 0x1000000) with adjacency 4,
// or sets offset -1 when absent; at offset == -1 moves to the previous sibling
// (adjacency 4) or the parent (adjacency 1, Parent or
// get_parent_cross_document when cross_document; all-zero Null when neither),
// and otherwise sets offset 0. Unported callees are passed as callbacks.
void move_to_previous_position(
    TextPositionView* position, bool cross_document,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_previous_sibling,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_lookaside_6,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_parent_cross_document,
    const std::function<void(TextPositionView*, const ElementNodeView*, int)>&
        move_to_node_fn);

void move_to_previous_position(
    TextPositionView* position,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_previous_sibling,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_lookaside_6,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_parent_cross_document,
    const std::function<void(TextPositionView*, const ElementNodeView*, int)>&
        move_to_node_fn);

// STextPosition::IsBeforeCharacterWithContinuation (0x18011D030): false
// unless IsBeforeCharacter. Returns true when GetUnicodeCharacterAfter reports
// a multi-unit character (count > 1). Otherwise advances a copy with
// MoveToNextPosition(copy, false) and, when the copy is still before a
// character, inspects the next character: CR LF returns true; a combining mark
// (ch <= 0xFFFF and s_fCombiningMark[CharClassFromChar(ch)]), a variation
// selector, or a codepoint in 0x20D0..0x20FF or 0x200C..0x200D then returns
// !IsWhiteSpace(GetCharacterAfter(position)). The Unicode classification and
// movement callees are passed in.
bool is_before_character_with_continuation(
    const TextPositionView& position,
    const std::function<void(const TextPositionView&, std::uint32_t*, int*)>&
        get_unicode_character_after,
    const std::function<void(TextPositionView*)>& move_to_next_position_plain,
    const std::function<bool(std::uint32_t)>& is_combining_mark,
    const std::function<bool(std::uint32_t)>& is_variation_selector,
    const std::function<std::uint16_t(const TextPositionView&)>&
        get_character_after,
    const std::function<bool(std::uint16_t)>& is_white_space);

}  // namespace edgehtml
