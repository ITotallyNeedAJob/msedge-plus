// SPDX-License-Identifier: MIT
//
// Ported from edgehtml.dll 11.00.17763.9623:
//   CMarkupVersion::s_IsStandardsDoctypeDeclaration       0x1804D7E20
//   CMarkupVersion::s_IsAlmostStandardsDoctypeDeclaration 0x1804D7D98
//   CHtml5TreeConstructor::HandleDoctypeToken             0x18041C460
// The 54 prefixes below were read verbatim from the pointer table at
// off_1812B43E8 (see source-material/ida/extract_quirky_prefixes.py).

#include "edgehtml/markup_version.h"

namespace edgehtml {
namespace {

u16string ascii_lower(u16string s) {
  for (char16_t& c : s) {
    if (c >= u'A' && c <= u'Z') c = static_cast<char16_t>(c + 32);
  }
  return s;
}

bool contains_ci(const u16string& haystack, const u16string& needle) {
  return ascii_lower(haystack).find(ascii_lower(needle)) != u16string::npos;
}

bool equals_ci(const u16string& a, const u16string& b) {
  return ascii_lower(a) == ascii_lower(b);
}

// off_1812B43E8: 54 WCHAR* entries, walked backwards by the tree constructor.
constexpr const char16_t* kQuirkyPublicIdPrefixes[] = {
    u"-//WebTechs//DTD Mozilla HTML//",
    u"-//WebTechs//DTD Mozilla HTML 2.0//",
    u"-//W3O//DTD W3 HTML 3.0//",
    u"-//W3C//DTD W3 HTML//",
    u"-//W3C//DTD HTML Experimental 970421//",
    u"-//W3C//DTD HTML Experimental 19960712//",
    u"-//W3C//DTD HTML 4.0 Transitional//",
    u"-//W3C//DTD HTML 4.0 Frameset//",
    u"-//W3C//DTD HTML 3.2S Draft//",
    u"-//W3C//DTD HTML 3.2//",
    u"-//W3C//DTD HTML 3.2 Final//",
    u"-//W3C//DTD HTML 3.2 Draft//",
    u"-//W3C//DTD HTML 3 1995-03-24//",
    u"-//Sun Microsystems Corp.//DTD HotJava Strict HTML//",
    u"-//Sun Microsystems Corp.//DTD HotJava HTML//",
    u"-//SQ//DTD HTML 2.0 HoTMetaL + extensions//",
    u"-//Spyglass//DTD HTML 2.0 Extended//",
    u"-//SoftQuad//DTD HoTMetaL PRO 4.0::19971010::extensions to HTML 4.0//",
    u"-//SoftQuad Software//DTD HoTMetaL PRO 6.0::19990601::extensions to HTML 4.0//",
    u"-//O'Reilly and Associates//DTD HTML Extended Relaxed 1.0//",
    u"-//O'Reilly and Associates//DTD HTML Extended 1.0//",
    u"-//O'Reilly and Associates//DTD HTML 2.0//",
    u"-//Netscape Comm. Corp.//DTD Strict HTML//",
    u"-//Netscape Comm. Corp.//DTD HTML//",
    u"-//Microsoft//DTD Internet Explorer 3.0 Tables//",
    u"-//Microsoft//DTD Internet Explorer 3.0 HTML//",
    u"-//Microsoft//DTD Internet Explorer 3.0 HTML Strict//",
    u"-//Microsoft//DTD Internet Explorer 2.0 Tables//",
    u"-//Microsoft//DTD Internet Explorer 2.0 HTML//",
    u"-//Microsoft//DTD Internet Explorer 2.0 HTML Strict//",
    u"-//Metrius//DTD Metrius Presentational//",
    u"-//IETF//DTD HTML//",
    u"-//IETF//DTD HTML Strict//",
    u"-//IETF//DTD HTML Strict Level 3//",
    u"-//IETF//DTD HTML Strict Level 2//",
    u"-//IETF//DTD HTML Strict Level 1//",
    u"-//IETF//DTD HTML Strict Level 0//",
    u"-//IETF//DTD HTML Level 3//",
    u"-//IETF//DTD HTML Level 2//",
    u"-//IETF//DTD HTML Level 1//",
    u"-//IETF//DTD HTML Level 0//",
    u"-//IETF//DTD HTML 3//",
    u"-//IETF//DTD HTML 3.2//",
    u"-//IETF//DTD HTML 3.2 Final//",
    u"-//IETF//DTD HTML 3.0//",
    u"-//IETF//DTD HTML 2.1E//",
    u"-//IETF//DTD HTML 2.0//",
    u"-//IETF//DTD HTML 2.0 Strict//",
    u"-//IETF//DTD HTML 2.0 Strict Level 2//",
    u"-//IETF//DTD HTML 2.0 Strict Level 1//",
    u"-//IETF//DTD HTML 2.0 Level 2//",
    u"-//IETF//DTD HTML 2.0 Level 1//",
    u"-//AS//DTD HTML 3.0 asWedit + extensions//",
    u"-//AdvaSoft Ltd//DTD HTML 3.0 asWedit + extensions//",
};

constexpr const char16_t* kQuirkyPublicIds[] = {
    u"-//W3O//DTD W3 HTML Strict 3.0//EN//",
    u"-/W3C/DTD HTML 4.0 Transitional/EN",
    u"HTML",
};

}  // namespace

bool is_standards_doctype(const u16string& doctype) {
  if (doctype.size() < 9) return false;
  if (ascii_lower(doctype.substr(0, 9)) != u"<!doctype") return false;
  if (contains_ci(doctype, u"DTD XHTML") ||
      (contains_ci(doctype, u"DTD HTML 4") && contains_ci(doctype, u"http://")))
    return true;
  if (contains_ci(doctype, u"DTD HTML 4.")) {
    if (!contains_ci(doctype, u" Transitional//"))
      return !contains_ci(doctype, u" Frameset//");
    return false;
  }
  if (!contains_ci(doctype, u" HTML 2") &&
      !contains_ci(doctype, u" HTML 3") &&
      !contains_ci(doctype, u" HTML 4") &&
      !contains_ci(doctype, u"DTD HTML//") &&
      !contains_ci(doctype, u"DTD W3 HTML//") &&
      !contains_ci(doctype, u"DTD HTML EXP") &&
      !contains_ci(doctype, u" HTML plus"))
    return !contains_ci(doctype, u"DOCTYPE NETSC");
  return false;
}

bool is_almost_standards_doctype(const u16string& doctype) {
  if (!contains_ci(doctype, u"DTD XHTML 1.0") &&
      !(contains_ci(doctype, u"DTD HTML 4.0") &&
        contains_ci(doctype, u"http://")))
    return false;
  return contains_ci(doctype, u" Transitional//") ||
         contains_ci(doctype, u" Frameset//");
}

bool is_quirky_public_id(const u16string& public_id) {
  for (const char16_t* id : kQuirkyPublicIds) {
    if (equals_ci(public_id, id)) return true;
  }
  // The original only scans the prefix table when the identifier is at least
  // 19 characters long (public identifier length >= 0x13).
  if (public_id.size() < 19) return false;
  const u16string lower = ascii_lower(public_id);
  for (const char16_t* prefix : kQuirkyPublicIdPrefixes) {
    if (lower.rfind(ascii_lower(prefix), 0) == 0) return true;
  }
  return false;
}

bool is_quirky_system_id(const u16string& system_id) {
  return equals_ci(
      system_id,
      u"http://www.ibm.com/data/dtd/v11/ibmxhtml1-transitional.dtd");
}

}  // namespace edgehtml
