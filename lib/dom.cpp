// SPDX-License-Identifier: MIT
//
// DOM node tree implementation (Document, DocumentType, Element, Text,
// Comment), HTML serialization and query helpers.
#include "edgehtml/dom.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>

#include "edgehtml/css_parser.h"
#include "edgehtml/css_tokenizer.h"

namespace edgehtml {
namespace {

char16_t lower_char(char16_t c) {
  return (c >= u'A' && c <= u'Z') ? static_cast<char16_t>(c + 32) : c;
}

u16string lower_str(u16string_view s) {
  u16string out;
  out.reserve(s.size());
  for (char16_t c : s) out.push_back(lower_char(c));
  return out;
}

bool ieq(u16string_view a, u16string_view b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (lower_char(a[i]) != lower_char(b[i])) return false;
  }
  return true;
}

// Live observers, in creation order (the DLL delivers records in that order).
std::vector<MutationObserver*>& live_observers() {
  static std::vector<MutationObserver*> observers;
  return observers;
}

// Nodes removed by remove_all_children() while a childList record references
// them. They are freed at the next delivery.
std::vector<std::unique_ptr<Node>>& parked_removed_nodes() {
  static std::vector<std::unique_ptr<Node>> parked;
  return parked;
}

// DOMAttrModified dispatch after an attribute mutation. The DLL dispatches
// from the removal path (CEventMgr::DispatchDOMAttrModified, called at
// 0x180047268) with attrChange 3 (removal), the old attribute as related node
// and the old value as prevValue. Event construction is skipped when nothing
// listens.
void dispatch_attr_modified(Node* target, const u16string& name,
                            const u16string& namespace_uri, int change,
                            const u16string& previous,
                            const u16string& current) {
  // Queue for the page-script bridge even when no native listener exists.
  DomAttrMutation mutation;
  mutation.target = target;
  mutation.name = name;
  mutation.namespace_uri = namespace_uri;
  mutation.attr_change = change;
  mutation.prev_value = previous;
  mutation.new_value = current;
  target->record_attr_mutation(mutation);
  if (!target->has_event_listener(u"DOMAttrModified")) return;
  Event event(u"DOMAttrModified", true, false);
  event.attribute_name = name;
  event.attribute_namespace = namespace_uri;
  event.attr_change = change;
  event.prev_value = previous;
  event.new_value = current;
  target->dispatch_event(event);
}

bool is_ancestor_of(const Node* ancestor, const Node* node) {
  for (const Node* p = node->parent(); p != nullptr; p = p->parent()) {
    if (p == ancestor) return true;
  }
  return false;
}

bool is_space_char(char16_t c) {
  return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' || c == u'\f';
}

bool is_void_element(u16string_view tag) {
  static const char16_t* kVoid[] = {
      u"area",  u"base",  u"basefont", u"bgsound", u"br",
      u"col",   u"embed", u"frame",    u"hr",      u"img",
      u"input", u"keygen",u"link",     u"meta",    u"param",
      u"source",u"track", u"wbr",
  };
  for (const char16_t* v : kVoid) {
    if (tag == v) return true;
  }
  return false;
}

bool is_rawtext_element(u16string_view tag) {
  return tag == u"style" || tag == u"script" || tag == u"xmp" ||
         tag == u"iframe" || tag == u"noembed" || tag == u"noframes" ||
         tag == u"plaintext";
}

void escape_text(u16string_view text, u16string& out) {
  for (char16_t c : text) {
    if (c == u'&') out += u"&amp;";
    else if (c == u'<') out += u"&lt;";
    else if (c == u'>') out += u"&gt;";
    else if (c == 0x00A0) out += u"&nbsp;";
    else out.push_back(c);
  }
}

void escape_attr(u16string_view text, u16string& out) {
  for (char16_t c : text) {
    if (c == u'&') out += u"&amp;";
    else if (c == u'"') out += u"&quot;";
    else if (c == u'<') out += u"&lt;";
    else if (c == u'>') out += u"&gt;";
    else out.push_back(c);
  }
}

}  // namespace

const char* node_type_name(NodeType type) {
  switch (type) {
    case NodeType::Document: return "Document";
    case NodeType::DocumentType: return "DocumentType";
    case NodeType::Element: return "Element";
    case NodeType::Text: return "Text";
    case NodeType::Comment: return "Comment";
  }
  return "Unknown";
}

Node::Node(NodeType type) : type_(type) {}
Node::~Node() { forget_mutation_node(this); }

Node* Node::append_child(std::unique_ptr<Node> child) {
  if (!child) return nullptr;
  Node* raw = child.get();
  Node* previous = children_.empty() ? nullptr : children_.back().get();
  child->parent_ = this;
  children_.push_back(std::move(child));
  MutationRecord record;
  record.type = u"childList";
  record.target = this;
  record.added_nodes.push_back(raw);
  record.previous_sibling = previous;
  queue_mutation_record(this, std::move(record));
  return raw;
}

Node* Node::insert_before(std::unique_ptr<Node> child, Node* reference) {
  if (!child) return nullptr;
  if (reference == nullptr) return append_child(std::move(child));
  for (std::size_t i = 0; i < children_.size(); ++i) {
    if (children_[i].get() == reference) {
      Node* raw = child.get();
      Node* previous =
          i == 0 ? nullptr : children_[i - 1].get();
      child->parent_ = this;
      children_.insert(children_.begin() + static_cast<std::ptrdiff_t>(i),
                       std::move(child));
      MutationRecord record;
      record.type = u"childList";
      record.target = this;
      record.added_nodes.push_back(raw);
      record.previous_sibling = previous;
      record.next_sibling = reference;
      queue_mutation_record(this, std::move(record));
      return raw;
    }
  }
  return append_child(std::move(child));
}

std::unique_ptr<Node> Node::remove_child(Node* child) {
  for (std::size_t i = 0; i < children_.size(); ++i) {
    if (children_[i].get() == child) {
      Node* previous = i == 0 ? nullptr : children_[i - 1].get();
      Node* next =
          i + 1 < children_.size() ? children_[i + 1].get() : nullptr;
      std::unique_ptr<Node> out = std::move(children_[i]);
      children_.erase(children_.begin() + static_cast<std::ptrdiff_t>(i));
      out->parent_ = nullptr;
      MutationRecord record;
      record.type = u"childList";
      record.target = this;
      record.removed_nodes.push_back(out.get());
      record.previous_sibling = previous;
      record.next_sibling = next;
      queue_mutation_record(this, std::move(record));
      return out;
    }
  }
  return nullptr;
}

void Node::remove_all_children() {
  if (children_.empty()) return;
  std::vector<std::unique_ptr<Node>> removed = std::move(children_);
  children_.clear();
  MutationRecord record;
  record.type = u"childList";
  record.target = this;
  for (auto& child : removed) {
    child->parent_ = nullptr;
    record.removed_nodes.push_back(child.get());
  }
  if (queue_mutation_record(this, std::move(record))) {
    // A queued record still points at these nodes; keep them alive until
    // deliver_mutation_records() runs.
    for (auto& child : removed) parked_removed_nodes().push_back(std::move(child));
  }
  // Otherwise the records were dropped and the nodes can be freed now.
}

Node* Node::document_element() const {
  for (const auto& child : children_) {
    if (child->is_element()) return child.get();
  }
  return nullptr;
}

Node* Node::head_element() const {
  Node* root = document_element();
  if (root == nullptr) return nullptr;
  for (const auto& child : root->children_) {
    if (child->is_element() && child->tag_name == u"head") return child.get();
  }
  return nullptr;
}

Node* Node::body_element() const {
  Node* root = document_element();
  if (root == nullptr) return nullptr;
  for (const auto& child : root->children_) {
    if (child->is_element() && child->tag_name == u"body") return child.get();
  }
  return nullptr;
}

const u16string* Node::get_attribute(u16string_view name) const {
  // EdgeHTML: Tree::Attribute::GetAttributeNode (0x1800D9554) uses the
  // namespace-aware legacy lookup for non-HTML elements (0x1800D95E0).
  // HTML attribute names are ASCII case-insensitive; foreign (SVG/MathML)
  // names are matched exactly.
  for (const DomAttribute& attr : attributes) {
    if (ns == Namespace::HTML ? ieq(attr.name, name) : attr.name == name)
      return &attr.value;
  }
  return nullptr;
}

bool Node::has_attribute(u16string_view name) const {
  return get_attribute(name) != nullptr;
}

const u16string* Node::get_attribute_ns(u16string_view namespace_uri,
                                       u16string_view local_name) const {
  u16string wanted(local_name);
  // HTML attribute names are lowercased by the parser, and the DOM lowercases
  // the local name for HTML elements in HTML documents.
  if (ns == Namespace::HTML) {
    for (char16_t& c : wanted) {
      if (c >= u'A' && c <= u'Z') c = static_cast<char16_t>(c + 32);
    }
  }
  for (const DomAttribute& attr : attributes) {
    u16string local = attr.name;
    const std::size_t colon = local.find(u':');
    if (colon != u16string::npos) local = local.substr(colon + 1);
    if (local != wanted) continue;
    if (attr.namespace_uri != namespace_uri) continue;
    return &attr.value;
  }
  return nullptr;
}

bool Node::has_attribute_ns(u16string_view namespace_uri,
                            u16string_view local_name) const {
  return get_attribute_ns(namespace_uri, local_name) != nullptr;
}

namespace {
u16string attribute_local_name(const u16string& name) {
  const std::size_t colon = name.find(u':');
  return colon == u16string::npos ? name : name.substr(colon + 1);
}
}  // namespace

bool Node::set_attribute_ns(u16string_view namespace_uri,
                            const u16string& qualified_name,
                            const u16string& value) {
  u16string name(qualified_name);
  // HTML elements in HTML documents lowercase the qualified name.
  if (ns == Namespace::HTML) {
    for (char16_t& c : name) {
      if (c >= u'A' && c <= u'Z') c = static_cast<char16_t>(c + 32);
    }
  }
  const std::size_t colon = name.find(u':');
  const u16string prefix =
      colon == u16string::npos ? u16string() : name.substr(0, colon);
  const u16string local =
      colon == u16string::npos ? name : name.substr(colon + 1);
  // DOM namespace validation.
  if (!prefix.empty() && namespace_uri.empty()) return false;
  if (prefix == u"xml" &&
      namespace_uri != u"http://www.w3.org/XML/1998/namespace")
    return false;
  if ((name == u"xmlns" || prefix == u"xmlns") &&
      namespace_uri != u"http://www.w3.org/2000/xmlns/")
    return false;
  for (DomAttribute& attr : attributes) {
    u16string attr_local = attr.name;
    const std::size_t c = attr_local.find(u':');
    if (c != u16string::npos) attr_local = attr_local.substr(c + 1);
    if (attr_local != local) continue;
    if (attr.namespace_uri != namespace_uri) continue;
    MutationRecord record;
    record.type = u"attributes";
    record.target = this;
    record.attribute_name = attribute_local_name(attr.name);
    record.attribute_namespace = attr.namespace_uri;
    record.has_old_value = true;
    record.old_value = attr.value;
    const u16string previous = attr.value;
    attr.name = name;
    attr.has_prefix = !prefix.empty();
    attr.value = value;
    queue_mutation_record(this, std::move(record));
    dispatch_attr_modified(this, record.attribute_name,
                           record.attribute_namespace, AttrModification,
                           previous, value);
    return true;
  }
  DomAttribute attr;
  attr.name = name;
  attr.value = value;
  attr.has_prefix = !prefix.empty();
  attr.namespace_uri = u16string(namespace_uri);
  MutationRecord record;
  record.type = u"attributes";
  record.target = this;
  record.attribute_name = local;
  record.attribute_namespace = attr.namespace_uri;
  attributes.push_back(std::move(attr));
  queue_mutation_record(this, std::move(record));
  dispatch_attr_modified(this, local, namespace_uri.empty()
                                        ? u16string()
                                        : u16string(namespace_uri),
                         AttrAddition, u16string(), value);
  return true;
}

bool Node::remove_attribute_ns(u16string_view namespace_uri,
                               u16string_view local_name) {
  u16string wanted(local_name);
  if (ns == Namespace::HTML) {
    for (char16_t& c : wanted) {
      if (c >= u'A' && c <= u'Z') c = static_cast<char16_t>(c + 32);
    }
  }
  for (auto it = attributes.begin(); it != attributes.end(); ++it) {
    u16string local = it->name;
    const std::size_t colon = local.find(u':');
    if (colon != u16string::npos) local = local.substr(colon + 1);
    if (local != wanted) continue;
    if (it->namespace_uri != namespace_uri) continue;
    MutationRecord record;
    record.type = u"attributes";
    record.target = this;
    record.attribute_name = local;
    record.attribute_namespace = it->namespace_uri;
    record.has_old_value = true;
    record.old_value = it->value;
    const u16string removed_name = record.attribute_name;
    const u16string removed_ns = record.attribute_namespace;
    const u16string removed_value = record.old_value;
    attributes.erase(it);
    queue_mutation_record(this, std::move(record));
    dispatch_attr_modified(this, removed_name, removed_ns, AttrRemoval,
                           removed_value, u16string());
    return true;
  }
  return false;
}

void Node::set_attribute(const u16string& name, const u16string& value) {
  u16string key = (ns == Namespace::HTML) ? lower_str(name) : name;
  for (DomAttribute& attr : attributes) {
    if (ns == Namespace::HTML ? ieq(attr.name, key) : attr.name == key) {
      MutationRecord record;
      record.type = u"attributes";
      record.target = this;
      record.attribute_name = attribute_local_name(attr.name);
      record.attribute_namespace = attr.namespace_uri;
      record.has_old_value = true;
      record.old_value = attr.value;
      const u16string previous = attr.value;
      attr.value = value;
      queue_mutation_record(this, std::move(record));
      dispatch_attr_modified(this, attr.name, attr.namespace_uri,
                             AttrModification, previous, value);
      return;
    }
  }
  DomAttribute attr;
  attr.name = key;
  attr.value = value;
  attr.has_prefix = key.find(u':') != u16string::npos;
  MutationRecord record;
  record.type = u"attributes";
  record.target = this;
  record.attribute_name = attribute_local_name(attr.name);
  const u16string created_name = attr.name;
  attributes.push_back(std::move(attr));
  queue_mutation_record(this, std::move(record));
  dispatch_attr_modified(this, created_name, u16string(), AttrAddition,
                         u16string(), value);
}

bool Node::remove_attribute(u16string_view name) {
  for (std::size_t i = 0; i < attributes.size(); ++i) {
    if (ns == Namespace::HTML ? ieq(attributes[i].name, name)
                              : attributes[i].name == name) {
      MutationRecord record;
      record.type = u"attributes";
      record.target = this;
      record.attribute_name = attribute_local_name(attributes[i].name);
      record.attribute_namespace = attributes[i].namespace_uri;
      record.has_old_value = true;
      record.old_value = attributes[i].value;
      const u16string removed_name = record.attribute_name;
      const u16string removed_ns = record.attribute_namespace;
      const u16string removed_value = record.old_value;
      attributes.erase(attributes.begin() + static_cast<std::ptrdiff_t>(i));
      queue_mutation_record(this, std::move(record));
      dispatch_attr_modified(this, removed_name, removed_ns, AttrRemoval,
                             removed_value, u16string());
      return true;
    }
  }
  return false;
}

u16string Node::id() const {
  const u16string* attr = get_attribute(u"id");
  return attr ? *attr : u16string();
}

std::vector<u16string> Node::class_list() const {
  std::vector<u16string> out;
  const u16string* attr = get_attribute(u"class");
  if (attr == nullptr) return out;
  std::size_t i = 0;
  while (i < attr->size()) {
    while (i < attr->size() && is_space_char((*attr)[i])) ++i;
    std::size_t start = i;
    while (i < attr->size() && !is_space_char((*attr)[i])) ++i;
    if (i > start) out.push_back(attr->substr(start, i - start));
  }
  return out;
}

bool Node::has_class(u16string_view cls) const {
  std::vector<u16string> list = class_list();
  for (const u16string& item : list) {
    if (item == cls) return true;
  }
  return false;
}

std::vector<Node*> Node::element_children() const {
  std::vector<Node*> out;
  for (const auto& child : children_) {
    if (child->is_element()) out.push_back(child.get());
  }
  return out;
}

Node* Node::previous_element_sibling() const {
  if (parent_ == nullptr) return nullptr;
  Node* prev = nullptr;
  for (const auto& child : parent_->children_) {
    if (child.get() == this) return prev;
    if (child->is_element()) prev = child.get();
  }
  return nullptr;
}

Node* Node::next_element_sibling() const {
  if (parent_ == nullptr) return nullptr;
  bool found = false;
  for (const auto& child : parent_->children_) {
    if (found) {
      if (child->is_element()) return child.get();
      continue;
    }
    if (child.get() == this) found = true;
  }
  return nullptr;
}

std::size_t Node::index_in_parent() const {
  if (parent_ == nullptr || !is_element()) return 0;
  std::size_t index = 0;
  for (const auto& child : parent_->children_) {
    if (child->is_element()) ++index;
    if (child.get() == this) return index;
  }
  return 0;
}

std::size_t Node::index_in_parent_of_type() const {
  if (parent_ == nullptr || !is_element()) return 0;
  std::size_t index = 0;
  for (const auto& child : parent_->children_) {
    if (child->is_element() && ieq(child->tag_name, tag_name)) ++index;
    if (child.get() == this) return index;
  }
  return 0;
}

Node* Node::first_element_child() const {
  for (const auto& child : children_) {
    if (child->is_element()) return child.get();
  }
  return nullptr;
}

Node* Node::last_element_child() const {
  for (auto it = children_.rbegin(); it != children_.rend(); ++it) {
    if ((*it)->is_element()) return it->get();
  }
  return nullptr;
}

bool Node::is_empty_element() const {
  for (const auto& child : children_) {
    if (child->is_element()) return false;
    if (child->is_text() && !child->data.empty()) return false;
  }
  return true;
}

u16string Node::text_content() const {
  // Tree::ElementNode::GetTextContent (0x180140800) walks preorder text nodes
  // only: a comment node's own textContent is its data, but comments are not
  // included in an ancestor's text content.
  if (is_text() || is_comment()) return data;
  u16string out;
  for (const auto& child : children_) {
    if (child->is_comment()) continue;
    out += child->text_content();
  }
  return out;
}

void Node::set_text_content(u16string_view text) {
  // Tree::ElementNode::SetTextContent (0x180115CB0): remove the children, then
  // create a text node only when the new text is non-empty. The specification
  // always creates one, even for "".
  if (is_text() || is_comment()) {
    set_data(text);
    return;
  }
  remove_all_children();
  if (!text.empty()) append_child(make_text(text));
}

void Node::set_custom_validity(u16string_view message) {
  custom_validity_message_.assign(message.begin(), message.end());
}

namespace {
struct InputTypeName {
  const char16_t* name;
  int id;
};
// The enum table of s_propdescCInputtype (0x181165980), in id order.
constexpr InputTypeName kInputTypeNames[] = {
    {u"button", kInputTypeButton}, {u"checkbox", kInputTypeCheckbox},
    {u"file", kInputTypeFile}, {u"hidden", kInputTypeHidden},
    {u"image", kInputTypeImage}, {u"password", kInputTypePassword},
    {u"radio", kInputTypeRadio}, {u"reset", kInputTypeReset},
    {u"select-one", kInputTypeSelectOne},
    {u"select-multiple", kInputTypeSelectMultiple},
    {u"submit", kInputTypeSubmit}, {u"text", kInputTypeText},
    {u"textarea", kInputTypeTextarea}, {u"htmlarea", kInputTypeHtmlarea},
    {u"range", kInputTypeRange}, {u"url", kInputTypeUrl},
    {u"email", kInputTypeEmail}, {u"number", kInputTypeNumber},
    {u"tel", kInputTypeTel}, {u"search", kInputTypeSearch},
    {u"date", kInputTypeDate}, {u"month", kInputTypeMonth},
    {u"week", kInputTypeWeek}, {u"time", kInputTypeTime},
    {u"datetime-local", kInputTypeDatetimeLocal},
    {u"color", kInputTypeColor},
};
}  // namespace

int input_type_id(u16string_view type) {
  for (const InputTypeName& entry : kInputTypeNames)
    if (equals_case_insensitive(type, entry.name)) return entry.id;
  return 0;
}

int supported_validation_constraints(int type_id) {
  // CInput::GetSupportedValidationContraints (0x18026FB20), switch on
  // (type << 4) & 0x1F0.
  switch (type_id) {
    case kInputTypeCheckbox:
    case kInputTypeFile:
    case kInputTypeRadio:
      return 0x1;
    case kInputTypePassword:
    case kInputTypeTel:
    case kInputTypeText:
    case kInputTypeSearch:
    case kInputTypeDate:
    case kInputTypeMonth:
    case kInputTypeWeek:
    case kInputTypeTime:
    case kInputTypeDatetimeLocal:
      return 0x20D;
    case kInputTypeUrl:
    case kInputTypeEmail:
      return 0x20F;
    case kInputTypeNumber:
      return 0x171;
    case kInputTypeRange:
      return 0x71;
    default:
      return 0;
  }
}

int ValidityState::error_bits() const {
  int bits = 0;
  if (value_missing) bits |= kValidityValueMissing;
  if (type_mismatch) bits |= kValidityTypeMismatch;
  if (pattern_mismatch) bits |= kValidityPatternMismatch;
  if (too_long) bits |= kValidityTooLong;
  if (range_underflow) bits |= kValidityRangeUnderflow;
  if (range_overflow) bits |= kValidityRangeOverflow;
  if (step_mismatch) bits |= kValidityStepMismatch;
  if (custom_error) bits |= kValidityCustomError;
  if (bad_input) bits |= kValidityBadInput;
  if (too_short) bits |= kValidityTooShort;
  return bits;
}

bool max_length_attribute_error(int max_length, int companion_limit) {
  // CSite::ValidateMaxLength (0x1808C65B0):
  //   if (a2 < 0 || (a3 != -1 && a2 < a3)) return 0x80700001;
  return max_length < 0 ||
         (companion_limit != -1 && max_length < companion_limit);
}

void sanitize_email_value(u16string& value, bool multiple) {
  // CInput::SanitizeEmailValue (0x1802DD94C): spaces are held back until the
  // next non-space; they are written only between two kept characters and,
  // with `multiple`, not next to a comma. The run length is preserved.
  const auto is_space = [](char16_t c) {
    return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' || c == u'\f';
  };
  u16string out;
  std::size_t pending = 0;
  bool previous_kept = false;
  for (const char16_t c : value) {
    if (is_space(c)) {
      ++pending;
      continue;
    }
    if (pending > 0 && previous_kept && (!multiple || c != u','))
      out.append(pending, u' ');
    pending = 0;
    if (multiple && c == u',') {
      previous_kept = false;
      out += c;
      continue;
    }
    previous_kept = true;
    out += c;
  }
  value.swap(out);
}

bool is_valid_number(u16string_view text, bool strict, double* value,
                     u16string* normalized) {
  // CInput::IsValidNumber (0x1800D30E8). IsCharSpaceW is approximated with
  // the HTML whitespace set.
  const auto is_space = [](char16_t c) {
    return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' || c == u'\f';
  };
  if (value != nullptr) *value = 0.0;
  if (normalized != nullptr) normalized->clear();
  if (text.empty()) return false;
  if (!strict && is_space(text[0])) return false;
  std::size_t start = 0;
  while (start < text.size() && is_space(text[start])) ++start;
  if (start >= text.size()) return false;
  const std::string narrow = utf16_to_utf8(text.substr(start));
  char* end = nullptr;
  const double parsed = std::strtod(narrow.c_str(), &end);
  if (!std::isfinite(parsed)) return false;
  if (end == narrow.c_str()) return false;
  std::size_t consumed = static_cast<std::size_t>(end - narrow.c_str());
  if (strict) {
    while (consumed < narrow.size() && is_space(text[start + consumed]))
      ++consumed;
  }
  if (consumed != narrow.size()) return false;
  if (value != nullptr) *value = parsed;
  if (normalized != nullptr) {
    std::size_t number_end = static_cast<std::size_t>(end - narrow.c_str());
    if (start != 0 || number_end != narrow.size())
      *normalized = text.substr(start, number_end);
    else
      *normalized = text;
  }
  return true;
}

bool is_empty_or_valid_number(u16string_view text, bool strict,
                              u16string* normalized) {
  // IsEmptyOrIsValidNumber (0x1800D30B0):
  //   if (text && *text) return IsValidNumber(text, a2, a3, null);
  //   if (a3) CStr::_Free(a3);
  //   return true;
  if (!text.empty()) return is_valid_number(text, strict, nullptr, normalized);
  if (normalized != nullptr) normalized->clear();
  return true;
}

int sanitize_email_value(u16string* text, bool strip_comma) {
  // SanitizeEmailValue (0x1802DD94C), decoded from the DLL's assembly:
  //   out = 0; seen = false; pending = 0;
  //   for each c:
  //     if (IsSpace(c)) { ++pending; continue; }
  //     if (pending > 0 && seen && !(strip_comma && c == ',')) {
  //       write `pending` spaces; out += pending;
  //     }
  //     if (strip_comma && c == ',') seen = false; else seen = true;
  //     text[out++] = c; pending = 0;
  //   text[out] = 0; SetLengthNoAlloc(out); return out;
  if (text == nullptr) return 0;
  std::size_t out = 0;
  bool seen = false;
  std::size_t pending = 0;
  for (char16_t c : *text) {
    if (CssTokenizer::is_space(c)) {
      ++pending;
      continue;
    }
    if (pending > 0 && seen && !(strip_comma && c == u',')) {
      for (std::size_t i = 0; i < pending; ++i) (*text)[out++] = u' ';
    }
    if (strip_comma && c == u',') {
      seen = false;
    } else {
      seen = true;
    }
    (*text)[out++] = c;
    pending = 0;
  }
  text->resize(out);
  return static_cast<int>(out);
}

u16string strip_char_space_w(u16string_view text) {
  // IsCharSpaceW: CRT iswspace in the C locale.
  auto is_char_space_w = [](char16_t c) {
    return c == u' ' || (c >= u'\t' && c <= u'\r');
  };
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end && is_char_space_w(text[begin])) ++begin;
  while (end > begin && is_char_space_w(text[end - 1])) --end;
  return u16string(text.substr(begin, end - begin));
}

int print_margin_inches(int stored_thousandths) {
  // get_marginTop/Bottom/Left/Right (0x180B08210/0x180B08150/0x180B08190/
  // 0x180B081D0): *out = stored / 1000, C integer division (truncating).
  return stored_thousandths / 1000;
}

bool print_margin_thousandths(int inches, int* stored) {
  // put_margin*: if (inches < 0) return E_INVALIDARG;
  // *field = 1000 * inches (32-bit wrapping multiply).
  if (inches < 0 || stored == nullptr) return false;
  *stored = static_cast<int>(1000u * static_cast<unsigned>(inches));
  return true;
}

int print_page_extent(int stored) {
  // get_pageHeight/get_pageWidth (0x180B083F0/0x180B08450) divide by 10 with
  // the magic 0x66666667 and a sign fix, i.e. truncating signed division.
  return stored / 10;
}

bool print_is_landscape(int page_width, int page_height) {
  // get_orientation (0x180B08370) compares the two dwords and picks
  // "landscape" (0x1815631D0) when width > height, else "portrait"
  // (0x1815631B8).
  return page_width > page_height;
}

int datetime_numeric_error_bits(std::int64_t value, bool has_min,
                                std::int64_t min, bool has_max,
                                std::int64_t max, std::int64_t allowed_step,
                                std::int64_t step_base) {
  // ValidateNumericConstraints (0x1800D32CC): the bits are OR-ed onto the
  // caller's mask; each test is independent.
  int bits = 0;
  if (has_min && value < min) bits |= 0x10;   // rangeUnderflow
  if (has_max && value > max) bits |= 0x20;   // rangeOverflow
  if (allowed_step != 0 && (step_base - value) % allowed_step != 0)
    bits |= 0x40;                            // stepMismatch
  return bits;
}

std::int64_t datetime_step_base(bool has_min, std::int64_t min,
                                bool has_value, std::int64_t value) {
  // _GetStepBase (0x180BE3884): min, else value, else the Unix epoch.
  if (has_min) return min;
  if (has_value) return value;
  return kDateTimeUnixEpochTicks;
}

int print_resolution(int first, int second) {
  // get_resolution (0x180B08490): cmp/cmovge, a signed minimum.
  return second < first ? second : first;
}

int decimal_wchar_to_fixed(u16string_view text) {
  // CTemplatePrinter::DecimalWCHARToFixed (0x180B0276C). The original uses
  // 32-bit int arithmetic that wraps; uint32_t reproduces that exactly.
  const std::size_t length = text.size();
  std::size_t position = 0;
  while (position < length && text[position] == u' ') ++position;
  if (position >= length) return 0;
  std::uint32_t value = 0;
  int fraction_digits = 0;
  while (position < length && text[position] >= u'0' && text[position] <= u'9')
    value = 10 * value + (text[position++] - u'0');
  if (position < length && text[position] == u'.' && position + 1 < length) {
    std::size_t fraction = position + 1;
    while (fraction_digits < 5 && fraction < length &&
           text[fraction] >= u'0' && text[fraction] <= u'9') {
      value = 10 * value + (text[fraction++] - u'0');
      ++fraction_digits;
    }
    if (fraction_digits >= 5) return static_cast<int>(value);
  }
  for (int i = fraction_digits; i < 5; ++i) value *= 10;
  return static_cast<int>(value);
}

u16string Node::validation_message() const {
  // Default per-type messages are not available from edgehtml.dll's
  // resources (§158), so only a custom validity message can be reported.
  if (validity_state(*this).custom_error) return custom_validity_message_;
  return {};
}

void Node::set_data(u16string_view text) {
  MutationRecord record;
  record.type = u"characterData";
  record.target = this;
  record.has_old_value = true;
  record.old_value = data;
  data = u16string(text);
  queue_mutation_record(this, std::move(record));
}

Node* Node::append_text(u16string_view text) {
  if (text.empty()) return nullptr;
  if (!children_.empty() && children_.back()->is_text()) {
    Node* last = children_.back().get();
    last->set_data(last->data + u16string(text));
    return last;
  }
  return append_child(make_text(text));
}

void Node::serialize_into(u16string& out) const {
  switch (type_) {
    case NodeType::Document:
      for (const auto& child : children_) child->serialize_into(out);
      break;
    case NodeType::DocumentType:
      out += u"<!DOCTYPE ";
      out += doctype_name;
      if (!public_id.empty()) {
        out += u" PUBLIC \"";
        out += public_id;
        out += u"\"";
        if (!system_id.empty()) {
          out += u" \"";
          out += system_id;
          out += u"\"";
        }
      } else if (!system_id.empty()) {
        out += u" SYSTEM \"";
        out += system_id;
        out += u"\"";
      }
      out += u">";
      break;
    case NodeType::Element:
      out += u"<";
      out += tag_name;
      for (const DomAttribute& attr : attributes) {
        out += u" ";
        out += attr.name;
        out += u"=\"";
        escape_attr(attr.value, out);
        out += u"\"";
      }
      out += u">";
      if (ns == Namespace::HTML && is_void_element(tag_name)) break;
      if (ns == Namespace::HTML && is_rawtext_element(tag_name)) {
        for (const auto& child : children_) {
          if (child->is_text()) out += child->data;
          else child->serialize_into(out);
        }
      } else {
        for (const auto& child : children_) child->serialize_into(out);
      }
      out += u"</";
      out += tag_name;
      out += u">";
      break;
    case NodeType::Text:
      if (parent_ != nullptr && parent_->is_element() &&
          parent_->ns == Namespace::HTML &&
          is_rawtext_element(parent_->tag_name)) {
        out += data;
      } else {
        escape_text(data, out);
      }
      break;
    case NodeType::Comment:
      out += u"<!--";
      out += data;
      out += u"-->";
      break;
  }
}

