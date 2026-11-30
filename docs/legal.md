# Clean implementation

Not legal advice. These are the rules this project follows so that its
output is free to redistribute.

## What is safe

- **API declarations**: function names, signatures, constants, structure
  layouts, COM interface layouts. A compatible runtime must match them.
  *Google v. Oracle* (US Supreme Court, 2021) held that reusing an API's
  declarations was fair use.
- **Functional, forced expression**: where there is only one sensible way to
  write something, it isn't protected (merger doctrine, scènes à faire;
  *Lotus v. Borland* on methods of operation).
- **Public documentation**: Microsoft's own SDK and DirectX documentation,
  books, articles.
- **Wine's source** (LGPL 2.1): reuse it, keep its licence on that code, and
  keep the result's licensing compatible (see `decisions.md`).
- **Observed behaviour**: running test programs on real Windows 98 and
  recording what they do. Black-box observation is not copying.

## What is not

- Reading, disassembling or decompiling Microsoft's binaries, by a person or
  a model, and writing the replacement from that. This keeps the original's
  non-trivial implementation choices. ReactOS halted development in 2006 to
  audit for exactly this.
- Shipping any Microsoft file, or anything extracted or generated from one.

## Practical risk

Wide distribution draws attention, and that risk is less about the merits
than about who can afford to litigate. Keeping to the rules above keeps the
merits clearly on this project's side.
