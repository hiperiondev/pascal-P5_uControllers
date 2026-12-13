program optimizer(output);
{ code that the optimizer rewrites: constants on the left of a commutative operator, squares, conditions that are known
  at compile time, negated conditions, loops with folded bounds, functions that end through a shared epilogue and
  jumps over jumps. The output must be the same at every optimization level. }
label 10, 99;
const
  n = 10;
  limit = 21;
  neg = -3;
type
  small = 1..9;
var
  i, j, k, total: integer;
  b, flag: boolean;
  r: small;
  c: char;
  a: array [1..n] of integer;

function pick(x: integer): integer;
begin
  if x < 0 then pick := -1
  else if x = 0 then pick := 0
  else pick := 1
end;

function twice(x: integer): integer;
begin
  twice := 2 * x
end;

function sum3(x, y, z: integer): integer;
begin
  sum3 := 3 + x * y + z
end;

function fib(m: integer): integer;
begin
  if m < 2 then fib := m else fib := fib(m - 1) + fib(m - 2)
end;

procedure early(x: integer; var res: integer);
begin
  res := 0;
  if x > 5 then res := 1
end;

function classify(ch: char): integer;
begin
  case ch of
    'a', 'e', 'i', 'o', 'u': classify := 1;
    'b', 'c', 'd': classify := 2;
    '0', '1', '2', '3', '4', '5', '6', '7', '8', '9': classify := 3;
    ':', ';', '<', '=', '>', '?', '@', 'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O': classify := 0;
    'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z', '[', '\', ']', '^', '_', '`', 'f', 'g', 'h', 'j', 'k', 'l', 'm', 'n', 'p', 'q', 'r', 's', 't', 'v', 'w', 'x', 'y', 'z': classify := 0
  end
end;

begin
  { constant on the left of + and *, over simple and compound operands }
  i := 7;
  j := 3 + i;
  k := 4 * i;
  total := 5 + i * j;
  writeln(j, ' ', k, ' ', total);
  total := 2 * (i + j) + 3 * (i - j);
  writeln(total);
  total := 3 + twice(i) + 4 * twice(j);
  writeln(total);
  total := 1 + sum3(i, j, k) * 2;
  writeln(total);

  { squares }
  i := 12;
  j := i * i;
  k := sqr(i) + i * i;
  writeln(j, ' ', k);
  i := -46340;
  writeln(i * i);

  { constant folding }
  writeln(2 + 3 * 4, ' ', 17 div 5, ' ', 17 mod 5, ' ', -17 div 5, ' ', (-17) mod 5, ' ', 7 div (-2));
  writeln(limit, ' ', limit * limit, ' ', neg * neg, ' ', abs(neg), ' ', sqr(neg), ' ', odd(limit), ' ', odd(neg));
  writeln(maxint - 1 + 1, ' ', -maxint + 1 - 1);

  { conditions that are known when the program is compiled }
  if 1 < 2 then writeln('1<2') else writeln('wrong');
  if 2 < 1 then writeln('wrong') else writeln('not 2<1');
  if not (3 = 3) then writeln('wrong') else writeln('3=3');
  if true then writeln('true');
  if false then writeln('wrong');
  if not false then writeln('not false');
  i := 0;
  while false do i := i + 1;
  repeat i := i + 1 until true;
  writeln(i);
  while true do begin i := i + 1; if i > 5 then goto 99 end;
  99: writeln('out of the loop at ', i);

  { negated conditions }
  i := 3; j := 5;
  b := i < j;
  if not (i < j) then writeln('wrong') else writeln('i<j');
  if not (i >= j) then writeln('i<j again');
  while not (i >= j) do i := i + 1;
  writeln(i);
  repeat j := j - 1 until not (j > 2);
  writeln(j);
  flag := false;
  while not flag do begin flag := true; writeln('once') end;
  if not b then writeln('wrong') else writeln('b');
  c := 'q';
  if not (c in ['a'..'f', 'x'..'z']) then writeln('q is not in the set');
  writeln(not b, ' ', not not b, ' ', not (i = j));

  { for loops whose bounds are constant expressions }
  total := 0;
  for i := 1 to n - 1 do total := total + i;
  writeln(total);
  for i := n downto n - 3 do write(i, ' ');
  writeln;
  for i := neg to -neg do write(i, ' ');
  writeln;
  for i := 2 * n to n + 1 do writeln('wrong');
  for i := limit - 5 to limit - 5 do writeln('one pass ', i);
  for r := 1 to 9 do total := total + r;
  writeln(total);
  for i := 1 to n do a[i] := i * i;
  total := 0;
  for i := 1 to n do total := total + a[i];
  writeln(total);

  { functions that end through the same epilogue }
  for i := -1 to 1 do write(pick(i), ' ');
  writeln;
  writeln(fib(15));
  early(7, i); early(2, j);
  writeln(i, ' ', j);
  for c := '0' to 'z' do if classify(c) > 0 then write(classify(c));
  writeln;

  { a jump over a jump }
  for i := 1 to 6 do begin
    if i mod 2 = 0 then goto 10;
    write(i, ' ');
    10:
  end;
  writeln
end.