u16string Node::serialize_html() const {
  u16string out;
  serialize_into(out);
  return out;
}

std::vector<Node*> Node::get_elements_by_tag_name(u16string_view tag) const {
  std::vector<Node*> out;
  bool all = (tag == u"*");
  std::function<void(const Node*)> walk = [&](const Node* node) {
    for (const auto& child : node->children_) {
      if (child->is_element()) {
        if (all || ieq(child->tag_name, tag)) out.push_back(child.get());
      }
      walk(child.get());
    }
  };
  walk(this);
  return out;
}

Node* Node::get_element_by_id(u16string_view wanted) const {
  for (const auto& child : children_) {
    if (child->is_element()) {
      const u16string* attr = child->get_attribute(u"id");
      if (attr != nullptr && *attr == wanted) return child.get();
    }
    if (Node* found = child->get_element_by_id(wanted)) return found;
  }
  return nullptr;
}

std::vector<Node*> Node::query_selector_all(
    u16string_view selector_list) const {
  std::vector<Node*> out;
  SelectorList selectors;
  if (!parse_selector_list(selector_list, &selectors)) return out;
  std::function<void(const Node*)> walk = [&](const Node* node) {
    for (const auto& child : node->children_) {
      if (child->is_element() &&
          matches_selector_list(selectors, *child)) {
        out.push_back(child.get());
      }
      walk(child.get());
    }
  };
  walk(this);
  return out;
}

bool Node::matches(u16string_view selector_list) const {
  SelectorList selectors;
  if (!parse_selector_list(selector_list, &selectors)) return false;
  return matches_selector_list(selectors, *this);
}

Node* Node::query_selector(u16string_view selector_list) const {
  std::vector<Node*> all = query_selector_all(selector_list);
  return all.empty() ? nullptr : all.front();
}

std::unique_ptr<Node> Node::make_document() {
  return std::make_unique<Node>(NodeType::Document);
}

std::unique_ptr<Node> Node::make_element(const u16string& tag, Namespace ns) {
  auto node = std::make_unique<Node>(NodeType::Element);
  node->tag_name = (ns == Namespace::HTML) ? lower_str(tag) : tag;
  node->ns = ns;
  return node;
}

std::unique_ptr<Node> Node::make_text(u16string_view text) {
  auto node = std::make_unique<Node>(NodeType::Text);
  node->data.assign(text.begin(), text.end());
  return node;
}

std::unique_ptr<Node> Node::make_comment(u16string_view text) {
  auto node = std::make_unique<Node>(NodeType::Comment);
  node->data.assign(text.begin(), text.end());
  return node;
}

std::unique_ptr<Node> Node::make_doctype(const u16string& name,
                                         const u16string& pub,
                                         const u16string& sys) {
  auto node = std::make_unique<Node>(NodeType::DocumentType);
  node->doctype_name = name;
  node->public_id = pub;
  node->system_id = sys;
  return node;
}

// ---- Property descriptors --------------------------------------------------

std::uint32_t hash_string_ci(u16string_view text, std::uint32_t seed) {
  for (char16_t c : text) {
    const std::uint32_t folded =
        static_cast<std::uint32_t>(c) & 0xFFFFFFDFu;
    seed = folded + ((seed >> 7) | (seed << 25));
  }
  return seed;
}

std::uint32_t hash_string_ci_detect(u16string_view text,
                                   std::uint32_t seed) {
  // HashStringCiDetectW (0x180420FD8):
  //   while (length && *text <= 0x7F) {
  //     c = *text++; seed = (c & 0xFFFFFFDF) + __ROR4__(seed, 7); --length;
  //   }
  //   if (length) return HashStringCiW(original_text, original_length,
  //                                    original_seed);
  //   return seed == 0 ? 1 : seed;
  std::uint32_t v3 = seed;
  std::size_t i = 0;
  for (; i < text.size(); ++i) {
    const char16_t c = text[i];
    if (c > 0x7Fu) return hash_string_ci(text, seed);
    v3 = (static_cast<std::uint32_t>(c) & 0xFFFFFFDFu) +
         ((v3 >> 7) | (v3 << 25));  // __ROR4__(v3, 7)
  }
  return v3 == 0 ? 1 : v3;
}

u16string property_lookup_name(u16string_view node_name) {
  const std::size_t colon = node_name.find(u':');
  if (colon == u16string_view::npos) return u16string(node_name);
  return u16string(node_name.substr(colon + 1));
}

const PropertyDescriptor* PropertyDescriptorTable::find(
    u16string_view name, bool case_sensitive) const {
  for (const PropertyDescriptor& entry : entries_) {
    if (case_sensitive ? entry.name == name : ieq(entry.name, name))
      return &entry;
  }
  return nullptr;
}

bool is_internal_dispid(int dispid) {
  return (static_cast<unsigned int>(dispid) & 0xFFFF0000u) == 0x80010000u;
}

bool is_temporary_dispid(int dispid) {
  // IsTemporaryDISPID (0x18033A0F8):
  //   if ((unsigned)(dispid + 2147412099) > 0x36
  //       || !_bittest64(&0x600000049C0007, (unsigned char)(dispid - 125))) {
  //     if (dispid != -2147411920 && dispid != -2147412003
  //         && (unsigned)(dispid + 2147411873) > 1 && dispid != -2147411853)
  //       return false;
  //   }
  //   return true;
  const auto bit_test = [](std::uint64_t mask, unsigned index) {
    return ((mask >> (index & 63)) & 1u) != 0;
  };
  const unsigned wrapped =
      static_cast<unsigned int>(dispid) + 2147412099u;
  if (wrapped > 0x36u ||
      !bit_test(0x600000049C0007ull,
                static_cast<unsigned char>(static_cast<unsigned int>(dispid) -
                                           125u))) {
    if (dispid != -2147411920 && dispid != -2147412003 &&
        static_cast<unsigned int>(dispid) + 2147411873u > 1u &&
        dispid != -2147411853) {
      return false;
    }
  }
  return true;
}

int get_compat_mode(const Node& document, u16string* out) {
  // get_compatMode (0x180573FA0):
  //   if (!a2) return E_POINTER;
  //   markup = Markup(this);
  //   return StringFromEnum(s_enumdeschtmlCompatMode, markup[+1088] == 0);
  if (out == nullptr) return static_cast<int>(0x80004003u);
  *out = document.quirks_mode ? u"BackCompat" : u"CSS1Compat";
  return 0;
}

bool is_text_and_not_hidden_internal(unsigned int input_type) {
  // IsTextAndNotHiddenInternal (0x1800897D0):
  //   if (type <= 0x14 && _bittest(&0x1F1040, type)) return true;
  //   return false;
  return input_type <= 0x14u && ((0x1F1040u >> input_type) & 1u) != 0;
}

bool is_date_time_control(unsigned int type_flags) {
  // IsDateTimeControl (0x180089410):
  //   bits = flags & 0x1F0; return bits >= 0x150 && bits <= 0x190;
  const unsigned int bits = type_flags & 0x1F0u;
  return bits >= 0x150u && bits <= 0x190u;
}

bool is_read_only_eligible(unsigned int type_flags) {
  // IsReadOnlyEligible (0x180087554):
  //   if (IsTextAndNotHiddenInternal((type_flags >> 4) & 0x1F)
  //       || IsDateTimeControl(type_flags)) return true;
  //   return false;
  return is_text_and_not_hidden_internal((type_flags >> 4) & 0x1Fu) ||
         is_date_time_control(type_flags);
}

const ElementNodeView& effective_element_node(const ElementNodeView& node) {
  // if ((node[+84] & 0x4000001) == 0x4000001 || node[+48] == nullptr)
  //   return node;
  // return node[+40];
  if ((node.flags84 & 0x4000001u) == 0x4000001u || node.field48 == nullptr) {
    return node;
  }
  if (node.field40 == nullptr) return node;  // the DLL would dereference it
  return *node.field40;
}

const ElementNodeView* parent(const ElementNodeView& node) {
  // Parent (0x1803A4C30):
  //   if ((this[0x54] & 0x4000001) == 0x4000001) return null;
  //   return this[0x30];
  if ((node.flags84 & 0x4000001u) == 0x4000001u) return nullptr;
  return node.field48;
}

std::optional<int> root_font_height_early(const ElementNodeView& node) {
  // GetRootFontHeightInTwips (0x180158A60):
  //   v2 = <effective node>;
  //   if ((v2[+84] & 4) == 0) return 240;
  //   if (v2[+40] == nullptr) return 240;
  const ElementNodeView& effective = effective_element_node(node);
  if ((effective.flags84 & 4u) == 0) return 240;
  if (effective.field40 == nullptr) return 240;
  return std::nullopt;
}

bool element_table_flag(int tag) {
  // The 56-byte element table records at 0x181167680: bit 0 of the first
  // dword, extracted from the DLL.
  static constexpr int kSpecial[] = {0,  29, 35, 91, 237, 239,
                                     240, 241, 242, 243, 244, 245, 246};
  for (const int special : kSpecial) {
    if (special == tag) return true;
  }
  return false;
}

const ElementNodeView* find_root_font_element(
    const ElementNodeView* root_node) {
  // GetRootFontHeightInTwips (0x180158A60):
  //   node = root[+144];
  //   if (!node) goto none;
  //   do { if (node[+84] & 2) break; node = GetNextPreorderNode(root, node); }
  //   while (node);
  //   if (!node) goto none;
  //   do { if (node[+84] & 1) break; node = GetNextSibling(node); }
  //   while (node);
  //   if (node) {
  //     while (1) {
  //       tag = node[+120] >> 16;
  //       if ((table[tag] & 1) == 0) break;
  //       for (node = GetNextSibling(node); node;
  //            node = GetNextSibling(node))
  //         if (node[+84] & 1) break;
  //       if (!node) goto none;
  //     }
  //   }
  // none: node = root;
  if (root_node == nullptr) return nullptr;
  const ElementNodeView* node = root_node->field144;
  if (node == nullptr) return root_node;
  while (node != nullptr && (node->flags84 & 2u) == 0) {
    node = get_next_preorder_node(root_node, node);
  }
  if (node == nullptr) return root_node;
  while (node != nullptr && (node->flags84 & 1u) == 0) {
    node = get_next_sibling(node);
  }
  if (node == nullptr) return root_node;
  for (;;) {
    const int tag = static_cast<std::int16_t>(node->tag_dword120 >> 16);
    if (!element_table_flag(tag)) break;
    node = get_next_sibling(node);
    while (node != nullptr) {
      if ((node->flags84 & 1u) != 0) break;
      node = get_next_sibling(node);
    }
    if (node == nullptr) return root_node;
  }
  return node;
}

const ElementNodeView* get_next_preorder_node(const ElementNodeView* root,
                                              const ElementNodeView* node) {
  // GetNextPreorderNode (0x1803C0ED0):
  //   if (!node) return root;
  //   if ((node[+84] & 1) == 0 || (result = node[+144]) == nullptr) {
  //     if (node == root) return nullptr;
  //     while (1) {
  //       result = node[+64];
  //       if (result) break;
  //       node = (node[+84] & 0x4000001) == 0x4000001 ? nullptr : node[+48];
  //       if (node == root) return nullptr;
  //     }
  //     if (node == root) return nullptr;
  //   }
  //   return result;
  if (node == nullptr) return root;
  const ElementNodeView* result = nullptr;
  if ((node->flags84 & 1u) == 0 || (result = node->field144) == nullptr) {
    if (node == root) return nullptr;
    for (;;) {
      if (node == nullptr) return nullptr;  // the DLL would dereference it
      result = node->field64;
      if (result != nullptr) break;
      node = (node->flags84 & 0x4000001u) == 0x4000001u ? nullptr
                                                       : node->field48;
      if (node == root) return nullptr;
    }
    if (node == root) return nullptr;
  }
  return result;
}

const ElementNodeView* element_node_parent(const ElementNodeView* node) {
  // Parent: (node[+84] & 0x4000001) == 0x4000001 ? null : node[+48];
  if (node == nullptr) return nullptr;
  if ((node->flags84 & 0x4000001u) == 0x4000001u) return nullptr;
  return node->field48;
}

const ElementNodeView* get_next_sibling(const ElementNodeView* node) {
  // GetNextSibling (0x18045B810):
  //   v1 = node[+64];
  //   if (!v1) {
  //     do {
  //       if ((node[+84] & 0x4000001) == 0x4000001) return nullptr;
  //       node = node[+48]; if (!node) return nullptr;
  //     } while ((node[+84] & 2) == 0 && node[+64] == 0);
  //     if (node[+84] & 2) return nullptr;
  //     v1 = node[+64]; if (!v1) return nullptr;
  //   }
  //   if ((v1[+84] & 2) == 0) {
  //     v3 = (v1[+84] & 0x4000001) == 0x4000001 ? null : v1[+48];
  //     if ((v3[+84] & 2) == 0)
  //       do { v5 = Parent(v3); if (!v5) break; v3 = v5; }
  //       while ((v5[+84] & 2) == 0);
  //     do {
  //       if ((v1[+84] & 1) == 0 || (v4 = v1[+144]) == 0) {
  //         if (v1 == v3) goto LABEL_23;
  //         while (1) {
  //           v4 = v1[+64]; if (v4) break;
  //           v1 = (v1[+84] & 0x4000001) == 0x4000001 ? 0 : v1[+48];
  //           if (v1 == v3) goto LABEL_23;
  //         }
  //         if (v1 == v3) LABEL_23: v4 = 0;
  //       }
  //       v1 = v4;
  //     } while (v4 != 0 && (v4[+84] & 2) == 0);
  //   }
  //   return v1;
  const ElementNodeView* current = node;
  const ElementNodeView* sibling = current->field64;
  if (sibling == nullptr) {
    do {
      if ((current->flags84 & 0x4000001u) == 0x4000001u) return nullptr;
      current = current->field48;
      if (current == nullptr) return nullptr;
    } while ((current->flags84 & 2u) == 0 && current->field64 == nullptr);
    if ((current->flags84 & 2u) != 0) return nullptr;
    sibling = current->field64;
    if (sibling == nullptr) return nullptr;
  }
  if ((sibling->flags84 & 2u) == 0) {
    const ElementNodeView* scope =
        (sibling->flags84 & 0x4000001u) == 0x4000001u ? nullptr
                                                      : sibling->field48;
    if (scope == nullptr) return sibling;  // the DLL would dereference null
    if ((scope->flags84 & 2u) == 0) {
      for (;;) {
        const ElementNodeView* const parent = element_node_parent(scope);
        if (parent == nullptr) break;
        scope = parent;
        if ((parent->flags84 & 2u) != 0) break;
      }
    }
    const ElementNodeView* next = nullptr;
    do {
      next = (sibling->flags84 & 1u) != 0 ? sibling->field144 : nullptr;
      if (next == nullptr) {
        if (sibling == scope) {
          next = nullptr;
        } else {
          for (;;) {
            next = sibling->field64;
            if (next != nullptr) break;
            sibling = (sibling->flags84 & 0x4000001u) == 0x4000001u
                          ? nullptr
                          : sibling->field48;
            if (sibling == scope) break;
            if (sibling == nullptr) break;
          }
          if (sibling == scope) next = nullptr;
        }
      }
      sibling = next;
    } while (next != nullptr && (next->flags84 & 2u) == 0);
  }
  return sibling;
}

bool are_all_formats_valid(const ElementNodeView& node) {
  // AreAllFormatsValid (0x180459BE0):
  //   v = node[+120];
  //   return (v & 0x2000) && node[+126] && (v & 0x1000) && node[+124]
  //       && (v & 0x4000) && node[+130];
  const std::uint32_t flags = node.tag_dword120;
  return (flags & 0x2000u) != 0 && node.word126 != 0 &&
         (flags & 0x1000u) != 0 && node.word124 != 0 &&
         (flags & 0x4000u) != 0 && node.word130 != 0;
}

std::optional<std::uint16_t> char_format_index(const ElementNodeView& node) {
  // GetCharFormatDirect (0x180377670):
  //   v2 = (node[+120] & 0x2000) ? node[+126] : 0;
  //   if (v2 == 0) { ComputeFormatsHelper(this); v2 = *GetICF(this, &v5); }
  if ((node.tag_dword120 & 0x2000u) != 0 && node.word126 != 0) {
    return node.word126;
  }
  return std::nullopt;
}

const void* char_format_at(const CharFormatCacheView& cache, int index) {
  // GetCharFormatDirect (0x180377670):
  //   if (index < 0 || index >= cache[+64]) __debugbreak();
  //   return cache[+56][index / 128][24 * (index % 128)] as CCharFormat*;
  if (index < 0 || static_cast<std::uint32_t>(index) >= cache.count) {
    return nullptr;  // the DLL debug-breaks
  }
  if (cache.blocks == nullptr) return nullptr;
  const unsigned char* const block =
      static_cast<const unsigned char*>(cache.blocks[index / 128]);
  if (block == nullptr) return nullptr;
  const void* const* const entry =
      reinterpret_cast<const void* const*>(block + 24 * (index % 128));
  return *entry;
}

bool is_quirks_body_element(const ElementNodeView& node) {
  // IsQuirksBodyElement (0x180450150):
  //   if ((node[+120] & 0xFFFF0000) == 0x120000 && markup[+1088] != 0)
  //     return true;
  //   return false;
  return (node.tag_dword120 & 0xFFFF0000u) == 0x120000u && node.quirks_mode;
}

bool is_quirks_zero_top_bottom_child_margins(const ElementNodeView& node) {
  // IsQuirksZeroTopBottomChildMargins (0x1804536F0):
  //   v1 = this;
  //   if ((this[+84] & 0x4000001) != 0x4000001 && this[+48] != nullptr)
  //     v1 = this[+48];
  //   v2 = (v1[+84] & 4) ? v1[+40] : nullptr;
  //   tag = (i16)this[+122];
  //   return v2[+1088] != 0 && (tag < 19 || tag >= 112)
  //          && (tag == 18 || tag == 112 || tag == 115);
  const ElementNodeView& effective = effective_element_node(node);
  bool quirks = false;
  if ((effective.flags84 & 4u) != 0 && effective.field40 != nullptr) {
    quirks = effective.field40->quirks_mode;  // the DLL would dereference null
  }
  const std::int16_t tag = static_cast<std::int16_t>(node.tag_dword120 >> 16);
  return quirks && (tag < 19 || tag >= 112) &&
         (tag == 18 || tag == 112 || tag == 115);
}

const char16_t* vtable_desc_to_string(const VTableDescView& desc) {
  // VTableDescToString (0x18034A580):
  //   v1 = desc[0]; v2 = desc[+12] >> 26;
  //   if (v2 & 4) v1 = *v1;
  //   if (v2 & 2) { r = v1[2]; if (!r) r = v1[1]; }
  //   else if (desc[+12] & 0x4000000) { r = v1[1]; if (!r) r = v1[2]; }
  //   else return nullptr;
  //   return r;
  const void* const* names = desc.data;
  const std::uint32_t shifted = desc.flags >> 26;
  if ((shifted & 4u) != 0) names = static_cast<const void* const*>(*names);
  if (names == nullptr) return nullptr;
  if ((shifted & 2u) != 0) {
    const char16_t* const third = static_cast<const char16_t*>(names[2]);
    return third != nullptr ? third : static_cast<const char16_t*>(names[1]);
  }
  if ((desc.flags & 0x4000000u) != 0) {
    const char16_t* const second = static_cast<const char16_t*>(names[1]);
    return second != nullptr ? second : static_cast<const char16_t*>(names[2]);
  }
  return nullptr;
}

const void* slow_get_prop_desc(const VTableDescView& desc, int owner) {
  // SlowGetPropDesc (0x18034A740):
  //   v2 = desc[+12] >> 26;
  //   if (!(v2 & 4)) {
  //     if ((v2 & 2) && owner == 0 || (desc[+12] & 0x4000000) && owner == 1)
  //       return desc[0];
  //     return nullptr;
  //   }
  //   if (owner == 0) return desc[0][0];
  //   if (owner != 1) return nullptr;
  //   return desc[0][1];
  const std::uint32_t shifted = desc.flags >> 26;
  if ((shifted & 4u) == 0) {
    if (((shifted & 2u) != 0 && owner == 0) ||
        ((desc.flags & 0x4000000u) != 0 && owner == 1)) {
      return desc.data[0];
    }
    return nullptr;
  }
  const void* const* const inner =
      static_cast<const void* const*>(desc.data[0]);
  if (owner == 0) return inner[0];
  if (owner != 1) return nullptr;
  return inner[1];
}

bool names_equal_exact(std::u16string_view text,
                        std::u16string_view candidate) {
  // _wcsnzequal (0x18034A6E0), decoded from the assembly:
  //   for (i = 0; i < count; ++i) {
  //     if (candidate[i] == 0) break;
  //     if (text[i] != candidate[i]) return false;
  //   }
  //   return i == count && candidate[count] == 0;
  const std::size_t count = text.size();
  if (candidate.size() != count) return false;
  for (std::size_t i = 0; i < count; ++i) {
    if (text[i] != candidate[i]) return false;
  }
  return true;
}

bool names_equal_ci(std::u16string_view text, std::u16string_view candidate) {
  // _7csnziequal (0x18034B2A0): as above, but a differing pair is accepted
  // when it differs by 0x20 and one of them is an ASCII letter.
  const std::size_t count = text.size();
  if (candidate.size() != count) return false;
  for (std::size_t i = 0; i < count; ++i) {
    char16_t a = text[i];
    char16_t b = candidate[i];
    if (a == b) continue;
    if ((a ^ b) != 0x20u) return false;
    const auto is_letter = [](char16_t c) {
      return (c >= u'A' && c <= u'Z') || (c >= u'a' && c <= u'z');
    };
    if (!is_letter(a) && !is_letter(b)) return false;
  }
  return true;
}

int get_internal_storage_dispid_for_transform_property_desc(
    std::u16string_view name) {
  // GetInternalStorageDispidForTransformPropertyDesc (0x180152D00):
  //   if (desc == &s_propdescCSVGMixinPropertiestransform) return 0x80011537;
  //   if (desc == &s_propdescCSVGGradientElementgradientTransform) return 0x41D;
  //   if (desc == &s_propdescCSVGPatternElementpatternTransform) return 0x41F;
  //   return -1;
  if (names_equal_ci(name, u"transform")) return static_cast<int>(0x80011537u);
  if (names_equal_ci(name, u"gradientTransform")) return 0x41D;
  if (names_equal_ci(name, u"patternTransform")) return 0x41F;
  return -1;
}

int is_uniform_in_current_program(const WebGLRenderingContextView& context,
                                  const WebGLUniformLocationView& location) {
  // IsUniformInCurrentProgram (0x1800E45F0):
  //   program = this[0x1A0];
  //   if (!program) return 0x80046027;
  //   if (program[0x30] != location[0x58]) return 0x8004602B;
  //   if (program[0x58] != location[0x5C]) return 0x8004602B;
  //   return 0;
  const WebGLProgramView* program = context.current_program;
  if (program == nullptr) return static_cast<int>(0x80046027u);
  if (program->field_30 != location.field_58) {
    return static_cast<int>(0x8004602Bu);
  }
  if (program->field_58 != location.field_5c) {
    return static_cast<int>(0x8004602Bu);
  }
  return 0;
}

const VTableDescView* assoc_from_string(const AssocArrayVTableModel& table,
                                        std::u16string_view text,
                                        unsigned hash, bool case_insensitive) {
  // AssocFromString (0x18034E218) / AssocFromStringCi (0x18034A790):
  //   buckets = table[+10]; index = hash % buckets;
  //   step = (hash & table[+12]) + 1;
  //   for (;;) {
  //     entry = table[0][index];
  //     if (!entry) return nullptr;
  //     if (entry[+24] == hash
  //         && names_equal(text, VTableDescToString(entry))) return entry;
  //     index = (index + buckets - step) % buckets;
  //   }
  if (table.entries == nullptr || table.bucket_count == 0) return nullptr;
  const unsigned buckets = table.bucket_count;
  unsigned index = hash % buckets;
  const unsigned step = (hash & table.mask) + 1u;
  for (;;) {
    const VTableDescView* const entry = table.entries[index];
    if (entry == nullptr) return nullptr;
    if (entry->hash == hash) {
      const char16_t* const name = vtable_desc_to_string(*entry);
      const std::u16string_view candidate =
          name != nullptr ? std::u16string_view(name) : std::u16string_view();
      const bool equal = case_insensitive ? names_equal_ci(text, candidate)
                                          : names_equal_exact(text, candidate);
      if (equal) return entry;
    }
    index = (index + buckets - step) % buckets;
  }
}

const VTableDescView* get_cs(const AssocArrayVTableModel* const* aggregate,
                             std::u16string_view text, unsigned hash,
                             int owner, int version, unsigned* out_index) {
  // GetCs (0x18034E170), decoded from the assembly:
  //   found = nullptr; index = 0;
  //   while (*aggregate != nullptr) {
  //     assoc = AssocFromString(*aggregate, text, len, hash);
  //     versioned = nullptr;
  //     if (assoc != nullptr && SlowGetPropDesc(assoc, owner) != nullptr)
  //       versioned = VTableDescToOMVersionedDesc(assoc, version);
  //     ++index; ++aggregate; found = versioned;
  //     if (found != nullptr) { *out_index = index - 1; return found; }
  //   }
  //   if (found != nullptr) *out_index = index - 1;
  //   return found;
  const VTableDescView* found = nullptr;
  unsigned index = 0;
  while (*aggregate != nullptr) {
    const VTableDescView* const assoc =
        assoc_from_string(**aggregate, text, hash, false);
    const VTableDescView* versioned = nullptr;
    if (assoc != nullptr && slow_get_prop_desc(*assoc, owner) != nullptr) {
      versioned = vtable_desc_to_om_versioned_desc(assoc, version);
    }
    ++index;
    ++aggregate;
    found = versioned;
    if (found != nullptr) {
      *out_index = index - 1;
      return found;
    }
  }
  if (found != nullptr) *out_index = index - 1;
  return found;
}

const VTableDescView* find_prop_desc_in_aggregate_ci(
    const AssocArrayVTableModel* const* aggregate, std::u16string_view name) {
  // FindPropDescForName (0x18034A320), the a3 == 0 path:
  //   hash = HashStringCi(name, len, 0);
  //   for (each table in the aggregate) {
  //     entry = probe(table, name, hash, case-insensitive);
  //     mapped = (entry && SlowGetPropDesc(entry, owner 1))
  //                  ? VTableDescToOMVersionedDesc(entry, version 1) : nullptr;
  //     if (mapped) return mapped;
  //   }
  //   return nullptr;
  const unsigned hash = hash_string_ci(name, 0);
  while (*aggregate != nullptr) {
    const VTableDescView* const entry =
        assoc_from_string(**aggregate, name, hash, true);
    const VTableDescView* mapped = nullptr;
    if (entry != nullptr && slow_get_prop_desc(*entry, 1) != nullptr) {
      mapped = vtable_desc_to_om_versioned_desc(entry, 1);
    }
    ++aggregate;
    if (mapped != nullptr) return mapped;
  }
  return nullptr;
}

const void* fast_get_prop_desc(const VTableDescView& desc, int owner) {
  // FastGetPropDesc (0x1804DF9D8):
  //   result = desc[0];
  //   if (desc[+12] & 0x10000000) {
  //     if (owner != 0) return result[1];
  //     return result[0];
  //   }
  //   return result;
  const void* const result = desc.data[0];
  if ((desc.flags & 0x10000000u) != 0) {
    const void* const* const inner = static_cast<const void* const*>(result);
    return owner != 0 ? inner[1] : inner[0];
  }
  return result;
}

const VTableDescView* vtable_desc_to_om_versioned_desc(
    const VTableDescView* desc, int version) {
  // VTableDescToOMVersionedDesc (0x18034A530):
  //   if (desc && ((desc[+12] >> 20) & 0x3F) != 0) {
  //     if (version == 0) version = 1;
  //     v3 = nullptr;
  //     while (true) {
  //       v4 = (desc[+12] >> 20) & 0x3F;
  //       if (v4 == version) break;
  //       if (v4 <= version) {
  //         v3 = desc; desc = desc[+16];
  //         if (desc != nullptr) continue;
  //       }
  //       return v3;
  //     }
  //   }
  //   return desc;
  if (desc != nullptr && ((desc->flags >> 20) & 0x3Fu) != 0) {
    if (version == 0) version = 1;
    const VTableDescView* previous = nullptr;
    while (true) {
      const unsigned int current = (desc->flags >> 20) & 0x3Fu;
      if (static_cast<int>(current) == version) break;
      if (static_cast<int>(current) <= version) {
        previous = desc;
        desc = desc->next;
        if (desc != nullptr) continue;
      }
      return previous;
    }
  }
  return desc;
}

void ptr_bag_iterator_start(PtrBagIterator* it, int owner,
                            const PtrBagVTableModel* bag) {
  // Start (0x1804DFA84):
  //   if (bag) it[0] = bag;
  //   it[+12] = owner;
  //   if (owner == 0) it[+8] = bag[+14];
  //   else if (owner == 1) it[+8] = bag[+16];
  if (bag != nullptr) it->bag = bag;
  it->owner = owner;
  if (it->bag == nullptr) return;
  if (owner == 0) it->index = it->bag->owner0_start;
  else if (owner == 1) it->index = it->bag->owner1_start;
}

void ptr_bag_iterator_next(PtrBagIterator* it) {
  // Next (0x1804DF958):
  //   if (owner == 0) index = (entries[index].counts >> 12) & 0xFFF;
  //   else if (owner == 1) index = entries[index].counts & 0xFFF;
  if (it->bag == nullptr || it->bag->entries == nullptr) return;
  const PtrBagEntryView* const entry = it->bag->entries[it->index];
  if (entry == nullptr) return;  // the DLL would dereference null here
  if (it->owner == 0) {
    it->index = static_cast<std::uint16_t>((entry->counts >> 12) & 0xFFFu);
  } else if (it->owner == 1) {
    it->index = static_cast<std::uint16_t>(entry->counts & 0xFFFu);
  }
}

const void* ptr_bag_aggregate_iterator_item(const PtrBagAggregateIterator& it) {
  // Item (0x1801FDE7C):
  //   if (aggregate[aggregate_index] != 0)
  //     return entries[inner.index];
  //   return nullptr;
  if (it.aggregate == nullptr ||
      it.aggregate[it.aggregate_index] == nullptr) {
    return nullptr;
  }
  if (it.inner.bag == nullptr || it.inner.bag->entries == nullptr) {
    return nullptr;
  }
  const PtrBagEntryView* const entry = it.inner.bag->entries[it.inner.index];
  return entry != nullptr ? entry->descriptor : nullptr;
}

