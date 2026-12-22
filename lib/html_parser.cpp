// SPDX-License-Identifier: MIT
//
// HTML5 tree constructor (CHtml5TreeConstructor reconstruction) built on the
// reconstructed CHtml5Tokenizer. See docs/EVIDENCE.md.
#include "edgehtml/html_parser.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

#include "edgehtml/markup_version.h"

namespace edgehtml {
namespace {

char16_t lower_char(char16_t c) {
  return (c >= u'A' && c <= u'Z') ? static_cast<char16_t>(c + 32) : c;
}

// HTML "adjust foreign attributes": the tokenizer lowercases every attribute
// name, and foreign content restores the canonical camelCase spelling.
constexpr const char16_t* kForeignAttributeNames[][2] = {
    {u"attributename", u"attributeName"},
    {u"attributetype", u"attributeType"},
    {u"basefrequency", u"baseFrequency"},
    {u"baseprofile", u"baseProfile"},
    {u"calcmode", u"calcMode"},
    {u"clippathunits", u"clipPathUnits"},
    {u"definitionurl", u"definitionURL"},
    {u"diffuseconstant", u"diffuseConstant"},
    {u"edgemode", u"edgeMode"},
    {u"filterunits", u"filterUnits"},
    {u"glyphref", u"glyphRef"},
    {u"gradienttransform", u"gradientTransform"},
    {u"gradientunits", u"gradientUnits"},
    {u"kernelmatrix", u"kernelMatrix"},
    {u"kernelunitlength", u"kernelUnitLength"},
    {u"keypoints", u"keyPoints"},
    {u"keysplines", u"keySplines"},
    {u"keytimes", u"keyTimes"},
    {u"lengthadjust", u"lengthAdjust"},
    {u"limitingconeangle", u"limitingConeAngle"},
    {u"markerheight", u"markerHeight"},
    {u"markerunits", u"markerUnits"},
    {u"markerwidth", u"markerWidth"},
    {u"maskcontentunits", u"maskContentUnits"},
    {u"maskunits", u"maskUnits"},
    {u"numoctaves", u"numOctaves"},
    {u"pathlength", u"pathLength"},
    {u"patterncontentunits", u"patternContentUnits"},
    {u"patterntransform", u"patternTransform"},
    {u"patternunits", u"patternUnits"},
    {u"pointsatx", u"pointsAtX"},
    {u"pointsaty", u"pointsAtY"},
    {u"pointsatz", u"pointsAtZ"},
    {u"preservealpha", u"preserveAlpha"},
    {u"preserveaspectratio", u"preserveAspectRatio"},
    {u"primitiveunits", u"primitiveUnits"},
    {u"refx", u"refX"},
    {u"refy", u"refY"},
    {u"repeatcount", u"repeatCount"},
    {u"repeatdur", u"repeatDur"},
    {u"requiredextensions", u"requiredExtensions"},
    {u"requiredfeatures", u"requiredFeatures"},
    {u"specularconstant", u"specularConstant"},
    {u"specularexponent", u"specularExponent"},
    {u"spreadmethod", u"spreadMethod"},
    {u"startoffset", u"startOffset"},
    {u"stddeviation", u"stdDeviation"},
    {u"stitchtiles", u"stitchTiles"},
    {u"surfacescale", u"surfaceScale"},
    {u"systemlanguage", u"systemLanguage"},
    {u"tablevalues", u"tableValues"},
    {u"targetx", u"targetX"},
    {u"targety", u"targetY"},
    {u"textlength", u"textLength"},
    {u"viewbox", u"viewBox"},
    {u"viewtarget", u"viewTarget"},
    {u"xchannelselector", u"xChannelSelector"},
    {u"ychannelselector", u"yChannelSelector"},
    {u"zoomandpan", u"zoomAndPan"},
};

// HTML "adjust SVG tag names": the HTML parser restores the canonical
// camelCase spelling of SVG element names.
constexpr const char16_t* kSvgTagNames[][2] = {
    {u"altglyph", u"altGlyph"},
    {u"altglyphdef", u"altGlyphDef"},
    {u"altglyphitem", u"altGlyphItem"},
    {u"animatecolor", u"animateColor"},
    {u"animatemotion", u"animateMotion"},
    {u"animatetransform", u"animateTransform"},
    {u"clippath", u"clipPath"},
    {u"feblend", u"feBlend"},
    {u"fecolormatrix", u"feColorMatrix"},
    {u"fecomponenttransfer", u"feComponentTransfer"},
    {u"fecomposite", u"feComposite"},
    {u"feconvolvematrix", u"feConvolveMatrix"},
    {u"fediffuselighting", u"feDiffuseLighting"},
    {u"fedisplacementmap", u"feDisplacementMap"},
    {u"fedistantlight", u"feDistantLight"},
    {u"fedropshadow", u"feDropShadow"},
    {u"feflood", u"feFlood"},
    {u"fefunca", u"feFuncA"},
    {u"fefuncb", u"feFuncB"},
    {u"fefuncg", u"feFuncG"},
    {u"fefuncr", u"feFuncR"},
    {u"fegaussianblur", u"feGaussianBlur"},
    {u"feimage", u"feImage"},
    {u"femerge", u"feMerge"},
    {u"femergenode", u"feMergeNode"},
    {u"femorphology", u"feMorphology"},
    {u"feoffset", u"feOffset"},
    {u"fepointlight", u"fePointLight"},
    {u"fespecularlighting", u"feSpecularLighting"},
    {u"fespotlight", u"feSpotLight"},
    {u"fetile", u"feTile"},
    {u"feturbulence", u"feTurbulence"},
    {u"foreignobject", u"foreignObject"},
    {u"glyphref", u"glyphRef"},
    {u"lineargradient", u"linearGradient"},
    {u"radialgradient", u"radialGradient"},
    {u"textpath", u"textPath"},
};

u16string adjust_svg_tag_name(const u16string& name) {
  for (const auto& entry : kSvgTagNames) {
    if (name == entry[0]) return entry[1];
  }
  return name;
}

// HTML "adjust foreign attributes": the namespaced attributes of SVG and
// MathML content.
u16string foreign_attribute_namespace(const u16string& name) {
  static const char16_t* const kXLink =
      u"http://www.w3.org/1999/xlink";
  static const char16_t* const kXml =
      u"http://www.w3.org/XML/1998/namespace";
  static const char16_t* const kXmlns = u"http://www.w3.org/2000/xmlns/";
  if (name == u"xlink:actuate" || name == u"xlink:arcrole" ||
      name == u"xlink:href" || name == u"xlink:role" ||
      name == u"xlink:show" || name == u"xlink:title" ||
      name == u"xlink:type") {
    return kXLink;
  }
  if (name == u"xml:lang" || name == u"xml:space") return kXml;
  if (name == u"xmlns" || name == u"xmlns:xlink") return kXmlns;
  return u16string();
}

u16string adjust_foreign_attribute(const u16string& name) {
  for (const auto& entry : kForeignAttributeNames) {
    if (name == entry[0]) return entry[1];
  }
  return name;
}

bool ieq(u16string_view a, u16string_view b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (lower_char(a[i]) != lower_char(b[i])) return false;
  }
  return true;
}

bool is_ws_char(char16_t c) {
  return c == 0x09 || c == 0x0A || c == 0x0C || c == 0x0D || c == 0x20;
}

bool is_all_whitespace(u16string_view s) {
  for (char16_t c : s) {
    if (!is_ws_char(c)) return false;
  }
  return true;
}

bool contains_tag(const u16string& tag,
                  std::initializer_list<const char16_t*> tags) {
  for (const char16_t* t : tags) {
    if (tag == t) return true;
  }
  return false;
}

u16string comment_body(u16string_view data) {
  if (data.size() >= 7 && data.compare(0, 4, u"<!--") == 0 &&
      data.compare(data.size() - 3, 3, u"-->") == 0) {
    return u16string(data.substr(4, data.size() - 7));
  }
  return u16string(data);
}

// EdgeHTML document-mode classification (docs/EVIDENCE.md §33):
// CMarkupVersion::SetDoctype (0x1804D7D40) records the standards and
// almost-standards flags from the serialized DOCTYPE, and
// CHtml5TreeConstructor::HandleDoctypeToken (0x18041C460) rejects the explicit
// quirky PUBLIC/SYSTEM identifiers. A doctype that is neither standards nor
// almost-standards is quirks.
bool doctype_is_quirks(const HtmlToken& t) {
  if (t.force_quirks || t.data != u"html") return true;
  // Serialized the way CHtml5TreeConstructor::PushDoctype (0x18041C050)
  // passes it to CMarkupVersion::SetDoctype.
  u16string doctype = u"<!DOCTYPE ";
  doctype += t.data;
  if (t.has_public_id) {
    doctype += u"PUBLIC \"";
    doctype += t.public_id;
    doctype += u"\" ";
  }
  if (t.has_system_id) {
    if (!t.has_public_id) doctype += u"SYSTEM \"";
    doctype += t.system_id;
    doctype += u"\"";
  }
  // Almost-standards is CSS1Compat, so it outranks the quirky-ID list (which
  // also contains the classic HTML 4.0 Transitional identifier).
  if (is_almost_standards_doctype(doctype)) return false;
  if (t.has_public_id && is_quirky_public_id(t.public_id)) return true;
  if (t.has_system_id && is_quirky_system_id(t.system_id)) return true;
  return !is_standards_doctype(doctype);
}

}  // namespace

// ---- Tree builder implementation ------------------------------------------

struct HtmlParser::Impl {
  enum class Mode {
    Initial,
    BeforeHtml,
    BeforeHead,
    InHead,
    InHeadNoscript,
    AfterHead,
    InBody,
    Text,
    InTable,
    InTableText,
    InCaption,
    InColumnGroup,
    InTableBody,
    InRow,
    InCell,
    InSelect,
    InSelectInTable,
    InTemplate,
    AfterBody,
    InFrameset,
    AfterFrameset,
    AfterAfterBody,
    AfterAfterFrameset,
  };

  struct FormattingEntry {
    bool marker = false;
    Node* element = nullptr;
    u16string tag_name;
    std::vector<DomAttribute> attributes;
  };

  struct ScopeKind {
    enum Value { Default, ListItem, Button, Table };
  };

  // ---- State ----
  CHtml5Tokenizer tokenizer_;
  std::unique_ptr<Node> document_;
  Node* document_ptr_ = nullptr;
  std::vector<Node*> open_elements_;
  std::vector<FormattingEntry> active_formatting_;
  std::vector<Mode> template_modes_;
  Node* head_ = nullptr;
  Node* form_ = nullptr;
  Mode mode_ = Mode::Initial;
  Mode original_mode_ = Mode::Initial;
  bool scripting_ = true;
  bool frameset_ok_ = true;
  // One-shot flag: a token at an SVG HTML integration point is reprocessed
  // once with the HTML rules instead of the foreign-content rules.
  bool reprocess_as_html_ = false;
  bool foster_parenting_ = false;
  bool ignore_lf_ = false;
  bool stopped_ = false;
  u16string pending_table_text_;
  std::vector<TokenizerParseError> tokenizer_errors_;
  std::vector<u16string> tree_errors_;

