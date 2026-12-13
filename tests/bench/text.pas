program text(output);
type str = packed array[1..60] of char;
var s: str;
    i, k, vowels, digits, upper: integer;
    ch: char;
    v: set of char;
begin
  v := ['a', 'e', 'i', 'o', 'u'];
  k := 0; vowels := 0; digits := 0; upper := 0;
  for i := 1 to 60 do begin
    k := (k * 41 + 7) mod 89;
    s[i] := chr(32 + k)
  end;
  for k := 1 to 100 do
    for i := 1 to 60 do begin
      ch := s[i];
      if ch in v then vowels := vowels + 1
      else if (ch >= '0') and (ch <= '9') then digits := digits + 1
      else if (ch >= 'A') and (ch <= 'Z') then upper := upper + 1
    end;
  writeln(vowels, ' ', digits, ' ', upper)
end.
