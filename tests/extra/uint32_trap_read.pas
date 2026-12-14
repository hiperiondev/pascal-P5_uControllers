program uint32trapread(output, t);
{ a number above 4294967295 is a read error for a uint32 }
var a: uint32;
    t: text;
begin
  rewrite(t);
  writeln(t, '4294967295 4294967296');
  reset(t);
  read(t, a);
  writeln(a);
  read(t, a);
  writeln('not reached', a)
end.