void ptr_bag_aggregate_iterator_next(PtrBagAggregateIterator* it) {
  // Next (0x1804DF8FC):
  //   if (aggregate[aggregate_index] != 0) {
  //     inner.Next();
  //     while (inner.index == 4095) {
  //       bag = aggregate[++aggregate_index];
  //       if (!bag) break;
  //       inner.Start(owner, bag);
  //     }
  //   }
  if (it->aggregate == nullptr ||
      it->aggregate[it->aggregate_index] == nullptr) {
    return;
  }
  ptr_bag_iterator_next(&it->inner);
  while (it->inner.index == 4095) {
    const PtrBagVTableModel* const bag = it->aggregate[++it->aggregate_index];
    if (bag == nullptr) break;
    ptr_bag_iterator_start(&it->inner, it->owner, bag);
  }
}

IdentifierKind identifier_kind_for_dispid(int dispid) {
  if (dispid == kIdDispId) return IdentifierKind::Id;
  if (dispid == kNameDispId) return IdentifierKind::Name;
  return IdentifierKind::Unique;
}

const PropertyDescriptorTable& html_input_text_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"accept", 2022, true});
    t.add(PropertyDescriptor{u"accessKey", static_cast<int>(0x800107D5u), true});
    t.add(PropertyDescriptor{u"align", static_cast<int>(0x80010049u), true});
    t.add(PropertyDescriptor{u"alt", 2010, true});
    t.add(PropertyDescriptor{u"aria-activedescendant", static_cast<int>(0x800104D0u), true});
    t.add(PropertyDescriptor{u"aria-atomic", static_cast<int>(0x8001160Bu), true});
    t.add(PropertyDescriptor{u"aria-autocomplete", static_cast<int>(0x8001160Cu), true});
    t.add(PropertyDescriptor{u"aria-busy", static_cast<int>(0x800104B5u), true});
    t.add(PropertyDescriptor{u"aria-checked", static_cast<int>(0x800104B6u), true});
    t.add(PropertyDescriptor{u"aria-colcount", static_cast<int>(0x8001159Bu), true});
    t.add(PropertyDescriptor{u"aria-colindex", static_cast<int>(0x8001159Cu), true});
    t.add(PropertyDescriptor{u"aria-colspan", static_cast<int>(0x8001159Du), true});
    t.add(PropertyDescriptor{u"aria-controls", static_cast<int>(0x800104CCu), true});
    t.add(PropertyDescriptor{u"aria-current", static_cast<int>(0x8001159Eu), true});
    t.add(PropertyDescriptor{u"aria-describedby", static_cast<int>(0x800104CDu), true});
    t.add(PropertyDescriptor{u"aria-details", static_cast<int>(0x800115A7u), true});
    t.add(PropertyDescriptor{u"aria-disabled", static_cast<int>(0x800104B7u), true});
    t.add(PropertyDescriptor{u"aria-dropeffect", static_cast<int>(0x8001160Du), true});
    t.add(PropertyDescriptor{u"aria-errormessage", static_cast<int>(0x8001159Fu), true});
    t.add(PropertyDescriptor{u"aria-expanded", static_cast<int>(0x800104B8u), true});
    t.add(PropertyDescriptor{u"aria-flowto", static_cast<int>(0x800104CEu), true});
    t.add(PropertyDescriptor{u"aria-grabbed", static_cast<int>(0x8001160Eu), true});
    t.add(PropertyDescriptor{u"aria-haspopup", static_cast<int>(0x800104B9u), true});
    t.add(PropertyDescriptor{u"aria-hidden", static_cast<int>(0x800104BAu), true});
    t.add(PropertyDescriptor{u"aria-invalid", static_cast<int>(0x800104BBu), true});
    t.add(PropertyDescriptor{u"aria-keyshortcuts", static_cast<int>(0x800115A0u), true});
    t.add(PropertyDescriptor{u"aria-label", static_cast<int>(0x8001160Fu), true});
    t.add(PropertyDescriptor{u"aria-labelledby", static_cast<int>(0x800104CFu), true});
    t.add(PropertyDescriptor{u"aria-level", static_cast<int>(0x800104C9u), true});
    t.add(PropertyDescriptor{u"aria-live", static_cast<int>(0x800104D3u), true});
    t.add(PropertyDescriptor{u"aria-modal", static_cast<int>(0x800115A1u), true});
    t.add(PropertyDescriptor{u"aria-multiline", static_cast<int>(0x80011610u), true});
    t.add(PropertyDescriptor{u"aria-multiselectable", static_cast<int>(0x800104BCu), true});
    t.add(PropertyDescriptor{u"aria-orientation", static_cast<int>(0x80011611u), true});
    t.add(PropertyDescriptor{u"aria-owns", static_cast<int>(0x800104D1u), true});
    t.add(PropertyDescriptor{u"aria-placeholder", static_cast<int>(0x800115A2u), true});
    t.add(PropertyDescriptor{u"aria-posinset", static_cast<int>(0x800104C7u), true});
    t.add(PropertyDescriptor{u"aria-pressed", static_cast<int>(0x800104BDu), true});
    t.add(PropertyDescriptor{u"aria-readonly", static_cast<int>(0x800104BEu), true});
    t.add(PropertyDescriptor{u"aria-relevant", static_cast<int>(0x800104D4u), true});
    t.add(PropertyDescriptor{u"aria-required", static_cast<int>(0x800104BFu), true});
    t.add(PropertyDescriptor{u"aria-roledescription", static_cast<int>(0x800115A3u), true});
    t.add(PropertyDescriptor{u"aria-rowcount", static_cast<int>(0x800115A4u), true});
    t.add(PropertyDescriptor{u"aria-rowindex", static_cast<int>(0x800115A5u), true});
    t.add(PropertyDescriptor{u"aria-rowspan", static_cast<int>(0x800115A6u), true});
    t.add(PropertyDescriptor{u"aria-secret", static_cast<int>(0x800104C0u), true});
    t.add(PropertyDescriptor{u"aria-selected", static_cast<int>(0x800104C1u), true});
    t.add(PropertyDescriptor{u"aria-setsize", static_cast<int>(0x800104C8u), true});
    t.add(PropertyDescriptor{u"aria-sort", static_cast<int>(0x80011612u), true});
    t.add(PropertyDescriptor{u"aria-valuemax", static_cast<int>(0x800104CBu), true});
    t.add(PropertyDescriptor{u"aria-valuemin", static_cast<int>(0x800104CAu), true});
    t.add(PropertyDescriptor{u"aria-valuenow", static_cast<int>(0x800104C6u), true});
    t.add(PropertyDescriptor{u"aria-valuetext", static_cast<int>(0x80011613u), true});
    t.add(PropertyDescriptor{u"autofocus", static_cast<int>(0x800107E7u), true});
    t.add(PropertyDescriptor{u"border", 2012, true});
    t.add(PropertyDescriptor{u"cache", 2021, true});
    t.add(PropertyDescriptor{u"checked", 2008, true});
    t.add(PropertyDescriptor{u"class", static_cast<int>(0x800103E9u), true});
    t.add(PropertyDescriptor{u"contentEditable", static_cast<int>(0x8001142Au), true});
    t.add(PropertyDescriptor{u"dir", static_cast<int>(0x800113FDu), true});
    t.add(PropertyDescriptor{u"disabled", static_cast<int>(0x8001004Cu), true});
    t.add(PropertyDescriptor{u"draggable", static_cast<int>(0x80011520u), true});
    t.add(PropertyDescriptor{u"dynsrc", 2017, true});
    t.add(PropertyDescriptor{u"formaction", 2036, true});
    t.add(PropertyDescriptor{u"formenctype", 2037, true});
    t.add(PropertyDescriptor{u"formmethod", 2038, true});
    t.add(PropertyDescriptor{u"formnovalidate", 2039, true});
    t.add(PropertyDescriptor{u"formtarget", 2040, true});
    t.add(PropertyDescriptor{u"height", static_cast<int>(0x80010006u), true});
    t.add(PropertyDescriptor{u"hideFocus", static_cast<int>(0x8001142Bu), true});
    t.add(PropertyDescriptor{u"hspace", 2014, true});
    t.add(PropertyDescriptor{u"id", static_cast<int>(0x800103EAu), true});
    t.add(PropertyDescriptor{u"implementation", static_cast<int>(0x80010441u), true});
    t.add(PropertyDescriptor{u"indeterminate", 2007, true});
    t.add(PropertyDescriptor{u"lang", static_cast<int>(0x80011391u), true});
    t.add(PropertyDescriptor{u"language", static_cast<int>(0x800113ECu), true});
    t.add(PropertyDescriptor{u"list", 2041, true});
    t.add(PropertyDescriptor{u"loop", 2019, true});
    t.add(PropertyDescriptor{u"lowsrc", 2015, true});
    t.add(PropertyDescriptor{u"max", 2029, true});
    t.add(PropertyDescriptor{u"maxLength", 2003, true});
    t.add(PropertyDescriptor{u"min", 2028, true});
    t.add(PropertyDescriptor{u"minLength", 2044, true});
    t.add(PropertyDescriptor{u"multiple", 2042, true});
    t.add(PropertyDescriptor{u"name", static_cast<int>(0x80010000u), true});
    t.add(PropertyDescriptor{u"onabort", static_cast<int>(0x8001178Cu), true});
    t.add(PropertyDescriptor{u"onactivate", static_cast<int>(0x800117C7u), true});
    t.add(PropertyDescriptor{u"onafterupdate", static_cast<int>(0x80011786u), true});
    t.add(PropertyDescriptor{u"onanimationend", static_cast<int>(0x80011820u), true});
    t.add(PropertyDescriptor{u"onanimationiteration", static_cast<int>(0x80011821u), true});
    t.add(PropertyDescriptor{u"onanimationstart", static_cast<int>(0x8001181Fu), true});
    t.add(PropertyDescriptor{u"onbeforeactivate", static_cast<int>(0x800117CAu), true});
    t.add(PropertyDescriptor{u"onbeforecopy", static_cast<int>(0x800117ABu), true});
    t.add(PropertyDescriptor{u"onbeforecut", static_cast<int>(0x800117AAu), true});
    t.add(PropertyDescriptor{u"onbeforedeactivate", static_cast<int>(0x800117BDu), true});
    t.add(PropertyDescriptor{u"onbeforeeditfocus", static_cast<int>(0x800117B5u), true});
    t.add(PropertyDescriptor{u"onbeforepaste", static_cast<int>(0x800117ACu), true});
    t.add(PropertyDescriptor{u"onbeforeupdate", static_cast<int>(0x80011785u), true});
    t.add(PropertyDescriptor{u"onblur", static_cast<int>(0x8001177Fu), true});
    t.add(PropertyDescriptor{u"oncanplay", static_cast<int>(0x800117F6u), true});
    t.add(PropertyDescriptor{u"oncanplaythrough", static_cast<int>(0x800117F7u), true});
    t.add(PropertyDescriptor{u"oncellchange", static_cast<int>(0x800117B0u), true});
    t.add(PropertyDescriptor{u"onchange", static_cast<int>(0x8001178Eu), true});
    t.add(PropertyDescriptor{u"onclick", static_cast<int>(0x80011778u), true});
    t.add(PropertyDescriptor{u"oncontextmenu", static_cast<int>(0x800117B1u), true});
    t.add(PropertyDescriptor{u"oncontrolselect", static_cast<int>(0x800117BFu), true});
    t.add(PropertyDescriptor{u"oncopy", static_cast<int>(0x800117A8u), true});
    t.add(PropertyDescriptor{u"oncuechange", static_cast<int>(0x80011831u), true});
    t.add(PropertyDescriptor{u"oncut", static_cast<int>(0x800117A7u), true});
    t.add(PropertyDescriptor{u"ondataavailable", static_cast<int>(0x80011799u), true});
    t.add(PropertyDescriptor{u"ondatasetchanged", static_cast<int>(0x80011798u), true});
    t.add(PropertyDescriptor{u"ondatasetcomplete", static_cast<int>(0x8001179Au), true});
    t.add(PropertyDescriptor{u"ondblclick", static_cast<int>(0x80011779u), true});
    t.add(PropertyDescriptor{u"ondeactivate", static_cast<int>(0x800117C8u), true});
    t.add(PropertyDescriptor{u"ondrag", static_cast<int>(0x800117A1u), true});
    t.add(PropertyDescriptor{u"ondragend", static_cast<int>(0x800117A2u), true});
    t.add(PropertyDescriptor{u"ondragenter", static_cast<int>(0x800117A3u), true});
    t.add(PropertyDescriptor{u"ondragleave", static_cast<int>(0x800117A5u), true});
    t.add(PropertyDescriptor{u"ondragover", static_cast<int>(0x800117A4u), true});
    t.add(PropertyDescriptor{u"ondragstart", static_cast<int>(0x80011793u), true});
    t.add(PropertyDescriptor{u"ondrop", static_cast<int>(0x800117A6u), true});
    t.add(PropertyDescriptor{u"ondurationchange", static_cast<int>(0x800117F8u), true});
    t.add(PropertyDescriptor{u"onemptied", static_cast<int>(0x800117F9u), true});
    t.add(PropertyDescriptor{u"onended", static_cast<int>(0x800117FAu), true});
    t.add(PropertyDescriptor{u"onerror", static_cast<int>(0x8001178Du), true});
    t.add(PropertyDescriptor{u"onerrorupdate", static_cast<int>(0x80011796u), true});
    t.add(PropertyDescriptor{u"onfilterchange", static_cast<int>(0x8001179Bu), true});
    t.add(PropertyDescriptor{u"onfocus", static_cast<int>(0x8001177Eu), true});
    t.add(PropertyDescriptor{u"onfocusin", static_cast<int>(0x800117CBu), true});
    t.add(PropertyDescriptor{u"onfocusout", static_cast<int>(0x800117CCu), true});
    t.add(PropertyDescriptor{u"ongotpointercapture", static_cast<int>(0x8001181Bu), true});
    t.add(PropertyDescriptor{u"oninput", static_cast<int>(0x800117EFu), true});
    t.add(PropertyDescriptor{u"oninvalid", static_cast<int>(0x8001182Cu), true});
    t.add(PropertyDescriptor{u"onkeydown", static_cast<int>(0x80011775u), true});
    t.add(PropertyDescriptor{u"onkeypress", static_cast<int>(0x80011777u), true});
    t.add(PropertyDescriptor{u"onkeyup", static_cast<int>(0x80011776u), true});
    t.add(PropertyDescriptor{u"onlayoutcomplete", static_cast<int>(0x800117B9u), true});
    t.add(PropertyDescriptor{u"onload", static_cast<int>(0x80011790u), true});
    t.add(PropertyDescriptor{u"onloadeddata", static_cast<int>(0x800117FBu), true});
    t.add(PropertyDescriptor{u"onloadedmetadata", static_cast<int>(0x800117FCu), true});
    t.add(PropertyDescriptor{u"onloadstart", static_cast<int>(0x800117FDu), true});
    t.add(PropertyDescriptor{u"onlosecapture", static_cast<int>(0x8001179Eu), true});
    t.add(PropertyDescriptor{u"onlostpointercapture", static_cast<int>(0x8001181Au), true});
    t.add(PropertyDescriptor{u"onmousedown", static_cast<int>(0x80011772u), true});
    t.add(PropertyDescriptor{u"onmouseenter", static_cast<int>(0x800117C5u), true});
    t.add(PropertyDescriptor{u"onmouseleave", static_cast<int>(0x800117C6u), true});
    t.add(PropertyDescriptor{u"onmousemove", static_cast<int>(0x80011774u), true});
    t.add(PropertyDescriptor{u"onmouseout", static_cast<int>(0x80011771u), true});
    t.add(PropertyDescriptor{u"onmouseover", static_cast<int>(0x80011770u), true});
    t.add(PropertyDescriptor{u"onmouseup", static_cast<int>(0x80011773u), true});
    t.add(PropertyDescriptor{u"onmousewheel", static_cast<int>(0x800117BCu), true});
    t.add(PropertyDescriptor{u"onmove", static_cast<int>(0x800117BEu), true});
    t.add(PropertyDescriptor{u"onmoveend", static_cast<int>(0x800117C2u), true});
    t.add(PropertyDescriptor{u"onmovestart", static_cast<int>(0x800117C1u), true});
    t.add(PropertyDescriptor{u"onmsanimationend", static_cast<int>(0x80011820u), true});
    t.add(PropertyDescriptor{u"onmsanimationiteration", static_cast<int>(0x80011821u), true});
    t.add(PropertyDescriptor{u"onmsanimationstart", static_cast<int>(0x8001181Fu), true});
    t.add(PropertyDescriptor{u"onmscontentzoom", static_cast<int>(0x8001181Cu), true});
    t.add(PropertyDescriptor{u"onmsgesturechange", static_cast<int>(0x80011814u), true});
    t.add(PropertyDescriptor{u"onmsgesturedoubletap", static_cast<int>(0x80011818u), true});
    t.add(PropertyDescriptor{u"onmsgestureend", static_cast<int>(0x80011815u), true});
    t.add(PropertyDescriptor{u"onmsgesturehold", static_cast<int>(0x80011816u), true});
    t.add(PropertyDescriptor{u"onmsgesturestart", static_cast<int>(0x80011813u), true});
    t.add(PropertyDescriptor{u"onmsgesturetap", static_cast<int>(0x80011817u), true});
    t.add(PropertyDescriptor{u"onmsgotpointercapture", static_cast<int>(0x8001181Bu), true});
    t.add(PropertyDescriptor{u"onmsinertiastart", static_cast<int>(0x80011819u), true});
    t.add(PropertyDescriptor{u"onmslostpointercapture", static_cast<int>(0x8001181Au), true});
    t.add(PropertyDescriptor{u"onmsmanipulationstatechanged", static_cast<int>(0x80011822u), true});
    t.add(PropertyDescriptor{u"onmspointercancel", static_cast<int>(0x8001180Fu), true});
    t.add(PropertyDescriptor{u"onmspointerdown", static_cast<int>(0x8001180Au), true});
    t.add(PropertyDescriptor{u"onmspointerenter", static_cast<int>(0x80011859u), true});
    t.add(PropertyDescriptor{u"onmspointerhover", static_cast<int>(0x80011810u), true});
    t.add(PropertyDescriptor{u"onmspointerleave", static_cast<int>(0x8001185Au), true});
    t.add(PropertyDescriptor{u"onmspointermove", static_cast<int>(0x8001180Bu), true});
    t.add(PropertyDescriptor{u"onmspointerout", static_cast<int>(0x8001180Eu), true});
    t.add(PropertyDescriptor{u"onmspointerover", static_cast<int>(0x8001180Du), true});
    t.add(PropertyDescriptor{u"onmspointerup", static_cast<int>(0x8001180Cu), true});
    t.add(PropertyDescriptor{u"onmsregionupdate", static_cast<int>(0x80011835u), true});
    t.add(PropertyDescriptor{u"onmstransitionend", static_cast<int>(0x8001181Eu), true});
    t.add(PropertyDescriptor{u"onmstransitionstart", static_cast<int>(0x8001181Du), true});
    t.add(PropertyDescriptor{u"onpage", static_cast<int>(0x800117BAu), true});
    t.add(PropertyDescriptor{u"onpaste", static_cast<int>(0x800117A9u), true});
    t.add(PropertyDescriptor{u"onpause", static_cast<int>(0x800117FEu), true});
    t.add(PropertyDescriptor{u"onplay", static_cast<int>(0x800117FFu), true});
    t.add(PropertyDescriptor{u"onplaying", static_cast<int>(0x80011800u), true});
    t.add(PropertyDescriptor{u"onpointercancel", static_cast<int>(0x8001180Fu), true});
    t.add(PropertyDescriptor{u"onpointerdown", static_cast<int>(0x8001180Au), true});
    t.add(PropertyDescriptor{u"onpointerenter", static_cast<int>(0x80011859u), true});
    t.add(PropertyDescriptor{u"onpointerleave", static_cast<int>(0x8001185Au), true});
    t.add(PropertyDescriptor{u"onpointermove", static_cast<int>(0x8001180Bu), true});
    t.add(PropertyDescriptor{u"onpointerout", static_cast<int>(0x8001180Eu), true});
    t.add(PropertyDescriptor{u"onpointerover", static_cast<int>(0x8001180Du), true});
    t.add(PropertyDescriptor{u"onpointerup", static_cast<int>(0x8001180Cu), true});
    t.add(PropertyDescriptor{u"onprogress", static_cast<int>(0x80011801u), true});
    t.add(PropertyDescriptor{u"onpropertychange", static_cast<int>(0x8001179Fu), true});
    t.add(PropertyDescriptor{u"onratechange", static_cast<int>(0x80011802u), true});
    t.add(PropertyDescriptor{u"onreadystatechange", static_cast<int>(0x80011789u), true});
    t.add(PropertyDescriptor{u"onreset", static_cast<int>(0x8001177Cu), true});
    t.add(PropertyDescriptor{u"onresize", static_cast<int>(0x80011794u), true});
    t.add(PropertyDescriptor{u"onresizeend", static_cast<int>(0x800117C4u), true});
    t.add(PropertyDescriptor{u"onresizestart", static_cast<int>(0x800117C3u), true});
    t.add(PropertyDescriptor{u"onrowenter", static_cast<int>(0x80011783u), true});
    t.add(PropertyDescriptor{u"onrowexit", static_cast<int>(0x80011782u), true});
    t.add(PropertyDescriptor{u"onrowsdelete", static_cast<int>(0x800117AEu), true});
    t.add(PropertyDescriptor{u"onrowsinserted", static_cast<int>(0x800117AFu), true});
    t.add(PropertyDescriptor{u"onscroll", static_cast<int>(0x8001178Fu), true});
    t.add(PropertyDescriptor{u"onseeked", static_cast<int>(0x80011803u), true});
    t.add(PropertyDescriptor{u"onseeking", static_cast<int>(0x80011804u), true});
    t.add(PropertyDescriptor{u"onselect", static_cast<int>(0x8001177Au), true});
    t.add(PropertyDescriptor{u"onselectionchange", static_cast<int>(0x800117C0u), true});
    t.add(PropertyDescriptor{u"onselectstart", static_cast<int>(0x80011795u), true});
    t.add(PropertyDescriptor{u"onstalled", static_cast<int>(0x80011805u), true});
    t.add(PropertyDescriptor{u"onsubmit", static_cast<int>(0x8001177Bu), true});
    t.add(PropertyDescriptor{u"onsuspend", static_cast<int>(0x80011806u), true});
    t.add(PropertyDescriptor{u"ontimeupdate", static_cast<int>(0x80011807u), true});
    t.add(PropertyDescriptor{u"ontouchcancel", static_cast<int>(0x8001186Bu), true});
    t.add(PropertyDescriptor{u"ontouchend", static_cast<int>(0x80011869u), true});
    t.add(PropertyDescriptor{u"ontouchmove", static_cast<int>(0x8001186Au), true});
    t.add(PropertyDescriptor{u"ontouchstart", static_cast<int>(0x80011868u), true});
    t.add(PropertyDescriptor{u"ontransitionend", static_cast<int>(0x8001181Eu), true});
    t.add(PropertyDescriptor{u"ontransitionstart", static_cast<int>(0x8001181Du), true});
    t.add(PropertyDescriptor{u"onvolumechange", static_cast<int>(0x80011808u), true});
    t.add(PropertyDescriptor{u"onwaiting", static_cast<int>(0x80011809u), true});
    t.add(PropertyDescriptor{u"onwheel", static_cast<int>(0x800117E1u), true});
    t.add(PropertyDescriptor{u"pattern", 2035, true});
    t.add(PropertyDescriptor{u"placeholder", 2034, true});
    t.add(PropertyDescriptor{u"readOnly", 2005, true});
    t.add(PropertyDescriptor{u"required", static_cast<int>(0x8001162Au), true});
    t.add(PropertyDescriptor{u"role", static_cast<int>(0x800104B4u), true});
    t.add(PropertyDescriptor{u"size", 2002, true});
    t.add(PropertyDescriptor{u"spellcheck", static_cast<int>(0x800114FBu), true});
    t.add(PropertyDescriptor{u"src", 2011, true});
    t.add(PropertyDescriptor{u"start", 2020, true});
    t.add(PropertyDescriptor{u"step", 2030, true});
    t.add(PropertyDescriptor{u"style", static_cast<int>(0x800103EBu), true});
    t.add(PropertyDescriptor{u"tabIndex", static_cast<int>(0x8001000Fu), true});
    t.add(PropertyDescriptor{u"title", static_cast<int>(0x80010045u), true});
    t.add(PropertyDescriptor{u"type", 2000, true});
    t.add(PropertyDescriptor{u"useMap", 2023, true});
    t.add(PropertyDescriptor{u"value", static_cast<int>(0x800113EDu), true});
    t.add(PropertyDescriptor{u"vrml", 2016, true});
    t.add(PropertyDescriptor{u"vspace", 2013, true});
    t.add(PropertyDescriptor{u"webkitdirectory", 2043, true});
    t.add(PropertyDescriptor{u"width", static_cast<int>(0x80010005u), true});
    t.add(PropertyDescriptor{u"x-ms-acceleratorkey", static_cast<int>(0x80010512u), true});
    t.add(PropertyDescriptor{u"x-ms-aria-flowfrom", static_cast<int>(0x80010513u), true});
      t.add(PropertyDescriptor{u"status", 2001, true});
    t.add(PropertyDescriptor{u"select", 2004, true});
    t.add(PropertyDescriptor{u"createTextRange", 2006, true});
    t.add(PropertyDescriptor{u"defaultChecked", 2008, true});
    t.add(PropertyDescriptor{u"complete", 2018, true});
  return t;
  }();
  return table;
}

const PropertyDescriptorTable& html_textarea_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"maxLength", 2003, true});
    t.add(PropertyDescriptor{u"placeholder", 2034, true});
    t.add(PropertyDescriptor{u"minLength", 2044, true});
    t.add(PropertyDescriptor{u"rows", 7001, true});
    t.add(PropertyDescriptor{u"cols", 7002, true});
    t.add(PropertyDescriptor{u"wrap", 7003, true});
    t.add(PropertyDescriptor{u"readOnly", 7004, true});
      t.add(PropertyDescriptor{u"type", 2000, true});
    t.add(PropertyDescriptor{u"status", 2001, true});
    t.add(PropertyDescriptor{u"select", 7005, true});
    t.add(PropertyDescriptor{u"createTextRange", 7006, true});
  return t;
  }();
  return table;
}

const PropertyDescriptorTable& html_button_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"type", 2000, true});
    t.add(PropertyDescriptor{u"formaction", 2036, true});
    t.add(PropertyDescriptor{u"formenctype", 2037, true});
    t.add(PropertyDescriptor{u"formmethod", 2038, true});
    t.add(PropertyDescriptor{u"formnovalidate", 2039, true});
    t.add(PropertyDescriptor{u"formtarget", 2040, true});
      t.add(PropertyDescriptor{u"status", 8001, true});
    t.add(PropertyDescriptor{u"createTextRange", 8002, true});
  return t;
  }();
  return table;
}

const PropertyDescriptorTable& html_anchor_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"href", 0, true});
    t.add(PropertyDescriptor{u"target", 1003, true});
    t.add(PropertyDescriptor{u"rel", 1005, true});
    t.add(PropertyDescriptor{u"rev", 1006, true});
    t.add(PropertyDescriptor{u"urn", 1007, true});
    t.add(PropertyDescriptor{u"Methods", 1008, true});
    t.add(PropertyDescriptor{u"charset", 1023, true});
    t.add(PropertyDescriptor{u"coords", 1024, true});
    t.add(PropertyDescriptor{u"hreflang", 1025, true});
    t.add(PropertyDescriptor{u"shape", 1026, true});
    t.add(PropertyDescriptor{u"type", 1027, true});
    t.add(PropertyDescriptor{u"download", 1028, true});
    t.add(PropertyDescriptor{u"ping", 1029, true});
      t.add(PropertyDescriptor{u"host", 1012, true});
    t.add(PropertyDescriptor{u"hostname", 1013, true});
    t.add(PropertyDescriptor{u"pathname", 1014, true});
    t.add(PropertyDescriptor{u"port", 1015, true});
    t.add(PropertyDescriptor{u"protocol", 1016, true});
    t.add(PropertyDescriptor{u"search", 1017, true});
    t.add(PropertyDescriptor{u"hash", 1018, true});
    t.add(PropertyDescriptor{u"mimeType", 1030, true});
    t.add(PropertyDescriptor{u"protocolLong", 1031, true});
    t.add(PropertyDescriptor{u"nameProp", 1032, true});
  return t;
  }();
  return table;
}

const PropertyDescriptorTable& html_image_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"alt", 1002, true});
    t.add(PropertyDescriptor{u"src", 1003, true});
    t.add(PropertyDescriptor{u"border", 1004, true});
    t.add(PropertyDescriptor{u"vspace", 1005, true});
    t.add(PropertyDescriptor{u"hspace", 1006, true});
    t.add(PropertyDescriptor{u"lowsrc", 1007, true});
    t.add(PropertyDescriptor{u"vrml", 1008, true});
    t.add(PropertyDescriptor{u"dynsrc", 1009, true});
    t.add(PropertyDescriptor{u"loop", 1011, true});
    t.add(PropertyDescriptor{u"start", 1013, true});
    t.add(PropertyDescriptor{u"x-ms-playtodisabled", 1157, true});
    t.add(PropertyDescriptor{u"x-ms-playtoprimary", 1158, true});
    t.add(PropertyDescriptor{u"x-ms-playtopreferredsourceuri", 1159, true});
    t.add(PropertyDescriptor{u"crossorigin", 1160, true});
    t.add(PropertyDescriptor{u"srcset", 1161, true});
    t.add(PropertyDescriptor{u"sizes", 1162, true});
    t.add(PropertyDescriptor{u"isMap", 2002, true});
    t.add(PropertyDescriptor{u"useMap", 2008, true});
    t.add(PropertyDescriptor{u"longDesc", 2019, true});
      t.add(PropertyDescriptor{u"complete", 1010, true});
    t.add(PropertyDescriptor{u"msPlayToDisabled", 1157, true});
    t.add(PropertyDescriptor{u"msPlayToPrimary", 1158, true});
    t.add(PropertyDescriptor{u"mimeType", 2010, true});
    t.add(PropertyDescriptor{u"fileSize", 2011, true});
    t.add(PropertyDescriptor{u"fileCreatedDate", 2012, true});
    t.add(PropertyDescriptor{u"fileModifiedDate", 2013, true});
    t.add(PropertyDescriptor{u"fileUpdatedDate", 2014, true});
    t.add(PropertyDescriptor{u"protocol", 2015, true});
    t.add(PropertyDescriptor{u"href", 2016, true});
    t.add(PropertyDescriptor{u"nameProp", 2017, true});
  return t;
  }();
  return table;
}

const PropertyDescriptorTable& html_link_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"href", 1005, true});
    t.add(PropertyDescriptor{u"rel", 1006, true});
    t.add(PropertyDescriptor{u"rev", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"media", 1016, true});
    t.add(PropertyDescriptor{u"target", 1017, true});
    t.add(PropertyDescriptor{u"charset", 1018, true});
    t.add(PropertyDescriptor{u"hreflang", 1019, true});
    t.add(PropertyDescriptor{u"integrity", 1020, true});
    t.add(PropertyDescriptor{u"crossorigin", 1021, true});
    t.add(PropertyDescriptor{u"as", 1022, true});
      t.add(PropertyDescriptor{u"styleSheet", 1014, true});
  return t;
  }();
  return table;
}

