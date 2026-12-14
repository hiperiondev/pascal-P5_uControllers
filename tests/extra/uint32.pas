program uint32test(output);
{ uint32: the unsigned 32-bit type. Values of 2**31 and above, arithmetic, comparisons, conversions with integer and
  real, case labels, for loops, parameters, arrays, records and typed files }
const
  top = 4294967295;
  half = 2147483648;
type
  pair = record lo, hi: uint32 end;
var
  a, b, c: uint32;
  i: integer;
  r: real;
  s: 0..100;
  arr: array [1..3] of uint32;
  p: pair;
  f: file of uint32;
  k: uint32;

procedure bump(var v: uint32; by: uint32);
begin
  v := v + by
end;

function twice(v: uint32): uint32;
begin
  twice := v * 2
end;

begin
  a := top;
  b := half;
  writeln(a, b);
  writeln(a > b, b < a, a = top, b <> a, b >= half, b <= half, a >= b);
  writeln(0 < b, b > 0, 5 < half, top > 7);
  c := b + 1000;
  writeln(c, c - b, c div 7, c mod 1000, c * 1);
  writeln(a - half, a div 2, a mod 10, (half - 1) * 2 + 1);
  i := 5;
  c := a - i;
  writeln(c);
  r := a;
  writeln(r:14:1);
  r := b * 1.5;
  writeln(r:14:1);
  writeln(sqrt(b):10:2);
  writeln(odd(a), odd(b), succ(b), pred(b), abs(a));
  writeln(sqr(46340), sqr(a div 65536));
  s := 7;
  c := s;
  i := c;
  writeln(i, ord(c), chr(c + 58));
  for k := 3 to 6 do write(k, ' ');
  writeln;
  for k := 6 downto 4 do write(k, ' ');
  writeln;
  case b of
    2147483648: writeln('half');
    4294967295: writeln('top');
    1: writeln('one')
  end;
  case a of
    2147483648: writeln('half');
    4294967295: writeln('top');
    1: writeln('one')
  end;
  case i of
    7: writeln('seven')
  end;
  bump(a, 0);
  c := 4000000000;
  bump(c, 294967295);
  writeln(c);
  writeln(twice(2000000000), twice(i));
  arr[1] := top;
  arr[2] := half;
  arr[3] := arr[1] - arr[2];
  writeln(arr[1], arr[2], arr[3]);
  arr[1] := 2;
  writeln(arr[arr[1]]);
  p.lo := 3000000000;
  p.hi := p.lo + 1294967295;
  writeln(p.lo, p.hi);
  rewrite(f);
  f^ := top;
  put(f);
  f^ := half;
  put(f);
  reset(f);
  while not eof(f) do begin
    k := f^;
    writeln(k:12);
    get(f)
  end;
  i := 2;
  writeln(arr[i], arr[i] div 3 + i, i + arr[i] - 1, (i - 1) * half div 3)
end.
