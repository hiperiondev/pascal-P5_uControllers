program bubble(output);
const n = 600;
var a: array[1..n] of integer;
    i, j, t, seed, check: integer;
begin
  seed := 12345;
  for i := 1 to n do begin
    seed := (seed * 1103 + 12345) mod 65536;
    a[i] := seed
  end;
  for i := 1 to n - 1 do
    for j := 1 to n - i do
      if a[j] > a[j + 1] then begin
        t := a[j]; a[j] := a[j + 1]; a[j + 1] := t
      end;
  check := 0;
  for i := 1 to n do check := (check * 31 + a[i]) mod 1000003;
  writeln(a[1], ' ', a[n], ' ', check)
end.
