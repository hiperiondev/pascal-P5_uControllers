program stdint_trap_u8(output);
var d: uint8_t; i: integer;
begin
  d := 0; i := 1;
  d := d - i;
  writeln(d);
end.