  void error(const char16_t* message) { tree_errors_.emplace_back(message); }

  // ---- Stack helpers ----
  Node* current_node() const {
    return open_elements_.empty() ? document_ptr_ : open_elements_.back();
  }

  static bool is_html(const Node* node, u16string_view tag) {
    return node != nullptr && node->is_element() &&
           node->ns == Namespace::HTML && node->tag_name == tag;
  }

  // HTML integration points: SVG foreignObject/desc/title, MathML text
  // integration points, and annotation-xml with an HTML-ish encoding.
  static bool is_mathml_text_integration_point(const Node* node) {
    return node != nullptr && node->is_element() &&
           node->ns == Namespace::MathML &&
           (node->tag_name == u"mi" || node->tag_name == u"mo" ||
            node->tag_name == u"mn" || node->tag_name == u"ms" ||
            node->tag_name == u"mtext");
  }

  static bool is_html_integration_point(const Node* node) {
    if (node == nullptr || !node->is_element()) return false;
    if (is_mathml_text_integration_point(node)) return true;
    if (node->ns == Namespace::SVG) {
      return node->tag_name == u"foreignObject" || node->tag_name == u"desc" ||
             node->tag_name == u"title";
    }
    if (node->ns == Namespace::MathML && node->tag_name == u"annotation-xml") {
      const u16string* encoding = node->get_attribute(u"encoding");
      return encoding != nullptr &&
             (ieq(*encoding, u"text/html") ||
              ieq(*encoding, u"application/xhtml+xml"));
    }
    return false;
  }

  static bool is_special(const Node* node) {
    if (node == nullptr || !node->is_element()) return false;
    if (node->ns == Namespace::MathML) {
      return node->tag_name == u"mi" || node->tag_name == u"mo" ||
             node->tag_name == u"mn" || node->tag_name == u"ms" ||
             node->tag_name == u"mtext" || node->tag_name == u"annotation-xml";
    }
    if (node->ns == Namespace::SVG) {
      return node->tag_name == u"foreignObject" || node->tag_name == u"desc" ||
             node->tag_name == u"title";
    }
    static const char16_t* kSpecial[] = {
        u"address", u"applet", u"area",     u"article", u"aside",
        u"base",    u"basefont", u"bgsound", u"blockquote", u"body",
        u"br",      u"button", u"caption",  u"center",  u"col",
        u"colgroup",u"dd",     u"details",  u"dir",     u"div",
        u"dl",      u"dt",     u"embed",    u"fieldset",u"figcaption",
        u"figure",  u"footer", u"form",     u"frame",   u"frameset",
        u"h1",      u"h2",     u"h3",       u"h4",      u"h5",
        u"h6",      u"head",   u"header",   u"hgroup",  u"hr",
        u"html",    u"iframe", u"img",      u"input",   u"keygen",
        u"li",      u"link",   u"listing",  u"main",    u"marquee",
        u"menu",    u"meta",   u"nav",      u"noembed", u"noframes",
        u"noscript",u"object", u"ol",       u"p",       u"param",
        u"plaintext",u"pre",   u"script",   u"section", u"select",
        u"source",  u"style",  u"summary",  u"table",   u"tbody",
        u"td",      u"template",u"textarea",u"tfoot",   u"th",
        u"thead",   u"title",  u"tr",       u"track",   u"ul",
        u"wbr",     u"xmp",
    };
    for (const char16_t* t : kSpecial) {
      if (node->tag_name == t) return true;
    }
    return false;
  }

  bool in_open_stack(const Node* node) const {
    return std::find(open_elements_.begin(), open_elements_.end(), node) !=
           open_elements_.end();
  }

  int open_stack_index(const Node* node) const {
    for (std::size_t i = 0; i < open_elements_.size(); ++i) {
      if (open_elements_[i] == node) return static_cast<int>(i);
    }
    return -1;
  }

  bool in_scope_impl(u16string_view tag, ScopeKind::Value kind) const {
    for (int i = static_cast<int>(open_elements_.size()) - 1; i >= 0; --i) {
      const Node* node = open_elements_[static_cast<std::size_t>(i)];
      if (is_html(node, tag)) return true;
      if (node->ns != Namespace::HTML) {
        if (kind != ScopeKind::Table) return false;
        continue;
      }
      const u16string& t = node->tag_name;
      bool boundary = false;
      switch (kind) {
        case ScopeKind::Table:
          boundary = (t == u"html" || t == u"table" || t == u"template");
          break;
        case ScopeKind::Button:
          boundary = contains_tag(t, {u"applet", u"caption", u"html", u"table",
                                      u"td", u"th", u"marquee", u"object",
                                      u"template", u"button"});
          break;
        case ScopeKind::ListItem:
          boundary = contains_tag(t, {u"applet", u"caption", u"html", u"table",
                                      u"td", u"th", u"marquee", u"object",
                                      u"template", u"ol", u"ul"});
          break;
        default:
          boundary = contains_tag(t, {u"applet", u"caption", u"html", u"table",
                                      u"td", u"th", u"marquee", u"object",
                                      u"template"});
          break;
      }
      if (boundary) return false;
    }
    return false;
  }

  bool has_element_in_scope(const Node* target) const {
    for (int i = static_cast<int>(open_elements_.size()) - 1; i >= 0; --i) {
      const Node* node = open_elements_[static_cast<std::size_t>(i)];
      if (node == target) return true;
      if (node->ns != Namespace::HTML) return false;
      if (contains_tag(node->tag_name,
                       {u"applet", u"caption", u"html", u"table", u"td",
                        u"th", u"marquee", u"object", u"template"}))
        return false;
    }
    return false;
  }

  bool has_in_scope(u16string_view tag) const {
    return in_scope_impl(tag, ScopeKind::Default);
  }
  bool has_in_button_scope(u16string_view tag) const {
    return in_scope_impl(tag, ScopeKind::Button);
  }
  bool has_in_list_item_scope(u16string_view tag) const {
    return in_scope_impl(tag, ScopeKind::ListItem);
  }
  bool has_in_table_scope(u16string_view tag) const {
    return in_scope_impl(tag, ScopeKind::Table);
  }
  bool has_in_select_scope(u16string_view tag) const {
    for (int i = static_cast<int>(open_elements_.size()) - 1; i >= 0; --i) {
      const Node* node = open_elements_[static_cast<std::size_t>(i)];
      if (is_html(node, tag)) return true;
      if (!is_html(node, u"optgroup") && !is_html(node, u"option"))
        return false;
    }
    return false;
  }
  bool has_heading_in_scope() const {
    for (int i = static_cast<int>(open_elements_.size()) - 1; i >= 0; --i) {
      const Node* node = open_elements_[static_cast<std::size_t>(i)];
      if (node->ns == Namespace::HTML &&
          contains_tag(node->tag_name,
                       {u"h1", u"h2", u"h3", u"h4", u"h5", u"h6"})) {
        return true;
      }
      if (node->ns == Namespace::HTML &&
          contains_tag(node->tag_name,
                       {u"applet", u"caption", u"html", u"table", u"td", u"th",
                        u"marquee", u"object", u"template"})) {
        return false;
      }
    }
    return false;
  }

  void pop_until(u16string_view tag) {
    while (!open_elements_.empty()) {
      Node* node = open_elements_.back();
      open_elements_.pop_back();
      if (is_html(node, tag)) break;
    }
  }

  void pop_until_any(std::initializer_list<const char16_t*> tags) {
    while (!open_elements_.empty()) {
      Node* node = open_elements_.back();
      open_elements_.pop_back();
      bool match = false;
      if (node->ns == Namespace::HTML) {
        for (const char16_t* t : tags) {
          if (node->tag_name == t) {
            match = true;
            break;
          }
        }
      }
      if (match) break;
    }
  }

  void generate_implied_end_tags(u16string_view except = u16string_view()) {
    while (!open_elements_.empty()) {
      const Node* node = open_elements_.back();
      if (node->ns != Namespace::HTML) break;
      const u16string& t = node->tag_name;
      if (t == except) break;
      if (t == u"dd" || t == u"dt" || t == u"li" || t == u"optgroup" ||
          t == u"option" || t == u"p" || t == u"rb" || t == u"rp" ||
          t == u"rt" || t == u"rtc") {
        open_elements_.pop_back();
      } else {
        break;
      }
    }
  }

  void close_p_element() {
    generate_implied_end_tags(u"p");
    pop_until(u"p");
  }

  void clear_stack_back_to_table_context() {
    while (!open_elements_.empty()) {
      Node* node = open_elements_.back();
      if (node->ns == Namespace::HTML &&
          (node->tag_name == u"table" || node->tag_name == u"template" ||
           node->tag_name == u"html")) {
        break;
      }
      open_elements_.pop_back();
    }
  }

  void clear_stack_back_to_table_body_context() {
    while (!open_elements_.empty()) {
      Node* node = open_elements_.back();
      if (node->ns == Namespace::HTML &&
          (node->tag_name == u"tbody" || node->tag_name == u"tfoot" ||
           node->tag_name == u"thead" || node->tag_name == u"template" ||
           node->tag_name == u"html")) {
        break;
      }
      open_elements_.pop_back();
    }
  }

  void clear_stack_back_to_table_row_context() {
    while (!open_elements_.empty()) {
      Node* node = open_elements_.back();
      if (node->ns == Namespace::HTML &&
          (node->tag_name == u"tr" || node->tag_name == u"template" ||
           node->tag_name == u"html")) {
        break;
      }
      open_elements_.pop_back();
    }
  }

  // ---- Active formatting elements ----
  int active_formatting_index(const Node* node) const {
    for (int i = static_cast<int>(active_formatting_.size()) - 1; i >= 0; --i) {
      if (!active_formatting_[static_cast<std::size_t>(i)].marker &&
          active_formatting_[static_cast<std::size_t>(i)].element == node) {
        return i;
      }
    }
    return -1;
  }

  void push_active_formatting(const HtmlToken& token, Node* element) {
    (void)token;
    FormattingEntry entry;
    entry.marker = false;
    entry.element = element;
    entry.tag_name = element->tag_name;
    entry.attributes = element->attributes;
    active_formatting_.push_back(std::move(entry));
  }

  void insert_formatting_marker() {
    FormattingEntry entry;
    entry.marker = true;
    active_formatting_.push_back(std::move(entry));
  }

