// SPDX-License-Identifier: MIT
#include "edgehtml/form.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "edgehtml/net.h"

namespace edgehtml {
namespace {

bool ascii_space(char16_t c) {
  return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' || c == u'\f';
}

char16_t lower_u16(char16_t c) {
  return c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c + 32) : c;
}

u16string trim_lower_u16(u16string_view value) {
  std::size_t first = 0, last = value.size();
  while (first < last && ascii_space(value[first])) ++first;
  while (last > first && ascii_space(value[last - 1])) --last;
  u16string out;
  out.reserve(last - first);
  for (std::size_t i = first; i < last; ++i) out.push_back(lower_u16(value[i]));
  return out;
}

std::string trim_lower_ascii(std::string_view value) {
  std::size_t first = 0, last = value.size();
  auto space = [](unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
  };
  while (first < last && space(static_cast<unsigned char>(value[first]))) ++first;
  while (last > first && space(static_cast<unsigned char>(value[last - 1]))) --last;
  std::string out;
  out.reserve(last - first);
  for (std::size_t i = first; i < last; ++i) {
    unsigned char c = static_cast<unsigned char>(value[i]);
    if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c - 'A' + 'a');
    out.push_back(static_cast<char>(c));
  }
  return out;
}

u16string collapsed_text(const Node& node) {
  const u16string text = node.text_content();
  u16string out;
  bool pending_space = false;
  for (char16_t c : text) {
    if (ascii_space(c)) {
      if (!out.empty()) pending_space = true;
    } else {
      if (pending_space) out.push_back(u' ');
      pending_space = false;
      out.push_back(c);
    }
  }
  return out;
}

bool option_disabled(const Node& option, const Node& select) {
  if (option.has_attribute(u"disabled")) return true;
  for (const Node* p = option.parent(); p && p != &select; p = p->parent()) {
    if (p->is_element() && p->ns == Namespace::HTML && p->tag_name == u"optgroup" &&
        p->has_attribute(u"disabled")) return true;
  }
  return false;
}

u16string option_value(const Node& option) {
  if (const auto* value = option.get_attribute(u"value")) return *value;
  return collapsed_text(option);
}

bool inside_first_legend(const Node& control, const Node& fieldset) {
  const Node* legend = nullptr;
  for (const auto& child : fieldset.children()) {
    if (child->is_element() && child->ns == Namespace::HTML &&
        child->tag_name == u"legend") {
      legend = child.get();
      break;
    }
  }
  if (!legend) return false;
  for (const Node* p = &control; p && p != &fieldset; p = p->parent()) {
    if (p == legend) return true;
  }
  return false;
}

bool control_disabled(const Node& control) {
  if (control.has_attribute(u"disabled")) return true;
  for (const Node* p = control.parent(); p && !p->is_document(); p = p->parent()) {
    if (p->is_element() && p->ns == Namespace::HTML && p->tag_name == u"fieldset" &&
        p->has_attribute(u"disabled") && !inside_first_legend(control, *p)) return true;
  }
  return false;
}

u16string input_type(const Node& input) {
  const auto* type = input.get_attribute(u"type");
  u16string value = type ? trim_lower_u16(*type) : u16string{};
  return value.empty() ? u16string(u"text") : value;
}

bool is_member_form(const Node& form) {
  return form.is_element() && form.ns == Namespace::HTML && form.tag_name == u"form";
}

bool append_field(std::string& body, std::size_t& fields,
                  const u16string& name, const u16string& value,
                  std::string& error) {
  if (name.empty()) return true;
  if (++fields > kFormFieldMax) {
    error = "Too many form fields";
    return false;
  }
  if (name.size() > kFormValueMax || value.size() > kFormValueMax) {
    error = "Form field is too large";
    return false;
  }
  const std::string encoded_name = form_urlencode(name);
  const std::string encoded_value = form_urlencode(value);
  const std::size_t extra = (body.empty() ? 0u : 1u) + encoded_name.size() + 1u +
                            encoded_value.size();
  if (extra > kFormBodyMax || body.size() > kFormBodyMax - extra) {
    error = "Form data is too large";
    return false;
  }
  if (!body.empty()) body.push_back('&');
  body += encoded_name;
  body.push_back('=');
  body += encoded_value;
  return true;
}

bool append_number_field(std::string& body, std::size_t& fields,
                         const u16string& name, int number,
                         std::string& error) {
  const std::string text = std::to_string(number);
  return append_field(body, fields, name, utf8_to_utf16(text), error);
}

