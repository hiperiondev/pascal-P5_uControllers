program collatz(output);
var n, x, steps, best, bestn: integer;
begin
  best := 0; bestn := 1;
  for n := 1 to 3000 do begin
    x := n; steps := 0;
    while x <> 1 do begin
      if odd(x) then x := 3 * x + 1 else x := x div 2;
      steps := steps + 1
    end;
    if steps > best then begin best := steps; bestn := n end
  end;
  writeln(bestn, ' ', best)
end.