  void clear_active_formatting_to_marker() {
    while (!active_formatting_.empty()) {
      bool marker = active_formatting_.back().marker;
      active_formatting_.pop_back();
      if (marker) break;
    }
  }

  std::unique_ptr<Node> element_from_entry(const FormattingEntry& entry) {
    auto el = Node::make_element(entry.tag_name, Namespace::HTML);
    el->attributes = entry.attributes;
    return el;
  }

  void reconstruct_active_formatting() {
    if (active_formatting_.empty()) return;
    std::size_t i = active_formatting_.size() - 1;
    if (active_formatting_[i].marker ||
        in_open_stack(active_formatting_[i].element)) {
      return;
    }
    while (i > 0) {
      --i;
      if (active_formatting_[i].marker ||
          in_open_stack(active_formatting_[i].element)) {
        ++i;
        break;
      }
    }
    for (; i < active_formatting_.size(); ++i) {
      FormattingEntry& entry = active_formatting_[i];
      auto el = element_from_entry(entry);
      Node* ptr = insert_node(std::move(el), true);
      entry.element = ptr;
    }
  }

  // ---- Insertion ----
  Node* insertion_parent(Node** before_out) {
    *before_out = nullptr;
    Node* target = current_node();
    if (foster_parenting_ && target != nullptr && target->is_element() &&
        target->ns == Namespace::HTML &&
        contains_tag(target->tag_name,
                     {u"table", u"tbody", u"tfoot", u"thead", u"tr"})) {
      int table_index = -1;
      for (int i = static_cast<int>(open_elements_.size()) - 1; i >= 0; --i) {
        if (is_html(open_elements_[static_cast<std::size_t>(i)], u"table")) {
          table_index = i;
          break;
        }
      }
      if (table_index >= 0) {
        Node* table = open_elements_[static_cast<std::size_t>(table_index)];
        if (table->parent() != nullptr) {
          *before_out = table;
          return table->parent();
        }
        if (table_index > 0)
          return open_elements_[static_cast<std::size_t>(table_index - 1)];
      }
      if (!open_elements_.empty()) return open_elements_.front();
    }
    return target;
  }

  Node* insert_node(std::unique_ptr<Node> node, bool push_open) {
    Node* before = nullptr;
    Node* parent = insertion_parent(&before);
    if (parent == nullptr) parent = document_ptr_;
    Node* raw = node.get();
    if (before != nullptr) {
      parent->insert_before(std::move(node), before);
    } else {
      parent->append_child(std::move(node));
    }
    if (push_open) open_elements_.push_back(raw);
    return raw;
  }

  Node* insert_element_from_token(const HtmlToken& token,
                                  Namespace ns = Namespace::HTML,
                                  bool push_open = true) {
    u16string tag = token.data;
    if (ns == Namespace::SVG) tag = adjust_svg_tag_name(tag);
    auto el = Node::make_element(tag, ns);
    for (const HtmlAttribute& attr : token.attributes) {
      DomAttribute d;
      d.name = (ns == Namespace::HTML) ? attr.name
                                      : adjust_foreign_attribute(attr.name);
      d.value = attr.value;
      d.has_prefix = attr.qualified_name;
      if (ns != Namespace::HTML) d.namespace_uri = foreign_attribute_namespace(d.name);
      el->attributes.push_back(std::move(d));
    }
    return insert_node(std::move(el), push_open);
  }

  Node* insert_synthetic_element(const u16string& tag) {
    auto el = Node::make_element(tag, Namespace::HTML);
    return insert_node(std::move(el), true);
  }

  void insert_void_from_token(const HtmlToken& token) {
    insert_element_from_token(token, Namespace::HTML, false);
  }

  void insert_characters(u16string_view text) {
    if (text.empty()) return;
    Node* before = nullptr;
    Node* parent = insertion_parent(&before);
    if (parent == nullptr) parent = document_ptr_;
    if (before != nullptr) {
      // Merge with the preceding text sibling when possible.
      Node* prev = nullptr;
      for (const auto& child : parent->children()) {
        if (child.get() == before) break;
        prev = child.get();
      }
      if (prev != nullptr && prev->is_text()) {
        prev->data.append(text);
      } else {
        parent->insert_before(Node::make_text(text), before);
      }
    } else {
      parent->append_text(text);
    }
  }

  void insert_comment(const HtmlToken& token, Node* override_parent = nullptr) {
    auto node = Node::make_comment(comment_body(token.data));
    if (override_parent != nullptr) {
      override_parent->append_child(std::move(node));
      return;
    }
    Node* before = nullptr;
    Node* parent = insertion_parent(&before);
    if (parent == nullptr) parent = document_ptr_;
    if (before != nullptr) {
      parent->insert_before(std::move(node), before);
    } else {
      parent->append_child(std::move(node));
    }
  }

  static void merge_attributes(Node* element, const HtmlToken& token) {
    for (const HtmlAttribute& attr : token.attributes) {
      if (!element->has_attribute(attr.name)) {
        element->set_attribute(attr.name, attr.value);
      }
    }
  }

  void enter_text_mode(Mode original, TokenizerState tokenizer_state) {
    tokenizer_.set_state(tokenizer_state);
    original_mode_ = original;
    mode_ = Mode::Text;
  }

  void reset_insertion_mode() {
    for (int i = static_cast<int>(open_elements_.size()) - 1; i >= 0; --i) {
      Node* node = open_elements_[static_cast<std::size_t>(i)];
      bool last = (i == 0);
      if (node->ns != Namespace::HTML) {
        if (last) {
          mode_ = Mode::InBody;
          return;
        }
        continue;
      }
      const u16string& tag = node->tag_name;
      if (tag == u"select") {
        mode_ = Mode::InSelect;
        return;
      }
      if ((tag == u"td" || tag == u"th") && !last) {
        mode_ = Mode::InCell;
        return;
      }
      if (tag == u"tr") {
        mode_ = Mode::InRow;
        return;
      }
      if (tag == u"tbody" || tag == u"thead" || tag == u"tfoot") {
        mode_ = Mode::InTableBody;
        return;
      }
      if (tag == u"caption") {
        mode_ = Mode::InCaption;
        return;
      }
      if (tag == u"colgroup") {
        mode_ = Mode::InColumnGroup;
        return;
      }
      if (tag == u"table") {
        mode_ = Mode::InTable;
        return;
      }
      if (tag == u"template") {
        mode_ = template_modes_.empty() ? Mode::InBody : template_modes_.back();
        return;
      }
      if (tag == u"head" && !last) {
        mode_ = Mode::InHead;
        return;
      }
      if (tag == u"body") {
        mode_ = Mode::InBody;
        return;
      }
      if (tag == u"frameset") {
        mode_ = Mode::InFrameset;
        return;
      }
      if (tag == u"html") {
        mode_ = (head_ == nullptr) ? Mode::BeforeHead : Mode::AfterHead;
        return;
      }
      if (last) {
        mode_ = Mode::InBody;
        return;
      }
    }
    mode_ = Mode::InBody;
  }

  // ---- Adoption agency algorithm ----
  void detach_and_append(Node* node, Node* new_parent, Node* before = nullptr) {
    if (node == nullptr || new_parent == nullptr) return;
    std::unique_ptr<Node> owned;
    if (node->parent() != nullptr) owned = node->parent()->remove_child(node);
    if (!owned) return;
    if (before != nullptr) new_parent->insert_before(std::move(owned), before);
    else new_parent->append_child(std::move(owned));
  }

  // AdoptionAgencyAlgorithm (0x18018E770): the final insert uses the
  // "appropriate place for inserting a node" with the common ancestor as
  // override target, so a table-related target foster-parents instead.
  void insert_appropriately(Node* node, Node* target) {
    if (node == nullptr || target == nullptr) return;
    if (target->is_element() && target->ns == Namespace::HTML &&
        contains_tag(target->tag_name,
                     {u"table", u"tbody", u"tfoot", u"thead", u"tr"})) {
      Node* table = nullptr;
      for (int i = static_cast<int>(open_elements_.size()) - 1; i >= 0; --i) {
        if (is_html(open_elements_[static_cast<std::size_t>(i)], u"table")) {
          table = open_elements_[static_cast<std::size_t>(i)];
          break;
        }
      }
      if (table != nullptr && table->parent() != nullptr) {
        detach_and_append(node, table->parent(), table);
        return;
      }
    }
    detach_and_append(node, target);
  }

