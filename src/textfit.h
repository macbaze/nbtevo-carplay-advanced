// The street fitted to a text field by its width (shared by kombi.h and hud.h; 1.5.4).
// A cluster's text field shows what fits and cuts the rest off at one edge (the KOMBI's windscreen HUD: the end, 1.3.5; the BMW 6WB's
// street line: the beginning, since its text is right-aligned, issue #73), and no cluster publishes the field's width. So a street is
// fitted by its width, not its length: in the advance widths of a grotesque sans (Helvetica's, 1/1000 em: a digit 556, "i" 222, "W" 944),
// shortened the way USPS writes addresses. No dependencies: freestanding (no libc), no static constructors.
#ifndef CPA_TEXTFIT_H
#define CPA_TEXTFIT_H
namespace textfit {

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned u32;

const u32 kDigitW = 556;  // the advance width of a digit, 1/1000 em

// The advance width of the character that starts with byte c (UTF-8): ASCII from the table, other letters 600, CJK and symbols 1000,
// a continuation byte 0
inline u32 leadW(u8 c) {
  static const u16 kW[95] = {
    278,  278, 355, 556, 556, 889, 667, 222, 333, 333, 389, 584, 278, 333, 278, 278,  // space ! " # $ % & ' ( ) * + , - . /
    556,  556, 556, 556, 556, 556, 556, 556, 556, 556, 278, 278, 584, 584, 584, 556,  // 0-9 : ; < = > ?
    1015, 667, 667, 722, 722, 667, 611, 778, 722, 278, 500, 667, 556, 833, 722, 778,  // @ A-O
    667,  778, 722, 667, 611, 722, 667, 944, 667, 667, 611, 278, 278, 278, 469, 556,  // P-Z [ \ ] ^ _
    222,  556, 556, 500, 556, 556, 278, 556, 556, 222, 222, 500, 222, 833, 556, 556,  // ` a-o
    556,  556, 333, 500, 278, 556, 500, 722, 500, 500, 500, 334, 260, 334, 584,       // p-z { | } ~
  };
  if (c >= 0x20 && c < 0x7f)
    return kW[c - 0x20];
  return c < 0xc0 ? 0 : c < 0xe0 ? 600 : 1000;
}
// the width of n bytes of UTF-8 text, in 1/1000 em
inline u32 textW(const char *s, u32 n) {
  u32 w = 0;
  for (u32 i = 0; i < n; i++)
    w += leadW((u8)s[i]);
  return w;
}
inline u32 zlen(const char *s) {
  u32 n = 0;
  while (s[n])
    n++;
  return n;
}
// The short forms USPS writes in addresses (Publication 28): the street suffixes as ghackt listed them for 1.3.5, with Route and
// Turnpike; the directions; and the words that also stand in front of a name. Matched as whole words in any case. WAY, LOOP, MALL,
// OVAL, PARK, ROW, RUN and SPUR are their own short forms and stay as the iPhone writes them.
const char *const kSuffix[][2] = {
  { "Avenue", "AVE" },     { "Boulevard", "BLVD" }, { "Circle", "CIR" },       { "Court", "CT" },         { "Drive", "DR" },
  { "Lane", "LN" },        { "Place", "PL" },       { "Road", "RD" },          { "Square", "SQ" },        { "Street", "ST" },
  { "Terrace", "TER" },    { "Alley", "ALY" },      { "Beach", "BCH" },        { "Bend", "BND" },         { "Bluff", "BLF" },
  { "Bottom", "BTM" },     { "Bridge", "BRG" },     { "Brook", "BRK" },        { "Burg", "BG" },          { "Bypass", "BYP" },
  { "Causeway", "CSWY" },  { "Center", "CTR" },     { "Canyon", "CYN" },       { "Cape", "CPE" },         { "Crossing", "XING" },
  { "Crest", "CRST" },     { "Creek", "CRK" },      { "Crescent", "CRES" },    { "Dale", "DL" },          { "Dam", "DM" },
  { "Divide", "DV" },      { "Estate", "EST" },     { "Expressway", "EXPY" },  { "Extension", "EXT" },    { "Falls", "FLS" },
  { "Ferry", "FRY" },      { "Field", "FLD" },      { "Fort", "FT" },          { "Freeway", "FWY" },      { "Garden", "GDN" },
  { "Gateway", "GTWY" },   { "Glen", "GLN" },       { "Grove", "GRV" },        { "Harbor", "HBR" },       { "Heights", "HTS" },
  { "Highway", "HWY" },    { "Hill", "HL" },        { "Hollow", "HOLW" },      { "Inlet", "INLT" },       { "Island", "IS" },
  { "Junction", "JCT" },   { "Key", "KY" },         { "Knoll", "KNL" },        { "Lake", "LK" },          { "Landing", "LNDG" },
  { "Light", "LGT" },      { "Lock", "LCK" },       { "Manor", "MNR" },        { "Meadow", "MDW" },       { "Mill", "ML" },
  { "Mission", "MSN" },    { "Mount", "MT" },       { "Mountain", "MTN" },     { "Neck", "NCK" },         { "Orchard", "ORCH" },
  { "Parkway", "PKWY" },   { "Point", "PT" },       { "Port", "PRT" },         { "Prairie", "PR" },       { "Ranch", "RNCH" },
  { "Rapids", "RPDS" },    { "Rest", "RST" },       { "Ridge", "RDG" },        { "River", "RIV" },        { "Shoal", "SHL" },
  { "Shore", "SHR" },      { "Spring", "SPG" },     { "Springs", "SPGS" },     { "Station", "STA" },      { "Stravenue", "STRA" },
  { "Stream", "STRM" },    { "Summit", "SMT" },     { "Trace", "TRCE" },       { "Trail", "TRL" },        { "Trailer", "TRLR" },
  { "Tunnel", "TNL" },     { "Route", "RTE" },      { "Turnpike", "TPKE" },
};
const char *const kDirection[][2] = {
  { "North", "N" },      { "South", "S" },      { "East", "E" },      { "West", "W" },      { "Northeast", "NE" }, { "Northwest", "NW" },
  { "Southeast", "SE" }, { "Southwest", "SW" }, { "Northbound", "NB" }, { "Southbound", "SB" }, { "Eastbound", "EB" },
  { "Westbound", "WB" },
};
const char *const kPrefix[][2] = { { "Mount", "MT" }, { "Fort", "FT" }, { "Point", "PT" }, { "Saint", "St" } };
// w[0..n) is s, ASCII letters in any case
inline bool wordIs(const char *w, u32 n, const char *s) {
  u32 i = 0;
  for (; i < n && s[i]; i++) {
    u8 a = (u8)w[i], b = (u8)s[i];
    if (a >= 'A' && a <= 'Z')
      a = (u8)(a + 32);
    if (b >= 'A' && b <= 'Z')
      b = (u8)(b + 32);
    if (a != b)
      return false;
  }
  return i == n && !s[i];
}
template <u32 N> inline int findWord(const char *const (&tab)[N][2], const char *w, u32 n) {
  for (u32 i = 0; i < N; i++)
    if (wordIs(w, n, tab[i][0]))
      return (int)i;
  return -1;
}
// The short form of w[0..n) in tab, if it is narrower than the word: PRT is wider than Port, CRST than Crest, INLT than Inlet, TRCE
// than Trace, and HOLW as wide as Hollow; those words stay. 0 = none.
template <u32 N> inline const char *shortOf(const char *const (&tab)[N][2], const char *w, u32 n) {
  int i = findWord(tab, w, n);
  return i >= 0 && textW(tab[i][1], zlen(tab[i][1])) < textW(w, n) ? tab[i][1] : 0;
}
inline bool isDirection(const char *w, u32 n) {
  for (u32 i = 0; i < sizeof kDirection / sizeof kDirection[0]; i++)
    if (wordIs(w, n, kDirection[i][0]) || wordIs(w, n, kDirection[i][1]))
      return true;
  return false;
}
// words 0..nw-1 joined by single spaces, each in its short form if it has one; ends[i] = where word i ends. Bytes written (< cap).
inline u32 joinWords(const char *const *w, const u32 *wl, const char *const *rep, u32 nw, char *t, u32 cap, u32 *ends) {
  u32 n = 0;
  for (u32 i = 0; i < nw; i++) {
    const char *s = rep[i] ? rep[i] : w[i];
    u32 l = rep[i] ? zlen(rep[i]) : wl[i];
    if (n && n + 1 < cap)
      t[n++] = ' ';
    for (u32 q = 0; q < l && n + 1 < cap; q++)
      t[n++] = s[q];
    ends[i] = n;
  }
  t[n] = 0;
  return n;
}
// The street made to fit in width (1/1000 em, textW); out holds cap bytes. A street that fits is sent as the iPhone wrote it (its
// spaces made single). A wider one is shortened the way USPS writes addresses, as far as it takes:
//   1. the street suffix (the last word that is not a direction, a number or one or two letters: "Highway 101" HWY 101, "Fifth
//      Avenue South" Fifth AVE S) and the directions (North N, Westbound WB; not one that is the name itself: "North Avenue" North AVE)
//   2. the words that also stand in front of a name, wherever they are (Mount MT, Fort FT, Point PT, Saint St), and every direction
//   3. trailing words dropped, never below the first word that is not a direction ("N Martin")
//   4. what is left cut after its last character that fits
inline void fitRoad(const char *in, char *out, u32 cap, u32 width) {
  const char *w[24], *rep[24];
  u32 wl[24], ends[24], nw = 0;
  for (const char *p = in; nw < 24;) {
    while (*p == ' ')
      p++;
    if (!*p || *p == '\n')
      break;
    u32 l = 0;
    while (p[l] && p[l] != ' ' && p[l] != '\n')
      l++;
    w[nw] = p;
    wl[nw] = l;
    rep[nw++] = 0;
    p += l;
  }
  char t[128];
  u32 n = joinWords(w, wl, rep, nw, t, sizeof t, ends);
  if (textW(t, n) > width || n >= cap) {
    int suf = -1;
    for (int i = (int)nw - 1; i >= 0; i--) {
      if (wl[i] <= 2 || (w[i][0] >= '0' && w[i][0] <= '9') || isDirection(w[i], wl[i]))
        continue;
      if (findWord(kSuffix, w[i], wl[i]) >= 0) {  // the suffix, even one that stays (Port): it is not the name
        rep[i] = shortOf(kSuffix, w[i], wl[i]);
        suf = i;
      }
      break;
    }
    u32 names = 0;
    for (u32 i = 0; i < nw; i++)
      names += (int)i != suf && !isDirection(w[i], wl[i]);
    for (u32 i = 0; i < nw && names; i++)
      if (const char *a = shortOf(kDirection, w[i], wl[i]))
        rep[i] = a;
    n = joinWords(w, wl, rep, nw, t, sizeof t, ends);
    if (textW(t, n) > width) {
      for (u32 i = 0; i < nw; i++) {
        if (!rep[i])
          rep[i] = shortOf(kPrefix, w[i], wl[i]);
        if (!rep[i])
          rep[i] = shortOf(kDirection, w[i], wl[i]);
      }
      n = joinWords(w, wl, rep, nw, t, sizeof t, ends);
    }
    u32 first = 1, keep = nw;
    while (first < nw && isDirection(w[first - 1], wl[first - 1]))
      first++;
    while (keep > first && textW(t, ends[keep - 1]) > width)
      keep--;
    n = keep ? ends[keep - 1] : 0;
    u32 sum = 0, i = 0;
    for (; i < n; i++) {  // a continuation byte adds 0: the cut falls before a character, never inside one
      u32 cw = leadW((u8)t[i]);
      if (sum + cw > width)
        break;
      sum += cw;
    }
    n = i;
  }
  if (n >= cap)
    n = cap - 1;
  while (n && ((u8)t[n] & 0xc0) == 0x80)  // never half a character
    n--;
  while (n && t[n - 1] == ' ')
    n--;
  for (u32 i = 0; i < n; i++)
    out[i] = t[i];
  out[n] = 0;
}

}  // namespace textfit
#endif
