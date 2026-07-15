#pragma once

// Declarative data for the hierarchical (four-direction) text-entry
// keyboard. Kept entirely separate from TextInputState.h/.cpp's state
// machine -- this file only ever describes "what the tree looks like,"
// never "what a button press does." See plans/ or the implementation
// report for the overall design.
//
// Internal character representation matches the rest of this codebase's
// convention (see PolishFont5x7.h / the "MeshCore UTF-8 transcoding
// gotcha"): a leaf's selected character is PolishFont5x7's single-byte
// codepage, NOT UTF-8. Every character here is exactly one byte, so
// there is no multi-byte cursor/deletion concern at all inside the
// editor -- conversion to real UTF-8 only happens at the existing
// DisplayDriver::translateBlocksToUTF8() boundary when text leaves the
// device (mesh send / persistence), exactly as the compose screens
// already do.

#include <stdint.h>

enum class KbDir : uint8_t { UP = 0, RIGHT = 1, DOWN = 2, LEFT = 3 };
static const int KB_DIR_COUNT = 4;

// One node in a directional-selection tree. A node is either:
//  - a LEAF: leaf_char != 0, every child[] is nullptr
//  - an INTERNAL (group) node: leaf_char == 0, at least one child[] is
//    non-null; 'label' is what's shown in that direction's slot on the
//    parent's screen (e.g. "A-F", ". ,")
// The same generic type is reused at every depth -- letters go 3 levels
// deep (root -> group -> pair -> leaf), digits 2 (root -> group -> leaf,
// with root's Left itself a direct leaf), punctuation up to 4 -- the
// tree-walk logic never needs to know which layer it's in, only whether
// the node it just landed on is a leaf.
struct KbNode {
  const char* label;                  // internal nodes only; leaves don't need one (leaf_char is shown directly)
  char leaf_char;                     // 0 = internal node
  const KbNode* child[KB_DIR_COUNT];  // indexed by KbDir; nullptr = that direction is unused here
};

// ---------------------------------------------------------------------
// Letters -- built bottom-up (leaves, then pairs, then groups, then
// root), since each level's children must already be declared. Leaves
// store the canonical UPPERCASE ascii letter; TextInputState applies the
// active case (and any auto-capitalization override) at insert time, so
// this one tree is shared by both the lowercase and uppercase modes --
// no duplicated tree per case.
namespace KbLetters {
  #define KB_LEAF(ch) { nullptr, ch, { nullptr, nullptr, nullptr, nullptr } }
  // label_str: pairs are internal (non-leaf) nodes, so -- like every other
  // internal node -- they need a label to show on the parent's screen;
  // this was missing originally, which left the "which pair did I just
  // open" level rendering completely blank even though the tree walk
  // itself worked (found via hardware testing).
  #define KB_PAIR(nm, label_str, up_leaf, right_leaf) \
    static const KbNode nm = { label_str, 0, { &(up_leaf), &(right_leaf), nullptr, nullptr } }

  static const KbNode A = KB_LEAF('A'), B = KB_LEAF('B'), C = KB_LEAF('C'), D = KB_LEAF('D');
  static const KbNode E = KB_LEAF('E'), F = KB_LEAF('F'), G = KB_LEAF('G'), H = KB_LEAF('H');
  static const KbNode I = KB_LEAF('I'), J = KB_LEAF('J'), K = KB_LEAF('K'), L = KB_LEAF('L');
  static const KbNode M = KB_LEAF('M'), N = KB_LEAF('N'), O = KB_LEAF('O'), P = KB_LEAF('P');
  static const KbNode Q = KB_LEAF('Q'), R = KB_LEAF('R'), S = KB_LEAF('S'), T = KB_LEAF('T');
  static const KbNode U = KB_LEAF('U'), V = KB_LEAF('V'), W = KB_LEAF('W'), X = KB_LEAF('X');
  static const KbNode Y = KB_LEAF('Y'), Z = KB_LEAF('Z');

