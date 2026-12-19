// SPDX-License-Identifier: MIT
//
// Portable reconstruction of EdgeHTML's DOCTYPE classification from
// CMarkupVersion (edgehtml.dll 11.00.17763.9623):
//   CMarkupVersion::s_IsStandardsDoctypeDeclaration       0x1804D7E20
//   CMarkupVersion::s_IsAlmostStandardsDoctypeDeclaration 0x1804D7D98
//   CHtml5TreeConstructor::HandleDoctypeToken             0x18041C460
//     (explicit quirky PUBLIC identifier list and the 54-entry prefix
//      table at off_1812B43E8)
#pragma once

#include "edgehtml/types.h"

namespace edgehtml {

// True when the serialized DOCTYPE text is accepted as standards mode by
// CMarkupVersion::s_IsStandardsDoctypeDeclaration. This is EdgeHTML's own
// substring heuristic, not the WHATWG doctype algorithm.
bool is_standards_doctype(const u16string& doctype);

// True when the serialized DOCTYPE text selects almost-standards layout
// (CMarkupVersion::s_IsAlmostStandardsDoctypeDeclaration).
bool is_almost_standards_doctype(const u16string& doctype);

// True when a PUBLIC identifier is an explicit EdgeHTML quirky identifier:
// case-insensitive equality with one of three legacy IDs, or a prefix match
// against the 54 entries at off_1812B43E8 (only when the identifier is at
// least 19 characters, as in the original).
bool is_quirky_public_id(const u16string& public_id);

// True for the IBM XHTML 1.0 transitional system identifier that EdgeHTML
// treats as quirks.
bool is_quirky_system_id(const u16string& system_id);

}  // namespace edgehtml
