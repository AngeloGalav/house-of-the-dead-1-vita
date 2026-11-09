Probes of the Vita's Cg compiler (libshacccg, run in Vita3K 1.3.3 with the console's own suprx, 2026-11-09):

- works: `WPOS` in fragment programs, `fwidth` / `ddx` / `ddy`, `tex2Dlod` in vertex programs (vertex textures),
  the `INDEX` vertex semantic, `half` outputs, constant arrays, uniform arrays, int bit operations and shifts
- not there: integer `/` and `%` by a variable ("does not support integer divides with arbitrary denominators"),
  `min` / `max` / `clamp` on ints (ambiguous: float / half / fixed only), `tex2Dgrad`, `tex2Dfetch(sampler2D, int2,
  int)`; `row` is a keyword
