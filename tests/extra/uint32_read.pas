program uint32read(output, t);
{ read takes a uint32 as an unsigned decimal number up to 4294967295 }
var a, b, c: uint32;
    t: text;
begin
  rewrite(t);
  writeln(t, '4294967295 2147483648');
  writeln(t, '+42');
  reset(t);
  read(t, a, b);
  readln(t);
  read(t, c);
  writeln(a, b, c);
  writeln(a - b)
end.
