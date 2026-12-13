program optimizertrap(output);
{ the checks that the optimizer keeps: a constant on the left of an operator, the square of a variable and a quotient
  by a constant zero are still run-time errors, at the line of the operation }
const
  ten = 10;
var
  x, y: integer;
begin
  x := maxint - 1;
  y := 1 + x;
  writeln(y);
  y := x - 1;
  writeln(y);
  x := 46340;
  y := x * x;
  writeln(y);
  y := 2 + x * 3;
  writeln(y);
  x := 46341;
  y := x * x;
  writeln('not reached ', y)
end.
