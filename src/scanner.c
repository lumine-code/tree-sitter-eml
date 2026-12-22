#include "tree_sitter/parser.h"
#include <wctype.h>
#include <stdlib.h>
#include <string.h>
static bool starts_with(const char *text, const char *prefix) {
  while (*prefix) {
    if (towlower((unsigned char)*text++) != (unsigned char)*prefix++) return false;
  }
  return true;
}

enum Token { MEDIA_TYPE, ENCODING, FIRST, BOUNDARY, CLOSE, TEXT, QUOTE, BASE64, QP,
             HTML, XML, JSON, DIFF, EMBEDDED, STATUS, RECOVERY };

// MIME boundaries are at most 70 bytes. Keep the stack in the incremental
// parser state so edits to a header invalidate the corresponding body.
typedef struct {
  uint8_t depth;
  uint8_t body;
  uint8_t first;
  char delimiters[14][71];
} State;

void *tree_sitter_eml_external_scanner_create(void) { return calloc(1, sizeof(State)); }
void tree_sitter_eml_external_scanner_destroy(void *p) { free(p); }

unsigned tree_sitter_eml_external_scanner_serialize(void *p, char *out) {
  State *s = p;
  unsigned size = 3 + s->depth * 71;
  memcpy(out, s, size);
  return size;
}

void tree_sitter_eml_external_scanner_deserialize(void *p, const char *in, unsigned size) {
  memset(p, 0, sizeof(State));
  if (size && size <= sizeof(State)) memcpy(p, in, size);
}

static void next(TSLexer *l) { l->advance(l, false); }
static bool space(int c) { return c == ' ' || c == '\t'; }
static const char *trim(const char *p) {
  while (space(*p)) ++p;
  return p;
}

static void media_type(State *s, const char *value) {
  // An encoded payload never becomes an injection, regardless of field order.
  if (s->body != BASE64 && s->body != QP) {
    char mime[128];
    size_t n = 0;
    while (value[n] && value[n] != ';' && !space(value[n]) && n < sizeof(mime)-1) {
      mime[n] = (char)towlower((unsigned char)value[n]);
      ++n;
    }
    mime[n] = 0;
    if (!strcmp(mime,"text/html")) s->body = HTML;
    else if (!strcmp(mime,"text/xml") || !strcmp(mime,"application/xml") ||
             (n >= 4 && !strcmp(mime+n-4,"+xml"))) s->body = XML;
    else if (!strcmp(mime,"application/json") || (n >= 5 && !strcmp(mime+n-5,"+json"))) s->body = JSON;
    else if (!strcmp(mime,"text/x-diff") || !strcmp(mime,"text/x-patch") ||
             !strcmp(mime,"application/x-patch")) s->body = DIFF;
    else if (!strcmp(mime,"message/rfc822")) s->body = EMBEDDED;
    else if (!strcmp(mime,"message/delivery-status")) s->body = STATUS;
  }
  if (s->depth >= 14 || !starts_with(value, "multipart/")) return;
  const char *p = value;
  while (*p) {
    while (*p && *p != ';') ++p;
    if (!*p) break;
    p = trim(p + 1);
    if (!starts_with(p, "boundary")) continue;
    p = trim(p + 8);
    if (*p != '=') continue;
    p = trim(p + 1);
    bool quoted = *p == '"';
    if (quoted) ++p;
    size_t n = 0;
    while (p[n] && (quoted ? p[n] != '"' : !space(p[n]) && p[n] != ';')) ++n;
    if (n && n <= 70 && (!quoted || p[n] == '"')) {
      char *delimiter = s->delimiters[s->depth++];
      memcpy(delimiter, p, n);
      delimiter[n] = 0;
      s->first = 1;
    }
    return;
  }
}

// Only consume the colon. The lookahead updates the serialized body state
// while the grammar parses the same field into addressable parameter nodes.
static bool header(State *s, TSLexer *l, enum Token token) {
  if (l->lookahead != ':') return false;
  next(l);
  l->mark_end(l);
  char value[4096];
  unsigned n = 0;
  do {
    while (!l->eof(l) && l->lookahead != '\n') {
      if (n < sizeof(value) - 1 && l->lookahead != '\r')
        value[n++] = l->lookahead > 0 && l->lookahead < 128 ? l->lookahead : '?';
      next(l);
    }
    if (!l->eof(l)) next(l);
  } while (space(l->lookahead));
  value[n] = 0;
  const char *v = trim(value);
  if (token == MEDIA_TYPE) media_type(s, v);
  else if (starts_with(v, "base64")) s->body = BASE64;
  else if (starts_with(v, "quoted-printable")) s->body = QP;
  l->result_symbol = token;
  return true;
}

// The caller has marked the start of the line. A failed match just leaves
// the consumed prefix inside the payload.
static int delimiter(TSLexer *l, const char *name) {
  next(l);
  if (l->lookahead != '-') return -1;
  next(l);
  for (; *name; ++name) {
    if (l->lookahead != *name) return -1;
    next(l);
  }
  int kind = BOUNDARY;
  if (l->lookahead == '-') {
    next(l);
    if (l->lookahead != '-') return -1;
    next(l);
    kind = CLOSE;
  }
  while (space(l->lookahead)) next(l);
  if (l->lookahead == '\r') next(l);
  if (l->lookahead == '\n') next(l);
  else if (!l->eof(l)) return -1;
  return kind;
}

bool tree_sitter_eml_external_scanner_scan(void *p, TSLexer *l, const bool *valid) {
  State *s = p;
  if (valid[RECOVERY]) return false;
  if (valid[MEDIA_TYPE]) return header(s, l, MEDIA_TYPE);
  if (valid[ENCODING]) return header(s, l, ENCODING);
  if (!valid[TEXT] && !valid[FIRST] && !valid[BOUNDARY] && !valid[CLOSE]) return false;

  bool consumed = false;
  int token = s->body ? s->body : (l->lookahead == '>' ? QUOTE : TEXT);
  while (!l->eof(l)) {
    if (s->depth && l->lookahead == '-') {
      int kind = delimiter(l, s->delimiters[s->depth - 1]);
      if (kind >= 0) {
        if (consumed) break;
        if (kind == BOUNDARY && s->first) kind = FIRST;
        if (!valid[kind]) return false;
        s->first = 0;
        if (kind == CLOSE) --s->depth;
        s->body = 0;
        l->mark_end(l);
        l->result_symbol = kind;
        return true;
      }
    }
    if (!valid[token]) return false;
    while (!l->eof(l) && l->lookahead != '\n') next(l);
    if (!l->eof(l)) next(l);
    consumed = true;
    l->mark_end(l);
    if (!s->body && (l->lookahead == '>') != (token == QUOTE)) break;
  }
  l->result_symbol = token;
  return consumed;
}
