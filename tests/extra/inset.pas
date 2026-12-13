program inset(output);
{ membership in constant sets and ranges }
var c: char; i, n: integer;
begin
   n := 0;
   for c := chr(0) to chr(127) do
      if c in ['a'..'z', 'A'..'Z', '_'] then n := n + 1;
   writeln(n);
   for i := -3 to 12 do
      if i in [0, 2..4, 9] then write(i:3);
   writeln
end.