  void adoption_agency(const u16string& subject) {
    Node* cur = current_node();
    if (cur != nullptr && is_html(cur, subject) &&
        active_formatting_index(cur) < 0) {
      open_elements_.pop_back();
      return;
    }
    for (int outer = 0; outer < 8; ++outer) {
      // Find formatting element after last marker.
      int fmt_index = -1;
      for (int i = static_cast<int>(active_formatting_.size()) - 1; i >= 0;
           --i) {
        if (active_formatting_[static_cast<std::size_t>(i)].marker) break;
        if (active_formatting_[static_cast<std::size_t>(i)].tag_name ==
            subject) {
          fmt_index = i;
          break;
        }
      }
      if (fmt_index < 0) {
        // Fall back to "any other end tag".
        for (int i = static_cast<int>(open_elements_.size()) - 1; i >= 0; --i) {
          Node* node = open_elements_[static_cast<std::size_t>(i)];
          if (is_html(node, subject)) {
            generate_implied_end_tags(subject);
            while (static_cast<int>(open_elements_.size()) > i)
              open_elements_.pop_back();
            return;
          }
          if (is_special(node)) return;
        }
        return;
      }
      Node* fmt = active_formatting_[static_cast<std::size_t>(fmt_index)].element;
      if (fmt == nullptr || !in_open_stack(fmt)) {
        active_formatting_.erase(active_formatting_.begin() + fmt_index);
        return;
      }
      if (!has_in_scope(subject)) return;
      int fmt_stack_index = open_stack_index(fmt);
      if (fmt_stack_index < 0) return;

      // Furthest block: topmost special element below fmt in the stack.
      int furthest_index = -1;
      for (int i = fmt_stack_index + 1;
           i < static_cast<int>(open_elements_.size()); ++i) {
        if (is_special(open_elements_[static_cast<std::size_t>(i)])) {
          furthest_index = i;
          break;
        }
      }
      if (furthest_index < 0) {
        while (static_cast<int>(open_elements_.size()) > fmt_stack_index)
          open_elements_.pop_back();
        active_formatting_.erase(active_formatting_.begin() + fmt_index);
        return;
      }
      Node* furthest_block = open_elements_[static_cast<std::size_t>(furthest_index)];
      Node* common_ancestor =
          fmt_stack_index > 0
              ? open_elements_[static_cast<std::size_t>(fmt_stack_index - 1)]
              : document_ptr_;
      int bookmark = fmt_index;
      Node* node = furthest_block;
      Node* last_node = furthest_block;
      int node_stack_index = furthest_index;
      // EdgeHTML caps this inner loop at three iterations (0x18018E770).
      for (int inner = 0; inner < 3; ++inner) {
        --node_stack_index;
        if (node_stack_index < fmt_stack_index) break;
        node = open_elements_[static_cast<std::size_t>(node_stack_index)];
        if (node == fmt) break;
        int node_fmt_index = active_formatting_index(node);
        if (node_fmt_index < 0) {
          open_elements_.erase(open_elements_.begin() + node_stack_index);
          --furthest_index;
          continue;
        }
        FormattingEntry& entry =
            active_formatting_[static_cast<std::size_t>(node_fmt_index)];
        auto new_el = element_from_entry(entry);
        Node* new_ptr = new_el.get();
        entry.element = new_ptr;
        open_elements_[static_cast<std::size_t>(node_stack_index)] = new_ptr;
        node = new_ptr;
        if (last_node == furthest_block) bookmark = node_fmt_index + 1;
        detach_and_append(last_node, node);
        last_node = node;
      }
      insert_appropriately(last_node, common_ancestor);
      auto new_fmt_el = Node::make_element(fmt->tag_name, Namespace::HTML);
      new_fmt_el->attributes = fmt->attributes;
      Node* new_fmt = new_fmt_el.get();
      // Move all children of furthest_block into new_fmt.
      while (!furthest_block->children().empty()) {
        std::unique_ptr<Node> child =
            furthest_block->remove_child(furthest_block->children().front().get());
        if (child) new_fmt->append_child(std::move(child));
      }
      furthest_block->append_child(std::move(new_fmt_el));
      // Remove fmt from active formatting and insert new entry at bookmark.
      active_formatting_.erase(active_formatting_.begin() + fmt_index);
      if (bookmark > static_cast<int>(active_formatting_.size()))
        bookmark = static_cast<int>(active_formatting_.size());
      FormattingEntry replacement;
      replacement.element = new_fmt;
      replacement.tag_name = new_fmt->tag_name;
      replacement.attributes = new_fmt->attributes;
      active_formatting_.insert(active_formatting_.begin() + bookmark,
                                std::move(replacement));
      // Remove fmt from open stack and insert new_fmt immediately below the
      // furthest block in the stack (i.e. just above it / more recent).
      int fmt_pos = open_stack_index(fmt);
      if (fmt_pos >= 0) open_elements_.erase(open_elements_.begin() + fmt_pos);
      int fb_pos = open_stack_index(furthest_block);
      if (fb_pos >= 0) {
        open_elements_.insert(open_elements_.begin() + fb_pos + 1, new_fmt);
      }
      return;
    }
  }

  // ---- Token handlers ----
  bool handle_initial(HtmlToken& token) {
    if (token.type == HtmlTokenType::Character) {
      if (is_all_whitespace(token.data)) return false;
    } else if (token.type == HtmlTokenType::Comment) {
      document_ptr_->append_child(Node::make_comment(comment_body(token.data)));
      return false;
    } else if (token.type == HtmlTokenType::DOCTYPE) {
      auto dt = Node::make_doctype(token.data, token.public_id, token.system_id);
      dt->force_quirks = token.force_quirks;
      document_ptr_->quirks_mode = doctype_is_quirks(token);
      document_ptr_->append_child(std::move(dt));
      mode_ = Mode::BeforeHtml;
      return false;
    }
    document_ptr_->quirks_mode = true;
    mode_ = Mode::BeforeHtml;
    return true;
  }

  bool handle_before_html(HtmlToken& token) {
    if (token.type == HtmlTokenType::DOCTYPE) return false;
    if (token.type == HtmlTokenType::Comment) {
      document_ptr_->append_child(Node::make_comment(comment_body(token.data)));
      return false;
    }
    if (token.type == HtmlTokenType::Character &&
        is_all_whitespace(token.data)) {
      return false;
    }
    if (token.type == HtmlTokenType::StartTag && token.data == u"html") {
      Node* el = insert_element_from_token(token);
      (void)el;
      mode_ = Mode::BeforeHead;
      return false;
    }
    if (token.type == HtmlTokenType::EndTag &&
        !contains_tag(token.data, {u"head", u"body", u"html", u"br"})) {
      return false;
    }
    insert_synthetic_element(u"html");
    mode_ = Mode::BeforeHead;
    return true;
  }

  bool handle_before_head(HtmlToken& token) {
    if (token.type == HtmlTokenType::Character &&
        is_all_whitespace(token.data)) {
      return false;
    }
    if (token.type == HtmlTokenType::Comment) {
      insert_comment(token);
      return false;
    }
    if (token.type == HtmlTokenType::DOCTYPE) return false;
    if (token.type == HtmlTokenType::StartTag && token.data == u"html") {
      return handle_in_body(token);
    }
    if (token.type == HtmlTokenType::StartTag && token.data == u"head") {
      head_ = insert_element_from_token(token);
      mode_ = Mode::InHead;
      return false;
    }
    if (token.type == HtmlTokenType::EndTag &&
        !contains_tag(token.data, {u"head", u"body", u"html", u"br"})) {
      return false;
    }
    head_ = insert_synthetic_element(u"head");
    mode_ = Mode::InHead;
    return true;
  }

  bool handle_in_head(HtmlToken& token) {
    if (token.type == HtmlTokenType::Character) {
      if (is_all_whitespace(token.data)) {
        insert_characters(token.data);
        return false;
      }
      // Fall through to anything else.
    } else if (token.type == HtmlTokenType::Comment) {
      insert_comment(token);
      return false;
    } else if (token.type == HtmlTokenType::DOCTYPE) {
      return false;
    } else if (token.type == HtmlTokenType::StartTag) {
      const u16string& tag = token.data;
      if (tag == u"html") return handle_in_body(token);
      if (contains_tag(tag, {u"base", u"basefont", u"bgsound", u"link",
                             u"meta"})) {
        insert_void_from_token(token);
        return false;
      }
      if (tag == u"title") {
        insert_element_from_token(token);
        enter_text_mode(mode_, TokenizerState::RCDATAState);
        return false;
      }
      if (tag == u"noscript") {
        insert_element_from_token(token);
        if (scripting_) {
          enter_text_mode(mode_, TokenizerState::RAWTEXTState);
        } else {
          mode_ = Mode::InHeadNoscript;
        }
        return false;
      }
      if (tag == u"noframes" || tag == u"style") {
        insert_element_from_token(token);
        enter_text_mode(mode_, TokenizerState::RAWTEXTState);
        return false;
      }
      if (tag == u"script") {
        insert_element_from_token(token);
        enter_text_mode(mode_, TokenizerState::ScriptDataState);
        return false;
      }
      if (tag == u"template") {
        insert_element_from_token(token);
        insert_formatting_marker();
        frameset_ok_ = false;
        mode_ = Mode::InTemplate;
        template_modes_.push_back(Mode::InTemplate);
        return false;
      }
      if (tag == u"head") return false;
    } else if (token.type == HtmlTokenType::EndTag) {
      const u16string& tag = token.data;
      if (tag == u"head") {
        if (!open_elements_.empty()) open_elements_.pop_back();
        mode_ = Mode::AfterHead;
        return false;
      }
      if (tag == u"template") {
        if (!has_in_scope(u"template")) return false;
        generate_implied_end_tags();
        pop_until(u"template");
        clear_active_formatting_to_marker();
        if (!template_modes_.empty()) template_modes_.pop_back();
        reset_insertion_mode();
        return false;
      }
      if (contains_tag(tag, {u"body", u"html", u"br"})) {
        // Anything else below.
      } else {
        return false;
      }
    }
    // Anything else.
    if (!open_elements_.empty()) open_elements_.pop_back();
    mode_ = Mode::AfterHead;
    return true;
  }

  bool handle_in_head_noscript(HtmlToken& token) {
    if (token.type == HtmlTokenType::DOCTYPE) return false;
    if (token.type == HtmlTokenType::StartTag) {
      const u16string& tag = token.data;
      if (tag == u"html") return handle_in_body(token);
      if (contains_tag(tag, {u"basefont", u"bgsound", u"link", u"meta",
                             u"noframes", u"style"})) {
        return handle_in_head(token);
      }
      if (tag == u"head" || tag == u"noscript") return false;
    } else if (token.type == HtmlTokenType::EndTag) {
      if (token.data == u"noscript") {
        if (!open_elements_.empty()) open_elements_.pop_back();
        mode_ = Mode::InHead;
        return false;
      }
      if (token.data != u"br") return false;
    } else if (token.type == HtmlTokenType::Comment ||
               (token.type == HtmlTokenType::Character &&
                is_all_whitespace(token.data))) {
      return handle_in_head(token);
    }
    if (!open_elements_.empty()) open_elements_.pop_back();
    mode_ = Mode::InHead;
    return true;
  }

  bool handle_after_head(HtmlToken& token) {
    if (token.type == HtmlTokenType::Character &&
        is_all_whitespace(token.data)) {
      insert_characters(token.data);
      return false;
    }
    if (token.type == HtmlTokenType::Comment) {
      insert_comment(token);
      return false;
    }
    if (token.type == HtmlTokenType::DOCTYPE) return false;
    if (token.type == HtmlTokenType::StartTag) {
      const u16string& tag = token.data;
      if (tag == u"html") return handle_in_body(token);
      if (tag == u"body") {
        insert_element_from_token(token);
        frameset_ok_ = false;
        mode_ = Mode::InBody;
        return false;
      }
      if (tag == u"frameset") {
        insert_element_from_token(token);
        mode_ = Mode::InFrameset;
        return false;
      }
      if (contains_tag(tag, {u"base", u"basefont", u"bgsound", u"link",
                             u"meta", u"noframes", u"script", u"style",
                             u"template", u"title"})) {
        if (head_ != nullptr) open_elements_.push_back(head_);
        bool again = handle_in_head(token);
        auto it = std::find(open_elements_.begin(), open_elements_.end(), head_);
        if (it != open_elements_.end()) open_elements_.erase(it);
        return again;
      }
      if (tag == u"head") return false;
    } else if (token.type == HtmlTokenType::EndTag) {
      if (token.data == u"template") return handle_in_head(token);
      if (!contains_tag(token.data, {u"body", u"html", u"br"})) return false;
    }
    insert_synthetic_element(u"body");
    mode_ = Mode::InBody;
    return true;
  }

