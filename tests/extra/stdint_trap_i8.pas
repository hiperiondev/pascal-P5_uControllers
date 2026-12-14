program stdint_trap_i8(output);
var a: int8_t; i: integer;
begin
  a := 127; i := 1;
  writeln(a);
  a := a + i;
  writeln(a);
end.
