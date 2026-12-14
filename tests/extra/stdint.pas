program stdint(output);
{ The fixed-width integer types that exist in both modes: int8_t, int16_t, int32_t, uint8_t, uint16_t, uint32_t. }
var a: int8_t; b: int16_t; c: int32_t; d: uint8_t; e: uint16_t; f: uint32_t; i: integer;
begin
  a := -128; b := 32767; c := 2147483647; d := 255; e := 65535; f := 4294967295;
  writeln(a, ' ', b, ' ', c, ' ', d, ' ', e, ' ', f);
  a := 100; i := a + 27; a := i; writeln(a);
  b := -32768; b := b + 1; writeln(b);
  c := -c; writeln(c);
  d := d - 255; e := e - 65535; writeln(d, ' ', e);
  f := d + 4000000000; writeln(f);
  i := 70; a := i; d := a; e := d; b := e; c := b; f := c; writeln(a, ' ', b, ' ', c, ' ', d, ' ', e, ' ', f);
  writeln(sqr(a), ' ', abs(a - 100), ' ', odd(d), ' ', succ(d), ' ', pred(e), ' ', a * b div 7);
  writeln(a < b, ' ', d > e, ' ', f = c);
end.
