program files(output);
{ File variables of the main program: each takes one entry of the table of file objects (PAS_MAX_FILES). }
var
  t: text;
  u: text;
  n: file of integer;
  i, k, total: integer;
procedure dump(var f: text);
begin
  while not eof(f) do begin
    while not eoln(f) do begin
      write(f^);
      get(f)
    end;
    writeln;
    readln(f)
  end
end;

begin
  rewrite(t);
  writeln(t, 'abc');
  writeln(t, 'de');
  rewrite(u);
  writeln(u, 12, ' ', 34);
  rewrite(n);
  for i := 1 to 5 do write(n, i * i);
  reset(t);
  reset(u);
  reset(n);
  total := 0;
  while not eof(n) do begin
    read(n, k);
    total := total + k
  end;
  writeln(total);
  read(u, i, k);
  writeln(i + k);
  dump(t)
end.
