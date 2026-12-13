program lists(output);
type link = ^node;
     node = record value: integer; next: link end;
var head, p, q, prev: link;
    i, sum: integer;
begin
  head := nil;
  for i := 1 to 2000 do begin
    new(p); p^.value := i; p^.next := head; head := p
  end;
  prev := nil; p := head;
  while p <> nil do begin q := p^.next; p^.next := prev; prev := p; p := q end;
  head := prev;
  sum := 0; p := head;
  while p <> nil do begin sum := sum + p^.value * (p^.value mod 3); p := p^.next end;
  writeln(sum, ' ', head^.value);
  while head <> nil do begin p := head; head := head^.next; dispose(p) end
end.
