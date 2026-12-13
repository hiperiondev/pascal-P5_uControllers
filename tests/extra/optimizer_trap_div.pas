program optimizertrapdiv(output);
{ a quotient by a constant zero is not folded: the run time reports it }
const
  ten = 10;
var
  y: integer;
begin
  writeln('start');
  y := 7 div (ten - 10);
  writeln('not reached ', y)
end.