FormSubmission invalid(std::string error) {
  FormSubmission out;
  out.valid = false;
  out.error = std::move(error);
  return out;
}

bool is_urlencoded_char(unsigned char c) {
  return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
         (c >= 'a' && c <= 'z') || c == '*' || c == '-' || c == '.' ||
         c == '_' || c == '+' || c == '=' || c == '&';
}

}  // namespace

std::string form_urlencode(u16string_view text) {
  const std::string utf8 = utf16_to_utf8(text);
  constexpr char hex[] = "0123456789ABCDEF";
  std::string out;
  out.reserve(utf8.size());
  for (std::size_t i = 0; i < utf8.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(utf8[i]);
    if (c == '\r') {
      if (i + 1 < utf8.size() && utf8[i + 1] == '\n') ++i;
      out += "%0D%0A";
    } else if (c == '\n') {
      out += "%0D%0A";
    } else if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
               (c >= 'a' && c <= 'z') || c == '*' || c == '-' || c == '.' ||
               c == '_') {
      out.push_back(static_cast<char>(c));
    } else if (c == ' ') {
      out.push_back('+');
    } else {
      out.push_back('%');
      out.push_back(hex[c >> 4]);
      out.push_back(hex[c & 15]);
    }
  }
  return out;
}

Node* form_owner(const Node& control, const Node& document) {
  if (!control.is_element()) return nullptr;
  if (const auto* id = control.get_attribute(u"form")) {
    if (id->empty()) return nullptr;
    Node* candidate = document.get_element_by_id(*id);
    return candidate && is_member_form(*candidate) ? candidate : nullptr;
  }
  for (Node* p = control.parent(); p; p = p->parent()) {
    if (is_member_form(*p)) return p;
  }
  return nullptr;
}

bool is_submit_control(const Node& node) {
  if (!node.is_element() || node.ns != Namespace::HTML || control_disabled(node))
    return false;
  if (node.tag_name == u"input") {
    const u16string type = input_type(node);
    return type == u"submit" || type == u"image";
  }
  if (node.tag_name == u"button") {
    const auto* type = node.get_attribute(u"type");
    if (!type) return true;
    const u16string value = trim_lower_u16(*type);
    return value.empty() || value == u"submit";
  }
  return false;
}

Node* find_submit_control(const Node& document, const Node* target) {
  for (const Node* node = target; node && !node->is_document(); node = node->parent()) {
    if (is_submit_control(*node) && form_owner(*node, document) != nullptr)
      return const_cast<Node*>(node);
  }
  return nullptr;
}

std::u16string form_control_value(const Node& control) {
  if (!control.is_element()) return {};
  if (control.tag_name == u"textarea") return control.text_content();
  if (control.tag_name == u"option") return option_value(control);
  if (control.tag_name == u"select") {
    const bool multiple = control.has_attribute(u"multiple");
    u16string fallback;
    bool have_fallback = false;
    for (const Node* option : control.get_elements_by_tag_name(u"option")) {
      if (option_disabled(*option, control)) continue;
      if (option->has_attribute(u"selected")) return option_value(*option);
      if (!multiple && !have_fallback) {
        fallback = option_value(*option);
        have_fallback = true;
      }
    }
    return !multiple && have_fallback ? fallback : u16string{};
  }
  if (control.tag_name == u"input") {
    const u16string type = input_type(control);
    const auto* value = control.get_attribute(u"value");
    if (value) return *value;
    return type == u"checkbox" || type == u"radio" ? u16string(u"on") : u16string{};
  }
  if (const auto* value = control.get_attribute(u"value")) return *value;
  return {};
}

bool valid_form_urlencoded(std::string_view body) {
  if (body.size() > kFormBodyMax) return false;
  std::size_t fields = 1;
  auto hex = [](unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
  };
  for (std::size_t i = 0; i < body.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(body[i]);
    if (c == '%') {
      if (i + 2 >= body.size() || !hex(static_cast<unsigned char>(body[i + 1])) ||
          !hex(static_cast<unsigned char>(body[i + 2]))) return false;
      i += 2;
    } else if (c == '&') {
      if (++fields > kFormFieldMax) return false;
    } else if (!is_urlencoded_char(c)) {
      return false;
    }
  }
  return true;
}

