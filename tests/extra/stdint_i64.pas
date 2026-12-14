program stdint_i64(output);
{ The 64-bit integer types: constants, mixed arithmetic, comparison, conversions, files, parameters. }
const big = 9223372036854775807; low = -9223372036854775808; k = 5000000000;
type rec = record a: int64_t; b: uint8_t; c: uint64_t end;
var a, b: int64_t; u: uint64_t; x: uint32_t; i: integer; r: rec; f: file of uint64_t; t: array [1..3] of int64_t;
    q: real;
function fact(n: integer): int64_t;
var j: integer; v: int64_t;
begin v := 1; for j := 2 to n do v := v * j; fact := v end;
procedure inc(n: int64_t; var m: uint64_t); begin m := m + n end;
begin
  writeln(big, ' ', low, ' ', k * 2);
  a := 9000000000; b := -a; x := 4000000000; i := 7;
  writeln(a + b, ' ', a * 2, ' ', a + x, ' ', x + i);
  u := 18446744073709551615;
  writeln(u, ' ', u div 10, ' ', u mod 10, ' ', u - x);
  writeln(a > b, ' ', u > a, ' ', a = 9000000000, ' ', a <> b);
  writeln(abs(b), ' ', sqr(a div 1000), ' ', odd(a + 1), ' ', succ(a), ' ', pred(u));
  q := a; writeln(q:8:1);
  i := a div 9000000000; writeln(i);
  writeln(fact(20), ' ', fact(20) mod 1000007, ' ', -7 mod 3);
  r.a := low; r.b := 255; r.c := u; writeln(r.a, ' ', r.b, ' ', r.c);
  for i := 1 to 3 do t[i] := fact(i * 5);
  writeln(t[1]:6, t[2]:14, t[3]:22);
  rewrite(f); write(f, u); write(f, 12345678901234); reset(f);
  while not eof(f) do begin read(f, u); writeln(u) end;
  u := 10; inc(5, u); writeln(u);
  a := big; a := a - big; writeln(a);
end.