  bool handle_in_body(HtmlToken& token) {
    if (token.type == HtmlTokenType::Character) {
      // HandleCharacterToken (0x1804FB550): a character token starting with
      // U+0000 is a parse error; the NUL itself is not inserted.
      if (!token.data.empty() && token.data[0] == 0)
        error(u"null character");
      u16string filtered;
      filtered.reserve(token.data.size());
      for (char16_t c : token.data) {
        if (c != 0) filtered.push_back(c);
      }
      if (filtered.empty()) return false;
      if (!is_all_whitespace(filtered)) frameset_ok_ = false;
      reconstruct_active_formatting();
      insert_characters(filtered);
      return false;
    }
    if (token.type == HtmlTokenType::Comment) {
      insert_comment(token);
      return false;
    }
    if (token.type == HtmlTokenType::DOCTYPE) return false;
    if (token.type == HtmlTokenType::EndOfFile) {
      if (!template_modes_.empty()) return handle_in_template(token);
      stopped_ = true;
      return false;
    }

    // Foreign content: inherit namespace from the current node.
    Node* cur = current_node();
    if (cur != nullptr && cur->ns != Namespace::HTML &&
        !reprocess_as_html_) {
      if (token.type == HtmlTokenType::StartTag) {
        // At an HTML integration point the token is reprocessed with the
        // rules of the current insertion mode; at a MathML text integration
        // point mglyph/malignmark stay in the MathML namespace.
        if (is_html_integration_point(cur) &&
            !(is_mathml_text_integration_point(cur) &&
              contains_tag(token.data, {u"mglyph", u"malignmark"}))) {
          reprocess_as_html_ = true;
          return true;
        }
        Node* el = insert_element_from_token(token, cur->ns);
        (void)el;
        if (token.self_closing) open_elements_.pop_back();
        return false;
      }
      if (token.type == HtmlTokenType::EndTag) {
        for (int i = static_cast<int>(open_elements_.size()) - 1; i >= 0; --i) {
          Node* node = open_elements_[static_cast<std::size_t>(i)];
          if (node->ns == Namespace::HTML) break;
          if (ieq(node->tag_name, token.data)) {
            while (static_cast<int>(open_elements_.size()) > i)
              open_elements_.pop_back();
            return false;
          }
        }
      }
    }
    reprocess_as_html_ = false;

    if (token.type == HtmlTokenType::StartTag) {
      const u16string& tag = token.data;
      if (tag == u"html") {
        if (!has_in_scope(u"template")) {
          // MergeAttrsForHtml (0x180C45650): attributes are merged into the
          // existing html element and a parse error is reported.
          error(u"html start tag");
          Node* html = document_ptr_->document_element();
          if (html != nullptr) merge_attributes(html, token);
        }
        return false;
      }
      if (contains_tag(tag, {u"base", u"basefont", u"bgsound", u"link",
                             u"meta", u"noframes", u"script", u"style",
                             u"template", u"title"})) {
        return handle_in_head(token);
      }
      if (tag == u"body") {
        if (open_elements_.size() < 2 ||
            !is_html(open_elements_[1], u"body") ||
            has_in_scope(u"template")) {
          return false;
        }
        // MergeAttrsForBody (0x180C45590): merge and report a parse error.
        error(u"body start tag");
        merge_attributes(open_elements_[1], token);
        frameset_ok_ = false;
        return false;
      }
      if (tag == u"frameset") {
        if (!frameset_ok_ || open_elements_.size() < 2 ||
            !is_html(open_elements_[1], u"body") ||
            has_in_scope(u"template")) {
          return false;
        }
        Node* body = open_elements_[1];
        if (body->parent() != nullptr) body->parent()->remove_child(body);
        while (open_elements_.size() > 1) open_elements_.pop_back();
        insert_element_from_token(token);
        mode_ = Mode::InFrameset;
        return false;
      }
      if (contains_tag(tag, {u"address", u"article", u"aside", u"blockquote",
                             u"center", u"details", u"dialog", u"dir", u"div",
                             u"dl", u"fieldset", u"figcaption", u"figure",
                             u"footer", u"header", u"hgroup", u"main",
                             u"menu", u"nav", u"ol", u"p", u"section",
                             u"summary", u"ul"})) {
        if (has_in_button_scope(u"p")) close_p_element();
        insert_element_from_token(token);
        return false;
      }
      if (contains_tag(tag, {u"h1", u"h2", u"h3", u"h4", u"h5", u"h6"})) {
        if (has_in_button_scope(u"p")) close_p_element();
        Node* cn = current_node();
        if (cn != nullptr && cn->ns == Namespace::HTML &&
            contains_tag(cn->tag_name,
                         {u"h1", u"h2", u"h3", u"h4", u"h5", u"h6"})) {
          open_elements_.pop_back();
        }
        insert_element_from_token(token);
        return false;
      }
      if (tag == u"pre" || tag == u"listing") {
        if (has_in_button_scope(u"p")) close_p_element();
        insert_element_from_token(token);
        ignore_lf_ = true;
        frameset_ok_ = false;
        return false;
      }
      if (tag == u"form") {
        // EdgeHTML HandleStartForm (0x18018AE60): a nested form is still
        // inserted; the form pointer is only replaced when no template is
        // open (the original checks the template element on the stack).
        bool template_on_stack = false;
        for (Node* node : open_elements_) {
          if (is_html(node, u"template")) {
            template_on_stack = true;
            break;
          }
        }
        if (form_ != nullptr && !template_on_stack)
          error(u"form element pointer");
        if (has_in_button_scope(u"p")) close_p_element();
        Node* el = insert_element_from_token(token);
        if (!template_on_stack) form_ = el;
        return false;
      }
      if (tag == u"li") {
        frameset_ok_ = false;
        for (int i = static_cast<int>(open_elements_.size()) - 1; i >= 0; --i) {
          Node* node = open_elements_[static_cast<std::size_t>(i)];
          if (is_html(node, u"li")) {
            generate_implied_end_tags(u"li");
            pop_until(u"li");
            break;
          }
          if (is_special(node) && !is_html(node, u"address") &&
              !is_html(node, u"div") && !is_html(node, u"p")) {
            break;
          }
        }
        if (has_in_button_scope(u"p")) close_p_element();
        insert_element_from_token(token);
        return false;
      }
      if (tag == u"dd" || tag == u"dt") {
        frameset_ok_ = false;
        for (int i = static_cast<int>(open_elements_.size()) - 1; i >= 0; --i) {
          Node* node = open_elements_[static_cast<std::size_t>(i)];
          if (is_html(node, u"dd") || is_html(node, u"dt")) {
            generate_implied_end_tags(node->tag_name);
            pop_until(node->tag_name);
            break;
          }
          if (is_special(node) && !is_html(node, u"address") &&
              !is_html(node, u"div") && !is_html(node, u"p")) {
            break;
          }
        }
        if (has_in_button_scope(u"p")) close_p_element();
        insert_element_from_token(token);
        return false;
      }
      if (tag == u"plaintext") {
        if (has_in_button_scope(u"p")) close_p_element();
        insert_element_from_token(token);
        tokenizer_.set_state(TokenizerState::PLAINTEXTState);
        return false;
      }
      if (tag == u"button") {
        if (has_in_scope(u"button")) {
          // StartButton (0x180246EE0): parse error when a button is in scope.
          error(u"nested button");
          generate_implied_end_tags();
          pop_until(u"button");
        }
        reconstruct_active_formatting();
        insert_element_from_token(token);
        frameset_ok_ = false;
        return false;
      }
      if (tag == u"a") {
        // EdgeHTML StartAnchor (0x18018E610): report a parse error when an
        // <a> is already in the active formatting list, but do not run the
        // adoption agency algorithm or remove it - a nested <a> is inserted.
        for (int i = static_cast<int>(active_formatting_.size()) - 1; i >= 0;
             --i) {
          const FormattingEntry& entry =
              active_formatting_[static_cast<std::size_t>(i)];
          if (entry.marker) break;
          if (entry.tag_name == u"a") {
            error(u"nested a element");
            break;
          }
        }
        reconstruct_active_formatting();
        Node* el = insert_element_from_token(token);
        push_active_formatting(token, el);
        return false;
      }
      if (contains_tag(tag, {u"b", u"big", u"code", u"em", u"font", u"i",
                             u"s", u"small", u"strike", u"strong", u"tt",
                             u"u"})) {
        reconstruct_active_formatting();
        Node* el = insert_element_from_token(token);
        push_active_formatting(token, el);
        return false;
      }
      if (tag == u"nobr") {
        reconstruct_active_formatting();
        if (has_in_scope(u"nobr")) {
          adoption_agency(u"nobr");
          reconstruct_active_formatting();
        }
        Node* el = insert_element_from_token(token);
        push_active_formatting(token, el);
        return false;
      }
      if (contains_tag(tag, {u"applet", u"marquee", u"object"})) {
        reconstruct_active_formatting();
        insert_element_from_token(token);
        insert_formatting_marker();
        frameset_ok_ = false;
        return false;
      }
      if (tag == u"table") {
        if (!document_ptr_->quirks_mode && has_in_button_scope(u"p")) {
          close_p_element();
        }
        insert_element_from_token(token);
        frameset_ok_ = false;
        mode_ = Mode::InTable;
        return false;
      }
      if (contains_tag(tag, {u"area", u"br", u"embed", u"img", u"keygen",
                             u"wbr"})) {
        reconstruct_active_formatting();
        insert_void_from_token(token);
        frameset_ok_ = false;
        return false;
      }
      if (tag == u"input") {
        reconstruct_active_formatting();
        insert_void_from_token(token);
        const u16string* type = nullptr;
        for (const HtmlAttribute& attr : token.attributes) {
          if (ieq(attr.name, u"type")) {
            type = &attr.value;
            break;
          }
        }
        if (type == nullptr || !ieq(*type, u"hidden")) frameset_ok_ = false;
        return false;
      }
      if (contains_tag(tag, {u"param", u"source", u"track"})) {
        insert_void_from_token(token);
        return false;
      }
      if (tag == u"hr") {
        if (has_in_button_scope(u"p")) close_p_element();
        insert_void_from_token(token);
        frameset_ok_ = false;
        return false;
      }
      if (tag == u"image") {
        token.data = u"img";
        return true;
      }
      if (tag == u"textarea") {
        insert_element_from_token(token);
        ignore_lf_ = true;
        enter_text_mode(mode_, TokenizerState::RCDATAState);
        frameset_ok_ = false;
        return false;
      }
      if (tag == u"xmp") {
        if (has_in_button_scope(u"p")) close_p_element();
        reconstruct_active_formatting();
        frameset_ok_ = false;
        insert_element_from_token(token);
        enter_text_mode(mode_, TokenizerState::RAWTEXTState);
        return false;
      }
      if (tag == u"iframe") {
        frameset_ok_ = false;
        insert_element_from_token(token);
        enter_text_mode(mode_, TokenizerState::RAWTEXTState);
        return false;
      }
      if (tag == u"noembed" || (tag == u"noscript" && scripting_)) {
        insert_element_from_token(token);
        enter_text_mode(mode_, TokenizerState::RAWTEXTState);
        return false;
      }
      if (tag == u"select") {
        reconstruct_active_formatting();
        insert_element_from_token(token);
        frameset_ok_ = false;
        if (mode_ == Mode::InTable || mode_ == Mode::InCaption ||
            mode_ == Mode::InTableBody || mode_ == Mode::InRow ||
            mode_ == Mode::InCell) {
          mode_ = Mode::InSelectInTable;
        } else {
          mode_ = Mode::InSelect;
        }
        return false;
      }
      if (tag == u"optgroup" || tag == u"option") {
        if (is_html(current_node(), u"option")) open_elements_.pop_back();
        reconstruct_active_formatting();
        insert_element_from_token(token);
        return false;
      }
      if (tag == u"rb" || tag == u"rtc") {
        if (has_in_scope(u"ruby")) generate_implied_end_tags();
        insert_element_from_token(token);
        return false;
      }
      if (tag == u"rp" || tag == u"rt") {
        if (has_in_scope(u"ruby")) generate_implied_end_tags(u"rtc");
        insert_element_from_token(token);
        return false;
      }
      if (tag == u"math" || tag == u"svg") {
        reconstruct_active_formatting();
        Node* el = insert_element_from_token(
            token, tag == u"math" ? Namespace::MathML : Namespace::SVG);
        (void)el;
        if (token.self_closing) open_elements_.pop_back();
        return false;
      }
      if (contains_tag(tag, {u"caption", u"col", u"colgroup", u"frame",
                             u"head", u"tbody", u"td", u"tfoot", u"th",
                             u"thead", u"tr"})) {
        return false;
      }
      // Any other start tag.
      reconstruct_active_formatting();
      insert_element_from_token(token);
      return false;
    }

    if (token.type == HtmlTokenType::EndTag) {
      const u16string& tag = token.data;
      if (tag == u"template") return handle_in_head(token);
      if (tag == u"body" || tag == u"html") {
        // EndBodyToken (0x1804C66A0): a missing body in scope is a parse
        // error, but EdgeHTML still switches to the after-body mode. For
        // </html>, EndHtmlToken (0x18031CA90) then reprocesses the token.
        if (!has_in_scope(u"body")) error(u"body end tag not in scope");
        mode_ = Mode::AfterBody;
        return tag == u"html";
      }
      if (contains_tag(tag, {u"address", u"article", u"aside", u"blockquote",
                             u"button", u"center", u"details", u"dialog",
                             u"dir", u"div", u"dl", u"fieldset", u"figcaption",
                             u"figure", u"footer", u"header", u"hgroup",
                             u"listing", u"main", u"menu", u"nav", u"ol",
                             u"pre", u"section", u"summary", u"ul"})) {
        if (!has_in_scope(tag)) {
          // CloseUpToTargetWithScope (0x1804C13D0): EdgeHTML reports a parse
          // error and continues popping. MSEdge+ stops here to keep the
          // stack sane; only the error is ported.
          error(u"end tag not in scope");
          return false;
        }
        generate_implied_end_tags();
        pop_until(tag);
        return false;
      }
      if (tag == u"form") {
        if (!has_in_scope(u"template")) {
          // EndFormToken (0x18018EF50): clear the form pointer, then after
          // implied end tags pop the CURRENT node - not the form element.
          Node* node = form_;
          form_ = nullptr;
          if (node == nullptr || !has_element_in_scope(node)) {
            error(u"form end tag");
            return false;
          }
          generate_implied_end_tags();
          if (current_node() != node) error(u"form end tag");
          if (!open_elements_.empty()) open_elements_.pop_back();
          return false;
        }
        if (!has_in_scope(u"form")) {
          error(u"form end tag");
          return false;
        }
        generate_implied_end_tags();
        // EndFormToken (0x18018EF50): parse error unless the current node is
        // the form element, then pop up to and including it.
        if (current_node() == nullptr || current_node()->tag_name != u"form")
          error(u"form end tag");
        pop_until(u"form");
        return false;
      }
      if (tag == u"p") {
        if (!has_in_button_scope(u"p")) {
          insert_synthetic_element(u"p");
        }
        close_p_element();
        return false;
      }
      if (tag == u"li") {
        if (!has_in_list_item_scope(u"li")) return false;
        generate_implied_end_tags(u"li");
        pop_until(u"li");
        return false;
      }
      if (tag == u"dd" || tag == u"dt") {
        if (!has_in_scope(tag)) return false;
        generate_implied_end_tags(tag);
        pop_until(tag);
        return false;
      }
      if (contains_tag(tag, {u"h1", u"h2", u"h3", u"h4", u"h5", u"h6"})) {
        if (!has_heading_in_scope()) return false;
        generate_implied_end_tags();
        pop_until_any({u"h1", u"h2", u"h3", u"h4", u"h5", u"h6"});
        return false;
      }
      if (tag == u"head") {
        // EdgeHTML's in-body CloseHeader (0x18018D1D0) is the end-tag
        // handler for head and h2..h6 (the dispatch table at 0x13ecc80):
        // it pops elements until one of that family has been popped, and
        // stops when PopElement refuses (the root). Its parse errors (1509
        // when no family member is found, 1508 when the current node is not
        // the token's tag) are not modeled.
        while (open_elements_.size() > 1) {
          Node* node = open_elements_.back();
          open_elements_.pop_back();
          if (is_html(node, u"head") ||
              contains_tag(node->tag_name,
                           {u"h2", u"h3", u"h4", u"h5", u"h6"})) {
            return false;
          }
        }
        return false;
      }
      if (contains_tag(tag, {u"a", u"b", u"big", u"code", u"em", u"font",
                             u"i", u"nobr", u"s", u"small", u"strike",
                             u"strong", u"tt", u"u"})) {
        adoption_agency(tag);
        return false;
      }
      if (contains_tag(tag, {u"applet", u"marquee", u"object"})) {
        if (!has_in_scope(tag)) return false;
        generate_implied_end_tags();
        pop_until(tag);
        clear_active_formatting_to_marker();
        return false;
      }
      if (tag == u"br") {
        // EndBrToken (0x18031EF60): parse error, then the <br> start-tag
        // behaviour (CreateEmptyElementAfterReconstruct).
        error(u"end tag br");
        HtmlToken br;
        br.type = HtmlTokenType::StartTag;
        br.data = u"br";
        return handle_in_body(br);
      }
      // Any other end tag.
      for (int i = static_cast<int>(open_elements_.size()) - 1; i >= 0; --i) {
        Node* node = open_elements_[static_cast<std::size_t>(i)];
        if (is_html(node, tag)) {
          generate_implied_end_tags(tag);
          while (static_cast<int>(open_elements_.size()) > i)
            open_elements_.pop_back();
          return false;
        }
        if (is_special(node)) return false;
      }
      return false;
    }
    return false;
  }