  KB_PAIR(pAB, "A B", A, B); KB_PAIR(pCD, "C D", C, D); KB_PAIR(pEF, "E F", E, F);
  KB_PAIR(pGH, "G H", G, H); KB_PAIR(pIJ, "I J", I, J); KB_PAIR(pKL, "K L", K, L);
  KB_PAIR(pMN, "M N", M, N); KB_PAIR(pOP, "O P", O, P); KB_PAIR(pQR, "Q R", Q, R);
  KB_PAIR(pST, "S T", S, T); KB_PAIR(pUV, "U V", U, V); KB_PAIR(pWX, "W X", W, X); KB_PAIR(pYZ, "Y Z", Y, Z);

  static const KbNode groupAF = { "A-F", 0, { &pAB, &pCD, &pEF, nullptr } };
  static const KbNode groupGL = { "G-L", 0, { &pGH, &pIJ, &pKL, nullptr } };
  static const KbNode groupMR = { "M-R", 0, { &pMN, &pOP, &pQR, nullptr } };
  static const KbNode groupSZ = { "S-Z", 0, { &pST, &pUV, &pWX, &pYZ } };

  static const KbNode root = { "abc", 0, { &groupAF, &groupGL, &groupMR, &groupSZ } };

  #undef KB_LEAF
  #undef KB_PAIR
}

// ---------------------------------------------------------------------
// Digits -- root's Left is a direct leaf ('0'), not a group; the three
// groups use Up/Right/Left (not Down) for their three digits.
namespace KbDigits {
  static const KbNode d1 = { nullptr, '1', {} }, d2 = { nullptr, '2', {} }, d3 = { nullptr, '3', {} };
  static const KbNode d4 = { nullptr, '4', {} }, d5 = { nullptr, '5', {} }, d6 = { nullptr, '6', {} };
  static const KbNode d7 = { nullptr, '7', {} }, d8 = { nullptr, '8', {} }, d9 = { nullptr, '9', {} };
  static const KbNode d0 = { nullptr, '0', {} };

  static const KbNode g123 = { "1-3", 0, { &d1, &d2, nullptr, &d3 } };
  static const KbNode g456 = { "4-6", 0, { &d4, &d5, nullptr, &d6 } };
  static const KbNode g789 = { "7-9", 0, { &d7, &d8, nullptr, &d9 } };

  static const KbNode root = { "123", 0, { &g123, &g456, &g789, &d0 } };
}

// ---------------------------------------------------------------------
// Punctuation -- root's Left opens a nested "additional symbols" branch,
// which itself opens a further page for the least-common symbols. Most
// frequently used characters (. , ? !) get the shortest paths, per spec.
namespace KbPunct {
  static const KbNode cDot = { nullptr, '.', {} }, cComma = { nullptr, ',', {} };
  static const KbNode cQ = { nullptr, '?', {} }, cBang = { nullptr, '!', {} };
  static const KbNode cColon = { nullptr, ':', {} }, cSemi = { nullptr, ';', {} };
  static const KbNode cDash = { nullptr, '-', {} }, cUnder = { nullptr, '_', {} };
  static const KbNode cLParen = { nullptr, '(', {} }, cRParen = { nullptr, ')', {} };
  static const KbNode cSQuote = { nullptr, '\'', {} }, cDQuote = { nullptr, '"', {} };
  static const KbNode cSlash = { nullptr, '/', {} }, cBSlash = { nullptr, '\\', {} };
  static const KbNode cAt = { nullptr, '@', {} }, cHash = { nullptr, '#', {} };
  static const KbNode cPlus = { nullptr, '+', {} }, cEquals = { nullptr, '=', {} };
  static const KbNode cPercent = { nullptr, '%', {} }, cAmp = { nullptr, '&', {} }, cStar = { nullptr, '*', {} };
  // Real line feed ('\n', not the two-char "\n" escape) -- messages can
  // now carry actual line breaks (see the translateUTF8ToBlocks() fix that
  // stopped silently dropping byte 0x0A). Host screen renders this leaf's
  // direction-option hint as "NL" and escapes it to two visible chars in
  // the single-line typed-text preview -- printing the raw byte in either
  // spot would jump the cursor a line via Adafruit_GFX's own '\n' handling.
  static const KbNode cNewline = { nullptr, '\n', {} };

