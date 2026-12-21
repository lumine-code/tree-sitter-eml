# tree-sitter-eml

Parses email headers and MIME parts with Tree-sitter.

## Features

- **Headers**: groups continued fields and identifies MIME content types and transfer encodings.
- **Multipart messages**: matches nested boundaries and separates headers, bodies and epilogues.
- **Attachments**: keeps a Base64 payload in one syntax node.

Run `npm ci` and `npm test` to generate the parser and run the corpus. The scanner tracks up to 14 nested boundaries and inspects the first 4095 bytes of each MIME field. Use a MIME decoder to read message content.

## Contributing

Got ideas to make this package better, found a bug, or want to help add new features? Just drop your thoughts on GitHub. Any feedback is welcome!