  bool handle_text(HtmlToken& token) {
    if (token.type == HtmlTokenType::Character) {
      insert_characters(token.data);
      return false;
    }
    if (token.type == HtmlTokenType::EndOfFile) {
      error(u"unexpected EOF in text element");
      if (!open_elements_.empty()) open_elements_.pop_back();
      mode_ = original_mode_;
      return true;
    }
    if (token.type == HtmlTokenType::EndTag) {
      if (!open_elements_.empty()) open_elements_.pop_back();
      mode_ = original_mode_;
      return false;
    }
    return false;
  }

  bool handle_in_table(HtmlToken& token) {
    if (token.type == HtmlTokenType::Character) {
      Node* cur = current_node();
      if (is_html(cur, u"table") || is_html(cur, u"tbody") ||
          is_html(cur, u"tfoot") || is_html(cur, u"thead") ||
          is_html(cur, u"tr")) {
        pending_table_text_.clear();
        original_mode_ = mode_;
        mode_ = Mode::InTableText;
        return true;
      }
    } else if (token.type == HtmlTokenType::Comment) {
      insert_comment(token);
      return false;
    } else if (token.type == HtmlTokenType::DOCTYPE) {
      return false;
    } else if (token.type == HtmlTokenType::StartTag) {
      const u16string& tag = token.data;
      if (tag == u"caption") {
        clear_stack_back_to_table_context();
        insert_formatting_marker();
        insert_element_from_token(token);
        mode_ = Mode::InCaption;
        return false;
      }
      if (tag == u"colgroup") {
        clear_stack_back_to_table_context();
        insert_element_from_token(token);
        mode_ = Mode::InColumnGroup;
        return false;
      }
      if (tag == u"col") {
        clear_stack_back_to_table_context();
        insert_synthetic_element(u"colgroup");
        mode_ = Mode::InColumnGroup;
        return true;
      }
      if (contains_tag(tag, {u"tbody", u"tfoot", u"thead"})) {
        clear_stack_back_to_table_context();
        insert_element_from_token(token);
        mode_ = Mode::InTableBody;
        return false;
      }
      if (contains_tag(tag, {u"td", u"th", u"tr"})) {
        clear_stack_back_to_table_context();
        insert_synthetic_element(u"tbody");
        mode_ = Mode::InTableBody;
        return true;
      }
      if (tag == u"table") {
        if (!has_in_table_scope(u"table")) return false;
        pop_until(u"table");
        reset_insertion_mode();
        return true;
      }
      if (contains_tag(tag, {u"style", u"script", u"template"})) {
        return handle_in_head(token);
      }
      if (tag == u"input") {
        const u16string* type = nullptr;
        for (const HtmlAttribute& attr : token.attributes) {
          if (ieq(attr.name, u"type")) {
            type = &attr.value;
            break;
          }
        }
        if (type != nullptr && ieq(*type, u"hidden")) {
          insert_void_from_token(token);
          return false;
        }
      }
      if (tag == u"form") {
        if (has_in_scope(u"template") || form_ != nullptr) return false;
        Node* el = insert_element_from_token(token);
        form_ = el;
        if (!open_elements_.empty() && open_elements_.back() == el)
          open_elements_.pop_back();
        return false;
      }
    } else if (token.type == HtmlTokenType::EndTag) {
      const u16string& tag = token.data;
      if (tag == u"table") {
        if (!has_in_table_scope(u"table")) return false;
        pop_until(u"table");
        reset_insertion_mode();
        return false;
      }
      if (contains_tag(tag, {u"body", u"caption", u"col", u"colgroup",
                             u"html", u"tbody", u"td", u"tfoot", u"th",
                             u"thead", u"tr"})) {
        return false;
      }
      if (tag == u"template") return handle_in_head(token);
    } else if (token.type == HtmlTokenType::EndOfFile) {
      return handle_in_body(token);
    }
    // Anything else: foster parent using in-body rules.
    error(u"unexpected token in table");
    foster_parenting_ = true;
    bool again = handle_in_body(token);
    foster_parenting_ = false;
    return again;
  }

