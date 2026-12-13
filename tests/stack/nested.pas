program nested(input, output);
var a, b, c, d, e, r: integer;

function sum3(x, y, z: integer): integer;
begin
   sum3 := x + (y + (z + (x + (y + z))))
end;

function twice(x: integer): integer;
begin
   twice := sum3(x, x + (x + (x + 1)), 2) + (x + (x + 1))
end;

begin
   read(a, b, c, d, e);
   r := a + (b + (c + (d + (e + twice(a + (b + 1))))));
   writeln(r)
end.
