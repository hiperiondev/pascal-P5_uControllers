program optimizertrapcommuted(output);
{ a constant on the left of `+` is commuted into the service; the overflow is still reported at the same line }
var
  x, y: integer;
begin
  x := maxint - 1;
  y := 1 + x;
  writeln(y);
  y := 2 + x;
  writeln('not reached ', y)
end.