const PropertyDescriptorTable& html_form_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"action", 1001, true});
    t.add(PropertyDescriptor{u"encType", 1003, true});
    t.add(PropertyDescriptor{u"method", 1004, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"accept-charset", 1011, true});
    t.add(PropertyDescriptor{u"novalidate", 1015, true});
      t.add(PropertyDescriptor{u"encoding", 1003, true});
    t.add(PropertyDescriptor{u"elements", 1005, true});
    t.add(PropertyDescriptor{u"submit", 1009, true});
    t.add(PropertyDescriptor{u"reset", 1010, true});
    t.add(PropertyDescriptor{u"acceptCharset", 1011, true});
    t.add(PropertyDescriptor{u"appendNameValuePair", 1012, true});
    t.add(PropertyDescriptor{u"appendNameFilePair", 1013, true});
    t.add(PropertyDescriptor{u"appendItemSeparator", 1014, true});
    t.add(PropertyDescriptor{u"length", 1500, true});
    t.add(PropertyDescriptor{u"tags", 1502, true});
    t.add(PropertyDescriptor{u"urns", 1505, true});
    t.add(PropertyDescriptor{u"namedItem", 1506, true});
  return t;
  }();
  return table;
}

const PropertyDescriptorTable& html_option_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"selected", 1001, true});
    t.add(PropertyDescriptor{u"value", 1002, true});
    t.add(PropertyDescriptor{u"label", 1007, true});
      t.add(PropertyDescriptor{u"defaultSelected", 1003, true});
    t.add(PropertyDescriptor{u"text", 1004, true});
    t.add(PropertyDescriptor{u"index", 1005, true});
    t.add(PropertyDescriptor{u"form", 1006, true});
  return t;
  }();
  return table;
}

const PropertyDescriptorTable& html_script_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"src", 1001, true});
    t.add(PropertyDescriptor{u"for", 1004, true});
    t.add(PropertyDescriptor{u"event", 1005, true});
    t.add(PropertyDescriptor{u"defer", 1007, true});
    t.add(PropertyDescriptor{u"type", 1009, true});
    t.add(PropertyDescriptor{u"charset", 1010, true});
    t.add(PropertyDescriptor{u"async", 1012, true});
    t.add(PropertyDescriptor{u"crossorigin", 1013, true});
    t.add(PropertyDescriptor{u"integrity", 1014, true});
    t.add(PropertyDescriptor{u"nomodule", 1015, true});
      t.add(PropertyDescriptor{u"htmlFor", 1004, true});
    t.add(PropertyDescriptor{u"text", 1006, true});
  return t;
  }();
  return table;
}

const PropertyDescriptorTable& html5_attribute_selector_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"accept", 1001, true});
    t.add(PropertyDescriptor{u"accept-charset", 1002, true});
    t.add(PropertyDescriptor{u"align", 1003, true});
    t.add(PropertyDescriptor{u"alink", 1004, true});
    t.add(PropertyDescriptor{u"axis", 1005, true});
    t.add(PropertyDescriptor{u"bgcolor", 1006, true});
    t.add(PropertyDescriptor{u"charset", 1007, true});
    t.add(PropertyDescriptor{u"checked", 1008, true});
    t.add(PropertyDescriptor{u"clear", 1009, true});
    t.add(PropertyDescriptor{u"codetype", 1010, true});
    t.add(PropertyDescriptor{u"color", 1011, true});
    t.add(PropertyDescriptor{u"compact", 1012, true});
    t.add(PropertyDescriptor{u"declare", 1013, true});
    t.add(PropertyDescriptor{u"defer", 1014, true});
    t.add(PropertyDescriptor{u"dir", 1015, true});
    t.add(PropertyDescriptor{u"direction", 1016, true});
    t.add(PropertyDescriptor{u"disabled", 1017, true});
    t.add(PropertyDescriptor{u"enctype", 1018, true});
    t.add(PropertyDescriptor{u"face", 1019, true});
    t.add(PropertyDescriptor{u"frame", 1020, true});
    t.add(PropertyDescriptor{u"hreflang", 1021, true});
    t.add(PropertyDescriptor{u"http-equiv", 1022, true});
    t.add(PropertyDescriptor{u"lang", 1023, true});
    t.add(PropertyDescriptor{u"language", 1024, true});
    t.add(PropertyDescriptor{u"link", 1025, true});
    t.add(PropertyDescriptor{u"media", 1026, true});
    t.add(PropertyDescriptor{u"method", 1027, true});
    t.add(PropertyDescriptor{u"multiple", 1028, true});
    t.add(PropertyDescriptor{u"nohref", 1029, true});
    t.add(PropertyDescriptor{u"noresize", 1030, true});
    t.add(PropertyDescriptor{u"noshade", 1031, true});
    t.add(PropertyDescriptor{u"nowrap", 1032, true});
    t.add(PropertyDescriptor{u"readonly", 1033, true});
    t.add(PropertyDescriptor{u"rel", 1034, true});
    t.add(PropertyDescriptor{u"rev", 1035, true});
    t.add(PropertyDescriptor{u"rules", 1036, true});
    t.add(PropertyDescriptor{u"scope", 1037, true});
    t.add(PropertyDescriptor{u"scrolling", 1038, true});
    t.add(PropertyDescriptor{u"selected", 1039, true});
    t.add(PropertyDescriptor{u"shape", 1040, true});
    t.add(PropertyDescriptor{u"target", 1041, true});
    t.add(PropertyDescriptor{u"text", 1042, true});
    t.add(PropertyDescriptor{u"type", 1043, true});
    t.add(PropertyDescriptor{u"valign", 1044, true});
    t.add(PropertyDescriptor{u"valuetype", 1045, true});
    t.add(PropertyDescriptor{u"vlink", 1046, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& html_select_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"size", 1002, true});
    t.add(PropertyDescriptor{u"multiple", 1003, true});
    t.add(PropertyDescriptor{u"options", 1005, true});
    t.add(PropertyDescriptor{u"selectedIndex", 1010, true});
    t.add(PropertyDescriptor{u"value", 1011, true});
    t.add(PropertyDescriptor{u"type", 1012, true});
    t.add(PropertyDescriptor{u"length", 1500, true});
    t.add(PropertyDescriptor{u"add", 1503, true});
    t.add(PropertyDescriptor{u"remove", 1504, true});
      t.add(PropertyDescriptor{u"tags", 1502, true});
    t.add(PropertyDescriptor{u"urns", 1505, true});
    t.add(PropertyDescriptor{u"namedItem", 1506, true});
  return t;
  }();
  return table;
}

