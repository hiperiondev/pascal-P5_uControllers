program writearray(output);
{ Long packed arrays of characters and fraction widths larger than the digits of a double. }
var
  a: packed array [1..2000] of char;
  i, n: integer;
  f: text;
  r: real;
begin
  for i := 1 to 2000 do a[i] := chr(ord('a') + i mod 26);
  a[1] := '<';
  a[2000] := '>';
  writeln(a);
  writeln(a: 2003);
  writeln('end of the arrays');
  write(0.5: 1: 1300);
  writeln;
  { count what was written: the text goes to a file first }
  rewrite(f);
  write(f, 0.25: 1: 1300);
  writeln(f);
  reset(f);
  n := 0;
  while not eoln(f) do begin
    read(f, a[1]);
    n := n + 1
  end;
  writeln('characters of 0.25:1:1300 = ', n);
  rewrite(f);
  write(f, '1');
  for i := 1 to 149 do write(f, '0');
  writeln(f);
  reset(f);
  read(f, r);
  writeln('a real with 150 digits: ', r: 24)
end.
