// SPDX-License-Identifier: MIT
//
// Portable reconstruction of the EdgeHTML HTML5 tree constructor
// (CHtml5TreeConstructor) on top of the reconstructed CHtml5Tokenizer.
// Implements the HTML5 insertion modes, stack of open elements, active
// formatting elements with the adoption agency algorithm, foster parenting,
// implicit html/head/body insertion, and parser-driven tokenizer state
// switching for RCDATA/RAWTEXT/ScriptData/PLAINTEXT elements.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "edgehtml/dom.h"
#include "edgehtml/html_tokenizer.h"
#include "edgehtml/types.h"

namespace edgehtml {

struct HtmlParseOptions {
  bool scripting_enabled = true;
};

class HtmlParser {
 public:
  HtmlParser();
  ~HtmlParser();
  HtmlParser(HtmlParser&&) noexcept;
  HtmlParser& operator=(HtmlParser&&) noexcept;

  // Parses a full HTML document and returns the Document node. The parser
  // always produces a document with html/head/body elements.
  std::unique_ptr<Node> parse(u16string_view input,
                              const HtmlParseOptions& options = {});

  const std::vector<TokenizerParseError>& tokenizer_errors() const;
  const std::vector<u16string>& tree_errors() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// Convenience wrapper.
std::unique_ptr<Node> parse_html(u16string_view input,
                                 const HtmlParseOptions& options = {});

}  // namespace edgehtml
