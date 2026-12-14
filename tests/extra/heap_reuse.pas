program heap_reuse(output);
{ Disposed blocks of different sizes are merged and split, so a program that allocates and disposes blocks of growing
  sizes does not exhaust the heap. }
type
  small = array[1..4] of integer;
  big = array[1..400] of integer;
var
  ps: array[1..100] of ^small;
  pb: ^big;
  i, round, sum: integer;
begin
  sum := 0;
  for round := 1 to 2000 do
  begin
    for i := 1 to 100 do
    begin
      new(ps[i]);
      ps[i]^[1] := i
    end;
    for i := 1 to 100 do
    begin
      sum := sum + ps[i]^[1];
      dispose(ps[i])
    end;
    new(pb);
    pb^[400] := round;
    sum := sum + pb^[400];
    dispose(pb)
  end;
  writeln(sum)
end.
