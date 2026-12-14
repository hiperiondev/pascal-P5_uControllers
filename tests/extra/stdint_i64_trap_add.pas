program stdint_i64_trap_add(output);
var a: int64_t;
begin
  a := 9223372036854775807;
  writeln(a);
  a := a + 1;
  writeln(a);
end.
