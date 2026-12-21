module.exports = grammar({
  name: "eml",
  extras: () => [],
  externals: $ => [
    $.media_type, $.encoding, $.first_boundary, $.boundary, $.closing_boundary,
    $.text, $.quote, $.base64, $.quoted_printable, $._recovery,
  ],
  rules: {
    message: $ => seq(optional($.headers), optional($._content)),
    headers: $ => repeat1($.header),
    header: $ => choice(
      seq(alias(token(prec(2, /content-type/i)), $.field), ":", $.media_type),
      seq(alias(token(prec(2, /content-transfer-encoding/i)), $.field), ":", $.encoding),
      seq($.field, ":", optional($.value), $._newline),
    ),
    field: () => /[!-9;-~]+/,
    value: () => /[^\r\n]+(\r?\n[ \t][^\r\n]*)*|(\r?\n[ \t][^\r\n]*)+/,
    _newline: () => /\r?\n/,
    _content: $ => seq($._newline, optional($.body), optional($.multipart)),
    body: $ => repeat1(choice($.text, $.quote, $.base64, $.quoted_printable)),
    multipart: $ => seq(alias($.first_part, $.part), repeat($.part), $.closing_boundary, optional($.body)),
    first_part: $ => seq($.first_boundary, optional($.headers), optional($._content)),
    part: $ => seq($.boundary, optional($.headers), optional($._content)),
  },
});
