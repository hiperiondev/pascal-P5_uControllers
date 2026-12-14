program stdint_i64_trap_int(output);
var a: int64_t; i: integer;
begin
  a := 2147483647; i := a; writeln(i);
  a := a + 1;
  i := a;
  writeln(i);
end.
