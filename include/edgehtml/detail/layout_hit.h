// SPDX-License-Identifier: MIT
#pragma once

#include "edgehtml/layout.h"

namespace edgehtml::detail {

inline bool contains(const Rect& box, float x, float y) {
  return x >= box.x && x < box.right() && y >= box.y && y < box.bottom();
}

// Input coordinates are in document space. Visit painted children and text
// fragments in reverse paint order; no native pointer crosses the IPC boundary.
inline const Node* hit_node(const LayoutBox& box, float x, float y) {
  const bool visible = box.style.visibility != Visibility::Hidden;
  const bool inside = contains(box.border_box, x, y);
  if (box.style.overflow == Overflow::Visible || inside || box.type == BoxType::Inline) {
    for (auto it = box.children.rbegin(); it != box.children.rend(); ++it) {
      if (!(*it)->painted_in_line) if (auto* n = hit_node(**it, x, y)) return n;
    }
    if (visible) for (auto line = box.lines.rbegin(); line != box.lines.rend(); ++line) {
      for (auto f = line->fragments.rbegin(); f != line->fragments.rend(); ++f) {
        if (f->box) {
          if (auto* n = hit_node(*f->box, x, y)) return n;
        } else if (f->node && (!f->style || f->style->visibility != Visibility::Hidden) &&
                   contains({f->x, f->y, f->width, f->height}, x, y)) {
          return f->node;
        }
      }
    }
  }
  return visible && inside ? box.node : nullptr;
}

inline const Node* hit_element(const LayoutBox& box, float x, float y) {
  const Node* element = hit_node(box, x, y);
  while (element && !element->is_element()) element = element->parent();
  return element;
}

}  // namespace edgehtml::detail
