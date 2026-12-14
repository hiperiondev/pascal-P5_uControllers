program stdint_i64_trap_conv(output);
var a: int64_t; i: integer; u: uint64_t;
begin
  a := 4000000000; u := a; writeln(u);
  a := -1;
  u := a;
  writeln(u);
end.
