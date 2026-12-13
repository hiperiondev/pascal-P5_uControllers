program matmul(output);
const n = 30;
type mat = array[1..n, 1..n] of integer;
var a, b, c: mat;
    i, j, k, s, check: integer;
begin
  for i := 1 to n do
    for j := 1 to n do begin a[i, j] := (i * j) mod 7; b[i, j] := (i + j) mod 5 end;
  for i := 1 to n do
    for j := 1 to n do begin
      s := 0;
      for k := 1 to n do s := s + a[i, k] * b[k, j];
      c[i, j] := s
    end;
  check := 0;
  for i := 1 to n do for j := 1 to n do check := (check * 7 + c[i, j]) mod 100003;
  writeln(c[1, 1], ' ', c[n, n], ' ', check)
end.
