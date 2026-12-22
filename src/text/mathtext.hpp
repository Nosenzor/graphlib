#pragma once
// Internal: the mathtext subset (docs/DESIGN.md §10, PARITY D19) — a TeX-lite
// typesetter over the embedded DejaVu faces, porting the layout constants and
// algorithms of matplotlib._mathtext (SHRINK_FACTOR 0.7, FontConstantsBase,
// subsuper/_genfrac/sqrt). Coordinates px, y-up, origin at baseline-left.
#include <string>
#include <string_view>
#include <vector>

#include "graphlib/path.hpp"

namespace graphlib::detail {

/// Ink box of a typeset math run.
struct MathBox {
    Path path;           // glyph outlines + rules
    double width = 0.0;  // px
    double height = 0.0; // px above the baseline
    double depth = 0.0;  // px below the baseline
};

/// True if the line is mathtext: an even, nonzero number of unescaped '$'
/// (matplotlib.cbook.is_math_text). Otherwise every '$' is literal.
bool contains_math(std::string_view utf8);

/// A piece of a line: plain text (with "\$" already unescaped — never parse it
/// again) or the content between two '$'s.
struct TextRun {
    std::string text;
    bool math = false;
};
/// Split a contains_math() line; ValueError on an unmatched '$'.
std::vector<TextRun> split_math_runs(std::string_view line);
/// Any line: split_math_runs() for mathtext, else a single plain run.
std::vector<TextRun> split_runs(std::string_view line);
/// Non-math text as drawn: "\$" -> "$" (mpl Text._preprocess_math).
std::string unescape_dollars(std::string_view text);

/// Typeset the inner content of a "$...$" run at the given em size.
/// `bold` is the weight of the surrounding text, which only \mathdefault picks
/// up. Throws graphlib::ValueError naming any unsupported command.
MathBox layout_math(std::string_view inner, double em_px, bool bold = false);

} // namespace graphlib::detail