  // Down was unused at this group -- newline rides along with the two
  // most-common punctuation marks so it's reachable in just two presses
  // from the PUNCT root (Up, then Down) instead of being buried several
  // pages deep in "more symbols".
  static const KbNode gDotComma = { ". ,", 0, { &cDot, &cComma, &cNewline, nullptr } };
  static const KbNode gQBang    = { "? !", 0, { &cQ, &cBang, nullptr, nullptr } };
  static const KbNode gColonSemi= { ": ;", 0, { &cColon, &cSemi, nullptr, nullptr } };

  static const KbNode gDashUnder = { "- _", 0, { &cDash, &cUnder, nullptr, nullptr } };
  static const KbNode gParens    = { "( )", 0, { &cLParen, &cRParen, nullptr, nullptr } };
  static const KbNode gQuotes    = { "' \"", 0, { &cSQuote, &cDQuote, nullptr, nullptr } };

  static const KbNode gSlashes  = { "/ \\", 0, { &cSlash, &cBSlash, nullptr, nullptr } };
  static const KbNode gAtHash   = { "@ #", 0, { &cAt, &cHash, nullptr, nullptr } };
  static const KbNode gPlusEq   = { "+ =", 0, { &cPlus, &cEquals, nullptr, nullptr } };
  static const KbNode gPctAmpStar = { "%&*", 0, { &cPercent, &cAmp, &cStar, nullptr } };

  // Deepest page: the rarest symbols.
  static const KbNode page2 = { "more", 0, { &gSlashes, &gAtHash, &gPlusEq, &gPctAmpStar } };

  // "additional symbols" branch (root's Left).
  static const KbNode additional = { "more", 0, { &gDashUnder, &gParens, &gQuotes, &page2 } };

  static const KbNode root = { "?!", 0, { &gDotComma, &gQBang, &gColonSemi, &additional } };
}

// ---------------------------------------------------------------------
// Polish diacritics -- data, not code, so another language pack is just
// another array + LocalizedCharacterMap, never a change to the editor's
// state machine. 'base' is the canonical uppercase ASCII letter this
// entry attaches to; 'variants' holds the LOWERCASE PolishFont5x7
// codepage byte(s) for each variant (the uppercase codepoint is always
// variant+1 -- see PolishFont5x7.h's paired 0x80/0x81, 0x82/0x83, ...
// layout -- so case is derived, never duplicated).
struct DiacriticEntry {
  char base;
  uint8_t variant_count;   // 1 or 2 for Polish (only Z has two)
  char variants[2];        // lowercase codepage byte(s); +1 for uppercase
};

namespace KbLangPolish {
  static const DiacriticEntry entries[] = {
    { 'A', 1, { '\x80', 0 } },       // a-ogonek
    { 'C', 1, { '\x82', 0 } },       // c-acute
    { 'E', 1, { '\x84', 0 } },       // e-ogonek
    { 'L', 1, { '\x86', 0 } },       // l-stroke
    { 'N', 1, { '\x88', 0 } },       // n-acute
    { 'O', 1, { '\x90', 0 } },       // o-acute
    { 'S', 1, { '\x8A', 0 } },       // s-acute
    { 'Z', 2, { '\x8C', '\x8E' } },  // z-acute, z-dot
  };
  static const int entries_count = sizeof(entries) / sizeof(entries[0]);
}

struct LocalizedCharacterMap {
  const DiacriticEntry* entries;
  int count;

  // nullptr if 'base' (a canonical uppercase ascii letter) has no
  // national variant in this language pack.
  const DiacriticEntry* find(char base) const {
    for (int i = 0; i < count; i++) {
      if (entries[i].base == base) return &entries[i];
    }
    return nullptr;
  }
};

static const LocalizedCharacterMap KB_LANG_POLISH = { KbLangPolish::entries, KbLangPolish::entries_count };