  bool handle_in_table_text(HtmlToken& token) {
    if (token.type == HtmlTokenType::Character) {
      for (char16_t c : token.data) {
        if (c != 0) pending_table_text_.push_back(c);
      }
      return false;
    }
    u16string text;
    text.swap(pending_table_text_);
    bool has_non_ws = false;
    for (char16_t c : text) {
      if (!is_ws_char(c)) {
        has_non_ws = true;
        break;
      }
    }
    if (has_non_ws) {
      error(u"foster parenting table text");
      bool saved = foster_parenting_;
      foster_parenting_ = true;
      if (!text.empty()) {
        reconstruct_active_formatting();
        insert_characters(text);
        frameset_ok_ = false;
      }
      foster_parenting_ = saved;
    } else {
      insert_characters(text);
    }
    mode_ = original_mode_;
    return true;
  }

  bool handle_in_caption(HtmlToken& token) {
    if (token.type == HtmlTokenType::EndTag) {
      const u16string& tag = token.data;
      if (tag == u"caption") {
        if (!has_in_table_scope(u"caption")) return false;
        generate_implied_end_tags();
        pop_until(u"caption");
        clear_active_formatting_to_marker();
        mode_ = Mode::InTable;
        return false;
      }
      if (tag == u"table") {
        if (!has_in_table_scope(u"caption")) return false;
        generate_implied_end_tags();
        pop_until(u"caption");
        clear_active_formatting_to_marker();
        mode_ = Mode::InTable;
        return true;
      }
      if (contains_tag(tag, {u"body", u"col", u"colgroup", u"html", u"tbody",
                             u"td", u"tfoot", u"th", u"thead", u"tr"})) {
        return false;
      }
    } else if (token.type == HtmlTokenType::StartTag) {
      if (contains_tag(token.data,
                       {u"caption", u"col", u"colgroup", u"tbody", u"td",
                        u"tfoot", u"th", u"thead", u"tr"})) {
        if (!has_in_table_scope(u"caption")) return false;
        generate_implied_end_tags();
        pop_until(u"caption");
        clear_active_formatting_to_marker();
        mode_ = Mode::InTable;
        return true;
      }
    }
    return handle_in_body(token);
  }

  bool handle_in_column_group(HtmlToken& token) {
    if (token.type == HtmlTokenType::Character &&
        is_all_whitespace(token.data)) {
      insert_characters(token.data);
      return false;
    }
    if (token.type == HtmlTokenType::Comment) {
      insert_comment(token);
      return false;
    }
    if (token.type == HtmlTokenType::DOCTYPE) return false;
    if (token.type == HtmlTokenType::StartTag) {
      const u16string& tag = token.data;
      if (tag == u"html") return handle_in_body(token);
      if (tag == u"col") {
        insert_void_from_token(token);
        return false;
      }
      if (tag == u"template") return handle_in_head(token);
    } else if (token.type == HtmlTokenType::EndTag) {
      if (token.data == u"colgroup") {
        if (!is_html(current_node(), u"colgroup")) return false;
        open_elements_.pop_back();
        mode_ = Mode::InTable;
        return false;
      }
      if (token.data == u"col") return false;
      if (token.data == u"template") return handle_in_head(token);
    } else if (token.type == HtmlTokenType::EndOfFile) {
      return handle_in_body(token);
    }
    if (!is_html(current_node(), u"colgroup")) return false;
    open_elements_.pop_back();
    mode_ = Mode::InTable;
    return true;
  }

  bool handle_in_table_body(HtmlToken& token) {
    if (token.type == HtmlTokenType::StartTag) {
      const u16string& tag = token.data;
      if (tag == u"tr") {
        clear_stack_back_to_table_body_context();
        insert_element_from_token(token);
        mode_ = Mode::InRow;
        return false;
      }
      if (tag == u"th" || tag == u"td") {
        clear_stack_back_to_table_body_context();
        insert_synthetic_element(u"tr");
        mode_ = Mode::InRow;
        return true;
      }
      if (contains_tag(tag, {u"caption", u"col", u"colgroup", u"tbody",
                             u"tfoot", u"thead"})) {
        if (!has_in_table_scope(u"tbody") && !has_in_table_scope(u"thead") &&
            !has_in_table_scope(u"tfoot")) {
          return false;
        }
        clear_stack_back_to_table_body_context();
        open_elements_.pop_back();
        mode_ = Mode::InTable;
        return true;
      }
    } else if (token.type == HtmlTokenType::EndTag) {
      const u16string& tag = token.data;
      if (contains_tag(tag, {u"tbody", u"tfoot", u"thead"})) {
        if (!has_in_table_scope(tag)) return false;
        clear_stack_back_to_table_body_context();
        open_elements_.pop_back();
        mode_ = Mode::InTable;
        return false;
      }
      if (tag == u"table") {
        if (!has_in_table_scope(u"tbody") && !has_in_table_scope(u"thead") &&
            !has_in_table_scope(u"tfoot")) {
          return false;
        }
        clear_stack_back_to_table_body_context();
        open_elements_.pop_back();
        mode_ = Mode::InTable;
        return true;
      }
      if (contains_tag(tag, {u"body", u"caption", u"col", u"colgroup",
                             u"html", u"td", u"th", u"tr"})) {
        return false;
      }
    }
    return handle_in_table(token);
  }

  bool handle_in_row(HtmlToken& token) {
    if (token.type == HtmlTokenType::StartTag) {
      const u16string& tag = token.data;
      if (tag == u"th" || tag == u"td") {
        clear_stack_back_to_table_row_context();
        insert_element_from_token(token);
        mode_ = Mode::InCell;
        insert_formatting_marker();
        return false;
      }
      if (contains_tag(tag, {u"caption", u"col", u"colgroup", u"tbody",
                             u"tfoot", u"thead", u"tr"})) {
        if (!has_in_table_scope(u"tr")) return false;
        clear_stack_back_to_table_row_context();
        open_elements_.pop_back();
        mode_ = Mode::InTableBody;
        return true;
      }
    } else if (token.type == HtmlTokenType::EndTag) {
      const u16string& tag = token.data;
      if (tag == u"tr") {
        if (!has_in_table_scope(u"tr")) return false;
        clear_stack_back_to_table_row_context();
        open_elements_.pop_back();
        mode_ = Mode::InTableBody;
        return false;
      }
      if (tag == u"table") {
        if (!has_in_table_scope(u"tr")) return false;
        clear_stack_back_to_table_row_context();
        open_elements_.pop_back();
        mode_ = Mode::InTableBody;
        return true;
      }
      if (contains_tag(tag, {u"tbody", u"tfoot", u"thead"})) {
        if (!has_in_table_scope(tag)) return false;
        if (!has_in_table_scope(u"tr")) return false;
        clear_stack_back_to_table_row_context();
        open_elements_.pop_back();
        mode_ = Mode::InTableBody;
        return true;
      }
      if (contains_tag(tag, {u"body", u"caption", u"col", u"colgroup",
                             u"html", u"td", u"th"})) {
        return false;
      }
    }
    return handle_in_table(token);
  }

  void close_cell() {
    generate_implied_end_tags();
    pop_until_any({u"td", u"th"});
    clear_active_formatting_to_marker();
    mode_ = Mode::InRow;
  }

  bool handle_in_cell(HtmlToken& token) {
    if (token.type == HtmlTokenType::EndTag) {
      const u16string& tag = token.data;
      if (tag == u"td" || tag == u"th") {
        if (!has_in_table_scope(tag)) return false;
        generate_implied_end_tags();
        pop_until(tag);
        clear_active_formatting_to_marker();
        mode_ = Mode::InRow;
        return false;
      }
      if (contains_tag(tag, {u"body", u"caption", u"col", u"colgroup",
                             u"html"})) {
        return false;
      }
      if (contains_tag(tag, {u"table", u"tbody", u"tfoot", u"thead",
                             u"tr"})) {
        if (!has_in_table_scope(tag)) return false;
        close_cell();
        return true;
      }
    } else if (token.type == HtmlTokenType::StartTag) {
      if (contains_tag(token.data,
                       {u"caption", u"col", u"colgroup", u"tbody", u"td",
                        u"tfoot", u"th", u"thead", u"tr"})) {
        if (!has_in_table_scope(u"td") && !has_in_table_scope(u"th"))
          return false;
        close_cell();
        return true;
      }
    }
    return handle_in_body(token);
  }

  bool handle_in_select(HtmlToken& token) {
    if (token.type == HtmlTokenType::Character) {
      u16string filtered;
      for (char16_t c : token.data) {
        if (c != 0) filtered.push_back(c);
      }
      insert_characters(filtered);
      return false;
    }
    if (token.type == HtmlTokenType::Comment) {
      insert_comment(token);
      return false;
    }
    if (token.type == HtmlTokenType::DOCTYPE) return false;
    if (token.type == HtmlTokenType::StartTag) {
      const u16string& tag = token.data;
      if (tag == u"html") return handle_in_body(token);
      if (tag == u"option") {
        if (is_html(current_node(), u"option")) open_elements_.pop_back();
        insert_element_from_token(token);
        return false;
      }
      if (tag == u"optgroup") {
        if (is_html(current_node(), u"option")) open_elements_.pop_back();
        if (is_html(current_node(), u"optgroup")) open_elements_.pop_back();
        insert_element_from_token(token);
        return false;
      }
      if (tag == u"select") {
        if (!has_in_select_scope(u"select")) return false;
        pop_until(u"select");
        reset_insertion_mode();
        return false;
      }
      if (contains_tag(tag, {u"input", u"keygen", u"textarea"})) {
        if (!has_in_select_scope(u"select")) return false;
        pop_until(u"select");
        reset_insertion_mode();
        return true;
      }
      if (tag == u"script" || tag == u"template") return handle_in_head(token);
    } else if (token.type == HtmlTokenType::EndTag) {
      const u16string& tag = token.data;
      if (tag == u"optgroup") {
        if (is_html(current_node(), u"option") &&
            open_elements_.size() >= 2 &&
            is_html(open_elements_[open_elements_.size() - 2], u"optgroup")) {
          open_elements_.pop_back();
        }
        if (is_html(current_node(), u"optgroup")) open_elements_.pop_back();
        return false;
      }
      if (tag == u"option") {
        if (is_html(current_node(), u"option")) open_elements_.pop_back();
        return false;
      }
      if (tag == u"select") {
        if (!has_in_select_scope(u"select")) return false;
        pop_until(u"select");
        reset_insertion_mode();
        return false;
      }
      if (tag == u"template") return handle_in_head(token);
    } else if (token.type == HtmlTokenType::EndOfFile) {
      return handle_in_body(token);
    }
    return false;
  }

