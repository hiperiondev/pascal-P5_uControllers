program sieve(output);
const n = 300000;
var flags: array[2..n] of boolean;
    i, j, count: integer;
begin
  for i := 2 to n do flags[i] := true;
  i := 2;
  while i * i <= n do begin
    if flags[i] then begin
      j := i * i;
      while j <= n do begin flags[j] := false; j := j + i end
    end;
    i := i + 1
  end;
  count := 0;
  for i := 2 to n do if flags[i] then count := count + 1;
  writeln(count)
end.
