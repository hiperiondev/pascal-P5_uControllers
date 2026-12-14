program real_overflow_trap(output);
{ A real operation whose result leaves the range of the real type is a run-time error. }
var
  x: real;
  i: integer;
begin
  x := 1.0;
  for i := 1 to 400 do
    x := x * 10.0;
  writeln('not reached')
end.