FormSubmission build_form_submission(const Node& document, const Node& form,
                                     const Node* submitter,
                                     const std::string& document_url,
                                     int image_x, int image_y) {
  if (!is_member_form(form)) return invalid("Not an HTML form");
  if (submitter && (!is_submit_control(*submitter) ||
                    form_owner(*submitter, document) != &form))
    submitter = nullptr;

  std::string raw_method;
  if (submitter && submitter->get_attribute(u"formmethod"))
    raw_method = trim_lower_ascii(utf16_to_utf8(*submitter->get_attribute(u"formmethod")));
  else if (const auto* method = form.get_attribute(u"method"))
    raw_method = trim_lower_ascii(utf16_to_utf8(*method));
  std::string method = "GET";
  if (raw_method == "post") method = "POST";
  else if (raw_method == "dialog") return invalid("Dialog form submission is not supported");
  else if (!raw_method.empty() && raw_method != "get") method = "GET";

  std::string raw_enctype;
  if (submitter && submitter->get_attribute(u"formenctype"))
    raw_enctype = trim_lower_ascii(utf16_to_utf8(*submitter->get_attribute(u"formenctype")));
  else if (const auto* enctype = form.get_attribute(u"enctype"))
    raw_enctype = trim_lower_ascii(utf16_to_utf8(*enctype));
  if (raw_enctype == "multipart/form-data" || raw_enctype == "text/plain")
    return invalid("Unsupported form enctype");
  if (!raw_enctype.empty() && raw_enctype != "application/x-www-form-urlencoded")
    raw_enctype = "application/x-www-form-urlencoded";

  const u16string* action_attr = nullptr;
  if (submitter) {
    if (const auto* override_action = submitter->get_attribute(u"formaction"))
      action_attr = override_action;
  }
  if (!action_attr) action_attr = form.get_attribute(u"action");
  const std::string action =
      action_attr ? utf16_to_utf8(*action_attr) : std::string{};
  const std::string target = resolve_url(document_url, action);

  std::string body;
  std::size_t fields = 0;
  std::string error;
  bool ok = true;

  auto process = [&](const Node& node) -> bool {
    if (!node.is_element() || node.ns != Namespace::HTML) return true;
    if (node.tag_name != u"input" && node.tag_name != u"button" &&
        node.tag_name != u"select" && node.tag_name != u"textarea") return true;
    if (form_owner(node, document) != &form || control_disabled(node)) return true;

    if (node.tag_name == u"input") {
      const u16string type = input_type(node);
      if (type == u"submit" || type == u"image" || type == u"reset" ||
          type == u"button") {
        if (&node != submitter) return true;
        const u16string* name = node.get_attribute(u"name");
        if (type == u"image") {
          const u16string base = name ? *name : u16string{};
          if (base.empty()) {
            if (!append_number_field(body, fields, u"x", image_x, error) ||
                !append_number_field(body, fields, u"y", image_y, error)) return false;
          } else {
            if (!append_number_field(body, fields, base + u".x", image_x, error) ||
                !append_number_field(body, fields, base + u".y", image_y, error)) return false;
          }
          return true;
        }
        if (!name || name->empty()) return true;
        const auto* value = node.get_attribute(u"value");
        const u16string submitted =
            value ? *value : (type == u"submit" ? u16string(u"Submit Query") : u16string{});
        return append_field(body, fields, *name, submitted, error);
      }
      if (type == u"file") {
        if (node.get_attribute(u"name") && !node.get_attribute(u"name")->empty())
          return false;
        return true;
      }
      const u16string* name = node.get_attribute(u"name");
      if (!name || name->empty()) return true;
      if (type == u"checkbox" || type == u"radio") {
        if (!node.has_attribute(u"checked")) return true;
        const auto* value = node.get_attribute(u"value");
        return append_field(body, fields, *name,
                             value ? *value : u16string(u"on"), error);
      }
      const auto* value = node.get_attribute(u"value");
      return append_field(body, fields, *name, value ? *value : u16string{}, error);
    }

    if (node.tag_name == u"textarea") {
      const u16string* name = node.get_attribute(u"name");
      if (!name || name->empty()) return true;
      return append_field(body, fields, *name, node.text_content(), error);
    }

    if (node.tag_name == u"select") {
      const u16string* name = node.get_attribute(u"name");
      if (!name || name->empty()) return true;
      const bool multiple = node.has_attribute(u"multiple");
      const Node* first = nullptr;
      bool added = false;
      for (const Node* option : node.get_elements_by_tag_name(u"option")) {
        if (option_disabled(*option, node)) continue;
        if (!first) first = option;
        if (!option->has_attribute(u"selected")) continue;
        if (!append_field(body, fields, *name, option_value(*option), error))
          return false;
        added = true;
        if (!multiple) break;
      }
      if (!added) {
        if (!multiple && first &&
            !append_field(body, fields, *name, option_value(*first), error))
          return false;
      }
      return true;
    }

    // button: only a clicked submit button contributes an entry.
    if (&node != submitter || !is_submit_control(node)) return true;
    const u16string* name = node.get_attribute(u"name");
    if (!name || name->empty()) return true;
    const auto* value = node.get_attribute(u"value");
    return append_field(body, fields, *name, value ? *value : u16string{}, error);
  };

  std::function<bool(const Node&)> walk = [&](const Node& node) -> bool {
    if (node.is_element() && node.ns == Namespace::HTML && node.tag_name == u"template")
      return true;
    if (!process(node)) return false;
    for (const auto& child : node.children()) {
      if (!walk(*child)) return false;
    }
    return true;
  };

  // An empty body on a disabled file input returns false without an error.
  if (!walk(document)) {
    if (error.empty()) error = "File uploads are not supported";
    ok = false;
  }
  if (!ok) return invalid(error.empty() ? "Invalid form data" : error);

  FormSubmission out;
  out.method = method;
  out.content_type = "application/x-www-form-urlencoded";
  if (method == "GET") {
    std::string base = target;
    std::string fragment;
    const auto hash = base.find('#');
    if (hash != std::string::npos) {
      fragment = base.substr(hash);
      base.resize(hash);
    }
    const auto query = base.find('?');
    if (query != std::string::npos) base.resize(query);
    std::string final_url = base;
    if (!body.empty()) final_url += "?" + body;
    final_url += fragment;
    if (final_url.size() > kFormUrlMax) return invalid("Form URL is too large");
    out.url = std::move(final_url);
  } else {
    if (target.size() > kFormUrlMax) return invalid("Form URL is too large");
    out.url = target;
    out.body = std::move(body);
  }
  out.valid = true;
  return out;
}

