program ft(output);
type rec = record a: integer; b: real; c: char end;
var f: file of rec; r: rec; i: integer;
    g: file of set of 0..9; s: set of 0..9;
begin
  rewrite(f);
  for i := 1 to 3 do begin
    f^.a := i; f^.b := i * 1.5; f^.c := chr(64 + i); put(f)
  end;
  reset(f);
  while not eof(f) do begin
    r := f^;
    writeln(r.a:3, r.b:8:2, r.c:2);
    get(f)
  end;
  rewrite(g); s := [1,3,5]; g^ := s; put(g); g^ := [2]; put(g);
  reset(g);
  while not eof(g) do begin s := g^; writeln(3 in s, 2 in s); get(g) end;
  rewrite(f); r.a := 9; r.b := 0.1; r.c := 'z'; write(f, r); reset(f); read(f, r); writeln(r.a, r.b, r.c)
end.
