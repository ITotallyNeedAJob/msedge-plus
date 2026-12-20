// SPDX-License-Identifier: MIT
//
// Portable HTML form submission support: form-owner lookup, submitter
// selection, application/x-www-form-urlencoded encoding, and bounded
// fail-closed validation for same-origin GET/POST navigation.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "edgehtml/dom.h"

namespace edgehtml {

constexpr std::size_t kFormBodyMax = 128u * 1024u;
constexpr std::size_t kFormUrlMax = 8192;
constexpr std::size_t kFormActionMax = 16;
constexpr std::size_t kFormFieldMax = 256;
constexpr std::size_t kFormValueMax = 64u * 1024u;

struct FormSubmission {
  bool valid = false;
  std::string method = "GET";  // "GET" or "POST"
  std::string url;             // final GET URL, or POST action URL
  std::string body;            // URL-encoded POST body; empty for GET
  std::string content_type = "application/x-www-form-urlencoded";
  std::string error;
};

// Encodes one name or value using the WHATWG URL-encoded serializer
// (UTF-8, space -> '+', newline -> %0D%0A, '*' '-' '.' '_' unescaped).
std::string form_urlencode(std::u16string_view text);

// Returns the nearest ancestor-or-self that is an enabled submit button
// associated with a form, or nullptr. The document is used to resolve
// <button form=id>/<input form=id> ownership.
Node* find_submit_control(const Node& document, const Node* target);

// Resolves a control's form owner, honoring an explicit form=id attribute.
Node* form_owner(const Node& control, const Node& document);

// True when node is a submit/ image input or a submit button (default button
// type is submit) and is not disabled.
bool is_submit_control(const Node& node);

// Current control value used by JS .value and form serialization.
std::u16string form_control_value(const Node& control);

// Serializes a form's successful controls in document order. The submitter
// contributes its name/value (or image coordinates) when non-null.
FormSubmission build_form_submission(const Node& document, const Node& form,
                                     const Node* submitter,
                                     const std::string& document_url,
                                     int image_x = 0, int image_y = 0);

// Validates a submission produced locally or received from an untrusted
// isolated helper before any HTTP request is issued. Rejects credentials,
// non-HTTP(S) targets, cross-origin targets, unsupported methods/content
// types, malformed URL-encoded bodies and oversize fields.
// CFormElement::DoSubmit (0x1801AB474) validates the form's controls before
// submitting, unless the form has novalidate or the submitter has
// formnovalidate. Returns false when the submission must be canceled.
bool form_validation_passes(const Node& document, const Node& form,
                            const Node* submitter);

bool validate_form_submission(const FormSubmission& submission,
                              const std::string& document_url,
                              std::string* error = nullptr);

bool valid_form_urlencoded(std::string_view body);

// Checks a Content-Type header value against its bounded form body:
// application/x-www-form-urlencoded (strict), text/plain (bounded), or
// multipart/form-data with a valid boundary and delimiter structure.
bool valid_form_content_type(std::string_view content_type,
                             std::string_view body);

}  // namespace edgehtml
