program mandel(output);
const w = 40; h = 24; maxit = 60;
var px, py, it, total: integer;
    cr, ci, zr, zi, t: real;
begin
  total := 0;
  for py := 0 to h - 1 do
    for px := 0 to w - 1 do begin
      cr := -2.0 + px * 3.0 / w;
      ci := -1.0 + py * 2.0 / h;
      zr := 0.0; zi := 0.0; it := 0;
      while (it < maxit) and (zr * zr + zi * zi <= 4.0) do begin
        t := zr * zr - zi * zi + cr;
        zi := 2.0 * zr * zi + ci;
        zr := t;
        it := it + 1
      end;
      total := total + it
    end;
  writeln(total)
end.
