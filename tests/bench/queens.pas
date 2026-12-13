program queens(output);
const n = 8; n2 = 16;
var col: array[1..n] of boolean;
    d1: array[2..n2] of boolean;
    d2: array[-n..n] of boolean;
    solutions, i: integer;
procedure place(r: integer);
var c: integer;
begin
  if r > n then solutions := solutions + 1
  else
    for c := 1 to n do
      if col[c] and d1[r + c] and d2[r - c] then begin
        col[c] := false; d1[r + c] := false; d2[r - c] := false;
        place(r + 1);
        col[c] := true; d1[r + c] := true; d2[r - c] := true
      end
end;
begin
  for i := 1 to n do col[i] := true;
  for i := 2 to 2 * n do d1[i] := true;
  for i := -n to n do d2[i] := true;
  solutions := 0;
  place(1);
  writeln(solutions)
end.