  bool handle_in_select_in_table(HtmlToken& token) {
    if ((token.type == HtmlTokenType::StartTag ||
         token.type == HtmlTokenType::EndTag) &&
        contains_tag(token.data,
                     {u"caption", u"table", u"tbody", u"tfoot", u"thead",
                      u"tr", u"td", u"th"})) {
      if (token.type == HtmlTokenType::EndTag &&
          !has_in_table_scope(token.data)) {
        return false;
      }
      pop_until(u"select");
      reset_insertion_mode();
      return true;
    }
    return handle_in_select(token);
  }

  bool handle_in_template(HtmlToken& token) {
    if (token.type == HtmlTokenType::Character ||
        token.type == HtmlTokenType::Comment ||
        token.type == HtmlTokenType::DOCTYPE) {
      return handle_in_body(token);
    }
    if (token.type == HtmlTokenType::StartTag) {
      const u16string& tag = token.data;
      if (contains_tag(tag, {u"base", u"basefont", u"bgsound", u"link",
                             u"meta", u"noframes", u"script", u"style",
                             u"template", u"title"})) {
        return handle_in_head(token);
      }
      if (contains_tag(tag, {u"caption", u"colgroup", u"tbody", u"tfoot",
                             u"thead"})) {
        if (!template_modes_.empty()) template_modes_.pop_back();
        template_modes_.push_back(Mode::InTable);
        mode_ = Mode::InTable;
        return true;
      }
      if (tag == u"col") {
        if (!template_modes_.empty()) template_modes_.pop_back();
        template_modes_.push_back(Mode::InColumnGroup);
        mode_ = Mode::InColumnGroup;
        return true;
      }
      if (tag == u"tr") {
        if (!template_modes_.empty()) template_modes_.pop_back();
        template_modes_.push_back(Mode::InTableBody);
        mode_ = Mode::InTableBody;
        return true;
      }
      if (tag == u"td" || tag == u"th") {
        if (!template_modes_.empty()) template_modes_.pop_back();
        template_modes_.push_back(Mode::InRow);
        mode_ = Mode::InRow;
        return true;
      }
      if (!template_modes_.empty()) template_modes_.pop_back();
      template_modes_.push_back(Mode::InBody);
      mode_ = Mode::InBody;
      return true;
    }
    if (token.type == HtmlTokenType::EndTag) {
      return false;
    }
    if (token.type == HtmlTokenType::EndOfFile) {
      if (!has_in_scope(u"template")) {
        stopped_ = true;
        return false;
      }
      pop_until(u"template");
      clear_active_formatting_to_marker();
      if (!template_modes_.empty()) template_modes_.pop_back();
      reset_insertion_mode();
      return true;
    }
    return false;
  }

  bool handle_after_body(HtmlToken& token) {
    if (token.type == HtmlTokenType::Character &&
        is_all_whitespace(token.data)) {
      return handle_in_body(token);
    }
    if (token.type == HtmlTokenType::Comment) {
      Node* html = open_elements_.empty() ? nullptr : open_elements_.front();
      insert_comment(token, html != nullptr ? html : document_ptr_);
      return false;
    }
    if (token.type == HtmlTokenType::DOCTYPE) return false;
    if (token.type == HtmlTokenType::StartTag && token.data == u"html") {
      return handle_in_body(token);
    }
    if (token.type == HtmlTokenType::EndTag && token.data == u"html") {
      mode_ = Mode::AfterAfterBody;
      return false;
    }
    if (token.type == HtmlTokenType::EndOfFile) {
      stopped_ = true;
      return false;
    }
    error(u"unexpected token after body");
    mode_ = Mode::InBody;
    return true;
  }

  bool handle_in_frameset(HtmlToken& token) {
    if (token.type == HtmlTokenType::Character &&
        is_all_whitespace(token.data)) {
      insert_characters(token.data);
      return false;
    }
    if (token.type == HtmlTokenType::Comment) {
      insert_comment(token);
      return false;
    }
    if (token.type == HtmlTokenType::DOCTYPE) return false;
    if (token.type == HtmlTokenType::StartTag) {
      const u16string& tag = token.data;
      if (tag == u"html") return handle_in_body(token);
      if (tag == u"frameset") {
        insert_element_from_token(token);
        return false;
      }
      if (tag == u"frame") {
        insert_void_from_token(token);
        return false;
      }
      if (tag == u"noframes") return handle_in_head(token);
      return false;
    }
    if (token.type == HtmlTokenType::EndTag && token.data == u"frameset") {
      if (is_html(current_node(), u"html")) return false;
      open_elements_.pop_back();
      if (!is_html(current_node(), u"frameset")) {
        mode_ = Mode::AfterFrameset;
      }
      return false;
    }
    if (token.type == HtmlTokenType::EndOfFile) {
      stopped_ = true;
      return false;
    }
    return false;
  }

  bool handle_after_frameset(HtmlToken& token) {
    if (token.type == HtmlTokenType::Character &&
        is_all_whitespace(token.data)) {
      insert_characters(token.data);
      return false;
    }
    if (token.type == HtmlTokenType::Comment) {
      insert_comment(token);
      return false;
    }
    if (token.type == HtmlTokenType::DOCTYPE) return false;
    if (token.type == HtmlTokenType::StartTag && token.data == u"html")
      return handle_in_body(token);
    if (token.type == HtmlTokenType::EndTag && token.data == u"html") {
      mode_ = Mode::AfterAfterFrameset;
      return false;
    }
    if (token.type == HtmlTokenType::StartTag && token.data == u"noframes")
      return handle_in_head(token);
    if (token.type == HtmlTokenType::EndOfFile) {
      stopped_ = true;
      return false;
    }
    return false;
  }

  bool handle_after_after_body(HtmlToken& token) {
    if (token.type == HtmlTokenType::Comment) {
      document_ptr_->append_child(Node::make_comment(comment_body(token.data)));
      return false;
    }
    if (token.type == HtmlTokenType::DOCTYPE ||
        (token.type == HtmlTokenType::Character &&
         is_all_whitespace(token.data)) ||
        (token.type == HtmlTokenType::StartTag && token.data == u"html")) {
      return handle_in_body(token);
    }
    if (token.type == HtmlTokenType::EndOfFile) {
      stopped_ = true;
      return false;
    }
    error(u"unexpected token after after body");
    mode_ = Mode::InBody;
    return true;
  }

  bool handle_after_after_frameset(HtmlToken& token) {
    if (token.type == HtmlTokenType::Comment) {
      document_ptr_->append_child(Node::make_comment(comment_body(token.data)));
      return false;
    }
    if (token.type == HtmlTokenType::DOCTYPE ||
        (token.type == HtmlTokenType::Character &&
         is_all_whitespace(token.data)) ||
        (token.type == HtmlTokenType::StartTag && token.data == u"html")) {
      return handle_in_body(token);
    }
    if (token.type == HtmlTokenType::StartTag && token.data == u"noframes")
      return handle_in_head(token);
    if (token.type == HtmlTokenType::EndOfFile) {
      stopped_ = true;
      return false;
    }
    return false;
  }

  bool dispatch(HtmlToken& token) {
    switch (mode_) {
      case Mode::Initial: return handle_initial(token);
      case Mode::BeforeHtml: return handle_before_html(token);
      case Mode::BeforeHead: return handle_before_head(token);
      case Mode::InHead: return handle_in_head(token);
      case Mode::InHeadNoscript: return handle_in_head_noscript(token);
      case Mode::AfterHead: return handle_after_head(token);
      case Mode::InBody: return handle_in_body(token);
      case Mode::Text: return handle_text(token);
      case Mode::InTable: return handle_in_table(token);
      case Mode::InTableText: return handle_in_table_text(token);
      case Mode::InCaption: return handle_in_caption(token);
      case Mode::InColumnGroup: return handle_in_column_group(token);
      case Mode::InTableBody: return handle_in_table_body(token);
      case Mode::InRow: return handle_in_row(token);
      case Mode::InCell: return handle_in_cell(token);
      case Mode::InSelect: return handle_in_select(token);
      case Mode::InSelectInTable: return handle_in_select_in_table(token);
      case Mode::InTemplate: return handle_in_template(token);
      case Mode::AfterBody: return handle_after_body(token);
      case Mode::InFrameset: return handle_in_frameset(token);
      case Mode::AfterFrameset: return handle_after_frameset(token);
      case Mode::AfterAfterBody: return handle_after_after_body(token);
      case Mode::AfterAfterFrameset: return handle_after_after_frameset(token);
    }
    return false;
  }

  std::unique_ptr<Node> parse(u16string_view input, bool scripting) {
    tokenizer_ = CHtml5Tokenizer();
    document_ = Node::make_document();
    document_ptr_ = document_.get();
    open_elements_.clear();
    active_formatting_.clear();
    template_modes_.clear();
    head_ = nullptr;
    form_ = nullptr;
    mode_ = Mode::Initial;
    original_mode_ = Mode::Initial;
    scripting_ = scripting;
    frameset_ok_ = true;
    foster_parenting_ = false;
    ignore_lf_ = false;
    stopped_ = false;
    pending_table_text_.clear();
    tokenizer_errors_.clear();
    tree_errors_.clear();

    tokenizer_.begin(input);
    HtmlToken token;
    while (tokenizer_.next_token(&token)) {
      if (ignore_lf_) {
        if (token.type == HtmlTokenType::Character) {
          if (!token.data.empty() && token.data[0] == u'\n') {
            token.data.erase(0, 1);
          }
          ignore_lf_ = false;
          if (token.data.empty()) continue;
        } else {
          ignore_lf_ = false;
        }
      }
      bool again = true;
      int guard = 0;
      while (again && guard++ < 200) {
        again = dispatch(token);
      }
      if (stopped_) break;
      if (token.type == HtmlTokenType::EndOfFile) break;
    }
    tokenizer_errors_ = tokenizer_.parse_errors();
    return std::move(document_);
  }
};

HtmlParser::HtmlParser() : impl_(std::make_unique<Impl>()) {}
HtmlParser::~HtmlParser() = default;
HtmlParser::HtmlParser(HtmlParser&&) noexcept = default;
HtmlParser& HtmlParser::operator=(HtmlParser&&) noexcept = default;

std::unique_ptr<Node> HtmlParser::parse(u16string_view input,
                                        const HtmlParseOptions& options) {
  return impl_->parse(input, options.scripting_enabled);
}

const std::vector<TokenizerParseError>& HtmlParser::tokenizer_errors() const {
  return impl_->tokenizer_errors_;
}

const std::vector<u16string>& HtmlParser::tree_errors() const {
  return impl_->tree_errors_;
}

std::unique_ptr<Node> parse_html(u16string_view input,
                                 const HtmlParseOptions& options) {
  HtmlParser parser;
  return parser.parse(input, options);
}

}  // namespace edgehtml