const PropertyDescriptorTable& keyboard_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"view", 1026, true});
    t.add(PropertyDescriptor{u"detail", 1027, true});
    t.add(PropertyDescriptor{u"initUIEvent", 1028, true});
    t.add(PropertyDescriptor{u"key", 1151, true});
    t.add(PropertyDescriptor{u"location", 1152, true});
    t.add(PropertyDescriptor{u"ctrlKey", 1153, true});
    t.add(PropertyDescriptor{u"shiftKey", 1154, true});
    t.add(PropertyDescriptor{u"altKey", 1155, true});
    t.add(PropertyDescriptor{u"metaKey", 1156, true});
    t.add(PropertyDescriptor{u"repeat", 1157, true});
    t.add(PropertyDescriptor{u"getModifierState", 1158, true});
    t.add(PropertyDescriptor{u"initKeyboardEvent", 1159, true});
    t.add(PropertyDescriptor{u"keyCode", 1160, true});
    t.add(PropertyDescriptor{u"charCode", 1161, true});
    t.add(PropertyDescriptor{u"which", 1162, true});
    t.add(PropertyDescriptor{u"ie9_char", 1163, true});
    t.add(PropertyDescriptor{u"locale", 1164, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& mouse_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"view", 1026, true});
    t.add(PropertyDescriptor{u"detail", 1027, true});
    t.add(PropertyDescriptor{u"initUIEvent", 1028, true});
    t.add(PropertyDescriptor{u"screenX", 1051, true});
    t.add(PropertyDescriptor{u"screenY", 1052, true});
    t.add(PropertyDescriptor{u"clientX", 1053, true});
    t.add(PropertyDescriptor{u"clientY", 1054, true});
    t.add(PropertyDescriptor{u"ctrlKey", 1055, true});
    t.add(PropertyDescriptor{u"shiftKey", 1056, true});
    t.add(PropertyDescriptor{u"altKey", 1057, true});
    t.add(PropertyDescriptor{u"metaKey", 1058, true});
    t.add(PropertyDescriptor{u"button", 1059, true});
    t.add(PropertyDescriptor{u"relatedTarget", 1060, true});
    t.add(PropertyDescriptor{u"initMouseEvent", 1061, true});
    t.add(PropertyDescriptor{u"getModifierState", 1062, true});
    t.add(PropertyDescriptor{u"buttons", 1063, true});
    t.add(PropertyDescriptor{u"fromElement", 1064, true});
    t.add(PropertyDescriptor{u"toElement", 1065, true});
    t.add(PropertyDescriptor{u"x", 1066, true});
    t.add(PropertyDescriptor{u"y", 1067, true});
    t.add(PropertyDescriptor{u"offsetX", 1068, true});
    t.add(PropertyDescriptor{u"offsetY", 1069, true});
    t.add(PropertyDescriptor{u"pageX", 1070, true});
    t.add(PropertyDescriptor{u"pageY", 1071, true});
    t.add(PropertyDescriptor{u"layerX", 1072, true});
    t.add(PropertyDescriptor{u"layerY", 1073, true});
    t.add(PropertyDescriptor{u"which", 1074, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& drag_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"view", 1026, true});
    t.add(PropertyDescriptor{u"detail", 1027, true});
    t.add(PropertyDescriptor{u"initUIEvent", 1028, true});
    t.add(PropertyDescriptor{u"screenX", 1051, true});
    t.add(PropertyDescriptor{u"screenY", 1052, true});
    t.add(PropertyDescriptor{u"clientX", 1053, true});
    t.add(PropertyDescriptor{u"clientY", 1054, true});
    t.add(PropertyDescriptor{u"ctrlKey", 1055, true});
    t.add(PropertyDescriptor{u"shiftKey", 1056, true});
    t.add(PropertyDescriptor{u"altKey", 1057, true});
    t.add(PropertyDescriptor{u"metaKey", 1058, true});
    t.add(PropertyDescriptor{u"button", 1059, true});
    t.add(PropertyDescriptor{u"relatedTarget", 1060, true});
    t.add(PropertyDescriptor{u"initMouseEvent", 1061, true});
    t.add(PropertyDescriptor{u"getModifierState", 1062, true});
    t.add(PropertyDescriptor{u"buttons", 1063, true});
    t.add(PropertyDescriptor{u"fromElement", 1064, true});
    t.add(PropertyDescriptor{u"toElement", 1065, true});
    t.add(PropertyDescriptor{u"x", 1066, true});
    t.add(PropertyDescriptor{u"y", 1067, true});
    t.add(PropertyDescriptor{u"offsetX", 1068, true});
    t.add(PropertyDescriptor{u"offsetY", 1069, true});
    t.add(PropertyDescriptor{u"pageX", 1070, true});
    t.add(PropertyDescriptor{u"pageY", 1071, true});
    t.add(PropertyDescriptor{u"layerX", 1072, true});
    t.add(PropertyDescriptor{u"layerY", 1073, true});
    t.add(PropertyDescriptor{u"which", 1074, true});
    t.add(PropertyDescriptor{u"dataTransfer", 1401, true});
    t.add(PropertyDescriptor{u"initDragEvent", 1402, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& wheel_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"view", 1026, true});
    t.add(PropertyDescriptor{u"detail", 1027, true});
    t.add(PropertyDescriptor{u"initUIEvent", 1028, true});
    t.add(PropertyDescriptor{u"screenX", 1051, true});
    t.add(PropertyDescriptor{u"screenY", 1052, true});
    t.add(PropertyDescriptor{u"clientX", 1053, true});
    t.add(PropertyDescriptor{u"clientY", 1054, true});
    t.add(PropertyDescriptor{u"ctrlKey", 1055, true});
    t.add(PropertyDescriptor{u"shiftKey", 1056, true});
    t.add(PropertyDescriptor{u"altKey", 1057, true});
    t.add(PropertyDescriptor{u"metaKey", 1058, true});
    t.add(PropertyDescriptor{u"button", 1059, true});
    t.add(PropertyDescriptor{u"relatedTarget", 1060, true});
    t.add(PropertyDescriptor{u"initMouseEvent", 1061, true});
    t.add(PropertyDescriptor{u"getModifierState", 1062, true});
    t.add(PropertyDescriptor{u"buttons", 1063, true});
    t.add(PropertyDescriptor{u"fromElement", 1064, true});
    t.add(PropertyDescriptor{u"toElement", 1065, true});
    t.add(PropertyDescriptor{u"x", 1066, true});
    t.add(PropertyDescriptor{u"y", 1067, true});
    t.add(PropertyDescriptor{u"offsetX", 1068, true});
    t.add(PropertyDescriptor{u"offsetY", 1069, true});
    t.add(PropertyDescriptor{u"pageX", 1070, true});
    t.add(PropertyDescriptor{u"pageY", 1071, true});
    t.add(PropertyDescriptor{u"layerX", 1072, true});
    t.add(PropertyDescriptor{u"layerY", 1073, true});
    t.add(PropertyDescriptor{u"which", 1074, true});
    t.add(PropertyDescriptor{u"deltaX", 1101, true});
    t.add(PropertyDescriptor{u"deltaY", 1102, true});
    t.add(PropertyDescriptor{u"deltaZ", 1103, true});
    t.add(PropertyDescriptor{u"deltaMode", 1104, true});
    t.add(PropertyDescriptor{u"initWheelEvent", 1105, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& event_object_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"srcElement", 1001, true});
    t.add(PropertyDescriptor{u"altKey", 1002, true});
    t.add(PropertyDescriptor{u"ctrlKey", 1003, true});
    t.add(PropertyDescriptor{u"shiftKey", 1004, true});
    t.add(PropertyDescriptor{u"x", 1005, true});
    t.add(PropertyDescriptor{u"y", 1006, true});
    t.add(PropertyDescriptor{u"returnValue", 1007, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1008, true});
    t.add(PropertyDescriptor{u"fromElement", 1009, true});
    t.add(PropertyDescriptor{u"toElement", 1010, true});
    t.add(PropertyDescriptor{u"keyCode", 1011, true});
    t.add(PropertyDescriptor{u"button", 1012, true});
    t.add(PropertyDescriptor{u"type", 1013, true});
    t.add(PropertyDescriptor{u"qualifier", 1014, true});
    t.add(PropertyDescriptor{u"reason", 1015, true});
    t.add(PropertyDescriptor{u"clientX", 1020, true});
    t.add(PropertyDescriptor{u"clientY", 1021, true});
    t.add(PropertyDescriptor{u"offsetX", 1022, true});
    t.add(PropertyDescriptor{u"offsetY", 1023, true});
    t.add(PropertyDescriptor{u"screenX", 1024, true});
    t.add(PropertyDescriptor{u"screenY", 1025, true});
    t.add(PropertyDescriptor{u"srcFilter", 1026, true});
    t.add(PropertyDescriptor{u"propertyName", 1027, true});
    t.add(PropertyDescriptor{u"bookmarks", 1031, true});
    t.add(PropertyDescriptor{u"recordset", 1032, true});
    t.add(PropertyDescriptor{u"dataFld", 1033, true});
    t.add(PropertyDescriptor{u"boundElements", 1034, true});
    t.add(PropertyDescriptor{u"repeat", 1035, true});
    t.add(PropertyDescriptor{u"srcUrn", 1036, true});
    t.add(PropertyDescriptor{u"dataTransfer", 1037, true});
    t.add(PropertyDescriptor{u"contentOverflow", 1038, true});
    t.add(PropertyDescriptor{u"shiftLeft", 1039, true});
    t.add(PropertyDescriptor{u"altLeft", 1040, true});
    t.add(PropertyDescriptor{u"ctrlLeft", 1041, true});
    t.add(PropertyDescriptor{u"imeCompositionChange", 1042, true});
    t.add(PropertyDescriptor{u"imeNotifyCommand", 1043, true});
    t.add(PropertyDescriptor{u"imeNotifyData", 1044, true});
    t.add(PropertyDescriptor{u"keyboardLayout", 1045, true});
    t.add(PropertyDescriptor{u"imeRequest", 1046, true});
    t.add(PropertyDescriptor{u"imeRequestData", 1047, true});
    t.add(PropertyDescriptor{u"behaviorCookie", 1048, true});
    t.add(PropertyDescriptor{u"behaviorPart", 1049, true});
    t.add(PropertyDescriptor{u"nextPage", 1050, true});
    t.add(PropertyDescriptor{u"wheelDelta", 1051, true});
    t.add(PropertyDescriptor{u"url", 1052, true});
    t.add(PropertyDescriptor{u"origin", 1053, true});
    t.add(PropertyDescriptor{u"data", 1054, true});
    t.add(PropertyDescriptor{u"source", 1055, true});
    t.add(PropertyDescriptor{u"issession", 1056, true});
    t.add(PropertyDescriptor{u"buttonID", 1057, true});
    t.add(PropertyDescriptor{u"actionURL", 1058, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& window_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"history", 2, true});
    t.add(PropertyDescriptor{u"close", 3, true});
    t.add(PropertyDescriptor{u"opener", 4, true});
    t.add(PropertyDescriptor{u"navigator", 5, true});
    t.add(PropertyDescriptor{u"moveTo", 6, true});
    t.add(PropertyDescriptor{u"moveBy", 7, true});
    t.add(PropertyDescriptor{u"resizeBy", 8, true});
    t.add(PropertyDescriptor{u"resizeTo", 9, true});
    t.add(PropertyDescriptor{u"name", 11, true});
    t.add(PropertyDescriptor{u"parent", 12, true});
    t.add(PropertyDescriptor{u"open", 13, true});
    t.add(PropertyDescriptor{u"location", 14, true});
    t.add(PropertyDescriptor{u"self", 20, true});
    t.add(PropertyDescriptor{u"top", 21, true});
    t.add(PropertyDescriptor{u"window", 22, true});
    t.add(PropertyDescriptor{u"closed", 23, true});
    t.add(PropertyDescriptor{u"navigate", 25, true});
    t.add(PropertyDescriptor{u"length", 1001, true});
    t.add(PropertyDescriptor{u"frames", 1100, true});
    t.add(PropertyDescriptor{u"defaultStatus", 1101, true});
    t.add(PropertyDescriptor{u"status", 1102, true});
    t.add(PropertyDescriptor{u"setTimeout", 1103, true});
    t.add(PropertyDescriptor{u"clearTimeout", 1104, true});
    t.add(PropertyDescriptor{u"alert", 1105, true});
    t.add(PropertyDescriptor{u"confirm", 1110, true});
    t.add(PropertyDescriptor{u"prompt", 1111, true});
    t.add(PropertyDescriptor{u"document", 1151, true});
    t.add(PropertyDescriptor{u"event", 1152, true});
    t.add(PropertyDescriptor{u"_newEnum", 1153, true});
    t.add(PropertyDescriptor{u"showModalDialog", 1154, true});
    t.add(PropertyDescriptor{u"showHelp", 1155, true});
    t.add(PropertyDescriptor{u"screen", 1156, true});
    t.add(PropertyDescriptor{u"focus", 1158, true});
    t.add(PropertyDescriptor{u"blur", 1159, true});
    t.add(PropertyDescriptor{u"scroll", 1160, true});
    t.add(PropertyDescriptor{u"clientInformation", 1161, true});
    t.add(PropertyDescriptor{u"setInterval", 1162, true});
    t.add(PropertyDescriptor{u"clearInterval", 1163, true});
    t.add(PropertyDescriptor{u"offscreenBuffering", 1164, true});
    t.add(PropertyDescriptor{u"execScript", 1165, true});
    t.add(PropertyDescriptor{u"toString", 1166, true});
    t.add(PropertyDescriptor{u"scrollBy", 1167, true});
    t.add(PropertyDescriptor{u"scrollTo", 1168, true});
    t.add(PropertyDescriptor{u"external", 1169, true});
    t.add(PropertyDescriptor{u"screenLeft", 1170, true});
    t.add(PropertyDescriptor{u"screenTop", 1171, true});
    t.add(PropertyDescriptor{u"print", 1174, true});
    t.add(PropertyDescriptor{u"clipboardData", 1175, true});
    t.add(PropertyDescriptor{u"showModelessDialog", 1176, true});
    t.add(PropertyDescriptor{u"createPopup", 1180, true});
    t.add(PropertyDescriptor{u"frameElement", 1181, true});
    t.add(PropertyDescriptor{u"sessionStorage", 1192, true});
    t.add(PropertyDescriptor{u"localStorage", 1193, true});
    t.add(PropertyDescriptor{u"maxConnectionsPerServer", 1194, true});
    t.add(PropertyDescriptor{u"postMessage", 1196, true});
    t.add(PropertyDescriptor{u"toStaticHTML", 1197, true});
    t.add(PropertyDescriptor{u"msWriteProfilerMark", 1198, true});
    t.add(PropertyDescriptor{u"performance", 1203, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& template_printer_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"startDoc", 1, true});
    t.add(PropertyDescriptor{u"stopDoc", 2, true});
    t.add(PropertyDescriptor{u"printBlankPage", 3, true});
    t.add(PropertyDescriptor{u"printPage", 4, true});
    t.add(PropertyDescriptor{u"ensurePrintDialogDefaults", 5, true});
    t.add(PropertyDescriptor{u"showPrintDialog", 6, true});
    t.add(PropertyDescriptor{u"showPageSetupDialog", 7, true});
    t.add(PropertyDescriptor{u"printNonNative", 8, true});
    t.add(PropertyDescriptor{u"printNonNativeFrames", 9, true});
    t.add(PropertyDescriptor{u"framesetDocument", 10, true});
    t.add(PropertyDescriptor{u"frameActive", 11, true});
    t.add(PropertyDescriptor{u"frameAsShown", 12, true});
    t.add(PropertyDescriptor{u"selection", 13, true});
    t.add(PropertyDescriptor{u"selectedPages", 14, true});
    t.add(PropertyDescriptor{u"currentPage", 15, true});
    t.add(PropertyDescriptor{u"currentPageAvail", 16, true});
    t.add(PropertyDescriptor{u"collate", 17, true});
    t.add(PropertyDescriptor{u"duplex", 18, true});
    t.add(PropertyDescriptor{u"copies", 19, true});
    t.add(PropertyDescriptor{u"pageFrom", 20, true});
    t.add(PropertyDescriptor{u"pageTo", 21, true});
    t.add(PropertyDescriptor{u"tableOfLinks", 22, true});
    t.add(PropertyDescriptor{u"allLinkedDocuments", 23, true});
    t.add(PropertyDescriptor{u"header", 24, true});
    t.add(PropertyDescriptor{u"footer", 25, true});
    t.add(PropertyDescriptor{u"marginLeft", 26, true});
    t.add(PropertyDescriptor{u"marginRight", 27, true});
    t.add(PropertyDescriptor{u"marginTop", 28, true});
    t.add(PropertyDescriptor{u"marginBottom", 29, true});
    t.add(PropertyDescriptor{u"pageWidth", 30, true});
    t.add(PropertyDescriptor{u"pageHeight", 31, true});
    t.add(PropertyDescriptor{u"unprintableLeft", 32, true});
    t.add(PropertyDescriptor{u"unprintableTop", 33, true});
    t.add(PropertyDescriptor{u"unprintableRight", 34, true});
    t.add(PropertyDescriptor{u"unprintableBottom", 35, true});
    t.add(PropertyDescriptor{u"updatePageStatus", 36, true});
    t.add(PropertyDescriptor{u"selectionEnabled", 37, true});
    t.add(PropertyDescriptor{u"frameActiveEnabled", 38, true});
    t.add(PropertyDescriptor{u"orientation", 39, true});
    t.add(PropertyDescriptor{u"usePrinterCopyCollate", 40, true});
    t.add(PropertyDescriptor{u"deviceSupports", 41, true});
    t.add(PropertyDescriptor{u"headerFooterFont", 42, true});
    t.add(PropertyDescriptor{u"getPageMarginTop", 43, true});
    t.add(PropertyDescriptor{u"getPageMarginRight", 44, true});
    t.add(PropertyDescriptor{u"getPageMarginBottom", 45, true});
    t.add(PropertyDescriptor{u"getPageMarginLeft", 46, true});
    t.add(PropertyDescriptor{u"getPageMarginTopImportant", 47, true});
    t.add(PropertyDescriptor{u"getPageMarginRightImportant", 48, true});
    t.add(PropertyDescriptor{u"getPageMarginBottomImportant", 49, true});
    t.add(PropertyDescriptor{u"getPageMarginLeftImportant", 50, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& print_manager_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"startDoc", 1, true});
    t.add(PropertyDescriptor{u"stopDoc", 2, true});
    t.add(PropertyDescriptor{u"printBlankPage", 3, true});
    t.add(PropertyDescriptor{u"printPage", 4, true});
    t.add(PropertyDescriptor{u"ensurePrintDialogDefaults", 5, true});
    t.add(PropertyDescriptor{u"showPrintDialog", 6, true});
    t.add(PropertyDescriptor{u"showPageSetupDialog", 7, true});
    t.add(PropertyDescriptor{u"printNonNative", 8, true});
    t.add(PropertyDescriptor{u"printNonNativeFrames", 9, true});
    t.add(PropertyDescriptor{u"framesetDocument", 10, true});
    t.add(PropertyDescriptor{u"frameActive", 11, true});
    t.add(PropertyDescriptor{u"frameAsShown", 12, true});
    t.add(PropertyDescriptor{u"selection", 13, true});
    t.add(PropertyDescriptor{u"selectedPages", 14, true});
    t.add(PropertyDescriptor{u"currentPage", 15, true});
    t.add(PropertyDescriptor{u"currentPageAvail", 16, true});
    t.add(PropertyDescriptor{u"collate", 17, true});
    t.add(PropertyDescriptor{u"duplex", 18, true});
    t.add(PropertyDescriptor{u"copies", 19, true});
    t.add(PropertyDescriptor{u"pageFrom", 20, true});
    t.add(PropertyDescriptor{u"pageTo", 21, true});
    t.add(PropertyDescriptor{u"tableOfLinks", 22, true});
    t.add(PropertyDescriptor{u"allLinkedDocuments", 23, true});
    t.add(PropertyDescriptor{u"header", 24, true});
    t.add(PropertyDescriptor{u"footer", 25, true});
    t.add(PropertyDescriptor{u"marginLeft", 26, true});
    t.add(PropertyDescriptor{u"marginRight", 27, true});
    t.add(PropertyDescriptor{u"marginTop", 28, true});
    t.add(PropertyDescriptor{u"marginBottom", 29, true});
    t.add(PropertyDescriptor{u"pageWidth", 30, true});
    t.add(PropertyDescriptor{u"pageHeight", 31, true});
    t.add(PropertyDescriptor{u"unprintableLeft", 32, true});
    t.add(PropertyDescriptor{u"unprintableTop", 33, true});
    t.add(PropertyDescriptor{u"unprintableRight", 34, true});
    t.add(PropertyDescriptor{u"unprintableBottom", 35, true});
    t.add(PropertyDescriptor{u"updatePageStatus", 36, true});
    t.add(PropertyDescriptor{u"selectionEnabled", 37, true});
    t.add(PropertyDescriptor{u"frameActiveEnabled", 38, true});
    t.add(PropertyDescriptor{u"orientation", 39, true});
    t.add(PropertyDescriptor{u"usePrinterCopyCollate", 40, true});
    t.add(PropertyDescriptor{u"deviceSupports", 41, true});
    t.add(PropertyDescriptor{u"headerFooterFont", 42, true});
    t.add(PropertyDescriptor{u"getPageMarginTop", 43, true});
    t.add(PropertyDescriptor{u"getPageMarginRight", 44, true});
    t.add(PropertyDescriptor{u"getPageMarginBottom", 45, true});
    t.add(PropertyDescriptor{u"getPageMarginLeft", 46, true});
    t.add(PropertyDescriptor{u"getPageMarginTopImportant", 47, true});
    t.add(PropertyDescriptor{u"getPageMarginRightImportant", 48, true});
    t.add(PropertyDescriptor{u"getPageMarginBottomImportant", 49, true});
    t.add(PropertyDescriptor{u"getPageMarginLeftImportant", 50, true});
    t.add(PropertyDescriptor{u"startPrint", 501, true});
    t.add(PropertyDescriptor{u"drawPreviewPage", 502, true});
    t.add(PropertyDescriptor{u"setPageCount", 503, true});
    t.add(PropertyDescriptor{u"invalidatePreview", 504, true});
    t.add(PropertyDescriptor{u"getPrintTaskOptionValue", 505, true});
    t.add(PropertyDescriptor{u"endPrint", 506, true});
    t.add(PropertyDescriptor{u"showHeaderFooter", 507, true});
    t.add(PropertyDescriptor{u"shrinkToFit", 508, true});
    t.add(PropertyDescriptor{u"percentScale", 509, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_range_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"startContainer", 1001, true});
    t.add(PropertyDescriptor{u"startOffset", 1002, true});
    t.add(PropertyDescriptor{u"endContainer", 1003, true});
    t.add(PropertyDescriptor{u"endOffset", 1004, true});
    t.add(PropertyDescriptor{u"collapsed", 1005, true});
    t.add(PropertyDescriptor{u"commonAncestorContainer", 1006, true});
    t.add(PropertyDescriptor{u"setStart", 1007, true});
    t.add(PropertyDescriptor{u"setEnd", 1008, true});
    t.add(PropertyDescriptor{u"setStartBefore", 1009, true});
    t.add(PropertyDescriptor{u"setStartAfter", 1010, true});
    t.add(PropertyDescriptor{u"setEndBefore", 1011, true});
    t.add(PropertyDescriptor{u"setEndAfter", 1012, true});
    t.add(PropertyDescriptor{u"collapse", 1013, true});
    t.add(PropertyDescriptor{u"selectNode", 1014, true});
    t.add(PropertyDescriptor{u"selectNodeContents", 1015, true});
    t.add(PropertyDescriptor{u"compareBoundaryPoints", 1016, true});
    t.add(PropertyDescriptor{u"deleteContents", 1017, true});
    t.add(PropertyDescriptor{u"extractContents", 1018, true});
    t.add(PropertyDescriptor{u"cloneContents", 1019, true});
    t.add(PropertyDescriptor{u"insertNode", 1020, true});
    t.add(PropertyDescriptor{u"surroundContents", 1021, true});
    t.add(PropertyDescriptor{u"cloneRange", 1022, true});
    t.add(PropertyDescriptor{u"toString", 1023, true});
    t.add(PropertyDescriptor{u"detach", 1024, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& text_range_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"moveToElementText", 1001, true});
    t.add(PropertyDescriptor{u"htmlText", 1003, true});
    t.add(PropertyDescriptor{u"text", 1004, true});
    t.add(PropertyDescriptor{u"parentElement", 1006, true});
    t.add(PropertyDescriptor{u"duplicate", 1008, true});
    t.add(PropertyDescriptor{u"moveToBookmark", 1009, true});
    t.add(PropertyDescriptor{u"inRange", 1010, true});
    t.add(PropertyDescriptor{u"isEqual", 1011, true});
    t.add(PropertyDescriptor{u"scrollIntoView", 1012, true});
    t.add(PropertyDescriptor{u"collapse", 1013, true});
    t.add(PropertyDescriptor{u"expand", 1014, true});
    t.add(PropertyDescriptor{u"move", 1015, true});
    t.add(PropertyDescriptor{u"moveStart", 1016, true});
    t.add(PropertyDescriptor{u"moveEnd", 1017, true});
    t.add(PropertyDescriptor{u"compareEndPoints", 1018, true});
    t.add(PropertyDescriptor{u"findText", 1019, true});
    t.add(PropertyDescriptor{u"moveToPoint", 1020, true});
    t.add(PropertyDescriptor{u"getBookmark", 1021, true});
    t.add(PropertyDescriptor{u"select", 1024, true});
    t.add(PropertyDescriptor{u"setEndPoint", 1025, true});
    t.add(PropertyDescriptor{u"pasteHTML", 1026, true});
    t.add(PropertyDescriptor{u"queryCommandSupported", 1027, true});
    t.add(PropertyDescriptor{u"queryCommandEnabled", 1028, true});
    t.add(PropertyDescriptor{u"queryCommandState", 1029, true});
    t.add(PropertyDescriptor{u"queryCommandIndeterm", 1030, true});
    t.add(PropertyDescriptor{u"queryCommandText", 1031, true});
    t.add(PropertyDescriptor{u"queryCommandValue", 1032, true});
    t.add(PropertyDescriptor{u"execCommand", 1033, true});
    t.add(PropertyDescriptor{u"execCommandShowHelp", 1034, true});
    t.add(PropertyDescriptor{u"offsetTop", 1035, true});
    t.add(PropertyDescriptor{u"offsetLeft", 1036, true});
    t.add(PropertyDescriptor{u"boundingTop", 1037, true});
    t.add(PropertyDescriptor{u"boundingLeft", 1038, true});
    t.add(PropertyDescriptor{u"boundingWidth", 1039, true});
    t.add(PropertyDescriptor{u"boundingHeight", 1040, true});
    t.add(PropertyDescriptor{u"getClientRects", 1041, true});
    t.add(PropertyDescriptor{u"getBoundingClientRect", 1042, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& media_audio_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"error", 1000, true});
    t.add(PropertyDescriptor{u"src", 1001, true});
    t.add(PropertyDescriptor{u"currentSrc", 1002, true});
    t.add(PropertyDescriptor{u"networkState", 1003, true});
    t.add(PropertyDescriptor{u"preload", 1004, true});
    t.add(PropertyDescriptor{u"buffered", 1005, true});
    t.add(PropertyDescriptor{u"load", 1006, true});
    t.add(PropertyDescriptor{u"canPlayType", 1007, true});
    t.add(PropertyDescriptor{u"seeking", 1009, true});
    t.add(PropertyDescriptor{u"currentTime", 1010, true});
    t.add(PropertyDescriptor{u"initialTime", 1011, true});
    t.add(PropertyDescriptor{u"duration", 1012, true});
    t.add(PropertyDescriptor{u"paused", 1013, true});
    t.add(PropertyDescriptor{u"defaultPlaybackRate", 1014, true});
    t.add(PropertyDescriptor{u"playbackRate", 1015, true});
    t.add(PropertyDescriptor{u"played", 1016, true});
    t.add(PropertyDescriptor{u"seekable", 1017, true});
    t.add(PropertyDescriptor{u"ended", 1018, true});
    t.add(PropertyDescriptor{u"autoplay", 1019, true});
    t.add(PropertyDescriptor{u"loop", 1020, true});
    t.add(PropertyDescriptor{u"play", 1021, true});
    t.add(PropertyDescriptor{u"pause", 1022, true});
    t.add(PropertyDescriptor{u"controls", 1023, true});
    t.add(PropertyDescriptor{u"volume", 1024, true});
    t.add(PropertyDescriptor{u"muted", 1025, true});
    t.add(PropertyDescriptor{u"autobuffer", 1026, true});
    t.add(PropertyDescriptor{u"msPlayToDisabled", 1033, true});
    t.add(PropertyDescriptor{u"x-ms-playtodisabled", 1033, true});
    t.add(PropertyDescriptor{u"msPlayToPrimary", 1034, true});
    t.add(PropertyDescriptor{u"x-ms-playtoprimary", 1034, true});
    t.add(PropertyDescriptor{u"x-ms-playtopreferredsourceuri", 1038, true});
    t.add(PropertyDescriptor{u"crossorigin", 1039, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& media_video_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"error", 1000, true});
    t.add(PropertyDescriptor{u"src", 1001, true});
    t.add(PropertyDescriptor{u"currentSrc", 1002, true});
    t.add(PropertyDescriptor{u"networkState", 1003, true});
    t.add(PropertyDescriptor{u"preload", 1004, true});
    t.add(PropertyDescriptor{u"buffered", 1005, true});
    t.add(PropertyDescriptor{u"load", 1006, true});
    t.add(PropertyDescriptor{u"canPlayType", 1007, true});
    t.add(PropertyDescriptor{u"seeking", 1009, true});
    t.add(PropertyDescriptor{u"currentTime", 1010, true});
    t.add(PropertyDescriptor{u"initialTime", 1011, true});
    t.add(PropertyDescriptor{u"duration", 1012, true});
    t.add(PropertyDescriptor{u"paused", 1013, true});
    t.add(PropertyDescriptor{u"defaultPlaybackRate", 1014, true});
    t.add(PropertyDescriptor{u"playbackRate", 1015, true});
    t.add(PropertyDescriptor{u"played", 1016, true});
    t.add(PropertyDescriptor{u"seekable", 1017, true});
    t.add(PropertyDescriptor{u"ended", 1018, true});
    t.add(PropertyDescriptor{u"autoplay", 1019, true});
    t.add(PropertyDescriptor{u"loop", 1020, true});
    t.add(PropertyDescriptor{u"play", 1021, true});
    t.add(PropertyDescriptor{u"pause", 1022, true});
    t.add(PropertyDescriptor{u"controls", 1023, true});
    t.add(PropertyDescriptor{u"volume", 1024, true});
    t.add(PropertyDescriptor{u"muted", 1025, true});
    t.add(PropertyDescriptor{u"autobuffer", 1026, true});
    t.add(PropertyDescriptor{u"msPlayToDisabled", 1033, true});
    t.add(PropertyDescriptor{u"x-ms-playtodisabled", 1033, true});
    t.add(PropertyDescriptor{u"msPlayToPrimary", 1034, true});
    t.add(PropertyDescriptor{u"x-ms-playtoprimary", 1034, true});
    t.add(PropertyDescriptor{u"x-ms-playtopreferredsourceuri", 1038, true});
    t.add(PropertyDescriptor{u"crossorigin", 1039, true});
    t.add(PropertyDescriptor{u"videoWidth", 1050, true});
    t.add(PropertyDescriptor{u"videoHeight", 1051, true});
    t.add(PropertyDescriptor{u"poster", 1052, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& d_list_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"compact", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& div_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"nofocusrect", 1000, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& font_name_options_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"length", 1501, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& hr_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"noShade", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& head_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"profile", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& html_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"version", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& li_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"value", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& list_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"compact", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& ms_html_web_view_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"src", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& map_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"areas", 1002, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_number_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"value", 1000, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& om_rect_collection_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"length", 1500, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& stylesheet_rule_array_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"length", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& stylesheet_page_array_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"length", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& stylesheet_array_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"length", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& static_node_list_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"length", 1500, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_children_collection_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"length", 1500, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_xml_serializer_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"serializeToString", 1000, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_parser_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"parseFromString", 1000, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_implementation_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"hasFeature", 1000, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_lineto_horizontal_abs_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"x", 1020, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_lineto_horizontal_rel_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"x", 1020, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_lineto_vertical_abs_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"y", 1020, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& u_list_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"compact", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_exception_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"code", 1000, true});
    t.add(PropertyDescriptor{u"message", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& font_size_options_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"length", 1502, true});
    t.add(PropertyDescriptor{u"forFont", 1503, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& progress_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"max", 1000, true});
    t.add(PropertyDescriptor{u"position", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_animated_angle_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"baseVal", 1000, true});
    t.add(PropertyDescriptor{u"animVal", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_animated_boolean_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"baseVal", 1000, true});
    t.add(PropertyDescriptor{u"animVal", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_animated_enumeration_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"baseVal", 1000, true});
    t.add(PropertyDescriptor{u"animVal", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_animated_integer_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"baseVal", 1000, true});
    t.add(PropertyDescriptor{u"animVal", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_animated_length_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"baseVal", 1000, true});
    t.add(PropertyDescriptor{u"animVal", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_animated_length_list_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"baseVal", 1000, true});
    t.add(PropertyDescriptor{u"animVal", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_animated_number_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"baseVal", 1000, true});
    t.add(PropertyDescriptor{u"animVal", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_animated_number_list_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"baseVal", 1000, true});
    t.add(PropertyDescriptor{u"animVal", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_animated_preserve_aspect_ratio_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"baseVal", 1000, true});
    t.add(PropertyDescriptor{u"animVal", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_animated_rect_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"baseVal", 1000, true});
    t.add(PropertyDescriptor{u"animVal", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_animated_string_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"baseVal", 1000, true});
    t.add(PropertyDescriptor{u"animVal", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_animated_transform_list_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"baseVal", 1000, true});
    t.add(PropertyDescriptor{u"animVal", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_element_instance_list_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"length", 1000, true});
    t.add(PropertyDescriptor{u"item", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_close_path_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_preserve_aspect_ratio_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"align", 1000, true});
    t.add(PropertyDescriptor{u"meetOrSlice", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& stylesheet_page_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"selector", 1001, true});
    t.add(PropertyDescriptor{u"pseudoClass", 1002, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& stylesheet_rule_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"selectorText", 1001, true});
    t.add(PropertyDescriptor{u"readOnly", 1002, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& web_geoposition_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"coords", 1001, true});
    t.add(PropertyDescriptor{u"timestamp", 1002, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& web_geoposition_error_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"code", 1001, true});
    t.add(PropertyDescriptor{u"message", 1002, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_lineto_vertical_rel_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"y", 1020, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_point_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"x", 1000, true});
    t.add(PropertyDescriptor{u"y", 1001, true});
    t.add(PropertyDescriptor{u"matrixTransform", 1002, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& attr_collectionator_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"length", 1500, true});
    t.add(PropertyDescriptor{u"getNamedItem", 1501, true});
    t.add(PropertyDescriptor{u"setNamedItem", 1502, true});
    t.add(PropertyDescriptor{u"removeNamedItem", 1503, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_curveto_quadratic_smooth_abs_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"x", 1020, true});
    t.add(PropertyDescriptor{u"y", 1021, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_curveto_quadratic_smooth_rel_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"x", 1020, true});
    t.add(PropertyDescriptor{u"y", 1021, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_moveto_rel_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"x", 1020, true});
    t.add(PropertyDescriptor{u"y", 1021, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_rect_object_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"x", 1000, true});
    t.add(PropertyDescriptor{u"y", 1001, true});
    t.add(PropertyDescriptor{u"width", 1002, true});
    t.add(PropertyDescriptor{u"height", 1003, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_metadata_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& areas_collection_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"length", 1500, true});
    t.add(PropertyDescriptor{u"tags", 1502, true});
    t.add(PropertyDescriptor{u"add", 1503, true});
    t.add(PropertyDescriptor{u"remove", 1504, true});
    t.add(PropertyDescriptor{u"urns", 1505, true});
    t.add(PropertyDescriptor{u"namedItem", 1506, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_angle_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"unitType", 1000, true});
    t.add(PropertyDescriptor{u"value", 1001, true});
    t.add(PropertyDescriptor{u"valueInSpecifiedUnits", 1002, true});
    t.add(PropertyDescriptor{u"valueAsString", 1003, true});
    t.add(PropertyDescriptor{u"newValueSpecifiedUnits", 1004, true});
    t.add(PropertyDescriptor{u"convertToSpecifiedUnits", 1005, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_merge_node_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"in", 1050, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_length_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"unitType", 1000, true});
    t.add(PropertyDescriptor{u"value", 1001, true});
    t.add(PropertyDescriptor{u"valueInSpecifiedUnits", 1002, true});
    t.add(PropertyDescriptor{u"valueAsString", 1003, true});
    t.add(PropertyDescriptor{u"newValueSpecifiedUnits", 1004, true});
    t.add(PropertyDescriptor{u"convertToSpecifiedUnits", 1005, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_curveto_cubic_smooth_abs_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"x", 1020, true});
    t.add(PropertyDescriptor{u"y", 1021, true});
    t.add(PropertyDescriptor{u"x2", 1022, true});
    t.add(PropertyDescriptor{u"y2", 1023, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_curveto_cubic_smooth_rel_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"x", 1020, true});
    t.add(PropertyDescriptor{u"y", 1021, true});
    t.add(PropertyDescriptor{u"x2", 1022, true});
    t.add(PropertyDescriptor{u"y2", 1023, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_distant_light_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"azimuth", 1050, true});
    t.add(PropertyDescriptor{u"elevation", 1051, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_stop_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"offset", 1050, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_point_light_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"z", 1052, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_flood_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    t.add(PropertyDescriptor{u"result", 1054, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_merge_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    t.add(PropertyDescriptor{u"result", 1054, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_tile_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    t.add(PropertyDescriptor{u"result", 1054, true});
    t.add(PropertyDescriptor{u"in", 1055, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_func_a_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"type", 1050, true});
    t.add(PropertyDescriptor{u"tableValues", 1051, true});
    t.add(PropertyDescriptor{u"slope", 1053, true});
    t.add(PropertyDescriptor{u"intercept", 1054, true});
    t.add(PropertyDescriptor{u"amplitude", 1055, true});
    t.add(PropertyDescriptor{u"exponent", 1056, true});
    t.add(PropertyDescriptor{u"offset", 1057, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_func_b_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"type", 1050, true});
    t.add(PropertyDescriptor{u"tableValues", 1051, true});
    t.add(PropertyDescriptor{u"slope", 1053, true});
    t.add(PropertyDescriptor{u"intercept", 1054, true});
    t.add(PropertyDescriptor{u"amplitude", 1055, true});
    t.add(PropertyDescriptor{u"exponent", 1056, true});
    t.add(PropertyDescriptor{u"offset", 1057, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_func_g_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"type", 1050, true});
    t.add(PropertyDescriptor{u"tableValues", 1051, true});
    t.add(PropertyDescriptor{u"slope", 1053, true});
    t.add(PropertyDescriptor{u"intercept", 1054, true});
    t.add(PropertyDescriptor{u"amplitude", 1055, true});
    t.add(PropertyDescriptor{u"exponent", 1056, true});
    t.add(PropertyDescriptor{u"offset", 1057, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_func_r_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"type", 1050, true});
    t.add(PropertyDescriptor{u"tableValues", 1051, true});
    t.add(PropertyDescriptor{u"slope", 1053, true});
    t.add(PropertyDescriptor{u"intercept", 1054, true});
    t.add(PropertyDescriptor{u"amplitude", 1055, true});
    t.add(PropertyDescriptor{u"exponent", 1056, true});
    t.add(PropertyDescriptor{u"offset", 1057, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& traversal_tree_walker_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"root", 1000, true});
    t.add(PropertyDescriptor{u"whatToShow", 1001, true});
    t.add(PropertyDescriptor{u"filter", 1002, true});
    t.add(PropertyDescriptor{u"expandEntityReferences", 1003, true});
    t.add(PropertyDescriptor{u"currentNode", 1020, true});
    t.add(PropertyDescriptor{u"parentNode", 1021, true});
    t.add(PropertyDescriptor{u"firstChild", 1022, true});
    t.add(PropertyDescriptor{u"lastChild", 1023, true});
    t.add(PropertyDescriptor{u"previousSibling", 1024, true});
    t.add(PropertyDescriptor{u"nextSibling", 1025, true});
    t.add(PropertyDescriptor{u"previousNode", 1026, true});
    t.add(PropertyDescriptor{u"nextNode", 1027, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_before_unload_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"returnValue", 1376, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_close_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"wasClean", 1526, true});
    t.add(PropertyDescriptor{u"initCloseEvent", 1529, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_custom_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"detail", 1201, true});
    t.add(PropertyDescriptor{u"initCustomEvent", 1202, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_site_mode_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"buttonID", 1301, true});
    t.add(PropertyDescriptor{u"actionURL", 1302, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_ms_animation_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"animationName", 1501, true});
    t.add(PropertyDescriptor{u"elapsedTime", 1502, true});
    t.add(PropertyDescriptor{u"initMSAnimationEvent", 1503, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_ms_transition_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"propertyName", 1476, true});
    t.add(PropertyDescriptor{u"elapsedTime", 1477, true});
    t.add(PropertyDescriptor{u"initMSTransitionEvent", 1478, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_ui_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"view", 1026, true});
    t.add(PropertyDescriptor{u"detail", 1027, true});
    t.add(PropertyDescriptor{u"initUIEvent", 1028, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_polygon_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"nearestViewportElement", 1002, true});
    t.add(PropertyDescriptor{u"farthestViewportElement", 1003, true});
    t.add(PropertyDescriptor{u"getBBox", 1004, true});
    t.add(PropertyDescriptor{u"getCTM", 1005, true});
    t.add(PropertyDescriptor{u"getScreenCTM", 1006, true});
    t.add(PropertyDescriptor{u"getTransformToElement", 1007, true});
    t.add(PropertyDescriptor{u"transform", 1008, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"points", 1051, true});
    t.add(PropertyDescriptor{u"animatedPoints", 1052, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_polyline_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"nearestViewportElement", 1002, true});
    t.add(PropertyDescriptor{u"farthestViewportElement", 1003, true});
    t.add(PropertyDescriptor{u"getBBox", 1004, true});
    t.add(PropertyDescriptor{u"getCTM", 1005, true});
    t.add(PropertyDescriptor{u"getScreenCTM", 1006, true});
    t.add(PropertyDescriptor{u"getTransformToElement", 1007, true});
    t.add(PropertyDescriptor{u"transform", 1008, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"points", 1051, true});
    t.add(PropertyDescriptor{u"animatedPoints", 1052, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_progress_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"lengthComputable", 1551, true});
    t.add(PropertyDescriptor{u"loaded", 1552, true});
    t.add(PropertyDescriptor{u"total", 1553, true});
    t.add(PropertyDescriptor{u"initProgressEvent", 1554, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& processing_instruction_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"target", 1000, true});
    t.add(PropertyDescriptor{u"data", 1001, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& phrase_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"cite", 1001, true});
    t.add(PropertyDescriptor{u"dateTime", 1002, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& para_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"cite", 1001, true});
    t.add(PropertyDescriptor{u"width", 1002, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& o_list_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"compact", 1001, true});
    t.add(PropertyDescriptor{u"start", 1003, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& header_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"cite", 1001, true});
    t.add(PropertyDescriptor{u"width", 1002, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& block_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"cite", 1001, true});
    t.add(PropertyDescriptor{u"width", 1002, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& generic_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"recordset", 1001, true});
    t.add(PropertyDescriptor{u"namedRecordset", 1002, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& base_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"href", 1003, true});
    t.add(PropertyDescriptor{u"target", 1004, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& table_col_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"span", 1001, true});
    t.add(PropertyDescriptor{u"ch", 1002, true});
    t.add(PropertyDescriptor{u"chOff", 1003, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& label_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"for", 1000, true});
    t.add(PropertyDescriptor{u"htmlFor", 1000, true});
    t.add(PropertyDescriptor{u"form", 1002, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& ms_performance_navigation_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"type", 1000, true});
    t.add(PropertyDescriptor{u"redirectCount", 1001, true});
    t.add(PropertyDescriptor{u"toString", 1002, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& ms_performance_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"navigation", 1000, true});
    t.add(PropertyDescriptor{u"timing", 1001, true});
    t.add(PropertyDescriptor{u"toString", 1002, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& time_ranges_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"length", 1000, true});
    t.add(PropertyDescriptor{u"start", 1001, true});
    t.add(PropertyDescriptor{u"end", 1002, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& web_geolocation_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"getCurrentPosition", 1001, true});
    t.add(PropertyDescriptor{u"watchPosition", 1002, true});
    t.add(PropertyDescriptor{u"clearWatch", 1003, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& html_stylesheet_rules_applied_collection_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"length", 1001, true});
    t.add(PropertyDescriptor{u"propertyAppliedBy", 1002, true});
    t.add(PropertyDescriptor{u"propertyAppliedTrace", 1004, true});
    t.add(PropertyDescriptor{u"propertyAppliedTraceLength", 1005, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& html_popup_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"show", 27001, true});
    t.add(PropertyDescriptor{u"hide", 27002, true});
    t.add(PropertyDescriptor{u"document", 27003, true});
    t.add(PropertyDescriptor{u"isOpen", 27004, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& rules_applied_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"element", 1001, true});
    t.add(PropertyDescriptor{u"inlineStyles", 1002, true});
    t.add(PropertyDescriptor{u"appliedRules", 1003, true});
    t.add(PropertyDescriptor{u"propertyIsInline", 1004, true});
    t.add(PropertyDescriptor{u"propertyIsInheritable", 1005, true});
    t.add(PropertyDescriptor{u"hasInheritableProperty", 1006, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& selection_object_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"createRange", 1001, true});
    t.add(PropertyDescriptor{u"empty", 1002, true});
    t.add(PropertyDescriptor{u"clear", 1003, true});
    t.add(PropertyDescriptor{u"type", 1004, true});
    t.add(PropertyDescriptor{u"createRangeCollection", 1005, true});
    t.add(PropertyDescriptor{u"typeDetail", 1006, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& table_section_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"rows", 1000, true});
    t.add(PropertyDescriptor{u"insertRow", 1001, true});
    t.add(PropertyDescriptor{u"deleteRow", 1002, true});
    t.add(PropertyDescriptor{u"moveRow", 1003, true});
    t.add(PropertyDescriptor{u"ch", 1004, true});
    t.add(PropertyDescriptor{u"chOff", 1005, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& source_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"src", 1000, true});
    t.add(PropertyDescriptor{u"type", 1001, true});
    t.add(PropertyDescriptor{u"media", 1002, true});
    t.add(PropertyDescriptor{u"msKeySystem", 1003, true});
    t.add(PropertyDescriptor{u"srcset", 1004, true});
    t.add(PropertyDescriptor{u"sizes", 1005, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& frame_set_site_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"rows", 1000, true});
    t.add(PropertyDescriptor{u"cols", 1001, true});
    t.add(PropertyDescriptor{u"border", 1002, true});
    t.add(PropertyDescriptor{u"borderColor", 1003, true});
    t.add(PropertyDescriptor{u"frameBorder", 1004, true});
    t.add(PropertyDescriptor{u"frameSpacing", 1005, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& document_type_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"name", 1000, true});
    t.add(PropertyDescriptor{u"entities", 1001, true});
    t.add(PropertyDescriptor{u"notations", 1002, true});
    t.add(PropertyDescriptor{u"publicId", 1003, true});
    t.add(PropertyDescriptor{u"systemId", 1004, true});
    t.add(PropertyDescriptor{u"internalSubset", 1005, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& meta_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"http-equiv", 1001, true});
    t.add(PropertyDescriptor{u"httpEquiv", 1001, true});
    t.add(PropertyDescriptor{u"content", 1002, true});
    t.add(PropertyDescriptor{u"url", 1003, true});
    t.add(PropertyDescriptor{u"charset", 1013, true});
    t.add(PropertyDescriptor{u"scheme", 1020, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& body_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"link", 2010, true});
    t.add(PropertyDescriptor{u"aLink", 2011, true});
    t.add(PropertyDescriptor{u"vLink", 2012, true});
    t.add(PropertyDescriptor{u"createTextRange", 2013, true});
    t.add(PropertyDescriptor{u"marginWidth", 2014, true});
    t.add(PropertyDescriptor{u"marginHeight", 2015, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& style_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"type", 1002, true});
    t.add(PropertyDescriptor{u"styleSheet", 1004, true});
    t.add(PropertyDescriptor{u"media", 1006, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& span_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"nofocusrect", 1000, true});
    t.add(PropertyDescriptor{u"cite", 1001, true});
    t.add(PropertyDescriptor{u"dateTime", 1002, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& param_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"name", 1001, true});
    t.add(PropertyDescriptor{u"value", 1002, true});
    t.add(PropertyDescriptor{u"type", 1003, true});
    t.add(PropertyDescriptor{u"valueType", 1004, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& om_history_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"length", 1, true});
    t.add(PropertyDescriptor{u"back", 2, true});
    t.add(PropertyDescriptor{u"forward", 3, true});
    t.add(PropertyDescriptor{u"go", 4, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& om_rect_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"left", 1001, true});
    t.add(PropertyDescriptor{u"top", 1002, true});
    t.add(PropertyDescriptor{u"right", 1003, true});
    t.add(PropertyDescriptor{u"bottom", 1004, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& track_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"kind", 1000, true});
    t.add(PropertyDescriptor{u"src", 1001, true});
    t.add(PropertyDescriptor{u"srclang", 1002, true});
    t.add(PropertyDescriptor{u"label", 1003, true});
    t.add(PropertyDescriptor{u"default", 1004, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& element_collection_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"length", 1500, true});
    t.add(PropertyDescriptor{u"toString", 1501, true});
    t.add(PropertyDescriptor{u"tags", 1502, true});
    t.add(PropertyDescriptor{u"urns", 1505, true});
    t.add(PropertyDescriptor{u"namedItem", 1506, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& data_transfer_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"setData", 1001, true});
    t.add(PropertyDescriptor{u"getData", 1002, true});
    t.add(PropertyDescriptor{u"clearData", 1003, true});
    t.add(PropertyDescriptor{u"dropEffect", 1004, true});
    t.add(PropertyDescriptor{u"effectAllowed", 1005, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& traversal_node_iterator_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"root", 1000, true});
    t.add(PropertyDescriptor{u"whatToShow", 1001, true});
    t.add(PropertyDescriptor{u"filter", 1002, true});
    t.add(PropertyDescriptor{u"expandEntityReferences", 1003, true});
    t.add(PropertyDescriptor{u"nextNode", 1010, true});
    t.add(PropertyDescriptor{u"previousNode", 1011, true});
    t.add(PropertyDescriptor{u"detach", 1012, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& rules_applied_collection_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"length", 1001, true});
    t.add(PropertyDescriptor{u"element", 1002, true});
    t.add(PropertyDescriptor{u"propertyInheritedFrom", 1003, true});
    t.add(PropertyDescriptor{u"propertyCount", 1004, true});
    t.add(PropertyDescriptor{u"property", 1005, true});
    t.add(PropertyDescriptor{u"propertyInheritedTrace", 1006, true});
    t.add(PropertyDescriptor{u"propertyInheritedTraceLength", 1007, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& storage_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"length", 1001, true});
    t.add(PropertyDescriptor{u"remainingSpace", 1002, true});
    t.add(PropertyDescriptor{u"getItem", 1003, true});
    t.add(PropertyDescriptor{u"setItem", 1004, true});
    t.add(PropertyDescriptor{u"removeItem", 1005, true});
    t.add(PropertyDescriptor{u"key", 1006, true});
    t.add(PropertyDescriptor{u"clear", 1007, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& table_row_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"rowIndex", 1000, true});
    t.add(PropertyDescriptor{u"sectionRowIndex", 1001, true});
    t.add(PropertyDescriptor{u"cells", 1002, true});
    t.add(PropertyDescriptor{u"insertCell", 1003, true});
    t.add(PropertyDescriptor{u"deleteCell", 1004, true});
    t.add(PropertyDescriptor{u"ch", 1009, true});
    t.add(PropertyDescriptor{u"chOff", 1010, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& ops_profile_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"addRequest", 1, true});
    t.add(PropertyDescriptor{u"clearRequest", 2, true});
    t.add(PropertyDescriptor{u"doRequest", 3, true});
    t.add(PropertyDescriptor{u"getAttribute", 4, true});
    t.add(PropertyDescriptor{u"setAttribute", 5, true});
    t.add(PropertyDescriptor{u"commitChanges", 6, true});
    t.add(PropertyDescriptor{u"addReadRequest", 7, true});
    t.add(PropertyDescriptor{u"doReadRequest", 8, true});
    t.add(PropertyDescriptor{u"doWriteRequest", 9, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& comment_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"text", 1001, true});
    t.add(PropertyDescriptor{u"atomic", 1002, true});
    t.add(PropertyDescriptor{u"data", 1003, true});
    t.add(PropertyDescriptor{u"length", 1004, true});
    t.add(PropertyDescriptor{u"substringData", 1005, true});
    t.add(PropertyDescriptor{u"appendData", 1006, true});
    t.add(PropertyDescriptor{u"insertData", 1007, true});
    t.add(PropertyDescriptor{u"deleteData", 1008, true});
    t.add(PropertyDescriptor{u"replaceData", 1009, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& text_node_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"data", 1000, true});
    t.add(PropertyDescriptor{u"toString", 1001, true});
    t.add(PropertyDescriptor{u"length", 1002, true});
    t.add(PropertyDescriptor{u"splitText", 1003, true});
    t.add(PropertyDescriptor{u"substringData", 1004, true});
    t.add(PropertyDescriptor{u"appendData", 1005, true});
    t.add(PropertyDescriptor{u"insertData", 1006, true});
    t.add(PropertyDescriptor{u"deleteData", 1007, true});
    t.add(PropertyDescriptor{u"replaceData", 1008, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& table_cell_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"rowSpan", 2001, true});
    t.add(PropertyDescriptor{u"colSpan", 2002, true});
    t.add(PropertyDescriptor{u"cellIndex", 2003, true});
    t.add(PropertyDescriptor{u"abbr", 2004, true});
    t.add(PropertyDescriptor{u"axis", 2005, true});
    t.add(PropertyDescriptor{u"ch", 2006, true});
    t.add(PropertyDescriptor{u"chOff", 2007, true});
    t.add(PropertyDescriptor{u"headers", 2008, true});
    t.add(PropertyDescriptor{u"scope", 2009, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& marquee_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"scrollDelay", 6000, true});
    t.add(PropertyDescriptor{u"direction", 6001, true});
    t.add(PropertyDescriptor{u"behavior", 6002, true});
    t.add(PropertyDescriptor{u"scrollAmount", 6003, true});
    t.add(PropertyDescriptor{u"loop", 6004, true});
    t.add(PropertyDescriptor{u"vspace", 6005, true});
    t.add(PropertyDescriptor{u"hspace", 6006, true});
    t.add(PropertyDescriptor{u"trueSpeed", 6007, true});
    t.add(PropertyDescriptor{u"start", 6010, true});
    t.add(PropertyDescriptor{u"stop", 6011, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& location_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"protocol", 1, true});
    t.add(PropertyDescriptor{u"host", 2, true});
    t.add(PropertyDescriptor{u"hostname", 3, true});
    t.add(PropertyDescriptor{u"port", 4, true});
    t.add(PropertyDescriptor{u"pathname", 5, true});
    t.add(PropertyDescriptor{u"search", 6, true});
    t.add(PropertyDescriptor{u"hash", 7, true});
    t.add(PropertyDescriptor{u"reload", 8, true});
    t.add(PropertyDescriptor{u"replace", 9, true});
    t.add(PropertyDescriptor{u"assign", 10, true});
    t.add(PropertyDescriptor{u"toString", 11, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& screen_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"colorDepth", 1001, true});
    t.add(PropertyDescriptor{u"bufferDepth", 1002, true});
    t.add(PropertyDescriptor{u"width", 1003, true});
    t.add(PropertyDescriptor{u"height", 1004, true});
    t.add(PropertyDescriptor{u"updateInterval", 1005, true});
    t.add(PropertyDescriptor{u"availHeight", 1006, true});
    t.add(PropertyDescriptor{u"availWidth", 1007, true});
    t.add(PropertyDescriptor{u"fontSmoothingEnabled", 1008, true});
    t.add(PropertyDescriptor{u"logicalXDPI", 1009, true});
    t.add(PropertyDescriptor{u"logicalYDPI", 1010, true});
    t.add(PropertyDescriptor{u"deviceXDPI", 1011, true});
    t.add(PropertyDescriptor{u"deviceYDPI", 1012, true});
    t.add(PropertyDescriptor{u"systemXDPI", 1013, true});
    t.add(PropertyDescriptor{u"systemYDPI", 1014, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& html_dialog_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"dialogArguments", 25000, true});
    t.add(PropertyDescriptor{u"returnValue", 25001, true});
    t.add(PropertyDescriptor{u"center", 25003, true});
    t.add(PropertyDescriptor{u"scroll", 25004, true});
    t.add(PropertyDescriptor{u"border", 25005, true});
    t.add(PropertyDescriptor{u"edge", 25006, true});
    t.add(PropertyDescriptor{u"dialogHide", 25007, true});
    t.add(PropertyDescriptor{u"minimize", 25008, true});
    t.add(PropertyDescriptor{u"maximize", 25009, true});
    t.add(PropertyDescriptor{u"close", 25011, true});
    t.add(PropertyDescriptor{u"toString", 25012, true});
    t.add(PropertyDescriptor{u"menuArguments", 25013, true});
    t.add(PropertyDescriptor{u"status", 25014, true});
    t.add(PropertyDescriptor{u"resizable", 25015, true});
    t.add(PropertyDescriptor{u"unadorned", 25016, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& area_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"shape", 1001, true});
    t.add(PropertyDescriptor{u"coords", 1002, true});
    t.add(PropertyDescriptor{u"target", 1004, true});
    t.add(PropertyDescriptor{u"alt", 1005, true});
    t.add(PropertyDescriptor{u"noHref", 1006, true});
    t.add(PropertyDescriptor{u"host", 1007, true});
    t.add(PropertyDescriptor{u"hostname", 1008, true});
    t.add(PropertyDescriptor{u"pathname", 1009, true});
    t.add(PropertyDescriptor{u"port", 1010, true});
    t.add(PropertyDescriptor{u"protocol", 1011, true});
    t.add(PropertyDescriptor{u"search", 1012, true});
    t.add(PropertyDescriptor{u"hash", 1013, true});
    t.add(PropertyDescriptor{u"rel", 1016, true});
    t.add(PropertyDescriptor{u"download", 1017, true});
    t.add(PropertyDescriptor{u"ping", 1018, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& html_selection_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"anchorNode", 1001, true});
    t.add(PropertyDescriptor{u"anchorOffset", 1002, true});
    t.add(PropertyDescriptor{u"focusNode", 1003, true});
    t.add(PropertyDescriptor{u"focusOffset", 1004, true});
    t.add(PropertyDescriptor{u"isCollapsed", 1005, true});
    t.add(PropertyDescriptor{u"collapse", 1006, true});
    t.add(PropertyDescriptor{u"collapseToStart", 1007, true});
    t.add(PropertyDescriptor{u"collapseToEnd", 1008, true});
    t.add(PropertyDescriptor{u"selectAllChildren", 1009, true});
    t.add(PropertyDescriptor{u"deleteFromDocument", 1010, true});
    t.add(PropertyDescriptor{u"rangeCount", 1011, true});
    t.add(PropertyDescriptor{u"getRangeAt", 1012, true});
    t.add(PropertyDescriptor{u"addRange", 1013, true});
    t.add(PropertyDescriptor{u"removeRange", 1014, true});
    t.add(PropertyDescriptor{u"removeAllRanges", 1015, true});
    t.add(PropertyDescriptor{u"toString", 1016, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& stylesheet_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"title", 1001, true});
    t.add(PropertyDescriptor{u"parentStyleSheet", 1002, true});
    t.add(PropertyDescriptor{u"owningElement", 1003, true});
    t.add(PropertyDescriptor{u"readOnly", 1004, true});
    t.add(PropertyDescriptor{u"imports", 1005, true});
    t.add(PropertyDescriptor{u"href", 1006, true});
    t.add(PropertyDescriptor{u"type", 1007, true});
    t.add(PropertyDescriptor{u"id", 1008, true});
    t.add(PropertyDescriptor{u"addImport", 1009, true});
    t.add(PropertyDescriptor{u"addRule", 1010, true});
    t.add(PropertyDescriptor{u"removeImport", 1011, true});
    t.add(PropertyDescriptor{u"removeRule", 1012, true});
    t.add(PropertyDescriptor{u"media", 1013, true});
    t.add(PropertyDescriptor{u"cssText", 1014, true});
    t.add(PropertyDescriptor{u"rules", 1015, true});
    t.add(PropertyDescriptor{u"pages", 1016, true});
    t.add(PropertyDescriptor{u"addPageRule", 1017, true});
    t.add(PropertyDescriptor{u"isAlternate", 1151, true});
    t.add(PropertyDescriptor{u"isPrefAlternate", 1152, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& options_holder_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"document", 1503, true});
    t.add(PropertyDescriptor{u"fonts", 1504, true});
    t.add(PropertyDescriptor{u"execArg", 1505, true});
    t.add(PropertyDescriptor{u"errorLine", 1506, true});
    t.add(PropertyDescriptor{u"errorCharacter", 1507, true});
    t.add(PropertyDescriptor{u"errorCode", 1508, true});
    t.add(PropertyDescriptor{u"errorMessage", 1509, true});
    t.add(PropertyDescriptor{u"errorDebug", 1510, true});
    t.add(PropertyDescriptor{u"unsecuredWindowOfDocument", 1511, true});
    t.add(PropertyDescriptor{u"findText", 1512, true});
    t.add(PropertyDescriptor{u"anythingAfterFrameset", 1513, true});
    t.add(PropertyDescriptor{u"sizes", 1514, true});
    t.add(PropertyDescriptor{u"openfiledlg", 1515, true});
    t.add(PropertyDescriptor{u"savefiledlg", 1516, true});
    t.add(PropertyDescriptor{u"choosecolordlg", 1517, true});
    t.add(PropertyDescriptor{u"showSecurityInfo", 1518, true});
    t.add(PropertyDescriptor{u"isApartmentModel", 1519, true});
    t.add(PropertyDescriptor{u"getCharset", 1520, true});
    t.add(PropertyDescriptor{u"secureConnectionInfo", 1521, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_moveto_abs_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"x", 1020, true});
    t.add(PropertyDescriptor{u"y", 1021, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_lineto_rel_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"x", 1020, true});
    t.add(PropertyDescriptor{u"y", 1021, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_lineto_abs_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"x", 1020, true});
    t.add(PropertyDescriptor{u"y", 1021, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_curveto_quadratic_rel_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"x", 1020, true});
    t.add(PropertyDescriptor{u"y", 1021, true});
    t.add(PropertyDescriptor{u"x1", 1022, true});
    t.add(PropertyDescriptor{u"y1", 1023, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_curveto_quadratic_abs_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"x", 1020, true});
    t.add(PropertyDescriptor{u"y", 1021, true});
    t.add(PropertyDescriptor{u"x1", 1022, true});
    t.add(PropertyDescriptor{u"y1", 1023, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_curveto_cubic_rel_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"x", 1020, true});
    t.add(PropertyDescriptor{u"y", 1021, true});
    t.add(PropertyDescriptor{u"x1", 1022, true});
    t.add(PropertyDescriptor{u"y1", 1023, true});
    t.add(PropertyDescriptor{u"x2", 1024, true});
    t.add(PropertyDescriptor{u"y2", 1025, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_curveto_cubic_abs_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"x", 1020, true});
    t.add(PropertyDescriptor{u"y", 1021, true});
    t.add(PropertyDescriptor{u"x1", 1022, true});
    t.add(PropertyDescriptor{u"y1", 1023, true});
    t.add(PropertyDescriptor{u"x2", 1024, true});
    t.add(PropertyDescriptor{u"y2", 1025, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& navigator_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"appCodeName", 1, true});
    t.add(PropertyDescriptor{u"appName", 2, true});
    t.add(PropertyDescriptor{u"appVersion", 3, true});
    t.add(PropertyDescriptor{u"userAgent", 4, true});
    t.add(PropertyDescriptor{u"javaEnabled", 5, true});
    t.add(PropertyDescriptor{u"taintEnabled", 6, true});
    t.add(PropertyDescriptor{u"mimeTypes", 7, true});
    t.add(PropertyDescriptor{u"plugins", 8, true});
    t.add(PropertyDescriptor{u"cookieEnabled", 9, true});
    t.add(PropertyDescriptor{u"opsProfile", 10, true});
    t.add(PropertyDescriptor{u"toString", 11, true});
    t.add(PropertyDescriptor{u"cpuClass", 12, true});
    t.add(PropertyDescriptor{u"systemLanguage", 13, true});
    t.add(PropertyDescriptor{u"browserLanguage", 14, true});
    t.add(PropertyDescriptor{u"userLanguage", 15, true});
    t.add(PropertyDescriptor{u"platform", 16, true});
    t.add(PropertyDescriptor{u"appMinorVersion", 17, true});
    t.add(PropertyDescriptor{u"connectionSpeed", 18, true});
    t.add(PropertyDescriptor{u"onLine", 19, true});
    t.add(PropertyDescriptor{u"userProfile", 20, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_element_instance_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"correspondingElement", 1000, true});
    t.add(PropertyDescriptor{u"correspondingUseElement", 1001, true});
    t.add(PropertyDescriptor{u"parentNode", 1002, true});
    t.add(PropertyDescriptor{u"childNodes", 1003, true});
    t.add(PropertyDescriptor{u"firstChild", 1004, true});
    t.add(PropertyDescriptor{u"lastChild", 1005, true});
    t.add(PropertyDescriptor{u"previousSibling", 1006, true});
    t.add(PropertyDescriptor{u"nextSibling", 1007, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_arc_rel_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"x", 1020, true});
    t.add(PropertyDescriptor{u"y", 1021, true});
    t.add(PropertyDescriptor{u"r1", 1022, true});
    t.add(PropertyDescriptor{u"r2", 1023, true});
    t.add(PropertyDescriptor{u"angle", 1024, true});
    t.add(PropertyDescriptor{u"largeArcFlag", 1025, true});
    t.add(PropertyDescriptor{u"sweepFlag", 1026, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_arc_abs_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"pathSegType", 1000, true});
    t.add(PropertyDescriptor{u"pathSegTypeAsLetter", 1001, true});
    t.add(PropertyDescriptor{u"x", 1020, true});
    t.add(PropertyDescriptor{u"y", 1021, true});
    t.add(PropertyDescriptor{u"r1", 1022, true});
    t.add(PropertyDescriptor{u"r2", 1023, true});
    t.add(PropertyDescriptor{u"angle", 1024, true});
    t.add(PropertyDescriptor{u"largeArcFlag", 1025, true});
    t.add(PropertyDescriptor{u"sweepFlag", 1026, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_seg_list_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"numberOfItems", 1000, true});
    t.add(PropertyDescriptor{u"clear", 1001, true});
    t.add(PropertyDescriptor{u"initialize", 1002, true});
    t.add(PropertyDescriptor{u"getItem", 1003, true});
    t.add(PropertyDescriptor{u"insertItemBefore", 1004, true});
    t.add(PropertyDescriptor{u"replaceItem", 1005, true});
    t.add(PropertyDescriptor{u"removeItem", 1006, true});
    t.add(PropertyDescriptor{u"appendItem", 1007, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_string_list_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"numberOfItems", 1000, true});
    t.add(PropertyDescriptor{u"clear", 1001, true});
    t.add(PropertyDescriptor{u"initialize", 1002, true});
    t.add(PropertyDescriptor{u"getItem", 1003, true});
    t.add(PropertyDescriptor{u"insertItemBefore", 1004, true});
    t.add(PropertyDescriptor{u"replaceItem", 1005, true});
    t.add(PropertyDescriptor{u"removeItem", 1006, true});
    t.add(PropertyDescriptor{u"appendItem", 1007, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_length_list_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"numberOfItems", 1000, true});
    t.add(PropertyDescriptor{u"clear", 1001, true});
    t.add(PropertyDescriptor{u"initialize", 1002, true});
    t.add(PropertyDescriptor{u"getItem", 1003, true});
    t.add(PropertyDescriptor{u"insertItemBefore", 1004, true});
    t.add(PropertyDescriptor{u"replaceItem", 1005, true});
    t.add(PropertyDescriptor{u"removeItem", 1006, true});
    t.add(PropertyDescriptor{u"appendItem", 1007, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_point_list_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"numberOfItems", 1000, true});
    t.add(PropertyDescriptor{u"clear", 1001, true});
    t.add(PropertyDescriptor{u"initialize", 1002, true});
    t.add(PropertyDescriptor{u"getItem", 1003, true});
    t.add(PropertyDescriptor{u"insertItemBefore", 1004, true});
    t.add(PropertyDescriptor{u"replaceItem", 1005, true});
    t.add(PropertyDescriptor{u"removeItem", 1006, true});
    t.add(PropertyDescriptor{u"appendItem", 1007, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_number_list_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"numberOfItems", 1000, true});
    t.add(PropertyDescriptor{u"clear", 1001, true});
    t.add(PropertyDescriptor{u"initialize", 1002, true});
    t.add(PropertyDescriptor{u"getItem", 1003, true});
    t.add(PropertyDescriptor{u"insertItemBefore", 1004, true});
    t.add(PropertyDescriptor{u"replaceItem", 1005, true});
    t.add(PropertyDescriptor{u"removeItem", 1006, true});
    t.add(PropertyDescriptor{u"appendItem", 1007, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_component_transfer_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    t.add(PropertyDescriptor{u"result", 1054, true});
    t.add(PropertyDescriptor{u"in", 1055, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_gaussian_blur_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    t.add(PropertyDescriptor{u"result", 1054, true});
    t.add(PropertyDescriptor{u"in", 1055, true});
    t.add(PropertyDescriptor{u"stdDeviation", 1056, true});
    t.add(PropertyDescriptor{u"stdDeviationX_Property", 1057, true});
    t.add(PropertyDescriptor{u"stdDeviationY_Property", 1058, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_morphology_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    t.add(PropertyDescriptor{u"result", 1054, true});
    t.add(PropertyDescriptor{u"in", 1055, true});
    t.add(PropertyDescriptor{u"operator", 1056, true});
    t.add(PropertyDescriptor{u"radius", 1057, true});
    t.add(PropertyDescriptor{u"radiusX_Property", 1058, true});
    t.add(PropertyDescriptor{u"radiusY_Property", 1059, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_displacement_map_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    t.add(PropertyDescriptor{u"result", 1054, true});
    t.add(PropertyDescriptor{u"in", 1055, true});
    t.add(PropertyDescriptor{u"in2", 1056, true});
    t.add(PropertyDescriptor{u"scale", 1057, true});
    t.add(PropertyDescriptor{u"xChannelSelector", 1058, true});
    t.add(PropertyDescriptor{u"yChannelSelector", 1059, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_diffuse_lighting_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    t.add(PropertyDescriptor{u"result", 1054, true});
    t.add(PropertyDescriptor{u"in", 1055, true});
    t.add(PropertyDescriptor{u"surfaceScale", 1056, true});
    t.add(PropertyDescriptor{u"diffuseConstant", 1057, true});
    t.add(PropertyDescriptor{u"kernelUnitLength", 1058, true});
    t.add(PropertyDescriptor{u"kernelUnitLengthX_Property", 1059, true});
    t.add(PropertyDescriptor{u"kernelUnitLengthY_Property", 1060, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_turbulence_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    t.add(PropertyDescriptor{u"result", 1054, true});
    t.add(PropertyDescriptor{u"baseFrequency", 1055, true});
    t.add(PropertyDescriptor{u"baseFrequencyX_Property", 1056, true});
    t.add(PropertyDescriptor{u"baseFrequencyY_Property", 1057, true});
    t.add(PropertyDescriptor{u"numOctaves", 1058, true});
    t.add(PropertyDescriptor{u"seed", 1059, true});
    t.add(PropertyDescriptor{u"stitchTiles", 1060, true});
    t.add(PropertyDescriptor{u"type", 1061, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_specular_lighting_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    t.add(PropertyDescriptor{u"result", 1054, true});
    t.add(PropertyDescriptor{u"in", 1055, true});
    t.add(PropertyDescriptor{u"surfaceScale", 1056, true});
    t.add(PropertyDescriptor{u"specularConstant", 1057, true});
    t.add(PropertyDescriptor{u"specularExponent", 1058, true});
    t.add(PropertyDescriptor{u"kernelUnitLength", 1059, true});
    t.add(PropertyDescriptor{u"kernelUnitLengthX_Property", 1060, true});
    t.add(PropertyDescriptor{u"kernelUnitLengthY_Property", 1061, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_composite_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    t.add(PropertyDescriptor{u"result", 1054, true});
    t.add(PropertyDescriptor{u"in", 1055, true});
    t.add(PropertyDescriptor{u"in2", 1056, true});
    t.add(PropertyDescriptor{u"operator", 1057, true});
    t.add(PropertyDescriptor{u"k1", 1058, true});
    t.add(PropertyDescriptor{u"k2", 1059, true});
    t.add(PropertyDescriptor{u"k3", 1060, true});
    t.add(PropertyDescriptor{u"k4", 1061, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_desc_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_script_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"href", 1026, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"type", 1051, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_title_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_gradient_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"href", 1026, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"gradientUnits", 1050, true});
    t.add(PropertyDescriptor{u"gradientTransform", 1052, true});
    t.add(PropertyDescriptor{u"spreadMethod", 1054, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_view_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"viewBox", 1021, true});
    t.add(PropertyDescriptor{u"preserveAspectRatio", 1023, true});
    t.add(PropertyDescriptor{u"zoomAndPan", 1025, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"viewTarget", 1051, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_symbol_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"viewBox", 1021, true});
    t.add(PropertyDescriptor{u"preserveAspectRatio", 1023, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_style_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"type", 1051, true});
    t.add(PropertyDescriptor{u"media", 1052, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_spot_light_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"z", 1052, true});
    t.add(PropertyDescriptor{u"pointsAtX", 1053, true});
    t.add(PropertyDescriptor{u"pointsAtY", 1054, true});
    t.add(PropertyDescriptor{u"pointsAtZ", 1055, true});
    t.add(PropertyDescriptor{u"specularExponent", 1056, true});
    t.add(PropertyDescriptor{u"limitingConeAngle", 1057, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_offset_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    t.add(PropertyDescriptor{u"result", 1054, true});
    t.add(PropertyDescriptor{u"in", 1055, true});
    t.add(PropertyDescriptor{u"dx", 1056, true});
    t.add(PropertyDescriptor{u"dy", 1057, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_image_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"viewBox", 1021, true});
    t.add(PropertyDescriptor{u"preserveAspectRatio", 1023, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    t.add(PropertyDescriptor{u"result", 1054, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_color_matrix_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    t.add(PropertyDescriptor{u"result", 1054, true});
    t.add(PropertyDescriptor{u"in", 1055, true});
    t.add(PropertyDescriptor{u"type", 1056, true});
    t.add(PropertyDescriptor{u"values", 1057, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_blend_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    t.add(PropertyDescriptor{u"result", 1054, true});
    t.add(PropertyDescriptor{u"in", 1055, true});
    t.add(PropertyDescriptor{u"in2", 1056, true});
    t.add(PropertyDescriptor{u"mode", 1057, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_matrix_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"a", 1000, true});
    t.add(PropertyDescriptor{u"b", 1001, true});
    t.add(PropertyDescriptor{u"c", 1002, true});
    t.add(PropertyDescriptor{u"d", 1003, true});
    t.add(PropertyDescriptor{u"e", 1004, true});
    t.add(PropertyDescriptor{u"f", 1005, true});
    t.add(PropertyDescriptor{u"multiply", 1006, true});
    t.add(PropertyDescriptor{u"inverse", 1007, true});
    t.add(PropertyDescriptor{u"translate", 1008, true});
    t.add(PropertyDescriptor{u"scale", 1009, true});
    t.add(PropertyDescriptor{u"scaleNonUniform", 1010, true});
    t.add(PropertyDescriptor{u"rotate", 1011, true});
    t.add(PropertyDescriptor{u"rotateFromVector", 1012, true});
    t.add(PropertyDescriptor{u"flipX", 1013, true});
    t.add(PropertyDescriptor{u"flipY", 1014, true});
    t.add(PropertyDescriptor{u"skewX", 1015, true});
    t.add(PropertyDescriptor{u"skewY", 1016, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_radial_gradient_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"href", 1026, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"gradientUnits", 1050, true});
    t.add(PropertyDescriptor{u"gradientTransform", 1052, true});
    t.add(PropertyDescriptor{u"spreadMethod", 1054, true});
    t.add(PropertyDescriptor{u"cx", 1070, true});
    t.add(PropertyDescriptor{u"cy", 1072, true});
    t.add(PropertyDescriptor{u"r", 1074, true});
    t.add(PropertyDescriptor{u"fx", 1076, true});
    t.add(PropertyDescriptor{u"fy", 1078, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_linear_gradient_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"href", 1026, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"gradientUnits", 1050, true});
    t.add(PropertyDescriptor{u"gradientTransform", 1052, true});
    t.add(PropertyDescriptor{u"spreadMethod", 1054, true});
    t.add(PropertyDescriptor{u"x1", 1070, true});
    t.add(PropertyDescriptor{u"y1", 1072, true});
    t.add(PropertyDescriptor{u"x2", 1074, true});
    t.add(PropertyDescriptor{u"y2", 1076, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_mask_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"maskUnits", 1050, true});
    t.add(PropertyDescriptor{u"maskContentUnits", 1052, true});
    t.add(PropertyDescriptor{u"x", 1054, true});
    t.add(PropertyDescriptor{u"y", 1056, true});
    t.add(PropertyDescriptor{u"width", 1058, true});
    t.add(PropertyDescriptor{u"height", 1060, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_filter_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"href", 1026, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    t.add(PropertyDescriptor{u"filterUnits", 1054, true});
    t.add(PropertyDescriptor{u"primitiveUnits", 1055, true});
    t.add(PropertyDescriptor{u"filterRes", 1056, true});
    t.add(PropertyDescriptor{u"filterResX_Property", 1057, true});
    t.add(PropertyDescriptor{u"filterResY_Property", 1058, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_circle_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"nearestViewportElement", 1002, true});
    t.add(PropertyDescriptor{u"farthestViewportElement", 1003, true});
    t.add(PropertyDescriptor{u"getBBox", 1004, true});
    t.add(PropertyDescriptor{u"getCTM", 1005, true});
    t.add(PropertyDescriptor{u"getScreenCTM", 1006, true});
    t.add(PropertyDescriptor{u"getTransformToElement", 1007, true});
    t.add(PropertyDescriptor{u"transform", 1008, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"cx", 1051, true});
    t.add(PropertyDescriptor{u"cy", 1053, true});
    t.add(PropertyDescriptor{u"r", 1055, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_switch_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"nearestViewportElement", 1002, true});
    t.add(PropertyDescriptor{u"farthestViewportElement", 1003, true});
    t.add(PropertyDescriptor{u"getBBox", 1004, true});
    t.add(PropertyDescriptor{u"getCTM", 1005, true});
    t.add(PropertyDescriptor{u"getScreenCTM", 1006, true});
    t.add(PropertyDescriptor{u"getTransformToElement", 1007, true});
    t.add(PropertyDescriptor{u"transform", 1008, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_g_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"nearestViewportElement", 1002, true});
    t.add(PropertyDescriptor{u"farthestViewportElement", 1003, true});
    t.add(PropertyDescriptor{u"getBBox", 1004, true});
    t.add(PropertyDescriptor{u"getCTM", 1005, true});
    t.add(PropertyDescriptor{u"getScreenCTM", 1006, true});
    t.add(PropertyDescriptor{u"getTransformToElement", 1007, true});
    t.add(PropertyDescriptor{u"transform", 1008, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_foreign_object_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"nearestViewportElement", 1002, true});
    t.add(PropertyDescriptor{u"farthestViewportElement", 1003, true});
    t.add(PropertyDescriptor{u"getBBox", 1004, true});
    t.add(PropertyDescriptor{u"getCTM", 1005, true});
    t.add(PropertyDescriptor{u"getScreenCTM", 1006, true});
    t.add(PropertyDescriptor{u"getTransformToElement", 1007, true});
    t.add(PropertyDescriptor{u"transform", 1008, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_ellipse_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"nearestViewportElement", 1002, true});
    t.add(PropertyDescriptor{u"farthestViewportElement", 1003, true});
    t.add(PropertyDescriptor{u"getBBox", 1004, true});
    t.add(PropertyDescriptor{u"getCTM", 1005, true});
    t.add(PropertyDescriptor{u"getScreenCTM", 1006, true});
    t.add(PropertyDescriptor{u"getTransformToElement", 1007, true});
    t.add(PropertyDescriptor{u"transform", 1008, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"cx", 1051, true});
    t.add(PropertyDescriptor{u"cy", 1053, true});
    t.add(PropertyDescriptor{u"rx", 1055, true});
    t.add(PropertyDescriptor{u"ry", 1057, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_defs_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"nearestViewportElement", 1002, true});
    t.add(PropertyDescriptor{u"farthestViewportElement", 1003, true});
    t.add(PropertyDescriptor{u"getBBox", 1004, true});
    t.add(PropertyDescriptor{u"getCTM", 1005, true});
    t.add(PropertyDescriptor{u"getScreenCTM", 1006, true});
    t.add(PropertyDescriptor{u"getTransformToElement", 1007, true});
    t.add(PropertyDescriptor{u"transform", 1008, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_marker_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"viewBox", 1021, true});
    t.add(PropertyDescriptor{u"preserveAspectRatio", 1023, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"refX", 1050, true});
    t.add(PropertyDescriptor{u"refY", 1052, true});
    t.add(PropertyDescriptor{u"markerUnits", 1054, true});
    t.add(PropertyDescriptor{u"markerWidth", 1056, true});
    t.add(PropertyDescriptor{u"markerHeight", 1058, true});
    t.add(PropertyDescriptor{u"orient", 1060, true});
    t.add(PropertyDescriptor{u"orientType", 1061, true});
    t.add(PropertyDescriptor{u"orientAngle", 1062, true});
    t.add(PropertyDescriptor{u"setOrientToAuto", 1063, true});
    t.add(PropertyDescriptor{u"setOrientToAngle", 1064, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_clip_path_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"nearestViewportElement", 1002, true});
    t.add(PropertyDescriptor{u"farthestViewportElement", 1003, true});
    t.add(PropertyDescriptor{u"getBBox", 1004, true});
    t.add(PropertyDescriptor{u"getCTM", 1005, true});
    t.add(PropertyDescriptor{u"getScreenCTM", 1006, true});
    t.add(PropertyDescriptor{u"getTransformToElement", 1007, true});
    t.add(PropertyDescriptor{u"transform", 1008, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"clipPathUnits", 1050, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& attribute_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"nodeName", 1000, true});
    t.add(PropertyDescriptor{u"specified", 1001, true});
    t.add(PropertyDescriptor{u"nodeValue", 1002, true});
    t.add(PropertyDescriptor{u"name", 1003, true});
    t.add(PropertyDescriptor{u"value", 1004, true});
    t.add(PropertyDescriptor{u"expando", 1005, true});
    t.add(PropertyDescriptor{u"nodeType", 1006, true});
    t.add(PropertyDescriptor{u"parentNode", 1007, true});
    t.add(PropertyDescriptor{u"childNodes", 1008, true});
    t.add(PropertyDescriptor{u"firstChild", 1009, true});
    t.add(PropertyDescriptor{u"lastChild", 1010, true});
    t.add(PropertyDescriptor{u"previousSibling", 1011, true});
    t.add(PropertyDescriptor{u"nextSibling", 1012, true});
    t.add(PropertyDescriptor{u"attributes", 1013, true});
    t.add(PropertyDescriptor{u"ownerDocument", 1014, true});
    t.add(PropertyDescriptor{u"insertBefore", 1015, true});
    t.add(PropertyDescriptor{u"replaceChild", 1016, true});
    t.add(PropertyDescriptor{u"removeChild", 1017, true});
    t.add(PropertyDescriptor{u"appendChild", 1018, true});
    t.add(PropertyDescriptor{u"hasChildNodes", 1019, true});
    t.add(PropertyDescriptor{u"cloneNode", 1020, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_a_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"nearestViewportElement", 1002, true});
    t.add(PropertyDescriptor{u"farthestViewportElement", 1003, true});
    t.add(PropertyDescriptor{u"getBBox", 1004, true});
    t.add(PropertyDescriptor{u"getCTM", 1005, true});
    t.add(PropertyDescriptor{u"getScreenCTM", 1006, true});
    t.add(PropertyDescriptor{u"getTransformToElement", 1007, true});
    t.add(PropertyDescriptor{u"transform", 1008, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"href", 1026, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"target", 1051, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& ms_performance_timing_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"navigationStart", 1000, true});
    t.add(PropertyDescriptor{u"unloadEventStart", 1001, true});
    t.add(PropertyDescriptor{u"unloadEventEnd", 1002, true});
    t.add(PropertyDescriptor{u"redirectStart", 1003, true});
    t.add(PropertyDescriptor{u"redirectEnd", 1004, true});
    t.add(PropertyDescriptor{u"fetchStart", 1005, true});
    t.add(PropertyDescriptor{u"domainLookupStart", 1006, true});
    t.add(PropertyDescriptor{u"domainLookupEnd", 1007, true});
    t.add(PropertyDescriptor{u"connectStart", 1008, true});
    t.add(PropertyDescriptor{u"connectEnd", 1009, true});
    t.add(PropertyDescriptor{u"requestStart", 1010, true});
    t.add(PropertyDescriptor{u"responseStart", 1011, true});
    t.add(PropertyDescriptor{u"responseEnd", 1012, true});
    t.add(PropertyDescriptor{u"domLoading", 1013, true});
    t.add(PropertyDescriptor{u"domInteractive", 1014, true});
    t.add(PropertyDescriptor{u"domContentLoadedEventStart", 1015, true});
    t.add(PropertyDescriptor{u"domContentLoadedEventEnd", 1016, true});
    t.add(PropertyDescriptor{u"domComplete", 1017, true});
    t.add(PropertyDescriptor{u"loadEventStart", 1018, true});
    t.add(PropertyDescriptor{u"loadEventEnd", 1019, true});
    t.add(PropertyDescriptor{u"msFirstPaint", 1020, true});
    t.add(PropertyDescriptor{u"toString", 1021, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_use_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"nearestViewportElement", 1002, true});
    t.add(PropertyDescriptor{u"farthestViewportElement", 1003, true});
    t.add(PropertyDescriptor{u"getBBox", 1004, true});
    t.add(PropertyDescriptor{u"getCTM", 1005, true});
    t.add(PropertyDescriptor{u"getScreenCTM", 1006, true});
    t.add(PropertyDescriptor{u"getTransformToElement", 1007, true});
    t.add(PropertyDescriptor{u"transform", 1008, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"href", 1026, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1051, true});
    t.add(PropertyDescriptor{u"y", 1053, true});
    t.add(PropertyDescriptor{u"width", 1055, true});
    t.add(PropertyDescriptor{u"height", 1057, true});
    t.add(PropertyDescriptor{u"instanceRoot", 1059, true});
    t.add(PropertyDescriptor{u"animatedInstanceRoot", 1060, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_ms_manipulation_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"view", 1026, true});
    t.add(PropertyDescriptor{u"detail", 1027, true});
    t.add(PropertyDescriptor{u"initUIEvent", 1028, true});
    t.add(PropertyDescriptor{u"lastState", 1526, true});
    t.add(PropertyDescriptor{u"currentState", 1527, true});
    t.add(PropertyDescriptor{u"initMSManipulationEvent", 1528, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_focus_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"view", 1026, true});
    t.add(PropertyDescriptor{u"detail", 1027, true});
    t.add(PropertyDescriptor{u"initUIEvent", 1028, true});
    t.add(PropertyDescriptor{u"relatedTarget", 1251, true});
    t.add(PropertyDescriptor{u"initFocusEvent", 1252, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_storage_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"key", 1351, true});
    t.add(PropertyDescriptor{u"oldValue", 1352, true});
    t.add(PropertyDescriptor{u"newValue", 1353, true});
    t.add(PropertyDescriptor{u"url", 1354, true});
    t.add(PropertyDescriptor{u"storageArea", 1355, true});
    t.add(PropertyDescriptor{u"initStorageEvent", 1356, true});
    return t;
  }();
  return table;
}

int get_related_node(const Event& event, Node** out) {
  // get_relatedNode (0x18108A130):
  //   if (!a2) return E_INVALIDARG;
  //   if (this[144]) return QI(IDispatch) on it; else *a2 = nullptr;
  //   return 0;
  if (out == nullptr) return static_cast<int>(0x80070057u);
  *out = event.related_node;
  return 0;
}

const PropertyDescriptorTable& dom_mutation_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"relatedNode", 1226, true});
    t.add(PropertyDescriptor{u"prevValue", 1227, true});
    t.add(PropertyDescriptor{u"newValue", 1228, true});
    t.add(PropertyDescriptor{u"attrName", 1229, true});
    t.add(PropertyDescriptor{u"attrChange", 1230, true});
    t.add(PropertyDescriptor{u"initMutationEvent", 1231, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_composition_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"view", 1026, true});
    t.add(PropertyDescriptor{u"detail", 1027, true});
    t.add(PropertyDescriptor{u"initUIEvent", 1028, true});
    t.add(PropertyDescriptor{u"data", 1176, true});
    t.add(PropertyDescriptor{u"initCompositionEvent", 1177, true});
    t.add(PropertyDescriptor{u"locale", 1178, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& dom_text_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"view", 1026, true});
    t.add(PropertyDescriptor{u"detail", 1027, true});
    t.add(PropertyDescriptor{u"initUIEvent", 1028, true});
    t.add(PropertyDescriptor{u"data", 1126, true});
    t.add(PropertyDescriptor{u"inputMethod", 1127, true});
    t.add(PropertyDescriptor{u"initTextEvent", 1128, true});
    t.add(PropertyDescriptor{u"locale", 1129, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_zoom_event_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"bubbles", 1001, true});
    t.add(PropertyDescriptor{u"cancelable", 1002, true});
    t.add(PropertyDescriptor{u"currentTarget", 1003, true});
    t.add(PropertyDescriptor{u"defaultPrevented", 1004, true});
    t.add(PropertyDescriptor{u"eventPhase", 1005, true});
    t.add(PropertyDescriptor{u"target", 1006, true});
    t.add(PropertyDescriptor{u"timeStamp", 1007, true});
    t.add(PropertyDescriptor{u"type", 1008, true});
    t.add(PropertyDescriptor{u"initEvent", 1009, true});
    t.add(PropertyDescriptor{u"preventDefault", 1010, true});
    t.add(PropertyDescriptor{u"stopPropagation", 1011, true});
    t.add(PropertyDescriptor{u"stopImmediatePropagation", 1012, true});
    t.add(PropertyDescriptor{u"isTrusted", 1013, true});
    t.add(PropertyDescriptor{u"cancelBubble", 1014, true});
    t.add(PropertyDescriptor{u"srcElement", 1015, true});
    t.add(PropertyDescriptor{u"view", 1026, true});
    t.add(PropertyDescriptor{u"detail", 1027, true});
    t.add(PropertyDescriptor{u"initUIEvent", 1028, true});
    t.add(PropertyDescriptor{u"zoomRectScreen", 1276, true});
    t.add(PropertyDescriptor{u"previousScale", 1277, true});
    t.add(PropertyDescriptor{u"previousTranslate", 1278, true});
    t.add(PropertyDescriptor{u"newScale", 1279, true});
    t.add(PropertyDescriptor{u"newTranslate", 1280, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_pattern_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"viewBox", 1021, true});
    t.add(PropertyDescriptor{u"preserveAspectRatio", 1023, true});
    t.add(PropertyDescriptor{u"href", 1026, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"patternUnits", 1050, true});
    t.add(PropertyDescriptor{u"patternContentUnits", 1052, true});
    t.add(PropertyDescriptor{u"patternTransform", 1054, true});
    t.add(PropertyDescriptor{u"x", 1056, true});
    t.add(PropertyDescriptor{u"y", 1058, true});
    t.add(PropertyDescriptor{u"width", 1060, true});
    t.add(PropertyDescriptor{u"height", 1062, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_image_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"nearestViewportElement", 1002, true});
    t.add(PropertyDescriptor{u"farthestViewportElement", 1003, true});
    t.add(PropertyDescriptor{u"getBBox", 1004, true});
    t.add(PropertyDescriptor{u"getCTM", 1005, true});
    t.add(PropertyDescriptor{u"getScreenCTM", 1006, true});
    t.add(PropertyDescriptor{u"getTransformToElement", 1007, true});
    t.add(PropertyDescriptor{u"transform", 1008, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"viewBox", 1021, true});
    t.add(PropertyDescriptor{u"preserveAspectRatio", 1023, true});
    t.add(PropertyDescriptor{u"href", 1026, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1052, true});
    t.add(PropertyDescriptor{u"width", 1054, true});
    t.add(PropertyDescriptor{u"height", 1056, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_text_content_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"lengthAdjust", 1050, true});
    t.add(PropertyDescriptor{u"textLength", 1052, true});
    t.add(PropertyDescriptor{u"getNumberOfChars", 1054, true});
    t.add(PropertyDescriptor{u"getComputedTextLength", 1055, true});
    t.add(PropertyDescriptor{u"getSubStringLength", 1056, true});
    t.add(PropertyDescriptor{u"getStartPositionOfChar", 1057, true});
    t.add(PropertyDescriptor{u"getEndPositionOfChar", 1058, true});
    t.add(PropertyDescriptor{u"getExtentOfChar", 1059, true});
    t.add(PropertyDescriptor{u"getRotationOfChar", 1060, true});
    t.add(PropertyDescriptor{u"getCharNumAtPosition", 1061, true});
    t.add(PropertyDescriptor{u"selectSubString", 1062, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_fe_convolve_matrix_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1050, true});
    t.add(PropertyDescriptor{u"y", 1051, true});
    t.add(PropertyDescriptor{u"width", 1052, true});
    t.add(PropertyDescriptor{u"height", 1053, true});
    t.add(PropertyDescriptor{u"result", 1054, true});
    t.add(PropertyDescriptor{u"in", 1055, true});
    t.add(PropertyDescriptor{u"order", 1056, true});
    t.add(PropertyDescriptor{u"orderX_Property", 1057, true});
    t.add(PropertyDescriptor{u"orderY_Property", 1058, true});
    t.add(PropertyDescriptor{u"kernelMatrix", 1059, true});
    t.add(PropertyDescriptor{u"divisor", 1061, true});
    t.add(PropertyDescriptor{u"bias", 1062, true});
    t.add(PropertyDescriptor{u"targetX", 1063, true});
    t.add(PropertyDescriptor{u"targetY", 1064, true});
    t.add(PropertyDescriptor{u"edgeMode", 1065, true});
    t.add(PropertyDescriptor{u"kernelUnitLength", 1066, true});
    t.add(PropertyDescriptor{u"kernelUnitLengthX_Property", 1067, true});
    t.add(PropertyDescriptor{u"kernelUnitLengthY_Property", 1068, true});
    t.add(PropertyDescriptor{u"preserveAlpha", 1069, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_line_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"nearestViewportElement", 1002, true});
    t.add(PropertyDescriptor{u"farthestViewportElement", 1003, true});
    t.add(PropertyDescriptor{u"getBBox", 1004, true});
    t.add(PropertyDescriptor{u"getCTM", 1005, true});
    t.add(PropertyDescriptor{u"getScreenCTM", 1006, true});
    t.add(PropertyDescriptor{u"getTransformToElement", 1007, true});
    t.add(PropertyDescriptor{u"transform", 1008, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x1", 1051, true});
    t.add(PropertyDescriptor{u"y1", 1053, true});
    t.add(PropertyDescriptor{u"x2", 1055, true});
    t.add(PropertyDescriptor{u"y2", 1057, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_rect_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"nearestViewportElement", 1002, true});
    t.add(PropertyDescriptor{u"farthestViewportElement", 1003, true});
    t.add(PropertyDescriptor{u"getBBox", 1004, true});
    t.add(PropertyDescriptor{u"getCTM", 1005, true});
    t.add(PropertyDescriptor{u"getScreenCTM", 1006, true});
    t.add(PropertyDescriptor{u"getTransformToElement", 1007, true});
    t.add(PropertyDescriptor{u"transform", 1008, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1051, true});
    t.add(PropertyDescriptor{u"y", 1053, true});
    t.add(PropertyDescriptor{u"width", 1055, true});
    t.add(PropertyDescriptor{u"height", 1057, true});
    t.add(PropertyDescriptor{u"rx", 1059, true});
    t.add(PropertyDescriptor{u"ry", 1061, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_text_path_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"href", 1026, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"lengthAdjust", 1050, true});
    t.add(PropertyDescriptor{u"textLength", 1052, true});
    t.add(PropertyDescriptor{u"getNumberOfChars", 1054, true});
    t.add(PropertyDescriptor{u"getComputedTextLength", 1055, true});
    t.add(PropertyDescriptor{u"getSubStringLength", 1056, true});
    t.add(PropertyDescriptor{u"getStartPositionOfChar", 1057, true});
    t.add(PropertyDescriptor{u"getEndPositionOfChar", 1058, true});
    t.add(PropertyDescriptor{u"getExtentOfChar", 1059, true});
    t.add(PropertyDescriptor{u"getRotationOfChar", 1060, true});
    t.add(PropertyDescriptor{u"getCharNumAtPosition", 1061, true});
    t.add(PropertyDescriptor{u"selectSubString", 1062, true});
    t.add(PropertyDescriptor{u"startOffset", 1070, true});
    t.add(PropertyDescriptor{u"method", 1072, true});
    t.add(PropertyDescriptor{u"spacing", 1074, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_tspan_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"lengthAdjust", 1050, true});
    t.add(PropertyDescriptor{u"textLength", 1052, true});
    t.add(PropertyDescriptor{u"getNumberOfChars", 1054, true});
    t.add(PropertyDescriptor{u"getComputedTextLength", 1055, true});
    t.add(PropertyDescriptor{u"getSubStringLength", 1056, true});
    t.add(PropertyDescriptor{u"getStartPositionOfChar", 1057, true});
    t.add(PropertyDescriptor{u"getEndPositionOfChar", 1058, true});
    t.add(PropertyDescriptor{u"getExtentOfChar", 1059, true});
    t.add(PropertyDescriptor{u"getRotationOfChar", 1060, true});
    t.add(PropertyDescriptor{u"getCharNumAtPosition", 1061, true});
    t.add(PropertyDescriptor{u"selectSubString", 1062, true});
    t.add(PropertyDescriptor{u"x", 1070, true});
    t.add(PropertyDescriptor{u"y", 1072, true});
    t.add(PropertyDescriptor{u"dx", 1074, true});
    t.add(PropertyDescriptor{u"dy", 1076, true});
    t.add(PropertyDescriptor{u"rotate", 1078, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_text_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"nearestViewportElement", 1002, true});
    t.add(PropertyDescriptor{u"farthestViewportElement", 1003, true});
    t.add(PropertyDescriptor{u"getBBox", 1004, true});
    t.add(PropertyDescriptor{u"getCTM", 1005, true});
    t.add(PropertyDescriptor{u"getScreenCTM", 1006, true});
    t.add(PropertyDescriptor{u"getTransformToElement", 1007, true});
    t.add(PropertyDescriptor{u"transform", 1008, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"lengthAdjust", 1050, true});
    t.add(PropertyDescriptor{u"textLength", 1052, true});
    t.add(PropertyDescriptor{u"getNumberOfChars", 1054, true});
    t.add(PropertyDescriptor{u"getComputedTextLength", 1055, true});
    t.add(PropertyDescriptor{u"getSubStringLength", 1056, true});
    t.add(PropertyDescriptor{u"getStartPositionOfChar", 1057, true});
    t.add(PropertyDescriptor{u"getEndPositionOfChar", 1058, true});
    t.add(PropertyDescriptor{u"getExtentOfChar", 1059, true});
    t.add(PropertyDescriptor{u"getRotationOfChar", 1060, true});
    t.add(PropertyDescriptor{u"getCharNumAtPosition", 1061, true});
    t.add(PropertyDescriptor{u"selectSubString", 1062, true});
    t.add(PropertyDescriptor{u"x", 1070, true});
    t.add(PropertyDescriptor{u"y", 1072, true});
    t.add(PropertyDescriptor{u"dx", 1074, true});
    t.add(PropertyDescriptor{u"dy", 1076, true});
    t.add(PropertyDescriptor{u"rotate", 1078, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_path_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"nearestViewportElement", 1002, true});
    t.add(PropertyDescriptor{u"farthestViewportElement", 1003, true});
    t.add(PropertyDescriptor{u"getBBox", 1004, true});
    t.add(PropertyDescriptor{u"getCTM", 1005, true});
    t.add(PropertyDescriptor{u"getScreenCTM", 1006, true});
    t.add(PropertyDescriptor{u"getTransformToElement", 1007, true});
    t.add(PropertyDescriptor{u"transform", 1008, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"d", 1051, true});
    t.add(PropertyDescriptor{u"pathSegList", 1052, true});
    t.add(PropertyDescriptor{u"pathLength", 1053, true});
    t.add(PropertyDescriptor{u"createSVGPathSegClosePath", 1054, true});
    t.add(PropertyDescriptor{u"createSVGPathSegMovetoAbs", 1055, true});
    t.add(PropertyDescriptor{u"createSVGPathSegMovetoRel", 1056, true});
    t.add(PropertyDescriptor{u"createSVGPathSegLinetoAbs", 1057, true});
    t.add(PropertyDescriptor{u"createSVGPathSegLinetoRel", 1058, true});
    t.add(PropertyDescriptor{u"createSVGPathSegCurvetoCubicAbs", 1059, true});
    t.add(PropertyDescriptor{u"createSVGPathSegCurvetoCubicRel", 1060, true});
    t.add(PropertyDescriptor{u"createSVGPathSegCurvetoQuadraticAbs", 1061, true});
    t.add(PropertyDescriptor{u"createSVGPathSegCurvetoQuadraticRel", 1062, true});
    t.add(PropertyDescriptor{u"createSVGPathSegArcAbs", 1063, true});
    t.add(PropertyDescriptor{u"createSVGPathSegArcRel", 1064, true});
    t.add(PropertyDescriptor{u"createSVGPathSegLinetoHorizontalAbs", 1065, true});
    t.add(PropertyDescriptor{u"createSVGPathSegLinetoHorizontalRel", 1066, true});
    t.add(PropertyDescriptor{u"createSVGPathSegLinetoVerticalAbs", 1067, true});
    t.add(PropertyDescriptor{u"createSVGPathSegLinetoVerticalRel", 1068, true});
    t.add(PropertyDescriptor{u"createSVGPathSegCurvetoCubicSmoothAbs", 1069, true});
    t.add(PropertyDescriptor{u"createSVGPathSegCurvetoCubicSmoothRel", 1070, true});
    t.add(PropertyDescriptor{u"createSVGPathSegCurvetoQuadraticSmoothAbs", 1071, true});
    t.add(PropertyDescriptor{u"createSVGPathSegCurvetoQuadraticSmoothRel", 1072, true});
    t.add(PropertyDescriptor{u"getTotalLength", 1073, true});
    t.add(PropertyDescriptor{u"getPointAtLength", 1074, true});
    t.add(PropertyDescriptor{u"getPathSegAtLength", 1075, true});
    t.add(PropertyDescriptor{u"normalizedPathSegList", 1076, true});
    t.add(PropertyDescriptor{u"animatedPathSegList", 1077, true});
    t.add(PropertyDescriptor{u"animatedNormalizedPathSegList", 1078, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& svg_svg_element_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"className", 1001, true});
    t.add(PropertyDescriptor{u"nearestViewportElement", 1002, true});
    t.add(PropertyDescriptor{u"farthestViewportElement", 1003, true});
    t.add(PropertyDescriptor{u"getBBox", 1004, true});
    t.add(PropertyDescriptor{u"getCTM", 1005, true});
    t.add(PropertyDescriptor{u"getScreenCTM", 1006, true});
    t.add(PropertyDescriptor{u"getTransformToElement", 1007, true});
    t.add(PropertyDescriptor{u"requiredFeatures", 1010, true});
    t.add(PropertyDescriptor{u"requiredExtensions", 1012, true});
    t.add(PropertyDescriptor{u"systemLanguage", 1014, true});
    t.add(PropertyDescriptor{u"hasExtension", 1016, true});
    t.add(PropertyDescriptor{u"xmllang", 1017, true});
    t.add(PropertyDescriptor{u"xmlspace", 1018, true});
    t.add(PropertyDescriptor{u"externalResourcesRequired", 1019, true});
    t.add(PropertyDescriptor{u"viewBox", 1021, true});
    t.add(PropertyDescriptor{u"preserveAspectRatio", 1023, true});
    t.add(PropertyDescriptor{u"zoomAndPan", 1025, true});
    t.add(PropertyDescriptor{u"base", 1032, true});
    t.add(PropertyDescriptor{u"xmlbase", 1032, true});
    t.add(PropertyDescriptor{u"ownerSVGElement", 1033, true});
    t.add(PropertyDescriptor{u"viewportElement", 1034, true});
    t.add(PropertyDescriptor{u"focusable", 1035, true});
    t.add(PropertyDescriptor{u"x", 1051, true});
    t.add(PropertyDescriptor{u"y", 1053, true});
    t.add(PropertyDescriptor{u"width", 1055, true});
    t.add(PropertyDescriptor{u"height", 1057, true});
    t.add(PropertyDescriptor{u"contentScriptType", 1059, true});
    t.add(PropertyDescriptor{u"contentStyleType", 1060, true});
    t.add(PropertyDescriptor{u"viewport", 1061, true});
    t.add(PropertyDescriptor{u"pixelUnitToMillimeterX", 1062, true});
    t.add(PropertyDescriptor{u"pixelUnitToMillimeterY", 1063, true});
    t.add(PropertyDescriptor{u"screenPixelToMillimeterX", 1064, true});
    t.add(PropertyDescriptor{u"screenPixelToMillimeterY", 1065, true});
    t.add(PropertyDescriptor{u"useCurrentView", 1066, true});
    t.add(PropertyDescriptor{u"currentView", 1067, true});
    t.add(PropertyDescriptor{u"currentScale", 1068, true});
    t.add(PropertyDescriptor{u"currentTranslate", 1069, true});
    t.add(PropertyDescriptor{u"suspendRedraw", 1070, true});
    t.add(PropertyDescriptor{u"unsuspendRedraw", 1071, true});
    t.add(PropertyDescriptor{u"unsuspendRedrawAll", 1072, true});
    t.add(PropertyDescriptor{u"forceRedraw", 1073, true});
    t.add(PropertyDescriptor{u"pauseAnimations", 1074, true});
    t.add(PropertyDescriptor{u"unpauseAnimations", 1075, true});
    t.add(PropertyDescriptor{u"animationsPaused", 1076, true});
    t.add(PropertyDescriptor{u"getCurrentTime", 1077, true});
    t.add(PropertyDescriptor{u"setCurrentTime", 1078, true});
    t.add(PropertyDescriptor{u"getIntersectionList", 1079, true});
    t.add(PropertyDescriptor{u"getEnclosureList", 1080, true});
    t.add(PropertyDescriptor{u"checkIntersection", 1081, true});
    t.add(PropertyDescriptor{u"checkEnclosure", 1082, true});
    t.add(PropertyDescriptor{u"deselectAll", 1083, true});
    t.add(PropertyDescriptor{u"createSVGNumber", 1084, true});
    t.add(PropertyDescriptor{u"createSVGLength", 1085, true});
    t.add(PropertyDescriptor{u"createSVGAngle", 1086, true});
    t.add(PropertyDescriptor{u"createSVGPoint", 1087, true});
    t.add(PropertyDescriptor{u"createSVGMatrix", 1088, true});
    t.add(PropertyDescriptor{u"createSVGRect", 1089, true});
    t.add(PropertyDescriptor{u"createSVGTransform", 1090, true});
    t.add(PropertyDescriptor{u"createSVGTransformFromMatrix", 1091, true});
    t.add(PropertyDescriptor{u"getElementById", 1092, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& html_document_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"Script", 1001, true});
    t.add(PropertyDescriptor{u"all", 1003, true});
    t.add(PropertyDescriptor{u"body", 1004, true});
    t.add(PropertyDescriptor{u"activeElement", 1005, true});
    t.add(PropertyDescriptor{u"anchors", 1007, true});
    t.add(PropertyDescriptor{u"applets", 1008, true});
    t.add(PropertyDescriptor{u"links", 1009, true});
    t.add(PropertyDescriptor{u"forms", 1010, true});
    t.add(PropertyDescriptor{u"images", 1011, true});
    t.add(PropertyDescriptor{u"title", 1012, true});
    t.add(PropertyDescriptor{u"scripts", 1013, true});
    t.add(PropertyDescriptor{u"designMode", 1014, true});
    t.add(PropertyDescriptor{u"embeds", 1015, true});
    t.add(PropertyDescriptor{u"selection", 1017, true});
    t.add(PropertyDescriptor{u"readyState", 1018, true});
    t.add(PropertyDescriptor{u"frames", 1019, true});
    t.add(PropertyDescriptor{u"plugins", 1021, true});
    t.add(PropertyDescriptor{u"alinkColor", 1022, true});
    t.add(PropertyDescriptor{u"vlinkColor", 1023, true});
    t.add(PropertyDescriptor{u"linkColor", 1024, true});
    t.add(PropertyDescriptor{u"URL", 1025, true});
    t.add(PropertyDescriptor{u"location", 1026, true});
    t.add(PropertyDescriptor{u"referrer", 1027, true});
    t.add(PropertyDescriptor{u"lastModified", 1028, true});
    t.add(PropertyDescriptor{u"domain", 1029, true});
    t.add(PropertyDescriptor{u"cookie", 1030, true});
    t.add(PropertyDescriptor{u"expando", 1031, true});
    t.add(PropertyDescriptor{u"charset", 1032, true});
    t.add(PropertyDescriptor{u"defaultCharset", 1033, true});
    t.add(PropertyDescriptor{u"parentWindow", 1034, true});
    t.add(PropertyDescriptor{u"mimeType", 1041, true});
    t.add(PropertyDescriptor{u"fileSize", 1042, true});
    t.add(PropertyDescriptor{u"fileCreatedDate", 1043, true});
    t.add(PropertyDescriptor{u"fileModifiedDate", 1044, true});
    t.add(PropertyDescriptor{u"fileUpdatedDate", 1045, true});
    t.add(PropertyDescriptor{u"security", 1046, true});
    t.add(PropertyDescriptor{u"protocol", 1047, true});
    t.add(PropertyDescriptor{u"nameProp", 1048, true});
    t.add(PropertyDescriptor{u"write", 1054, true});
    t.add(PropertyDescriptor{u"writeln", 1055, true});
    t.add(PropertyDescriptor{u"open", 1056, true});
    t.add(PropertyDescriptor{u"close", 1057, true});
    t.add(PropertyDescriptor{u"clear", 1058, true});
    t.add(PropertyDescriptor{u"queryCommandSupported", 1059, true});
    t.add(PropertyDescriptor{u"queryCommandEnabled", 1060, true});
    t.add(PropertyDescriptor{u"queryCommandState", 1061, true});
    t.add(PropertyDescriptor{u"queryCommandIndeterm", 1062, true});
    t.add(PropertyDescriptor{u"queryCommandText", 1063, true});
    t.add(PropertyDescriptor{u"queryCommandValue", 1064, true});
    t.add(PropertyDescriptor{u"execCommand", 1065, true});
    t.add(PropertyDescriptor{u"execCommandShowHelp", 1066, true});
    t.add(PropertyDescriptor{u"createElement", 1067, true});
    t.add(PropertyDescriptor{u"elementFromPoint", 1068, true});
    t.add(PropertyDescriptor{u"styleSheets", 1069, true});
    t.add(PropertyDescriptor{u"toString", 1070, true});
    t.add(PropertyDescriptor{u"createStyleSheet", 1071, true});
    t.add(PropertyDescriptor{u"releaseCapture", 1072, true});
    t.add(PropertyDescriptor{u"recalc", 1073, true});
    t.add(PropertyDescriptor{u"createTextNode", 1074, true});
    t.add(PropertyDescriptor{u"documentElement", 1075, true});
    t.add(PropertyDescriptor{u"createDocumentFragment", 1076, true});
    t.add(PropertyDescriptor{u"uniqueID", 1077, true});
    t.add(PropertyDescriptor{u"parentDocument", 1078, true});
    t.add(PropertyDescriptor{u"enableDownload", 1079, true});
    t.add(PropertyDescriptor{u"baseUrl", 1080, true});
    t.add(PropertyDescriptor{u"inheritStyleSheets", 1082, true});
    t.add(PropertyDescriptor{u"getElementsByName", 1086, true});
    t.add(PropertyDescriptor{u"getElementsByTagName", 1087, true});
    t.add(PropertyDescriptor{u"getElementById", 1088, true});
    t.add(PropertyDescriptor{u"focus", 1089, true});
    t.add(PropertyDescriptor{u"hasFocus", 1090, true});
    t.add(PropertyDescriptor{u"namespaces", 1091, true});
    t.add(PropertyDescriptor{u"createDocumentFromUrl", 1092, true});
    t.add(PropertyDescriptor{u"media", 1093, true});
    t.add(PropertyDescriptor{u"createEventObject", 1094, true});
    t.add(PropertyDescriptor{u"fireEvent", 1095, true});
    t.add(PropertyDescriptor{u"createRenderStyle", 1096, true});
    t.add(PropertyDescriptor{u"URLUnencoded", 1097, true});
    t.add(PropertyDescriptor{u"doctype", 1098, true});
    t.add(PropertyDescriptor{u"implementation", 1099, true});
    t.add(PropertyDescriptor{u"createAttribute", 1100, true});
    t.add(PropertyDescriptor{u"createComment", 1101, true});
    t.add(PropertyDescriptor{u"compatMode", 1102, true});
    t.add(PropertyDescriptor{u"compatible", 1103, true});
    t.add(PropertyDescriptor{u"documentMode", 1104, true});
    t.add(PropertyDescriptor{u"updateSettings", 1109, true});
    t.add(PropertyDescriptor{u"msCapsLockWarningOff", 1141, true});
    return t;
  }();
  return table;
}

const PropertyDescriptorTable& html_table_property_table() {
  static const PropertyDescriptorTable table = [] {
    PropertyDescriptorTable t;
    t.add(PropertyDescriptor{u"cols", 1001, true});
    t.add(PropertyDescriptor{u"border", 1002, true});
    t.add(PropertyDescriptor{u"rules", 1003, true});
    t.add(PropertyDescriptor{u"frame", 1004, true});
    t.add(PropertyDescriptor{u"cellSpacing", 1005, true});
    t.add(PropertyDescriptor{u"cellPadding", 1006, true});
    t.add(PropertyDescriptor{u"dataPageSize", 1017, true});
    t.add(PropertyDescriptor{u"summary", 1039, true});
      t.add(PropertyDescriptor{u"refresh", 1015, true});
    t.add(PropertyDescriptor{u"rows", 1016, true});
    t.add(PropertyDescriptor{u"nextPage", 1018, true});
    t.add(PropertyDescriptor{u"previousPage", 1019, true});
    t.add(PropertyDescriptor{u"tHead", 1020, true});
    t.add(PropertyDescriptor{u"tFoot", 1021, true});
    t.add(PropertyDescriptor{u"tBodies", 1024, true});
    t.add(PropertyDescriptor{u"caption", 1025, true});
    t.add(PropertyDescriptor{u"createTHead", 1026, true});
    t.add(PropertyDescriptor{u"deleteTHead", 1027, true});
    t.add(PropertyDescriptor{u"createTFoot", 1028, true});
    t.add(PropertyDescriptor{u"deleteTFoot", 1029, true});
    t.add(PropertyDescriptor{u"createCaption", 1030, true});
    t.add(PropertyDescriptor{u"deleteCaption", 1031, true});
    t.add(PropertyDescriptor{u"insertRow", 1032, true});
    t.add(PropertyDescriptor{u"deleteRow", 1033, true});
    t.add(PropertyDescriptor{u"firstPage", 1035, true});
    t.add(PropertyDescriptor{u"lastPage", 1036, true});
    t.add(PropertyDescriptor{u"cells", 1037, true});
    t.add(PropertyDescriptor{u"moveRow", 1038, true});
  return t;
  }();
  return table;
}

DomPropertyLookup resolve_dom_property(
    u16string_view node_name, bool case_sensitive_attributes,
    bool is_xhtml_element, bool has_namespace_argument,
    const PropertyDescriptorTable& table, int* next_expando_dispid) {
  DomPropertyLookup result;
  const bool has_prefix = node_name.find(u':') != u16string_view::npos;
  const u16string local = property_lookup_name(node_name);
  const PropertyDescriptor* descriptor = table.find(local, false);
  if (descriptor != nullptr && case_sensitive_attributes && is_xhtml_element) {
    // The DLL requires the original name to be all lowercase before it keeps
    // the descriptor found by the case-folded lookup.
    for (char16_t c : node_name) {
      if (c >= u'A' && c <= u'Z') {
        descriptor = nullptr;
        break;
      }
    }
  }
  result.expando = descriptor == nullptr;
  result.dispid = descriptor != nullptr
                      ? descriptor->dispid
                      : (*next_expando_dispid)++;
  // A prefix or an explicit namespace argument discards the descriptor, but
  // the DISPID already taken from it is kept.
  if (has_prefix || has_namespace_argument) descriptor = nullptr;
  result.descriptor = descriptor;
  return result;
}

void Node::set_attr_mutation_collection(bool enabled) {
  Node* root = this;
  while (root->parent() != nullptr) root = root->parent();
  root->collect_attr_mutations_ = enabled;
  // Undelivered events are dropped when the last listener goes away, matching
  // a synchronous dispatch that would no longer reach anyone.
  if (!enabled) {
    root->attr_mutation_dispatch_ = nullptr;
    root->attr_mutations_.clear();
  }
}

void Node::set_attr_mutation_dispatch(AttrMutationDispatch dispatch) {
  Node* root = this;
  while (root->parent() != nullptr) root = root->parent();
  root->attr_mutation_dispatch_ = std::move(dispatch);
}

void Node::record_attr_mutation(const DomAttrMutation& mutation) {
  Node* root = this;
  while (root->parent() != nullptr) root = root->parent();
  if (!root->collect_attr_mutations_) return;
  // Prefer synchronous delivery; a dispatcher that declines (because script
  // is executing) leaves the mutation for the next binding boundary.
  if (root->attr_mutation_dispatch_ &&
      root->attr_mutation_dispatch_(mutation))
    return;
  // A page that registers a listener but never calls back into the bindings
  // would otherwise queue without bound.
  if (root->attr_mutations_.size() >= 1024) return;
  root->attr_mutations_.push_back(mutation);
}

std::vector<DomAttrMutation> Node::take_attr_mutations() {
  Node* root = this;
  while (root->parent() != nullptr) root = root->parent();
  std::vector<DomAttrMutation> out = std::move(root->attr_mutations_);
  root->attr_mutations_.clear();
  return out;
}

// ---- Events ----------------------------------------------------------------

Node::EventListenerId Node::add_event_listener(u16string_view type,
                                               EventListener listener,
                                               bool capture) {
  EventListenerEntry entry;
  entry.type.assign(type.begin(), type.end());
  entry.capture = capture;
  entry.id = next_event_listener_id_++;
  entry.listener = std::move(listener);
  event_listeners_.push_back(std::move(entry));
  return event_listeners_.back().id;
}

bool Node::remove_event_listener(u16string_view type, EventListenerId id) {
  for (auto it = event_listeners_.begin(); it != event_listeners_.end(); ++it) {
    if (it->id == id && it->type == type) {
      event_listeners_.erase(it);
      return true;
    }
  }
  return false;
}

bool Node::has_event_listener(u16string_view type) const {
  for (const EventListenerEntry& entry : event_listeners_) {
    if (entry.type == type) return true;
  }
  return false;
}

void Node::invoke_event_listeners(Event& event, bool capture) {
  event.current_target = this;
  // The listener list is cloned: listeners added or removed by a callback
  // affect the next dispatch, not this one.
  const std::vector<EventListenerEntry> snapshot = event_listeners_;
  for (const EventListenerEntry& entry : snapshot) {
    if (entry.type != event.type || entry.capture != capture) continue;
    entry.listener(event);
    if (event.immediate_stopped) break;
  }
}

bool Node::dispatch_event(Event& event) {
  event.target = this;
  std::vector<Node*> path;
  for (Node* node = this; node != nullptr; node = node->parent_) {
    path.push_back(node);
  }
  std::reverse(path.begin(), path.end());  // root first

  event.phase = EventPhase::Capturing;
  for (std::size_t i = 0; i + 1 < path.size(); ++i) {
    if (event.propagation_stopped) break;
    path[i]->invoke_event_listeners(event, true);
  }
  if (!event.propagation_stopped) {
    event.phase = EventPhase::AtTarget;
    invoke_event_listeners(event, true);
    // stopPropagation() does not skip the remaining listeners on the target.
    if (!event.immediate_stopped) invoke_event_listeners(event, false);
  }
  if (event.bubbles) {
    event.phase = EventPhase::Bubbling;
    for (std::size_t i = path.size() - 1; i > 0; --i) {
      if (event.propagation_stopped) break;
      path[i - 1]->invoke_event_listeners(event, false);
    }
  }
  event.phase = EventPhase::None;
  event.current_target = nullptr;
  return !event.default_prevented;
}

// ---- Mutation observers ----------------------------------------------------

MutationObserver::MutationObserver(Callback callback)
    : callback_(std::move(callback)) {
  live_observers().push_back(this);
}

MutationObserver::~MutationObserver() {
  auto& observers = live_observers();
  observers.erase(std::remove(observers.begin(), observers.end(), this),
                  observers.end());
}

void MutationObserver::observe(Node* target, const MutationObserverInit& init) {
  if (target == nullptr) return;
  for (Registration& reg : registrations_) {
    if (reg.target == target) {
      reg.init = init;
      return;
    }
  }
  Registration reg;
  reg.target = target;
  reg.init = init;
  registrations_.push_back(std::move(reg));
}

void MutationObserver::disconnect() {
  registrations_.clear();
  records_.clear();
}

std::vector<MutationRecord> MutationObserver::take_records() {
  std::vector<MutationRecord> out = std::move(records_);
  records_.clear();
  registrations_.erase(
      std::remove_if(registrations_.begin(), registrations_.end(),
                     [](const Registration& reg) { return reg.transient; }),
      registrations_.end());
  return out;
}

void MutationObserver::deliver() {
  if (records_.empty()) return;
  std::vector<MutationRecord> records = take_records();
  if (callback_) callback_(*this, records);
}

void MutationObserver::add_transient_registration(
    Node* node, const MutationObserverInit& init) {
  if (node == nullptr) return;
  for (const Registration& reg : registrations_) {
    if (reg.target == node) return;
  }
  // A removed subtree keeps notifying attributes/characterData changes until
  // the records are delivered.
  Registration reg;
  reg.target = node;
  reg.transient = true;
  reg.init.subtree = true;
  reg.init.attributes = true;
  reg.init.character_data = true;
  reg.init.attribute_old_value = init.attribute_old_value;
  reg.init.character_data_old_value = init.character_data_old_value;
  registrations_.push_back(std::move(reg));
}

bool queue_mutation_record(Node* target, MutationRecord record) {
  bool queued = false;
  for (MutationObserver* observer : live_observers()) {
    const MutationObserverInit* init = nullptr;
    for (const MutationObserver::Registration& reg :
         observer->registrations_) {
      if (reg.target == target ||
          (reg.init.subtree && is_ancestor_of(reg.target, target))) {
        init = &reg.init;
        break;
      }
    }
    if (init == nullptr) continue;
    bool matches = false;
    if (record.type == u"attributes") {
      matches = init->attributes;
      if (matches && !init->attribute_filter.empty()) {
        matches = std::find(init->attribute_filter.begin(),
                            init->attribute_filter.end(),
                            record.attribute_name) !=
                  init->attribute_filter.end();
      }
    } else if (record.type == u"childList") {
      matches = init->child_list;
    } else if (record.type == u"characterData") {
      matches = init->character_data;
    }
    if (!matches) continue;

    MutationRecord copy = record;
    const bool want_old_value =
        (record.type == u"attributes" && init->attribute_old_value) ||
        (record.type == u"characterData" && init->character_data_old_value);
    if (!want_old_value) {
      copy.has_old_value = false;
      copy.old_value.clear();
    }
    if (record.type == u"childList") {
      for (Node* removed : record.removed_nodes) {
        observer->add_transient_registration(removed, *init);
      }
    }
    observer->records_.push_back(std::move(copy));
    queued = true;
  }
  return queued;
}

void deliver_mutation_records() {
  // Copy: a callback may create or destroy observers.
  std::vector<MutationObserver*> observers = live_observers();
  for (MutationObserver* observer : observers) {
    observer->deliver();
  }
  parked_removed_nodes().clear();
}

void forget_mutation_node(Node* node) {
  for (MutationObserver* observer : live_observers()) {
    auto& regs = observer->registrations_;
    regs.erase(std::remove_if(regs.begin(), regs.end(),
                              [node](const MutationObserver::Registration& reg) {
                                return reg.target == node;
                              }),
               regs.end());
  }
}

bool is_empty(const ImgCtxCookieView& cookie) {
  // IsEmpty (0x18042A8E0):
  //   v1 = *this;
  //   if ((unsigned char)v1) return (unsigned char)v1 != 1;
  //   return v1 < 0x100;
  const unsigned int v1 = cookie.field_0;
  const unsigned char low = static_cast<unsigned char>(v1);
  if (low != 0) return low != 1;
  return v1 < 0x100u;
}

unsigned int get_sandbox_flags(unsigned int flags_1012,
                               unsigned char byte_1004,
                               unsigned int* out) {
  // GetSandboxFlags (0x1804947A8):
  //   v = this[+1012];
  //   *a2 = (v & 0x100) != 0;
  //   if (v & 0x100) {
  //     r = 1 | (4 * ((this[+1004] & 1) == 0));
  //     *a2 = ((v >> 7) & 0x68) | r |
  //           (((v & 0x200) | ((v & 0x800 | ((v >> 3) & 0x20000)) >> 5)) >> 5);
  //     return r;
  //   }
  //   return <undefined>;
  const bool gated = (flags_1012 & 0x100u) != 0;
  *out = gated ? 1u : 0u;
  if (!gated) return 0;
  const unsigned int r = 1u | (4u * ((byte_1004 & 1u) == 0 ? 1u : 0u));
  *out = ((flags_1012 >> 7) & 0x68u) | r |
         (((flags_1012 & 0x200u) |
           ((flags_1012 & 0x800u | ((flags_1012 >> 3) & 0x20000u)) >> 5)) >>
          5);
  return r;
}

int compare_content_position(int field_0_a, unsigned char flag_a,
                             int field_0_b, unsigned char flag_b,
                             int position_compare) {
  // Compare (0x18048E1BC), from the assembly:
  //   r = CPCompatibleCompare(&this->pos, &a2->pos);
  //   if (r) return r;
  //   if (this->flag != a2->flag)
  //     return this->flag ? -1 : 1;
  //   return this->field_0 - a2->field_0;
  if (position_compare != 0) return position_compare;
  if (flag_a != flag_b) return flag_a != 0 ? -1 : 1;
  return field_0_a - field_0_b;
}

int is_positioned_api(bool positioned, int* out) {
  // IsPositioned (0x180B989E0):
  //   if (a2) { *a2 = IsPositioned(this); return 0; }
  //   return 0x80070057;
  if (out == nullptr) return static_cast<int>(0x80070057u);
  *out = positioned ? 1 : 0;
  return 0;
}

namespace {

// The shared ANode redirect: a non-markup node with a +48 link uses +40.
const ElementNodeView& redirected(const ElementNodeView& node) {
  if ((node.flags84 & 0x4000001u) != 0x4000001u && node.field48 != nullptr) {
    return *node.field40;
  }
  return node;
}

}  // namespace

bool is_in_markup(const ElementNodeView& node) {
  // IsInMarkup (0x18045E170):
  //   if ((this[84] & 0x4000001) != 0x4000001 && this[+48]) this = this[+40];
  //   return (this[84] & 4) != 0;
  return (redirected(node).flags84 & 4u) != 0;
}

const void* markup(const ElementNodeView& node) {
  // Markup (0x18045E200):
  //   if ((this[84] & 0x4000001) != 0x4000001 && this[+48]) this = this[+40];
  //   if (this[84] & 4) return this[+40]; return 0;
  const ElementNodeView& n = redirected(node);
  if ((n.flags84 & 4u) == 0) return nullptr;
  return reinterpret_cast<const void*>(n.field40);
}

const ElementNodeView& element(const ElementNodeView& node) {
  // Element (0x18045E1A0):
  //   if (this[84] & 2) return this;
  //   VerifyIsGeneratedNodeOrFailFast(this);
  //   if ((this[+0xD8] & 0x4078) == 0) return this;
  //   return this[+0x148];
  if ((node.flags84 & 2u) != 0) return node;
  if ((node.field_216 & 0x4078u) == 0) return node;
  return *node.field_328;
}

const ElementNodeView& root_node(const ElementNodeView& node) {
  // RootNode (0x180355820):
  //   if ((this[84] & 0x4000001) == 0x4000001 || this[+48] == 0) return this;
  //   return this[+40];
  if ((node.flags84 & 0x4000001u) == 0x4000001u || node.field48 == nullptr) {
    return node;
  }
  return *node.field40;
}

const ElementNodeView* subordinate_master(const ElementNodeView& node) {
  // SubordinateMaster (0x1803D6C60):
  //   if (this[84] & 0x4000000) return this[+48];
  //   return 0;
  if ((node.flags84 & 0x4000000u) != 0) return node.field48;
  return nullptr;
}

int subordinate_depth(const ElementNodeView& node) {
  // SubordinateDepth (0x18027ACB4), verified from the assembly:
  //   edx = 0; rax = node;
  //   do { ++edx; rax = RootNode(rax); rax = SubordinateMaster(rax); }
  //   while (rax);
  //   return edx;
  const ElementNodeView* current = &node;
  int depth = 0;
  do {
    ++depth;
    current = subordinate_master(root_node(*current));
  } while (current != nullptr);
  return depth;
}

const ElementNodeView* subordinate_ancestor(const ElementNodeView& node,
                                            int count) {
  // SubordinateAncestor (0x180289114), verified from the assembly:
  //   while (count > 0) { node = SubordinateMaster(RootNode(node)); --count; }
  //   return node;
  const ElementNodeView* current = &node;
  while (count > 0) {
    current = subordinate_master(root_node(*current));
    if (current == nullptr) return nullptr;
    --count;
  }
  return current;
}

bool are_in_same_tree(const ElementNodeView& a, const ElementNodeView& b) {
  // AreInSameTree (0x18048D36C), from the assembly:
  //   r8 = a; if (Parent(a)) r8 = a[+40];
  //   rdx = b; if (Parent(b)) rdx = b[+40];
  //   return r8 == rdx;
  const ElementNodeView* ra = parent(a) != nullptr ? a.field40 : &a;
  const ElementNodeView* rb = parent(b) != nullptr ? b.field40 : &b;
  return ra == rb;
}

int compare_in_same_tree(ElementNodeView* a, ElementNodeView* b) {
  // CompareInSameTree (0x18048D590):
  //   if (a1 == a2) return 0;
  //   v6 = (a1 pattern) ? 0 : a1[+48]; v7 = (a2 pattern) ? 0 : a2[+48];
  //   if (v6 == v7) { v5 = a1; v4 = a2; }
  //   else {
  //     depth1 = do { ++depth1; if (pattern(v9)) break; v9 = v9[+48]; } while (v9);
  //     depth2 = do { ++depth2; if (pattern(a2)) break; a2 = a2[+48]; } while (a2);
  //     if (depth2 < depth1) walk v11 up (depth1 - depth2); else walk v12 up;
  //     while (v11 != v12) { v5 = v11; v4 = v12; v11 = next(v11); v12 = next(v12); }
  //     if (v11 == a1) return 3; if (v11 == a2_original) return 4;
  //   }
  //   v14 = v5[+80];
  //   if (v14 == 0 || v4[+80] == 0) {
  //     for (child = Parent(v5)[+0x90], i = 0x7FFFFFFF; child;
  //          child = child[+0x40], i += 256) child[+80] = i;
  //     v14 = v5[+80];
  //   }
  //   return 2 - (v14 < v4[+80]);
  ElementNodeView* const a_original = a;
  ElementNodeView* const b_original = b;
  if (a == b) return 0;
  const ElementNodeView* v5 = nullptr;
  const ElementNodeView* v4 = nullptr;
  const auto next = [](const ElementNodeView* node) -> const ElementNodeView* {
    return (node->flags84 & 0x4000001u) == 0x4000001u ? nullptr
                                                      : node->field48;
  };
  const ElementNodeView* v6 = next(a);
  const ElementNodeView* v7 = next(b);
  if (v6 == v7) {
    v5 = a;
    v4 = b;
  } else {
    int depth1 = 0;
    const ElementNodeView* v9 = a;
    do {
      ++depth1;
      if ((v9->flags84 & 0x4000001u) == 0x4000001u) break;
      v9 = v9->field48;
    } while (v9 != nullptr);
    int depth2 = 0;
    do {
      ++depth2;
      if ((b->flags84 & 0x4000001u) == 0x4000001u) break;
      b = const_cast<ElementNodeView*>(b->field48);
    } while (b != nullptr);
    const ElementNodeView* v11 = a;
    const ElementNodeView* v12 = b_original;
    if (depth2 < depth1) {
      int steps = depth1 - depth2;
      depth1 = depth2;
      do {
        v11 = next(v11);
        --steps;
      } while (steps != 0);
    }
    if (depth2 > depth1) {
      int steps = depth2 - depth1;
      do {
        v12 = next(v12);
        --steps;
      } while (steps != 0);
    }
    while (v11 != v12) {
      v5 = v11;
      v4 = v12;
      v11 = next(v11);
      v12 = next(v12);
    }
    if (v11 == a_original) return 3;
    if (v11 == b_original) return 4;
  }
  int v14 = static_cast<int>(v5->field_80);
  if (v14 == 0 || v4->field_80 == 0) {
    const ElementNodeView* const p5 = parent(*v5);
    const ElementNodeView* child = p5 != nullptr ? p5->field144 : nullptr;
    if (child != nullptr) {
      unsigned int index = 0x7FFFFFFFu;  // the DLL adds as dwords
      do {
        const_cast<ElementNodeView*>(child)->field_80 = index;
        index += 256u;
        child = child->field64;
      } while (child != nullptr);
      v14 = static_cast<int>(v5->field_80);
    }
  }
  // The DLL compares the two dwords as unsigned (cmp + sbb).
  return 2 - (static_cast<unsigned int>(v14) < v4->field_80 ? 1 : 0);
}

bool is_before_character(const TextPositionView& position) {
  // IsBeforeCharacter (0x18048C2D0):
  //   v = this[+8]; if (v < 0) return false; return v < this[+12];
  const int offset = position.offset;
  if (offset < 0) return false;
  return offset < position.end;
}

bool is_before_text_node_edge(const TextPositionView& position) {
  // IsBeforeTextNodeEdge (0x18048C2A8):
  //   if (IsBeforeCharacter(this)) return 0;
  //   if (this->node[84] & 1) return 0;
  //   return 1;
  if (is_before_character(position)) return false;
  if ((position.node->flags84 & 1u) != 0) return false;
  return true;
}

void move_to_node(
    TextPositionView* position, const ElementNodeView* node, int adjacency,
    const std::function<bool(const ElementNodeView&)>& apply_filter,
    const std::function<void(TextPositionView*)>& move_to_next_position) {
  // MoveToNode (0x1803A1E80):
  //   if (!(a2[84] & 2))
  //     for (i = Parent(a2); i; i = Parent(i))
  //       if (!ApplyFilter(i, 0)) break;
  //   this->node = a2;
  //   v6 = 0;
  //   if (a2[84] & 1) a2 = null;
  //   if (a2)
  //     v6 = ((a2[84] & 0x2000002) == 0x2000000) ? a2[+156] : *a2[+104];
  //   this->end = v6;
  //   this->offset = (u8)(a3 - 1) > 1 ? v6 : -1;
  //   if (a3 == 8 || a3 == 2) MoveToNextPosition(this, false);
  const ElementNodeView* v5 = node;
  if ((node->flags84 & 2u) == 0) {
    for (const ElementNodeView* i = parent(*node); i != nullptr;
         i = parent(*i)) {
      if (!apply_filter(*i)) break;
    }
  }
  position->node = v5;
  int v6 = 0;
  if ((v5->flags84 & 1u) != 0) v5 = nullptr;
  if (v5 != nullptr) {
    if ((v5->flags84 & 0x2000002u) == 0x2000000u) {
      v6 = static_cast<int>(v5->field_156);
    } else {
      v6 = v5->field_104 != nullptr ? static_cast<int>(*v5->field_104) : 0;
    }
  }
  position->end = v6;
  position->offset =
      static_cast<unsigned char>(adjacency - 1) > 1u ? v6 : -1;
  if (adjacency == 8 || adjacency == 2) move_to_next_position(position);
}

void move_to_next_position(
    TextPositionView* position, bool cross_document,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_lookaside_6,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_parent_cross_document,
    const std::function<void(TextPositionView*, const ElementNodeView*, int)>&
        move_to_node_fn) {
  // MoveToNextPosition (0x1803A1D60):
  //   v2 = this->offset;
  //   if (0 <= v2 && v2 < this->end) { this->offset = v2 + 1; return; }
  //   if (v2 == -1) { ... } else if (v2 == this->end) { ... } else { Null; }
  const int v2 = position->offset;
  if (v2 >= 0 && v2 < position->end) {
    position->offset = v2 + 1;
    return;
  }
  if (v2 == -1) {
    const ElementNodeView* node = position->node;
    if (node == nullptr) {
      *position = TextPositionView{};
      return;
    }
    const std::uint32_t flags = node->flags84;
    if ((flags & 1u) != 0) {
      const ElementNodeView* child =
          (cross_document && (flags & 0x1000000u) != 0)
              ? get_lookaside_6(*node)
              : node->field144;
      if (child != nullptr) {
        move_to_node_fn(position, child, 1);
      } else {
        position->offset = position->end;
      }
    } else {
      position->offset = 0;
    }
    return;
  }
  if (v2 == position->end) {
    const ElementNodeView* node = position->node;
    if (node == nullptr) {
      *position = TextPositionView{};
      return;
    }
    if (node->field64 != nullptr) {
      move_to_node_fn(position, node->field64, 1);
      return;
    }
    const ElementNodeView* next_parent = nullptr;
    if (cross_document) {
      next_parent = get_parent_cross_document(*node);
    } else if ((node->flags84 & 0x4000001u) == 0x4000001u) {
      next_parent = nullptr;
    } else {
      next_parent = node->field48;
    }
    if (v2 <= 0 && (node->flags84 & 1u) != 0 &&
        (node->tag_dword120 & 0xFFFF0000u) == 0x5D0000u) {
      if (next_parent == nullptr) {
        position->offset = 1;
        return;
      }
    } else if (next_parent == nullptr) {
      *position = TextPositionView{};
      return;
    }
    move_to_node_fn(position, next_parent, 4);
    return;
  }
  *position = TextPositionView{};
}

void move_to_next_position(
    TextPositionView* position,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_lookaside_6,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_parent_cross_document,
    const std::function<void(TextPositionView*, const ElementNodeView*, int)>&
        move_to_node_fn) {
  // 0x18079820C: forwards to MoveToNextPosition(this, false).
  move_to_next_position(position, false, get_lookaside_6,
                        get_parent_cross_document, move_to_node_fn);
}

int text_length(const ElementNodeView& node) {
  // TextLength (0x18038E690):
  //   if ((flags84 & 0x2000002) == 0x2000000) return field_156;
  //   return *field_104;
  if ((node.flags84 & 0x2000002u) == 0x2000000u) {
    return static_cast<int>(node.field_156);
  }
  return node.field_104 != nullptr ? static_cast<int>(*node.field_104) : 0;
}

bool is_before_element_edge(const TextPositionView& position) {
  // IsBeforeElementEdge (0x18048BC98):
  //   if (offset > 0) return false;
  //   return (node->flags84 & 1) != 0;
  if (position.offset > 0) return false;
  return position.node != nullptr && (position.node->flags84 & 1u) != 0;
}

bool is_before_element_end(const TextPositionView& position) {
  // IsBeforeElementEnd (0x18039EBC0):
  //   return offset <= 0 && (node->flags84 & 1) && offset == end;
  const int offset = position.offset;
  if (offset > 0) return false;
  if (position.node == nullptr || (position.node->flags84 & 1u) == 0) {
    return false;
  }
  return offset == position.end;
}

bool is_before_element_begin(const TextPositionView& position) {
  // IsBeforeElementBegin (0x18011CB74):
  //   return offset == -1 && IsBeforeElementEdge(this);
  return position.offset == -1 && is_before_element_edge(position);
}

bool is_after_character(const TextPositionView& position) {
  // IsAfterCharacter (0x18011EE8C):
  //   if (offset <= 0) return false;
  //   if (offset > end) return false;
  //   return (node->flags84 & 1) == 0;
  const int offset = position.offset;
  if (offset <= 0) return false;
  if (offset > position.end) return false;
  return position.node == nullptr || (position.node->flags84 & 1u) == 0;
}

void move_to_text_node(
    TextPositionView* position, const ElementNodeView* node, int offset,
    const std::function<void(const ElementNodeView&)>&
        get_non_generated_element_or_ancestor) {
  // MoveToTextNode (0x18008681C):
  //   GetNonGeneratedElementOrAncestor(a2);  // result unused
  //   this->node = a2;
  //   this->offset = a3;
  //   this->end = TextLength(a2);
  get_non_generated_element_or_ancestor(*node);
  position->node = node;
  position->offset = offset;
  position->end = text_length(*node);
}

const ElementNodeView* get_node_before(
    const TextPositionView& position,
    const std::function<void(TextPositionView*, bool)>&
        move_to_previous_position,
    const std::function<const ElementNodeView*(const TextPositionView&)>&
        get_node_after) {
  // GetNodeBefore (0x180086864):
  //   v2 = *this; MoveToPreviousPosition(&v2, false);
  //   if (v2.node) return GetNodeAfter(&v2);
  //   return null;
  TextPositionView copy = position;
  move_to_previous_position(&copy, false);
  if (copy.node != nullptr) return get_node_after(copy);
  return nullptr;
}

bool is_after_character_with_continuation(
    const TextPositionView& position,
    const std::function<void(TextPositionView*, bool)>&
        move_to_previous_position,
    const std::function<bool(const TextPositionView&)>&
        is_before_character_with_continuation) {
  // IsAfterCharacterWithContinuation (0x18011EE4C):
  //   if (!IsAfterCharacter(this)) return false;
  //   v3 = *this; MoveToPreviousPosition(&v3, false);
  //   return IsBeforeCharacterWithContinuation(&v3);
  if (!is_after_character(position)) return false;
  TextPositionView copy = position;
  move_to_previous_position(&copy, false);
  return is_before_character_with_continuation(copy);
}

bool is_before_root_element_end(
    const TextPositionView& position,
    const std::function<const ElementNodeView*(const TextPositionView&)>&
        get_node_after) {
  // IsBeforeRootElementEnd (0x180121890):
  //   if (!IsBeforeElementEnd(this)) return false;
  //   return (GetNodeAfter(this)->tag_dword120 & 0xFFFF0000) == 0x5D0000;
  if (!is_before_element_end(position)) return false;
  const ElementNodeView* after = get_node_after(position);
  if (after == nullptr) return false;
  return (after->tag_dword120 & 0xFFFF0000u) == 6094848u;
}

const ElementNodeView* get_node_after(const TextPositionView& position) {
  // GetNodeAfter (0x18048BFB0):
  //   if ((offset >= 0 && offset < end) || offset > end) return null;
  //   return node;
  const int offset = position.offset;
  if ((offset >= 0 && offset < position.end) || offset > position.end) {
    return nullptr;
  }
  return position.node;
}

void move_to_previous_position(
    TextPositionView* position, bool cross_document,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_previous_sibling,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_lookaside_6,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_parent_cross_document,
    const std::function<void(TextPositionView*, const ElementNodeView*, int)>&
        move_to_node_fn) {
  // MoveToPreviousPosition (0x18039DF50):
  //   if (0 <= offset && offset < end) { --offset; return; }
  //   if (offset == end) {
  //     if (!(node->flags84 & 1)) { offset = end - 1; return; }
  //     prev = cross_document && (flags84 & 0x1000000)
  //              ? GetLookasidePtr(node, 6)
  //              : node->field144 ? node->field144->field56 : null;
  //     if (prev) MoveToNode(this, prev, 4); else offset = -1;
  //     return;
  //   }
  //   if (offset == -1) {
  //     prev = GetPreviousSibling(node);
  //     if (prev) { MoveToNode(this, prev, 4); return; }
  //     parent = cross_document ? GetParentCrossDocument(node) : ANode::Parent(node);
  //     if (parent) { MoveToNode(this, parent, 1); return; }
  //     *this = Null;  // all-zero 16 bytes (BSS static)
  //     return;
  //   }
  //   offset = 0;
  const int offset = position->offset;
  if (offset >= 0 && offset < position->end) {
    position->offset = offset - 1;
    return;
  }
  if (offset == position->end) {
    const ElementNodeView* node = position->node;
    if ((node->flags84 & 1u) == 0) {
      position->offset = position->end - 1;
      return;
    }
    const ElementNodeView* prev = nullptr;
    if (cross_document && (node->flags84 & 0x1000000u) != 0) {
      prev = get_lookaside_6(*node);
    } else if (node->field144 != nullptr) {
      prev = node->field144->field56;
    }
    if (prev != nullptr) {
      move_to_node_fn(position, prev, 4);
    } else {
      position->offset = -1;
    }
    return;
  }
  if (offset == -1) {
    const ElementNodeView* node = position->node;
    const ElementNodeView* prev = get_previous_sibling(*node);
    if (prev != nullptr) {
      move_to_node_fn(position, prev, 4);
      return;
    }
    const ElementNodeView* parent_node =
        cross_document ? get_parent_cross_document(*node) : parent(*node);
    if (parent_node != nullptr) {
      move_to_node_fn(position, parent_node, 1);
      return;
    }
    *position = TextPositionView{};  // Tree::STextPosition::Null (zero BSS)
    return;
  }
  position->offset = 0;
}

void move_to_previous_position(
    TextPositionView* position,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_previous_sibling,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_lookaside_6,
    const std::function<const ElementNodeView*(const ElementNodeView&)>&
        get_parent_cross_document,
    const std::function<void(TextPositionView*, const ElementNodeView*, int)>&
        move_to_node_fn) {
  // 0x180B9D350 forwards with cross_document = false.
  move_to_previous_position(position, false, get_previous_sibling,
                            get_lookaside_6, get_parent_cross_document,
                            move_to_node_fn);
}

bool is_before_character_with_continuation(
    const TextPositionView& position,
    const std::function<void(const TextPositionView&, std::uint32_t*, int*)>&
        get_unicode_character_after,
    const std::function<void(TextPositionView*)>& move_to_next_position_plain,
    const std::function<bool(std::uint32_t)>& is_combining_mark,
    const std::function<bool(std::uint32_t)>& is_variation_selector,
    const std::function<std::uint16_t(const TextPositionView&)>&
        get_character_after,
    const std::function<bool(std::uint16_t)>& is_white_space) {
  // IsBeforeCharacterWithContinuation (0x18011D030):
  //   if (!IsBeforeCharacter(this)) return false;
  //   count = 0; GetUnicodeCharacterAfter(this, &ch, &count);
  //   if (count > 1) return true;
  //   copy = *this; MoveToNextPosition(&copy, false);
  //   if (!IsBeforeCharacter(&copy)) return false;
  //   GetUnicodeCharacterAfter(&copy, &ch2, &count);
  //   if (ch == 13 && ch2 == 10) return true;
  //   combining = ch2 <= 0xFFFF && s_fCombiningMark[CharClassFromChar(ch2)];
  //   if (combining || IsVariationSelector(ch2) ||
  //       ch2 - 0x20D0 <= 0x2F || ch2 - 0x200C <= 1)
  //     return !IsWhiteSpace(GetCharacterAfter(this));
  //   return false;
  if (!is_before_character(position)) return false;
  std::uint32_t ch = 0;
  int count = 0;
  get_unicode_character_after(position, &ch, &count);
  if (count > 1) return true;
  TextPositionView copy = position;
  move_to_next_position_plain(&copy);
  if (!is_before_character(copy)) return false;
  std::uint32_t ch2 = 0;
  get_unicode_character_after(copy, &ch2, &count);
  if (ch == 13 && ch2 == 10) return true;
  const bool combining = ch2 <= 0xFFFFu && is_combining_mark(ch2);
  if (combining || is_variation_selector(ch2) ||
      (ch2 - 0x20D0u) <= 0x2Fu || (ch2 - 0x200Cu) <= 1u) {
    const std::uint16_t after = get_character_after(position);
    return !is_white_space(after);
  }
  return false;
}

}  // namespace edgehtml
