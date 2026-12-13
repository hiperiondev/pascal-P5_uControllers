program frame_reuse(output);
{ The temporary cells of a statement (the limits of a for loop, the selector of a case, the
  set that a typed file receives) are reused by the next statement: the results must not
  change when many loops, cases and nested statements share the same cells. }
type
  digits = set of 0..9;
var
  n, i, j, k, total: integer;
  f: file of digits;
  d: digits;

function weigh(n: integer): integer;
var a, b, s: integer;
begin
  s := 0;
  for a := 1 to n do s := s + a;
  for a := n downto 1 do s := s + a * 2;
  for a := 1 to n do
    for b := a to n do
      case (a + b) mod 3 of
        0: s := s + 1;
        1: s := s + 10;
        2: s := s + 100
      end;
  for b := n - 1 downto 0 do
    case b mod 2 of
      0: s := s + 1000;
      1: s := s + 2000
    end;
  weigh := s
end;

function depth(n: integer): integer;
var a, c: integer;
begin
  a := 0;
  for c := 1 to n do a := a + 1;
  if n > 0 then a := a + depth(n - 1);
  for c := 1 to n do a := a + 1;
  depth := a
end;

begin
  n := 5;
  total := 0;
  for i := 1 to n do total := total + i;
  writeln(total);
  for i := n downto 1 do total := total + i;
  writeln(total);
  for i := 1 to n do
    for j := i to n do
      for k := j to n do
        total := total + 1;
  writeln(total);
  writeln(weigh(4), ' ', weigh(7));
  rewrite(f);
  d := [1, 3, 5];
  write(f, d);
  d := [0, 2] + [4, 6, 8];
  write(f, d);
  d := [9];
  write(f, d);
  reset(f);
  for i := 1 to 3 do begin
    read(f, d);
    for k := 0 to 9 do
      if k in d then write(k:2);
    writeln
  end;
  reset(f);
  for i := 1 to 2 do begin
    case i of
      1: begin for j := 1 to 3 do total := total + j; read(f, d) end;
      2: begin for j := 3 downto 1 do total := total + j * 2; read(f, d) end
    end;
    for k := 9 downto 0 do
      if k in d then write(k:2);
    writeln
  end;
  writeln(total);
  writeln(depth(6))
end.
