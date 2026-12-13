program recur(output);
var moves: integer;
function fib(n: integer): integer;
begin
  if n < 2 then fib := n else fib := fib(n - 1) + fib(n - 2)
end;
function ack(m, n: integer): integer;
begin
  if m = 0 then ack := n + 1
  else if n = 0 then ack := ack(m - 1, 1)
  else ack := ack(m - 1, ack(m, n - 1))
end;
procedure hanoi(n: integer; var count: integer);
begin
  if n > 0 then begin
    hanoi(n - 1, count); count := count + 1; hanoi(n - 1, count)
  end
end;
begin
  moves := 0;
  hanoi(12, moves);
  writeln(fib(20), ' ', ack(2, 3), ' ', moves)
end.