bool validate_form_submission(const FormSubmission& submission,
                              const std::string& document_url,
                              std::string* error) {
  auto fail = [&](const std::string& message) {
    if (error) *error = message;
    return false;
  };
  if (!submission.valid)
    return fail(submission.error.empty() ? "Invalid form submission" : submission.error);
  if (submission.method != "GET" && submission.method != "POST")
    return fail("Unsupported form method");
  if (submission.content_type != "application/x-www-form-urlencoded")
    return fail("Unsupported form content type");
  if (submission.method == "GET" && !submission.body.empty())
    return fail("GET form submission cannot contain a request body");
  if (submission.method == "POST" && !valid_form_urlencoded(submission.body))
    return fail("Invalid URL-encoded form body");
  if (submission.url.empty() || submission.url.size() > kFormUrlMax)
    return fail("Invalid or oversized form URL");
  for (unsigned char c : submission.url) {
    if (c <= 0x20 || c == 0x7f || c == '\\')
      return fail("Invalid character in form URL");
  }
  const ParsedUrl target = parse_url(submission.url);
  const ParsedUrl base = parse_url(document_url);
  if (!target.valid || !target.has_authority || !target.userinfo.empty())
    return fail("Invalid form target URL");
  if (base.scheme == "http" || base.scheme == "https") {
    if ((target.scheme != "http" && target.scheme != "https") || target.host.empty())
      return fail("Form target must use HTTP(S)");
    const std::string origin = http_origin_key(document_url);
    if (origin.empty() || http_origin_key(submission.url) != origin)
      return fail("Cross-origin form submission is not allowed");
  } else if (base.scheme == "file") {
    if (submission.method != "GET")
      return fail("POST form submission from a local file is not allowed");
    if (base.host != "" && base.host != "localhost")
      return fail("Local form document must use a local file URL");
    if (target.scheme != "file" || !target.userinfo.empty() ||
        (!target.host.empty() && target.host != "localhost") ||
        target.path != base.path)
      return fail("Local form submission must stay on the same file");
  } else {
    return fail("Unsupported form document URL");
  }
  if (error) error->clear();
  return true;
}

}  // namespace edgehtml
