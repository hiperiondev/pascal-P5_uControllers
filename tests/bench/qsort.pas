program qsort(output);
const n = 3000;
var a: array[1..n] of integer;
    i, seed, check: integer;
procedure sort(lo, hi: integer);
var i, j, pivot, t: integer;
begin
  i := lo; j := hi; pivot := a[(lo + hi) div 2];
  repeat
    while a[i] < pivot do i := i + 1;
    while pivot < a[j] do j := j - 1;
    if i <= j then begin t := a[i]; a[i] := a[j]; a[j] := t; i := i + 1; j := j - 1 end
  until i > j;
  if lo < j then sort(lo, j);
  if i < hi then sort(i, hi)
end;
begin
  seed := 4321;
  for i := 1 to n do begin seed := (seed * 421 + 1663) mod 7875; a[i] := seed end;
  sort(1, n);
  check := 0;
  for i := 1 to n do check := (check * 17 + a[i]) mod 1000003;
  writeln(a[1], ' ', a[n], ' ', check)
end.
